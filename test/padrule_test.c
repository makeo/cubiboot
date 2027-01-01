// padrule.c: the controller boot rule's evidence accounting, decision and tick state machine;
// iplpad.c: the pad-driver locators on synthetic code and, when BS2_DIR names a directory with
// descrambled IPL images (bs2_ntsc10.bin bs2_ntsc11.bin bs2_ntsc12.bin bs2_pal10.bin
// bs2_pal11.bin bs2_pal12.bin), the per-revision table checked against those images.
// The images are never part of the repository; without BS2_DIR those checks are skipped.
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int16_t s16; typedef int32_t s32;
#define __attribute_data__
#define OSReport(...) printf("    " __VA_ARGS__)
#define PAD_BUTTON_LEFT 0x0001
#define PAD_BUTTON_RIGHT 0x0002
#define PAD_BUTTON_DOWN 0x0004
#define PAD_BUTTON_UP 0x0008
#define PAD_TRIGGER_Z 0x0010
#define PAD_TRIGGER_R 0x0020
#define PAD_TRIGGER_L 0x0040
#define PAD_BUTTON_A 0x0100
#define PAD_BUTTON_B 0x0200
#define PAD_BUTTON_X 0x0400
#define PAD_BUTTON_Y 0x0800
#define PAD_BUTTON_START 0x1000

// the IPL-side types the rule uses (structs.h, games.h, ipl.h on the console)
typedef struct { u16 button; int8_t sx, sy, cx, cy; u8 tl, tr, aa, ab; int8_t err; } PADStatus;
typedef struct { PADStatus pad; u16 buttons_down, buttons_up, unk, analog_down, analog_up; } bios_pad;
typedef enum { GM_FILE_TYPE_UNKNOWN, GM_FILE_TYPE_DIRECTORY, GM_FILE_TYPE_PROGRAM, GM_FILE_TYPE_GAME } gm_file_type_t;
typedef struct { u8 game_id[6]; u8 disc_num, disc_ver, padding, dvd_bnr_type; u32 dvd_bnr_offset, dvd_dol_offset, dvd_fst_offset, dvd_fst_size, dvd_max_fst_size; } gm_extra_t;
typedef struct gm_file_entry_struct gm_file_entry_t;
struct gm_file_entry_struct { char path[128]; gm_extra_t extra; gm_file_type_t type; gm_file_entry_t *second; };
typedef enum { IPL_UNKNOWN, IPL_NTSC_10_001, IPL_NTSC_10_002, IPL_DEV_10, IPL_NTSC_11_001, IPL_PAL_10_001, IPL_PAL_10_002, IPL_MPAL_11, IPL_TDEV_11, IPL_NTSC_12_001, IPL_NTSC_12_101, IPL_PAL_12_101 } ipl_revision_t;

// stand-ins for the console side
static bios_pad ipl_pad; bios_pad *pad_status = &ipl_pad;
gm_file_entry_t boot_entry, second_boot_entry;
static gm_file_entry_t scan[8]; int game_backing_count = 0; static int mcp_calls = 0;
gm_file_entry_t *gm_get_game_entry(int i) { return i < game_backing_count ? &scan[i] : NULL; }
void mcp_set_gameid(gm_file_entry_t *e) { (void)e; mcp_calls++; }
static const char *game_exts[] = {".gcm", ".iso", ".fdi"}, *prog_exts[] = {".dol", ".dol+cli"};
gm_file_type_t gm_get_file_type(const char *path) {           // as games.c
    const char *ext = strrchr(path, '.'); if (!ext) return GM_FILE_TYPE_UNKNOWN;
    for (unsigned i = 0; i < 3; i++) if (!strcasecmp(ext, game_exts[i])) return GM_FILE_TYPE_GAME;
    for (unsigned i = 0; i < 2; i++) if (!strcasecmp(ext, prog_exts[i])) return GM_FILE_TYPE_PROGRAM;
    return GM_FILE_TYPE_UNKNOWN;
}
static bool g_found_swiss = true;
bool emu_can_boot(gm_file_type_t t) { return (t == GM_FILE_TYPE_PROGRAM || t == GM_FILE_TYPE_GAME) ? g_found_swiss : true; } // as emu/tweaks.c
bool is_swiss(char *p) { const char *f = strrchr(p, '/'); f = f ? f + 1 : p; return strlen(f) >= 10 && !strncasecmp(f, "swiss", 5) && !strcasecmp(f + strlen(f) - 4, ".dol"); }

#include "padrule.c"
#include "iplpad.c"

