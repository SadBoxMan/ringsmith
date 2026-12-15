# Controls: pads, keyboard and mouse in the port (ER-178, ER-429)

Written by ER-178 (Opus 5.5, high), Mon 23 Nov 2026. The port's controller input: which pads it reads, how they map to
the DualShock 2 the game expects, and what the game itself asks of the pad. Patch: `patches/er178_native_pads.patch`
(the fifteenth local patch; notes in `tools/recomp/ER-178_native_pads.md`). Run record: `docs/recomp_spike.md`
section 20. Rule followed (roadmap, "Port controls"): DualShock-family pads first, as shipped; Xbox too.

**Keyboard and mouse** were added by ER-429 (Sat 12 Dec 2026): the next section. Their specification, with every
address, is `docs/input_design.md`; patch `patches/er429_keyboard_mouse.patch` (the fifty-first local patch); run record
`docs/recomp_spike.md` section 68.

## Keyboard and mouse (patch 51, the default)

The keyboard and mouse work beside the pads at all times. A key does one thing while walking and another in menus; the
port knows which applies. Keys are taken by their position, so W A S D stays in the same place on every keyboard.

| While walking | Keys and mouse |
|---|---|
| Forward, back, step left, step right | W, S, A, D |
| Turn left, right; look up, down | the arrow keys (and the mouse, with free-look on) |
| Attack / magic | left click / right click |
| Magic ring 1 to 5 | 1 to 5 (an empty slot does nothing) |
| Next / previous ring | wheel down or R / wheel up |
| Talk, open, look at an object | E or Space |
| Walk slowly | Left Shift, held |
| Quick item | Q |
| Level the view | middle click |
| Main menu | Esc or Tab |

| In menus, conversations, movies | Keys and mouse |
|---|---|
| Move | W A S D, arrows, wheel |
| Choose, next message, skip a movie | left click, Enter, Space, E |
| Back | right click, Esc, Backspace |
| Details (Triangle) / go ahead in ring making (Square) / set the quick item (Select) / Start | F / R / Q / Tab |

* **Changing rings restarts the charge**, as on the PS2.
* **Cross on a pad** still walks slowly and acts, as shipped; on the keyboard the two are split (Shift and E).
* **Esc never closes the game.** It closes by its window button or Alt+F4.
* **Alt+Enter** switches between the window and Borderless or Fullscreen (the one used last); it is never START. In both
  the pointer is hidden (ER-427).
* For tests only, with `PS2X_PICTURE_KEYS=1`: F6 the next picture shape, F7 the next filter, F8 vsync: on, on without the wait
  for the monitor, off (ER-428). With `PS2X_WIDE=16:9` and `PS2X_WIDE_TEST=keys`: F5 changes between the wide view and the game's
  own 4:3 view while walking (ER-445).
* F1 (debug panel), F9 (capture) and F12 (screenshot) stay as they were. With Alt or a Windows key held no key reaches
  the game.
* **A key or click held while the context changes counts as released** until it is pressed again, so the click that ends
  a conversation does not swing the sword. Only held movement keys and Shift go on when walking starts again.
* **When the window loses the focus every key is released.** Pads go on working in the background, as before. The click
  that brings the window back is not given to the game.
* **Free-look** (off by default) turns the view with the mouse, the same angle for the same hand movement at any frame
  rate. While it is on and you are walking, the pointer is hidden and held; a menu, a conversation, Alt, a Windows key
  or another window let it go. The view is limited up and down as with the pad (57 degrees, or `PS2X_LOOK_LIMIT`).
* It is ignored, and not saved up, whenever the game itself ignores the pad: conversations, cutscenes, death.

| Variable | Values | Effect |
|---|---|---|
| `PS2X_KBM` | `on` (default) | the keys above |
| | `old` | the runtime's keyboard mapping from before ER-429 (the last column of the table further down), no mouse |
| | `off` | no keyboard and no mouse; the game's function table is untouched |
| `PS2X_FREELOOK` | `on`, `off` (default) | free-look |
| `PS2X_MOUSE_SENS` | 0.1 to 10, default 1 | free-look speed: 1 = 0.04 degrees per mouse count |
| `PS2X_MOUSE_SENS_Y` | 0.1 to 10, default 1 | an extra factor for up and down |
| `PS2X_MOUSE_INVERT_Y` | `on`, `off` (default) | mouse forward looks down |
| `PS2X_LOOK_LIMIT` | 57 (default) to 85 | how far the view goes up and down, in degrees, for the mouse, the keys and pads alike (ER-435) |
| `PS2X_KBM_RECORD` | a file | for tests: writes the keys and mouse movement given to the game, with their step, as text |

`PS2X_NO_PAD_INPUT=1` reads nothing at all, and `PS2X_PAD=raylib` keeps the runtime's original pad and keyboard code.

## What the game asks of the pad (from the code)

