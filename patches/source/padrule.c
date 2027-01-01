// Controller boot rule (see padrule.h).
#include "padrule.h"

#ifdef IPL_CODE
#include "picolibc.h"
#include "attr.h"
#include "structs.h"
#include "reloc.h"
#include "time.h"
#include "games.h"
#include "gameid.h"
#include "ipl.h"
#include "emu/tweaks.h"
extern bool is_swiss(char *game_path);    // emu/loader.c
extern u32 (*PADSync)();                   // main.c (IPL reloc)
extern void (*__OSStopAudioSystem)();      // main.c
#endif

// Filled from config.ini by cubeboot.dol; "" means the key is absent.
__attribute_data__ char padrule_nopad[PADRULE_PATH_MAX] = {0};
__attribute_data__ char padrule_default[PADRULE_PATH_MAX] = {0};
__attribute_data__ char padrule_button[MAX_BUTTONS][PADRULE_PATH_MAX] = {{0}};
__attribute_data__ u32 pad_detect = PAD_DETECT_IPL;

#define PADRULE_UNDECIDED 0
#define PADRULE_MENU      1
#define PADRULE_BOOT      2
#define PADRULE_STOP      3

#define PADRULE_CHANNELS 4
#define PADRULE_ABSENT_MIN 5          // absence observations per port before an empty port is proven
#define PADRULE_WATCHDOG_FRAMES 180   // longest wait for the card scan after the animation
#define PADRULE_RESERVED (0x0010 | 0x0080)  // Z (the IPL's boot-sound switch) and the pad library's origin bit
#define PADRULE_A_INDEX 8             // PAD_BUTTON_A = 1 << 8

__attribute_data__ static u32 padrule_state = PADRULE_UNDECIDED;
__attribute_data__ static u16 padrule_held = 0;               // buttons seen held on any controller
__attribute_data__ static u32 padrule_pad_seen = 0;           // a port answered: a controller is there
__attribute_data__ static u32 padrule_frames = 0;
__attribute_data__ static u32 padrule_after_anim = 0;

// per controller port
typedef struct {
    u32 en;        // last EnabledBits / SIPOLL state
    u32 present;   // frames with a controller
    u32 obs;       // absence observations, one per frame at most
    u32 rsn;       // frames seen being reset
    u32 rs_frame;  // frame of the last reset observation
    u32 obs_frame; // frame of the last absence observation
} padrule_chan_t;
__attribute_data__ static padrule_chan_t padrule_chan[PADRULE_CHANNELS];
__attribute_data__ static u32 padrule_bits_active = 0;   // the pad driver has been seen working

// Where each IPL revision keeps its pad driver's state. SI Type[4] (revisions whose SDK has it):
// error byte 8 = no response, 0x09xxxx00 = a GameCube pad answered, 0x80 = query in progress.
// PAD.c EnabledBits / ResettingBits (0x80000000 >> port) / ResettingChan (32 = idle).
// Addresses are absolute. A revision not listed leaves them 0: absence is never proven and
// nopad_program never fires. test/iplpad.c derives a row from a descrambled IPL image.
typedef struct {
    ipl_revision_t rev;
    u32 si_type, enabled, resetting, resetting_chan;
} padrule_rev_t;
static const padrule_rev_t padrule_rev_table[] = {
    { IPL_NTSC_10_001, 0,           0x8145DAA4u, 0x8145DAA8u, 0x8145D470u },  // no SI Type[] in this SDK
    { IPL_NTSC_11_001, 0x8148007Cu, 0x81481B5Cu, 0x81481B60u, 0x81481310u },
    { IPL_NTSC_12_101, 0x81481648u, 0x8148411Cu, 0x81484120u, 0x81483880u },
    { IPL_PAL_10_001,  0x814ABF1Cu, 0x814AD9FCu, 0x814ADA00u, 0x814AD1B0u },
    { IPL_MPAL_11,     0x8147AD3Cu, 0x8147C81Cu, 0x8147C820u, 0x8147BFD0u },
    { IPL_PAL_12_101,  0x814AD248u, 0x814AFD5Cu, 0x814AFD60u, 0x814AF4C0u },
};
#define SI_TYPE_NO_RESPONSE 0x00000008u
#define SI_TYPE_GC          0x08000000u
#define SI_TYPE_ERROR_MASK  0x000000FFu
__attribute_data__ static u32 padrule_type_addr = 0;                          // resolved Type[] address, 0 = none
__attribute_data__ static u32 padrule_bits_en = 0, padrule_bits_rs = 0, padrule_bits_rc = 0;
__attribute_data__ static int padrule_resolved = 0;
__attribute_data__ static u32 padrule_type_words[PADRULE_CHANNELS];