// the hardware sampling step: the cases feed evidence themselves
void padrule_sample(void) {}

static int fails = 0;
static void reset(void) {
    memset(&ipl_pad, 0, sizeof ipl_pad); memset(padrule_button, 0, sizeof padrule_button);
    padrule_nopad[0] = padrule_default[0] = 0; padrule_state = PADRULE_UNDECIDED;
    padrule_held = 0; padrule_pad_seen = 0; padrule_frames = 0; padrule_after_anim = 0; pad_detect = PAD_DETECT_IPL;
    memset(padrule_chan, 0, sizeof padrule_chan); padrule_bits_active = 0;
    memset(&boot_entry, 0, sizeof boot_entry); memset(&second_boot_entry, 0, sizeof second_boot_entry); g_found_swiss = true;
    game_backing_count = 0; mcp_calls = 0;
}
static gm_file_entry_t *add_game(const char *path, u32 dol_off, const char *id, int disc) {
    gm_file_entry_t *e = &scan[game_backing_count++]; memset(e, 0, sizeof *e);
    strcpy(e->path, path); e->type = GM_FILE_TYPE_GAME; e->extra.dvd_dol_offset = dol_off; memcpy(e->extra.game_id, id, 6); e->extra.disc_num = disc; return e;
}
// a whole animation as the IPL's pad driver shows it: `pads` controllers in the first ports
// (EnabledBits), the other ports reset again every frame, `buttons` held on the pads
static u32 g_frame = 0;
static void frame(u16 buttons, int pads) {
    u32 en = 0, rs = 0;
    for (int ch = 0; ch < 4; ch++) { if (ch < pads) en |= 0x80000000u >> ch; else rs |= 0x80000000u >> ch; }
    for (int f = 0; f < 8; f++) {
        g_frame++;
        padrule_ipl_frame(false, NULL, true, en, rs, pads < 4 ? pads : 32, g_frame);
        if (pads) padrule_note_buttons(buttons);
    }
}
static void check(const char *name, u32 want, const char *path) {
    u32 got = padrule_decide(); bool ok = got == want && (!path || !strcmp(boot_entry.path, path));
    printf("%s %s: state=%u path=%s\n", ok ? "ok  " : "FAIL", name, got, boot_entry.path); if (!ok) fails++;
}
static void expect(const char *name, long got, long want) {
    printf("%s %s: %ld (want %ld)\n", got == want ? "ok  " : "FAIL", name, got, want); if (got != want) fails++;
}