Read from the decomp's assembly (`asm/nonmatchings/text_001CA8D8/`, `text_001000C0/`, `sdk/libpad/`); names below are
address names or Unofficial labels, offsets are Unconfirmed readings unless a run showed them.

* **One pad, port 0.** The game opens only port 0, slot 0 (`func_001CAAC0(0, 0)` in its start-up, through
  `scePadPortOpen`); its pad manager (`func_001CAB10`) polls ports 0 and 1, but port 1 is never opened.
* **Pad records**: one of 0x1C0 bytes per port and slot at `D_01B72600`; +0x100 holds the last 32-byte `scePadRead`
  buffer, +0x102 the buttons (inverted to active high), +0x17A the manager's phase, +0x17D what the pad can do (bit 0
  modes / analog, bit 1 actuators, bit 2 pressure), +0x17E the mode reached (0 digital, 1 analog, 2 analog with
  pressure), +0x17F the mode asked for (0xFF none), +0x180 the lock passed to `scePadSetMainMode`, +0x174 the six
  actuator bytes. The frame's copy the game reads is `D_001F6590` (36 bytes, `func_00101238(D_001F6590, record + 0x100, 9)`).
* **Analog mode is not locked.** The game never asks for a mode by itself at power-on: the pad stays in whatever mode
  it is in (a DualShock 2 powers up digital) and the player presses ANALOG. When it does ask
  (`func_001CB478(port, slot, lock)`, analog), it passes **lock 0** (`func_001014F8`), read here as unlocked
  (Unconfirmed: libpad locks with 3). A mode change shows in the read buffer's byte 1 (high nibble 4 / 7); the
  game's reader (`func_001CA8D8`) then returns -1 and the manager runs its detection again (seen: after the PS press
  the game set the actuator align a second time).
* **Pressure mode on an options toggle.** `D_001FF890+0x73` (default 0, set in `func_001BAF58`; toggled by an options
  screen, `func_00173A20`; on screen "DUALSHOCK 2 Analog", ER-419) makes the per-frame pad code (`func_001014F8`) ask for
  analog, then pressure (`func_001CB4C0` sets +0x17F = 2), which the manager turns into libpad's
  `scePadEnterPressMode`, here the game's own copy at 0x1D7060 (`scePadSetButtonInfo(port, slot, 0xFFF)`; 0x1D7080 is
  the exit, with 0). With the toggle off and pressure on, it asks for plain analog again.
* **The pressure bytes it reads**: `func_00119FE0` reads `D_001F6590` bytes 8, 9, 0xA, 0xB (right, left, up, down)
  and 0x10..0x13 (L1, R1, L2, R2), shuffled by the game's option Controller Configuration, Type-A to Type-D (ER-419). Never
  the face buttons' pressures (0xC..0xF).
* **Vibration.** The manager sets the actuator align `00 01 FF FF FF FF` (byte 0 = small motor, byte 1 = large; seen
  in the run) and then sends the six bytes at +0x174 with `scePadSetActDirect` every frame. Those bytes are set by
  `func_001CB410(port, slot, v)`: small = 1 when v is not 0, large = v. `func_001014F8` computes v as
  `D_001FF390+0x1B8 / (0x21 - D_001FF390+0x1BA)` and counts +0x1BA down once a frame, so a burst fades out over about
  31 frames (seen: small 1, large 25, 12, 8, 6, 5, 4, 3, 2, 1, 0). With the Vibration option off
  (`D_001FF890+0x71` = 0) it sends 0. The fade is counted in game frames, so at the port's 12-15 FPS a burst lasts
  4-5 times as long as at 60 (LuciDin: leave it; it will be right at full speed).

## The port's pad path (patch 15, the default)

