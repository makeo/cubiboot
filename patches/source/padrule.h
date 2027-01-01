#pragma once

// Controller boot rule. At the end of the cube animation, decide from the controllers whether to
// start a configured program (button_<name>, nopad_program, default_program; see docs/settings.md)
// instead of showing the menu. Precedence: held button (stop first, then PAD bit order),
// nopad_program, default_program, menu. Anything unproven counts as a controller being present,
// and an unusable target falls through to the menu.
// The decision logic has no hardware dependencies and runs in test/padrule_test.c; the IPL
// parts are under IPL_CODE.

#include <gctypes.h>
#include "const.h"

extern char padrule_nopad[PADRULE_PATH_MAX];
extern char padrule_default[PADRULE_PATH_MAX];
extern char padrule_button[MAX_BUTTONS][PADRULE_PATH_MAX];
extern u32 pad_detect;   // PAD_DETECT_*

#define PAD_DETECT_OFF 0
#define PAD_DETECT_IPL 1

// What bs2tick() should return this frame.
typedef enum {
    PADRULE_TICK_STOCK,   // no decision: show the menu
    PADRULE_TICK_WAIT,    // keep the IPL waiting (STATE_WAIT_LOAD)
    PADRULE_TICK_START,   // start the selected entry (STATE_START_GAME)
} padrule_tick_t;

// Once per frame from bs2tick(). anim_done: the cube animation has finished. scan_running: the
// card scan is still listing the root directory.
padrule_tick_t padrule_tick(bool anim_done, bool scan_running);

// Collects one frame of evidence from the IPL's pad driver (IPL build only).
void padrule_sample(void);

// Called from bs2start() in place of the PADSync() wait. Halts for a "stop" decision, otherwise
// waits for the pad driver to settle, bounded to a second while the rule is active.
void padrule_before_start(void);
