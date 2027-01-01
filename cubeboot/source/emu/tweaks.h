#ifndef TWEAKS_H
#define TWEAKS_H

#include <stdint.h>
#include <stdbool.h>
#ifdef IPL_CODE
#include "../games.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

const char* emu_get_device();

// Result of the last flippy_emu_mount() call.
#define EMU_MOUNT_OK         0  // a card is mounted
#define EMU_MOUNT_NO_CARD    1  // no card in any slot
#define EMU_MOUNT_UNREADABLE 2  // a card answered but FatFS cannot mount it
extern int emu_mount_result;

#ifdef IPL_CODE
void emu_update_boot();
bool emu_can_boot(gm_file_type_t type);
void emu_draw_boot_error(gm_file_type_t type, u8 ui_alpha);
bool emu_has_dvd();

bool bnr_cache_get(u8 game_id[6], BNR* bnr);
void bnr_cache_put(u8 game_id[6], BNR* bnr);

#else
void ensure_ipl_loaded(uint8_t* bios_buffer);
#endif

#ifdef __cplusplus
}
#endif

#endif // TWEAKS_H