// Evidence
static bool padrule_active(void) {
    if (padrule_nopad[0] || padrule_default[0]) return true;
    for (int i = 0; i < MAX_BUTTONS; i++) if (padrule_button[i][0]) return true;
    return false;
}

static void padrule_note_buttons(u16 buttons) {
    padrule_held |= buttons;
}

// Ports the IPL polls (SIPOLL EN0..EN3, bits 7..4) hold a controller.
static void padrule_poll_frame(u32 sipoll) {
    for (int ch = 0; ch < PADRULE_CHANNELS; ch++) {
        if (!((sipoll >> (7 - ch)) & 1)) continue;
        padrule_chan_t *c = &padrule_chan[ch];
        c->present++;
        c->obs = 0;
        padrule_pad_seen = 1;
    }
}

// One frame of pad driver state per port:
//   EnabledBits bit set                       -> present
//   SI Type[] GameCube type, error 0          -> present;  error byte 8 -> absence
//   reset in progress on two distinct frames  -> absence (the menu resets only unenabled ports)
//   none of these while the driver is active  -> absence
// One absence observation per port per frame; PADRULE_ABSENT_MIN of them prove a port empty.
static void padrule_ipl_frame(bool have_type, const u32 tw[PADRULE_CHANNELS], bool have_bits, u32 en, u32 rs, int rc, u32 frame) {
    if (have_bits && (en || rs || (rc >= 0 && rc < PADRULE_CHANNELS))) padrule_bits_active = 1;
    for (int ch = 0; ch < PADRULE_CHANNELS; ch++) {
        padrule_chan_t *c = &padrule_chan[ch];
        u32 bit = 0x80000000u >> ch;
        u32 w = have_type ? tw[ch] : 0;
        bool resetting = have_bits && ((rs & bit) || rc == ch);
        int ev = 0;
        if (have_bits) c->en = (en & bit) ? 1 : 0;
        if (have_bits && (en & bit)) {
            ev = 1;
            c->obs = 0;
        } else if (have_type && (w & SI_TYPE_GC) && !(w & SI_TYPE_ERROR_MASK)) {
            ev = 1;
        } else if (have_type && (w & SI_TYPE_ERROR_MASK) == SI_TYPE_NO_RESPONSE) {
            ev = -1;
        } else if (resetting) {
            bool earlier = c->rsn && c->rs_frame != frame;
            if (c->rs_frame != frame) { c->rsn++; c->rs_frame = frame; }
            if (earlier) ev = -1;
        } else if (have_bits && padrule_bits_active) {
            ev = -1;
        }
        if (ev > 0) {
            c->present++;
            padrule_pad_seen = 1;
        } else if (ev < 0 && c->obs_frame != frame) {
            c->obs++;
            c->obs_frame = frame;
        }
    }
}

// True only on positive evidence that no port answered.
static bool padrule_no_controller(void) {
    if (padrule_pad_seen) return false;
    for (int ch = 0; ch < PADRULE_CHANNELS; ch++) if (padrule_chan[ch].obs < PADRULE_ABSENT_MIN) return false;
    return true;
}

// Decision

