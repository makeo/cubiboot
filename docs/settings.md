# Settings

All settings live in `config.ini` in the root of the SD card, under a `[cubeboot]` section
(see [config.ini](config.ini) for a complete example). Paths are relative to the card root.

```ini
[cubeboot]
cube_color = 00ffff            ; hex colour of the cube, or `random`
cube_logo = logo.png           ; 352x40 px PNG drawn in place of the GameCube logo
force_progressive = 1          ; progressive scan (PAL IPL 1.0 needs it for 480p)
force_swiss_default = 1        ; boot game images through Swiss instead of the built-in apploader
show_watermark = 1             ; draw the version watermark on the menu
disable_mcp_select = 1         ; do not select a memory card game-ID entry for the booted game
preboot_delay_ms = 1500        ; wait this long before the animation (lets a TV/scaler sync)
postboot_delay_ms = 3000       ; keep the finished animation on screen this long before the game
```

## Controller boot rules

These decide, once the cube animation has finished, whether to start a program instead of
showing the menu. The rule watches the controllers during the animation; nothing is read from
the card until the decision is made.

```ini
default_program = swiss-gc.dol ; a controller is present and nothing configured is held -> start this
nopad_program = gcremote.dol   ; no controller is connected at all -> start this
button_y = game.iso            ; Y held during the animation -> start this (DOL or game image)
button_x = stop                ; X held -> fade to black and halt (start nothing)
pad_detect = ipl               ; ipl (default) or off, see below
```

Targets can be a `.dol` (booted through Swiss like any program entry) or a `.gcm`/`.iso`/`.fdi` game image
(booted exactly like the menu's entry for it, so it has to be in the root scan and `swiss-gc.dol`
must be present when `force_swiss_default` is set), or the word `stop`.

Buttons: `button_left`, `button_right`, `button_down`, `button_up`, `button_r`, `button_l`,
`button_a`, `button_b`, `button_x`, `button_y`, `button_start`. Z cannot be bound (the IPL uses it
to switch the boot sound). Holding A while `button_a` is not set forces the menu.

Precedence: a held configured button (`stop` first, then the order above), then `nopad_program`
when no controller answered, then `default_program`, then the menu. Anything the rule cannot
prove counts as "a controller is present", and a target that cannot be used (unknown extension,
game not found on the card, `swiss-gc.dol` needed but missing) falls through to the menu.

### pad_detect

`nopad_program` needs to tell an empty port from a controller that has not pressed anything.
With `pad_detect = ipl` (default) the rule reads the state of the IPL's own pad driver, whose
location differs per IPL revision. NTSC 1.0, 1.1, 1.2 (DOL-101), PAL 1.0, MPAL 1.1 and PAL 1.2 are
known; on any other revision absence is never proven, so `nopad_program` never fires and everything
else still works. A revision is one row in the table in `patches/source/padrule.c`.
`pad_detect = off` skips all of this and assumes a controller.