int main(void) {
    reset(); expect("active with nothing set", padrule_active(), 0);
    reset(); strcpy(padrule_nopad, "/gcremote.dol"); expect("active with nopad", padrule_active(), 1);

    // presence: only proven silence on every port selects nopad_program
    reset(); strcpy(padrule_nopad, "/a.dol"); strcpy(padrule_default, "/default.dol"); check("nothing sampled -> unresolved -> default", PADRULE_BOOT, "/default.dol");
    reset(); strcpy(padrule_nopad, "/a.dol"); frame(0, 0); check("no pad, every port reset frame after frame -> nopad", PADRULE_BOOT, "/a.dol");
    reset(); strcpy(padrule_nopad, "/a.dol"); frame(0, 1); check("pad, nothing held, no default -> menu", PADRULE_MENU, NULL);
    reset(); strcpy(padrule_nopad, "/a.dol"); strcpy(padrule_default, "/default.dol"); frame(0, 1); check("pad, nothing held -> default", PADRULE_BOOT, "/default.dol");
    reset(); strcpy(padrule_default, "/default.dol"); frame(0, 0); check("no pad, no nopad key -> default", PADRULE_BOOT, "/default.dol");
    reset(); strcpy(padrule_nopad, "/a.dol"); padrule_poll_frame(0x00000080u); frame(0, 0); check("IPL polling port 1 (SIPOLL EN0) -> present -> menu", PADRULE_MENU, NULL);
    reset(); strcpy(padrule_nopad, "/a.dol"); for (int f = 1; f <= 8; f++) padrule_ipl_frame(false, NULL, true, 0, 0, 32, f); check("driver idle, never seen active -> unknown -> menu", PADRULE_MENU, NULL);
    // buttons
    reset(); strcpy(padrule_nopad, "/a.dol"); strcpy(padrule_button[3], "/up.dol"); strcpy(padrule_button[2], "/swiss-gc.dol"); strcpy(padrule_button[9], "stop");
    frame(0, 1); frame(PAD_BUTTON_UP, 1); frame(0, 1); check("up held once during the animation -> up.dol", PADRULE_BOOT, "/up.dol");
    reset(); strcpy(padrule_button[2], "/swiss-gc.dol"); g_found_swiss = false; frame(PAD_BUTTON_DOWN, 1); check("down -> /swiss-gc.dol as a program entry", PADRULE_BOOT, "/swiss-gc.dol");
    reset(); strcpy(padrule_button[3], "/up.dol"); g_found_swiss = false; frame(PAD_BUTTON_UP, 1); check("non-swiss target without /swiss-gc.dol -> menu", PADRULE_MENU, NULL);
    reset(); strcpy(padrule_button[9], "stop"); strcpy(padrule_button[3], "/up.dol"); frame(PAD_BUTTON_B | PAD_BUTTON_UP, 1); check("B=stop beats up", PADRULE_STOP, NULL);
    reset(); strcpy(padrule_button[3], "/up.dol"); frame(PAD_BUTTON_A | PAD_BUTTON_UP, 1); check("A unbound forces the menu", PADRULE_MENU, NULL);
    reset(); strcpy(padrule_button[8], "/a.dol"); frame(PAD_BUTTON_A, 1); check("A bound -> boots", PADRULE_BOOT, "/a.dol");
    reset(); strcpy(padrule_button[4], "/z.dol"); strcpy(padrule_default, "/default.dol"); frame(PAD_TRIGGER_Z, 1); check("Z never binds", PADRULE_BOOT, "/default.dol");
    reset(); strcpy(padrule_button[5], "/r.dol"); strcpy(padrule_button[6], "/l.dol"); strcpy(padrule_button[10], "/x.dol"); frame(PAD_BUTTON_X, 2); check("X bound", PADRULE_BOOT, "/x.dol");
    reset(); strcpy(padrule_button[12], "/start.dol"); frame(PAD_BUTTON_START, 4); check("start on pad 4", PADRULE_BOOT, "/start.dol");
    reset(); strcpy(padrule_button[0], "/left.dol"); strcpy(padrule_button[1], "/right.dol"); frame(PAD_BUTTON_LEFT | PAD_BUTTON_RIGHT, 1); check("left before right (bit order)", PADRULE_BOOT, "/left.dol");
    // game image targets: booted from the scanned root entry, as the menu does
    const char *iso = "/Some Game (USA).iso";
    reset(); add_game("/other.gcm", 0x1000, "GXXE01", 0); add_game(iso, 0x2e00, "GYYE01", 0); strcpy(padrule_button[12], iso); frame(PAD_BUTTON_START, 1);
    check("start -> iso from the scan", PADRULE_BOOT, iso);
    expect("  entry type GAME", boot_entry.type, GM_FILE_TYPE_GAME); expect("  dol offset kept", boot_entry.extra.dvd_dol_offset, 0x2e00); expect("  mcp_set_gameid calls", mcp_calls, 1);
    reset(); add_game("/other.gcm", 0x1000, "GXXE01", 0); strcpy(padrule_button[12], iso); frame(PAD_BUTTON_START, 1); check("missing iso -> menu", PADRULE_MENU, NULL);
    reset(); add_game(iso, 0x2e00, "GYYE01", 0); strcpy(padrule_nopad, iso); frame(0, 0); check("nopad -> iso", PADRULE_BOOT, iso);
    reset(); add_game(iso, 0x2e00, "GYYE01", 0); g_found_swiss = false; strcpy(padrule_default, iso); frame(0, 1); check("iso without /swiss-gc.dol -> menu (as the menu refuses)", PADRULE_MENU, NULL);
    reset(); strcpy(padrule_default, "/notes.txt"); frame(0, 1); check("unknown extension -> menu", PADRULE_MENU, NULL);
    reset(); { gm_file_entry_t *d1 = add_game("/game-disc1.iso", 0x100, "GMDE01", 0); gm_file_entry_t *d2 = add_game("/game-disc2.iso", 0x200, "GMDE01", 1); d1->second = d2; d2->second = d1; }
    strcpy(padrule_default, "/GAME-DISC1.ISO"); frame(0, 1); check("multi-disc, case-insensitive path", PADRULE_BOOT, "/game-disc1.iso");
    expect("  second disc copied", boot_entry.second == &second_boot_entry && !strcmp(second_boot_entry.path, "/game-disc2.iso"), 1);
    reset(); strcpy(padrule_button[3], "/up.dol"); expect("needs_scan with a dol only", padrule_needs_scan(), 0);
    reset(); strcpy(padrule_nopad, iso); expect("needs_scan with an iso", padrule_needs_scan(), 1);

    // evidence from the pad driver's words, frame by frame
    {
        reset(); strcpy(padrule_nopad, "/a.dol");
        for (u32 f = 1; f <= 6; f++) padrule_ipl_frame(false, NULL, true, 0, 0x70000000, 0, f);
        check("no pad: en=0 rs=70000000 rc=0 for 6 frames -> proven absent -> nopad", PADRULE_BOOT, "/a.dol");
        reset(); strcpy(padrule_nopad, "/a.dol");
        for (u32 f = 1; f <= 5; f++) padrule_ipl_frame(false, NULL, true, 0, 0x70000000, 0, f);
        check("same, 5 frames only (the first reset proves nothing) -> unknown -> menu", PADRULE_MENU, NULL);
        reset(); strcpy(padrule_nopad, "/a.dol"); strcpy(padrule_default, "/default.dol");
        for (u32 f = 1; f <= 6; f++) padrule_ipl_frame(false, NULL, true, 0x80000000, 0x30000000, 1, f);
        check("pad in P1: en=80000000 rs=30000000 rc=1 -> present -> default", PADRULE_BOOT, "/default.dol");
        expect("  P1 present 6 / obs 0, P2..P4 obs 5", padrule_chan[0].present == 6 && padrule_chan[0].obs == 0 && padrule_chan[1].obs == 5 && padrule_chan[2].obs == 5 && padrule_chan[3].obs == 5, 1);
        reset(); strcpy(padrule_nopad, "/a.dol");
        for (u32 f = 1; f <= 6; f++) for (int k = 0; k < 3; k++) padrule_ipl_frame(false, NULL, true, 0, 0x70000000, 0, f);
        check("three samples per frame still need 6 frames", PADRULE_BOOT, "/a.dol"); expect("  P1 obs counted once per frame", padrule_chan[0].obs, 5);
        reset(); strcpy(padrule_nopad, "/a.dol");
        for (u32 f = 1; f <= 4; f++) padrule_ipl_frame(false, NULL, true, 0, 0x70000000, 0, f);
        for (u32 f = 5; f <= 6; f++) padrule_ipl_frame(false, NULL, true, 0x40000000, 0x30000000, 0, f);
        check("pad plugged into P2 after 4 resets -> present, its observations reset -> menu", PADRULE_MENU, NULL);
        expect("  P2 obs 0 present 2", padrule_chan[1].obs == 0 && padrule_chan[1].present == 2, 1);
        reset(); strcpy(padrule_nopad, "/a.dol");
        padrule_ipl_frame(false, NULL, true, 0, 0x70000000, 0, 1);
        for (u32 f = 2; f <= 6; f++) padrule_ipl_frame(false, NULL, true, 0, 0, 32, f);
        check("idle-and-not-enabled frames after one reset -> proven -> nopad", PADRULE_BOOT, "/a.dol");
        // SI Type[] (revisions whose SDK has it): error byte 8 = absence, GameCube type = presence, EnabledBits wins
        reset(); strcpy(padrule_nopad, "/a.dol");
        { u32 tw[4] = { 8, 0x09002008, 8, 8 }; for (u32 f = 1; f <= 6; f++) padrule_ipl_frame(true, tw, true, 0, 0x70000000, 0, f); }
        check("Type[] = 8 on all ports (one with stale pad bytes) + resets -> nopad", PADRULE_BOOT, "/a.dol");
        reset(); strcpy(padrule_nopad, "/a.dol");
        { u32 tw[4] = { 0x09002000, 8, 8, 8 }; for (u32 f = 1; f <= 6; f++) padrule_ipl_frame(true, tw, true, 0x80000000, 0x70000000, 1, f); }
        check("Type[0] GameCube + EnabledBits -> present -> menu", PADRULE_MENU, NULL);
        reset();
        { u32 tw[4] = { 0x80, 0x80, 0x80, 0x80 }; for (u32 f = 1; f <= 6; f++) padrule_ipl_frame(true, tw, false, 0, 0, 32, f); }
        expect("Type[] busy, no bits -> nothing", padrule_chan[0].obs == 0 && !padrule_pad_seen, 1);
    }

    // the tick state machine (what bs2tick returns)
    {
        reset(); expect("tick without any key -> stock", padrule_tick(false, true), PADRULE_TICK_STOCK);
        reset(); strcpy(padrule_nopad, "/a.dol");
        expect("animation running -> wait", padrule_tick(false, true), PADRULE_TICK_WAIT);
        frame(0, 0);
        expect("animation done, dol target, scan still running -> start (no scan needed)", padrule_tick(true, true), PADRULE_TICK_START);
        expect("  and again next frame", padrule_tick(true, false), PADRULE_TICK_START);
        reset(); strcpy(padrule_nopad, iso); add_game(iso, 0x2e00, "GYYE01", 0); frame(0, 0);
        expect("iso target, scan running -> wait", padrule_tick(true, true), PADRULE_TICK_WAIT);
        expect("scan done -> start", padrule_tick(true, false), PADRULE_TICK_START);
        reset(); strcpy(padrule_nopad, iso); frame(0, 0);
        { int w = 0; while (padrule_tick(true, true) == PADRULE_TICK_WAIT) w++; expect("scan never ends -> menu after the watchdog", w, PADRULE_WATCHDOG_FRAMES - 1); }
        expect("  then stock", padrule_tick(true, false), PADRULE_TICK_STOCK);
        reset(); strcpy(padrule_nopad, "/a.dol"); frame(0, 1); strcpy(padrule_default, "");
        expect("pad present, nothing to do -> stock (menu)", padrule_tick(true, false), PADRULE_TICK_STOCK);
        expect("  stays stock", padrule_tick(true, false), PADRULE_TICK_STOCK);
    }

    // SI driver Type[] locator: the SDK's completion code with wild-carded registers
    {   // lis r4,0x8148 ; slwi r5,r30,2 ; addi r0,r4,0x1648 ; add r4,r0,r5 ; lwz r0,0(r4) ; rlwinm. ; bne +12 ; li r0,8 ; stw r0,0(r4)
        u32 code[16] = { 0x60000000, 0x60000000, 0x3C808148, 0x57C5103A, 0x38041648, 0x7C802A14, 0x80040000, 0x54000631, 0x4082000C, 0x38000008, 0x90040000, 0x4BFF988D, 0, 0, 0, 0 };
        expect("Type[] from the SDK sequence", padrule_find_si_type(code, 16), 0x81481648);
        u32 code2[16] = { 0, 0, 0x3C608147, 0x57C5103A, 0x3803F000, 0x7C602A14, 0x80030000, 0x54000631, 0x4082000C, 0x38000008, 0x90030000, 0, 0, 0, 0, 0 };
        expect("Type[] with a negative low half / other registers", padrule_find_si_type(code2, 16), 0x8146F000);
        u32 none[16] = { 0, 0, 0x54000631, 0x4082000C, 0x38000008, 0x90040000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        expect("no base -> not found", padrule_find_si_type(none, 16), 0);
        u32 code3[16] = { 0x3C808148, 0x57C5103A, 0x38041648, 0x7C802A14, 0x80040000, 0x54000631, 0x40820010, 0x60000000, 0x38000008, 0x60000000, 0x90040000, 0, 0, 0, 0, 0 };
        expect("tolerant shape (test 3 words back, store after a nop)", padrule_find_si_type(code3, 16), 0x81481648);
        u32 code4[16] = { 0x60000000, 0x38000008, 0x90040000, 0, 0, 0x38000008, 0x9001000c, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        expect("plain `= 8` stores without the BUSY test are not matches", padrule_find_si_type(code4, 16), 0);
        // a struct pointer set up at the function start plus an lwzu displacement:  lis r3,0x8148 ; addi r31,r3,104 ; ... ;
        // slwi r0,r3,2 ; add r3,r31,r0 ; lwzu r0,20(r3) ; rlwinm. ; bne +12 ; li r0,8 ; stw r0,0(r3)
        u32 code5[32] = { 0x3C608148, 0x3BE30068, 0x80040000, 0x7C0802A6, 0x2C000000, 0x80DF0008, 0x80BF000C, 0x38000000, 0x80E60000,
                          0x80BF0000, 0x3C00F000, 0x60000000, 0x60000000, 0x60000000, 0x60000000, 0x60000000, 0x60000000, 0x60000000,
                          0x60000000, 0x60000000, 0x5460103A, 0x7C7F0214, 0x84030014, 0x54000631, 0x4082000C, 0x38000008, 0x90030000, 0, 0, 0, 0, 0 };
        expect("completion shape (struct pointer + lwzu 20)", padrule_find_si_type(code5, 32), 0x8148007C);
        // SIGetResponse: li r4,8 nine words ahead of the store, the base a plain lis/addi
        u32 code6[16] = { 0x60000000, 0x38800008, 0x7C800030, 0x3CA08148, 0x7FC00039, 0x38A5007C, 0x41820014, 0x80050000, 0x54000631, 0x40820008, 0x90850000, 0, 0, 0, 0, 0 };
        expect("SIGetResponse shape (li 9 words back, lis/addi base)", padrule_find_si_type(code6, 16), 0x8148007C);
        u32 code7[16] = { 0x60000000, 0x38800008, 0x38800009, 0x3CA08148, 0x38A5007C, 0x80050000, 0x54000631, 0x40820008, 0x90850000, 0, 0, 0, 0, 0, 0, 0 };
        expect("rZ rewritten before the store -> no match", padrule_find_si_type(code7, 16), 0);
        // PAD bits locator on the PADRead shape (SDA offsets -30840 ResettingBits, -32432 ResettingChan, -30844 EnabledBits)
        u32 code8[32] = { 0x800D8788, 0x7C9FE830, 0x20790003, 0x7C002039, 0x389C0000, 0x5703183A, 0x40820010, 0x800D8150, 0x7C00E800, 0x4082001C,
                          0x3800FFFE, 0x981B000A, 0x60000000, 0x60000000, 0x60000000, 0x48000000, 0x800D8784, 0x7C00E039, 0x40820020, 0x3800FFFF, 0x981B000A, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        s16 off[3]; bool fb = padrule_find_pad_bits(code8, 32, off);
        expect("PAD bits from the PADRead shape", fb && off[0] == -30844 && off[1] == -30840 && off[2] == -32432, 1);
    }

    // the real images (BS2_DIR): the table row of each revision = what iplpad locates in its image
    {
        struct { const char *file; ipl_revision_t rev; u32 sda; u32 type; s16 e, r, c; const char *name; } imgs[] = {
            { "bs2_ntsc10.bin", IPL_NTSC_10_001, 0x81465320, 0,          -30844, -30840, -32432, "NTSC 1.0" },
            { "bs2_ntsc11.bin", IPL_NTSC_11_001, 0x81489120, 0x8148007C, -30148, -30144, -32272, "NTSC 1.1" },
            { "bs2_ntsc12.bin", IPL_NTSC_12_101, 0x8148b640, 0x81481648, -29988, -29984, -32192, "NTSC 1.2 (DOL-101)" },
            { "bs2_pal10.bin",  IPL_PAL_10_001,  0x814b4fc0, 0x814ABF1C, -30148, -30144, -32272, "PAL 1.0" },
            { "bs2_pal11.bin",  IPL_MPAL_11,     0x81483de0, 0x8147AD3C, -30148, -30144, -32272, "MPAL 1.1" },
            { "bs2_pal12.bin",  IPL_PAL_12_101,  0x814b7280, 0x814AD248, -29988, -29984, -32192, "PAL 1.2" },
        };
        const char *dir = getenv("BS2_DIR");
        static u32 img[0x100000 / 4];
        for (unsigned i = 0; i < sizeof imgs / sizeof imgs[0]; i++) {
            const padrule_rev_t *e = NULL;
            for (unsigned k = 0; k < sizeof padrule_rev_table / sizeof padrule_rev_table[0]; k++) if (padrule_rev_table[k].rev == imgs[i].rev) e = &padrule_rev_table[k];
            expect(imgs[i].name, e && e->si_type == imgs[i].type && e->enabled == imgs[i].sda + imgs[i].e && e->resetting == imgs[i].sda + imgs[i].r && e->resetting_chan == imgs[i].sda + imgs[i].c, 1);
            char path[512]; FILE *f = NULL;
            if (dir) { snprintf(path, sizeof path, "%s/%s", dir, imgs[i].file); f = fopen(path, "rb"); }
            if (!f) { printf("skip %s image (set BS2_DIR)\n", imgs[i].name); continue; }
            size_t n = fread(img, 4, sizeof img / 4, f); fclose(f);
            for (size_t k = 0; k < n; k++) img[k] = __builtin_bswap32(img[k]);   // big-endian file
            expect("  Type[] locator on the image", padrule_find_si_type(img, (u32)n), imgs[i].type);
            s16 off[3]; bool fb = padrule_find_pad_bits(img, (u32)n, off);
            expect("  PAD bits locator on the image", fb && off[0] == imgs[i].e && off[1] == imgs[i].r && off[2] == imgs[i].c, 1);
        }
    }
    printf("%s (%d failures)\n", fails ? "FAILED" : "ALL OK", fails); return fails != 0;
}