// True when a rule key names a game image, which needs the card scan's entries.
static bool padrule_needs_scan(void) {
    if (gm_get_file_type(padrule_nopad) == GM_FILE_TYPE_GAME) return true;
    if (gm_get_file_type(padrule_default) == GM_FILE_TYPE_GAME) return true;
    for (int i = 0; i < MAX_BUTTONS; i++) if (gm_get_file_type(padrule_button[i]) == GM_FILE_TYPE_GAME) return true;
    return false;
}

// Fills boot_entry for a card path the way the menu does on START: a DOL becomes a program
// entry, a game image the entry the root scan built. Returns false for an unknown extension, a
// missing /swiss-gc.dol or a game not in the scan.
static bool padrule_select(const char *path) {
    if (path == NULL || path[0] == '\0') return false;

    gm_file_type_t type = gm_get_file_type(path);
    if (type == GM_FILE_TYPE_PROGRAM) {
        if (!is_swiss((char*)path) && !emu_can_boot(GM_FILE_TYPE_PROGRAM)) {
            OSReport("padrule: %s needs /swiss-gc.dol, menu\n", path);
            return false;
        }
        memset(&boot_entry, 0, sizeof(boot_entry));
        strncpy(boot_entry.path, path, sizeof(boot_entry.path) - 1);
        boot_entry.type = GM_FILE_TYPE_PROGRAM;
        boot_entry.second = NULL;
        OSReport("padrule: booting %s\n", boot_entry.path);
        return true;
    }

    if (type == GM_FILE_TYPE_GAME) {
        if (!emu_can_boot(GM_FILE_TYPE_GAME)) {
            OSReport("padrule: %s needs /swiss-gc.dol, menu\n", path);
            return false;
        }
        for (int i = 0; i < game_backing_count; i++) {
            gm_file_entry_t *entry = gm_get_game_entry(i);
            if (entry == NULL || entry->type != GM_FILE_TYPE_GAME) continue;
            if (strcasecmp(entry->path, path) != 0) continue;

            // same as handle_gameselect_inputs()
            mcp_set_gameid(entry);
            memcpy(&boot_entry, entry, sizeof(gm_file_entry_t));
            if (boot_entry.second != NULL) {
                memcpy(&second_boot_entry, boot_entry.second, sizeof(gm_file_entry_t));
                boot_entry.second = &second_boot_entry;
            }
            OSReport("padrule: booting game %s\n", boot_entry.path);
            return true;
        }
        OSReport("padrule: game %s not found in the root scan, menu\n", path);
        return false;
    }

    OSReport("padrule: %s has no bootable extension, menu\n", path);
    return false;
}

static u32 padrule_decide(void) {
    u16 held = padrule_held & ~PADRULE_RESERVED;
    if ((held & (1 << PADRULE_A_INDEX)) && !padrule_button[PADRULE_A_INDEX][0]) {
        OSReport("padrule: A held, menu\n");
        return PADRULE_MENU;
    }
    for (int i = 0; i < MAX_BUTTONS; i++) {
        if ((held & (1 << i)) && padrule_button[i][0] && strcmp(padrule_button[i], "stop") == 0) {
            OSReport("padrule: stop button held\n");
            return PADRULE_STOP;
        }
    }
    for (int i = 0; i < MAX_BUTTONS; i++) {
        if ((held & (1 << i)) && padrule_button[i][0]) {
            return padrule_select(padrule_button[i]) ? PADRULE_BOOT : PADRULE_MENU;
        }
    }
    if (padrule_nopad[0]) {
        if (padrule_no_controller()) {
            OSReport("padrule: no controller on any port\n");
            return padrule_select(padrule_nopad) ? PADRULE_BOOT : PADRULE_MENU;
        }
        if (!padrule_pad_seen) OSReport("padrule: presence unresolved, treated as present\n");
    }
    if (padrule_default[0]) {
        return padrule_select(padrule_default) ? PADRULE_BOOT : PADRULE_MENU;
    }
    return PADRULE_MENU;
}