Every connected pad is read; **the pad pressed last drives pad 1** (LuciDin's choice); the keyboard and mouse are
added to it at all times. Pads can be plugged in, paired, unplugged or switched off while the game runs.

| Pads | How | Hot-plug |
|---|---|---|
| Sony DualShock 4 (both models, the USB wireless adapter), DualSense, DualSense Edge | the Windows HID API directly, up to 4 at once, one reader thread each (adapted from Project Twinblade's `pc/win/sony_pad.c`, same author, LuciDin's permission) | new pads looked for every 2 s; a failed read closes the pad |
| Xbox pads (anything XInput) | XInput (`xinput1_4.dll`, else 1_3, else 9_1_0), slots 0..3 | connected slots read every frame, empty ones probed once a second |
| Keyboard and mouse | Windows raw input (ER-429, above); with `PS2X_KBM=old` raylib and the runtime's own mapping | always on |

### Mapping to the DualShock 2

| DualShock 2 | Sony pad | Xbox pad | Keyboard, only with `PS2X_KBM=old` |
|---|---|---|---|
| D-pad | d-pad | d-pad | arrows or W A S D |
| Cross / Circle / Square / Triangle | the same | A / B / X / Y | X or Space / C or Esc / Z or keypad 0 / V or keypad 1 |
| L1 / R1 | L1 / R1 | LB / RB | Q / E |
| L2 / R2 | L2 / R2 (the pad's own digital bits) | LT / RT past 30 of 255 (XInput's threshold) | Left Shift / Right Shift |
| L3 / R3 | L3 / R3 | stick clicks | none |
| Select / Start | Share (Create) / Options | View (Back) / Menu (Start) | Tab / Enter |
| ANALOG | PS | Guide (XInputGetStateEx, Unofficial) | none |
| Left / right stick | the sticks, raw (no dead zone, as a DualShock 2) | the sticks, Y turned over (XInput's +Y is up) | none |
| Small motor (on / off) | the weak (right) motor at 255 | the right (high-frequency) motor at full | |
| Large motor (0..255) | the strong (left) motor, same value | the left (low-frequency) motor, value x 257 | |

### What pad 1 reports (as a DualShock 2)

* **Digital at power-up** (mode 0x41), as a DualShock 2 and as the runtime did before: the sticks are not sent
  (given centred) until ANALOG is pressed. **ANALOG** (PS / Guide) flips digital / analog (0x73) unless the game
  locked the mode with lock 3 (it does not); a flip also drops pressure mode (Unconfirmed: what a DualShock 2 does).
* **Pressure** (mode 0x79) only after the game turns it on with `scePadSetButtonInfo` (above): byte 8 + i follows
  bit i of the game's mask, in libpad's order right, left, up, down, triangle, circle, cross, square, L1, R1, L2, R2;
  a pressed button reads 0xFF (a digital button at full pressure), a released one 0.
  The runtime's original stub never turned pressure on for this call and had L2 / R1 swapped in that order; both
  are kept as they were on the raylib path.
* **Vibration**: `scePadSetActAlign` and `scePadSetActDirect` now drive the motors of the pad that drives pad 1
  (before ER-178 they did nothing); the motors stop when the driving pad changes, at `scePadPortClose` /
  `scePadEnd` and at exit. `PS2X_NO_PAD_INPUT=1` (scripted runs) reads no pad and vibrates none.
* Pad 2 (port 1) gets no input (the runtime's original backend gave port 1 the same input as port 0; the game never
  opens port 1).

### Options (environment variables)

| Variable | Kind | Effect |
|---|---|---|
| `PS2X_PAD=raylib` | original path | the runtime's pad code before ER-178, untouched: one raylib / GLFW gamepad (slot 0, standard mapping only) or, with none, the keyboard; no vibration, no ANALOG button, its own pressure handling |
| `PS2X_PAD_START_ANALOG=1` | EX | the pad opens in analog mode, as if ANALOG had been pressed |
| `PS2X_PAD_ANALOG_TRIGGERS=1` | EX | L2 / R2 pressure from the triggers' travel (Sony L2 / R2, Xbox LT / RT) instead of 0 / 0xFF; only matters while the game has pressure on |
| `PS2X_PAD_STICK_AS_DPAD=1` | EX | in digital mode the left stick also presses the d-pad (Twinblade's `stick_as_dpad`) |
| `PS2X_NO_PAD_INPUT=1` | run convenience (ER-058) | no pad, no keyboard, no vibration |

The run script `C:\rs\recomp\scripts\er178_run.ps1` (outside git) sets these with `-Raylib`, `-StartAnalog`,
`-AnalogTriggers`, `-StickAsDpad`, `-NoPad`; it loads `p.ps2` as card 1 by default.

## Tested (Mon 23 Nov 2026, run 1; LuciDin drove)

DualShock 4 (2nd model) on Bluetooth (full reports, id 0x11) and an Xbox pad on XInput slot 0 connected together;
pad 1 followed the pad pressed (Xbox, then DualShock 4); the PS button switched the game to analog; one vibration
burst was felt on the DualShock 4 (Bluetooth output report 0x11 with its CRC). LuciDin: "It all worked".

## Not verified / Unconfirmed

* **Not tested** (LuciDin: assume they work; test if they become an issue): the DualShock 4 over USB, unplugging and
  re-plugging either pad (only a pad arriving mid-run was seen), the Guide button as ANALOG, Xbox vibration, the
  DualSense (any connection; its Bluetooth feature report 0x05 to switch to full reports is from public descriptions
  of the protocol), the USB wireless adapter, several Sony pads at once, pressure mode (the options toggle was not
  turned on) and the three EX options.
* Lock 0 read as unlocked; what libpad leaves in the stick and pressure bytes in digital mode (given centred / 0);
  a flip of ANALOG dropping pressure mode. A real DualShock 2's large motor may not turn at the small values the game sends (25 at most in
  the burst seen); the port passes the values on unchanged.