padrule_tick_t padrule_tick(bool anim_done, bool scan_running) {
    if (padrule_state == PADRULE_MENU || !padrule_active()) return PADRULE_TICK_STOCK;

    if (padrule_state == PADRULE_UNDECIDED) {
        padrule_frames++;
        padrule_sample();
        if (!anim_done) return PADRULE_TICK_WAIT;   // neither the menu nor a boot is committed yet
        // a game image target needs the card scan; wait for it, up to the watchdog
        padrule_after_anim++;
        if (scan_running && padrule_needs_scan()) {
            if (padrule_after_anim < PADRULE_WATCHDOG_FRAMES) return PADRULE_TICK_WAIT;
            OSReport("padrule: card scan still running after %u frames, menu\n", padrule_after_anim);
            padrule_state = PADRULE_MENU;
            return PADRULE_TICK_STOCK;
        }
        padrule_state = padrule_decide();
    }

    // the IPL fades out and calls bs2start as for a menu start
    if (padrule_state == PADRULE_BOOT || padrule_state == PADRULE_STOP) return PADRULE_TICK_START;
    return PADRULE_TICK_STOCK;
}

#ifdef IPL_CODE
// Hardware side
#define SI_POLL_REG (*(volatile u32*)0xCC006430u)

// Looks the IPL revision up in the table; anything else leaves the addresses 0.
static void padrule_resolve_ipl(void) {
    padrule_resolved = 1;
    ipl_revision_t rev = get_ipl_revision();
    for (u32 i = 0; i < sizeof padrule_rev_table / sizeof padrule_rev_table[0]; i++) {
        if (padrule_rev_table[i].rev != rev) continue;
        padrule_type_addr = padrule_rev_table[i].si_type;
        padrule_bits_en = padrule_rev_table[i].enabled;
        padrule_bits_rs = padrule_rev_table[i].resetting;
        padrule_bits_rc = padrule_rev_table[i].resetting_chan;
    }
    OSReport("padrule: IPL revision %d: SI Type[] %08x, PAD bits %08x %08x %08x\n", rev,
             padrule_type_addr, padrule_bits_en, padrule_bits_rs, padrule_bits_rc);
}

void padrule_sample(void) {
    padrule_note_buttons(pad_status->pad.button);   // the IPL's merged pad, when it polls
    if (pad_detect != PAD_DETECT_IPL) {
        padrule_pad_seen = 1;
        return;
    }
    padrule_poll_frame(SI_POLL_REG);
    if (!padrule_resolved) padrule_resolve_ipl();
    if (!padrule_type_addr && !padrule_bits_en) return;   // nothing to read: unproven = present
    u32 en = 0, rs = 0; int rc = 32;
    if (padrule_bits_en) {
        en = *(volatile u32*)padrule_bits_en;
        rs = *(volatile u32*)padrule_bits_rs;
        rc = (int)*(volatile u32*)padrule_bits_rc;
    }
    for (int ch = 0; ch < PADRULE_CHANNELS; ch++) {
        padrule_type_words[ch] = padrule_type_addr ? *(volatile u32*)(padrule_type_addr + 4 * ch) : 0;
    }
    padrule_ipl_frame(padrule_type_addr != 0, padrule_type_words, padrule_bits_en != 0, en, rs, rc, padrule_frames);
}

// The menu re-probes empty ports every frame, so PADSync() may never settle mid-chain; bound the
// wait to a second while the rule is active.
static void padrule_pad_sync(void) {
    if (!padrule_active()) { while (!PADSync()); return; }
    u64 t0 = gettime();
    while (!PADSync() && diff_msec(t0, gettime()) < 1000);
}

void padrule_before_start(void) {
    if (padrule_state == PADRULE_STOP) {
        // button_<x> = stop: the IPL has faded to black, start nothing
        OSReport("padrule: stop, halting\n");
        gm_deinit_thread();
        padrule_pad_sync();
        OSDisableInterrupts();
        __OSStopAudioSystem();
        while (1);
    }
    padrule_pad_sync();
}
#endif
