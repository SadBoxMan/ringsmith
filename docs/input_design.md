# Keyboard, mouse and rebinding for the PC port (ER-419)

Written by ER-419 (Opus 5.5, medium), Sat 12 Dec 2026. **Design only: nothing was built, run or changed in the
runtime.** Read: the decomp's C and assembly (`..\Decomp`), and `C:\rs\recomp\game_build` as it stood that afternoon
(read only). It takes in ER-191 (pad remapping and the lightbar). The pads themselves: `docs/controls.md`.

How each claim is marked:

- **[R]** read directly in the code or data.
- **[U]** Unconfirmed: a reading or an estimate that no run has tested.
- `func_...` and `D_...` are addresses. What a function is *for* is a reading, so **[U]** unless its text or data says
  it. "Step" = one pass of the game's main loop = one game frame.

LuciDin's wishes (Sat 12 Dec 2026): "Mouse should allow for a free-look, like a modern FPS game"; "Left click would be
attack, right click would be magic, scroll wheel (as well as 1 - 5) will be switching between magic rings". Free-look is
an option, off by default.

## 0. Short answer

- **All of it can be done, and the rings fit exactly.** The game has five magic ring slots and keeps "which one is
  selected" in one byte, so keys 1 to 5 can select a slot directly.
- **Attack, magic, next ring, action, use item and the menu are single pad buttons**, so keyboard and mouse buttons
  need no change to the game.
- **The mouse should turn the view directly, not through the pad.** The pad turns at most 1.5 degrees per step (89
  degrees a second at 60 FPS), so a mouse fed through it would always lag behind the hand.
- **One hook does it**: a small function of ours in front of `func_00119FE0`, the function that does all the walking,
  turning, attacking and casting. The game's own code then runs as it is, with its own limits. With the option off the
  hook changes nothing.
- **The game never reads the analog sticks** [R]. Everything is buttons, on every pad. Not what one would expect of a
  DualShock game, and useful to know before anybody designs stick controls.
- **Today Esc closes the port at once** (section 2.5). The first build card fixes that.
- **Stick controls can be added the same way** (LuciDin wants them): the right stick turns the view through the same
  hook, the left stick walks and sidesteps.
- Build: six cards. The first gives a playable keyboard and mouse, free-look included.
- **LuciDin answered the questions on Sat 12 Dec 2026** (section 7); the text below follows the answers.

## 1. What the game reads

### 1.1 The path from pad to game

| Step | Where | What |
|---|---|---|
| 1 | `func_001CAB10` (`text_001CA8D8.c`) | reads the pad once per step into its record at `D_01B72600` |
| 2 | `func_001014F8` (`text_001000C0.c`) | copies 36 bytes to `D_001F6590`; the buttons are the u16 at `D_001F6592`, active high |
| 3 | `func_001000C0`, the main loop | `D_0035B828` = buttons held now; `D_0035B82C` = the inverse of the last step's. **"Pressed" = held now and not last step** |

- **A press is only seen if it lasts until a step reads it.** At 20 FPS that is 50 ms, longer than a quick mouse click.
  Section 3.5 keeps short presses.
- **The sticks are never read** [R]. The whole game (C and the remaining assembly) touches only the button word and the
  pressure bytes 8 to 0x13 of `D_001F6590`; nothing reads bytes 4 to 7 (the sticks).
- `D_0035B830` / `D_0035B834`, a second set of buttons, come from `D_001F65C2`, which nothing writes [R]. The code that
  uses them (text positions, viewers) is left-over developer code that never runs [U].

### 1.2 Walking: `func_00119FE0`

The fixed buttons [R] (meanings from the code they run):

| Pad button | Bit | What it does | Where |
|---|---|---|---|
| Triangle | 0x1000 | attack with the weapon; needs a weapon equipped and no attack running | `func_00119FE0`, last block |
| Square | 0x8000 | cast the selected magic ring; needs the charge at 100 and enough MP | `func_00119FE0` |
| Circle | 0x2000 | select the next magic ring | `func_00119FE0`, `func_0017A298` |
| Cross, pressed | 0x4000 | act on what is in front (talk, open, look at an object) | `func_00126338`, `func_00124BE8` |
| Cross, held | 0x4000 | **walk at half speed** | `func_00119FE0` |
| Select | 0x0001 | use the quick item (`D_001FF890`+0x26E, chosen in the item list) | `func_00126338`, `func_0012AA70` |
| Start | 0x0008 | open the main menu | `func_001000C0` |
| L3, R3 | | nothing | |

There is no jump and no map button [R].

The other eight buttons depend on the game's own option **Controller Configuration** (its name on screen;
`func_001746C0`, byte `D_001FF890`+0x1F). `func_00119C08` writes eight button masks from it at `D_001FF390`+0x174 to
+0x190 [R]:

| Action | Mask at | Type-A (default) | Type-B | Type-C | Type-D |
|---|---|---|---|---|---|
| Forward / back | 0x1FF504 / 508 | Up / Down | Up / Down | Up / Down | Up / Down |
| Turn left / right | 0x1FF50C / 510 | Left / Right | Left / Right | L1 / R1 | R2 / R1 |
| Step left / right | 0x1FF514 / 51C | L1 / R1 | R2 / R1 | Left / Right | Left / Right |
| Look up / down | 0x1FF518 / 520 | L2 / R2 | L1 / L2 | L2 / R2 | L1 / L2 |

Look up and look down pressed within about four steps of each other **level the view**: `func_0011C598` shrinks the
angle by 21% a step until it is 0 [R]. That up is the plus direction is worked out from the aiming code
(`func_00111578`) [U].

The option "DUALSHOCK 2 Analog" (`D_001FF890`+0x73; off by default) makes walking and turning follow how hard the
button is pressed. This names the toggle that `docs/controls.md` left Unconfirmed; its "four-way setting" is Controller
Configuration. Keys and mouse buttons count as pressed fully, so with this option on they give top speed at once.

### 1.3 Everything else

| Mode | Buttons read | Where |
|---|---|---|
| Title screen | Cross or Start to begin; Up / Down, Cross, Start in its menu | `func_00101F20` (assembly) |
| Main menu and option lists | Up / Down (repeat after 30 steps held), Cross = choose, Circle = back | `func_0016B6F0`, `func_001765B0` |
| Item, ring and weapon lists | the same; Triangle = details on and off where shown; Select = set the quick item; Left / Right = change a quantity | `func_0016CAC0` |
| Options, Sound, Controller Configuration | directions, Cross, Circle | `func_00173A20`, `func_001741C8`, `func_001746C0` |
| Ring making and exchange (gems) | directions, Cross = pick, Circle = back, Triangle = take the gems out again, Square = go ahead | `func_0016EBF8`, `func_0016FD70`, `func_00170D18`, `func_001750F0` |
| Messages and dialogue | Cross = next | `func_0017BCB8` |
| Looking at an object | Cross = put it back | `func_00124BE8` |
| Memory card screens | Up / Down, Cross = choose, Circle = back | `func_001C1928` and the functions it calls |
| Movies | Cross or Start skips, only where the caller allows it: `TEXT0.PSS` yes, `TEXT1.PSS` and `STAFF.PSS` no | `func_001C5188` |

Script commands can also wait for any button (`func_001BEA20`). Some enemy or object code reads buttons too
(`func_0013A888`, `func_00144488`, `func_00147100`, `func_0014E450`); whether it ever runs is **[U]**. The one that
matters is `func_00147100`: something nearby checks whether the player holds Left or Right on the d-pad. It would not
notice a mouse turn.

### 1.4 How turning and looking work

| What | Address | Facts [R] |
|---|---|---|
| Pitch (look up / down) | `D_001FF340`+0x10 = **0x1FF350**, float, radians | limited to -1.0 to +1.0 (57.3 degrees each way) |
| Yaw (turn) | `D_001FF340`+0x14 = **0x1FF354**, float, radians | wraps at +-pi; plus = right |
| Roll | 0x1FF358 | |
| This step's pitch / yaw speed | `D_001FF390`+0x70 / +0x74 | added to the angles once per step |
| Turn and look counters | `D_001FF390`+0xB4 / +0xB0 | run up to 25 while held and back down when released |

Speeds per step: turning starts at 0.0068 and reaches **0.026** radians after 25 steps; looking starts at 0.0066 and
reaches **0.021**. At 60 FPS that is 89 and 72 degrees a second, after 0.4 s of speeding up, and the view coasts for up
to 0.4 s after release. The pressure option has the same top speeds. A slowing effect (counter at
`D_001FF890`+0x274) halves both.

`func_00119FE0` works in this order, which makes the hook simple: copy the old position and angles to `D_001FF7A0`;
work out the speeds; add them; **limit pitch and wrap yaw**; turn the walking direction by the new yaw; cast along the
new angles; build the view matrix `D_001FF180`; place the weapon model.

What else writes the angles [R]:

| Writer | When |
|---|---|
| `func_00119FE0` with `D_001FF390`+0x100 / +0x102 set (by script commands `func_001BEB18`, `func_001BF8E0`, `func_001BFAC8`) | a script walks or turns the player towards a point |
| `func_001BE9C0` | a script sets position and angles at once |
| `func_001163F8` | start of an area |
| `func_0011C598` | levelling the view |
| `func_001BA920` | a shake added to the pitch while a status effect runs (counter at +0x272) |
| `func_0011CB58` | death: the view tips over (`D_001FF390`+0x170 not 0) |
| `func_0011BB90` | a fly camera for developers; nothing calls it |

There is no lock-on or targeting that moves the view. "Player locked" is the byte **0x1FFAA4** (`D_001FF890`+0x214),
set and cleared by scripts (`func_001BE880`, `func_001BE898`), by death and by looking at an object; the game then
ignores movement, turning, attack and magic.

### 1.5 How the magic ring is chosen

| What | Address |
|---|---|
| Which slot is selected, 0 to 4 | `D_001FF890`+0x261 = **0x1FFAF1** |
| The ring in each slot ("(L) Mag Ring"), five bytes, 0 = empty | 0x1FFAF2 to 0x1FFAF6 |
| The other five rings ("(R) Attr Ring"), always active, never selected | 0x1FFAF7 to 0x1FFAFB |
| Charge, 0 to 100; casting needs 100 | `D_001FF890`+0x14 = 0x1FF8A4 |

- **Circle only steps forward**, skipping empty slots. The game has no "previous" and no direct choice.
- After a step `func_0017A298` shows the ring window, and **if the slot really changed it sets the charge to 0**. So
  every change costs a new charge, by any route.
- The step itself is one byte written plus `func_0017A298`, so a direct choice is the same operation with another
  number, not an imitation.

## 2. Keys and mouse buttons as pad buttons

### 2.1 One idea: actions, and two contexts

The same key must mean different pad buttons in different places: D is "step right" when walking (R1 in Type-A) and
"right" in a menu. So keys are bound to **actions**, and the port turns an action into a pad button for the current
**context**:

| Context | When |
|---|---|
| **Walking** | our hook ran in the last step and the player was not locked (section 3.2's test) |
| **Menu** | everything else: title, menus, dialogue with the player locked, movies, memory card |

- In the walking context the eight movement actions use **the game's own masks** at 0x1FF504 to 0x1FF520, so the keys
  keep their meaning whichever Controller Configuration is chosen.
- **A key or button held while the context changes counts as released until it is pressed again.** Otherwise the click
  that ends a conversation would also swing the sword.
- A message shown while the player is *not* locked keeps the walking context, so E or Space answers it and left click
  attacks. Whether such messages exist is **[U]**; the live run of card K1 looks for one.

### 2.2 Default layout

| Action | Keys and mouse | Pad button when walking |
|---|---|---|
| Forward, back | W, S | by mask (Up, Down) |
| Step left, right | A, D | by mask (L1, R1) |
| Turn left, right | Left, Right arrows | by mask (Left, Right) |
| Look up, down | Up, Down arrows | by mask (L2, R2) |
| **Attack** | **left click** | Triangle |
| **Magic** | **right click** | Square |
| **Next / previous ring** | **wheel down / up** | Circle / section 4 |
| **Ring 1 to 5** | **1 to 5** | section 4 |
| Next ring, second key | R | as the wheel down |
| Interact (talk, open) | E, Space | Cross, for acting only (2.6) |
| Walk slowly | Left Shift (held) | Cross, for walking only (2.6) |
| Use quick item | Q | Select |
| Level the view | middle click | look up + look down |
| Main menu | Esc, Tab | Start |

| Action in menus | Keys and mouse | Pad button |
|---|---|---|
| Move | W A S D, arrows; wheel = up / down | d-pad |
| Choose, next message, skip a movie | left click, Enter, Space, E | Cross |
| Back | right click, Esc, Backspace | Circle |
| Details (Triangle) | F | Triangle |
| Go ahead in ring making (Square) | R | Square |
| Set quick item | Q | Select |
| Start | Tab | Start |

- ANALOG (the PS / Guide button) gets no key: the game has no use for the sticks, and the analog mode only matters for
  real pressure buttons.
- Keys are stored by **position** (scan code), so W A S D stays in the same place on a French or German keyboard; names
  on screen come from Windows for the player's layout.
- Pads work at the same time, as now: the pad pressed last plus the keyboard and mouse.

### 2.3 The mouse in menus

The menus are lists moved by a d-pad; the game has no pointer. Wheel = move, left = choose, right = back covers every
screen. Pointing at an entry would mean knowing where each screen draws its lines: possible later, screen by screen,
and not proposed here.

### 2.4 Today's keyboard

The current mapping in `ps2_pad.cpp` (X, C, Z, V, Q, E, both Shifts) comes from PS2Recomp. It stays as
`PS2X_KBM=old`. `PS2X_PAD=raylib` (the original path) and `PS2X_NO_PAD_INPUT=1` (nothing is read) keep working.

### 2.5 Keys that are already taken

- **Esc closes the game** [R]: raylib's default exit key is Esc (`rcore.c`) and the runtime never calls `SetExitKey`.
  The same key is Circle in the current mapping. Card K1 calls `SetExitKey(KEY_NULL)`; the game then closes by its
  window button or Alt+F4.
- F1 (debug panel), F9 (capture) and F12 (screenshot) are reserved and cannot be bound.
- Enter is ignored while Alt is held (Alt+Enter will switch the window mode, ER-345).

### 2.6 Interact and slow walking, split (LuciDin: "Split 'em, Shift for walk, E for Interact")

On the pad both are Cross. The two meanings are read by two different functions, one after the other in every step, so
the port can show each of them its own Cross:

1. Our hook in front of `func_00119FE0` sets the Cross bit of `D_0035B828` (0x35B828) to "Shift is held". That function
   uses Cross for the walking speed only.
2. A second small hook, in front of `func_00126338` (table slot 0x126338, called later in the same step), sets the bit to
   "E or Space is held". That function uses the press to act. The game then keeps this value as "last step's buttons",
   so the press is seen once, as it should be.

Cross on a **pad** still does both, as shipped: the pad's own Cross is added in both places. In menus and messages E and
Space are an ordinary Cross. If the first hook did not run in a step, the second changes nothing.

## 3. Free-look

### 3.1 Two ways, and the choice

| | A: through the pad's turning | B: add the movement to the angles |
|---|---|---|
| Top speed | 89 degrees a second; half a turn takes over 2 s | as fast as the hand |
| Feel | speeds up and coasts for up to 0.4 s; only on or off without the pressure option | exact: the same hand movement always gives the same angle |
| Below 60 FPS | turns less per second, as the pad does | the same angle at any frame rate |
| What the game sees | a pad, nothing new | two floats changed before its own code runs |
| Work | small | small |

**Recommendation: B.** A cannot give what LuciDin asked for, at any setting: its limit is inside the game. B is a new
behaviour, so it sits behind the free-look option, off by default, and the pad's and keys' turning stay as they are.

### 3.2 The hook

- **Where:** the runtime calls the game's functions through a table, and `func_001000C0` calls `func_00119FE0` through
  it [R]. `PS2Runtime::replaceFunction(0x119FE0, ours)` puts our function in that one table slot. Ours does its work and
  then calls the generated `func_00119FE0_0x119fe0`. The function's 60 or so re-entry addresses have their own slots and
  are not touched, so our part runs **exactly once per step**. No generated code changes, and no new patch to the
  translator.
- **What it does:** takes the mouse movement since the last step, turns it into two angles, adds them to 0x1FF354 (yaw)
  and 0x1FF350 (pitch). It brings the yaw movement into +-pi and limits the pitch to +-1.0 itself, because the game's
  wrap corrects only one turn; the game then applies its own limits again.
- **Why before and not after:** everything in that function uses the new angles, so walking direction, magic, the
  weapon and the picture agree within the same step.

Guards: the movement is **thrown away** (not saved up) unless all of these hold:

| Test | Address | Why |
|---|---|---|
| Player not locked | byte 0x1FFAA4 = 0 | cutscenes, conversations, looking at objects: the game's own test for the pad |
| No input pause | word 0x1FF4FC = 0 | the game's second test on the same line |
| Not dead | halfword 0x1FF500 = 0 | the death camera owns the pitch |
| No script steering | byte 0x1FF490 = 0 | a script is turning the player towards a point |
| Menu not opening | byte 0x1FFAFC = 0 | the steps between START and the menu |
| View not being levelled (pitch only) | bytes 0x1FF540 and 0x1FF541 not both set | otherwise the two fight |
| Free-look on, pointer captured, window in front | host | section 3.4 |

Menus, movies, shops, loading and the title never run `func_00119FE0`, so they need no test; movement from before such
a break is dropped at the first step after it.

The slowing effect halves the mouse's turning too, because the game does that to the pad: otherwise the option would
quietly remove a penalty.

### 3.3 Small differences to know

- Turning with the pad also moves the walking bob, and counts as steps for one effect that fires every few steps
  (`func_0011C3A8`, flag 0x800) [R]. Mouse turning does neither.
- Faster turning makes fights easier than on the PS2. That comes with the wish, and is a reason to keep it an option.
- The vertical limit: section 3.6.

### 3.4 Sensitivity, raw input, capture

- **Raw input** (`WM_INPUT`): the mouse's own counts, without Windows' pointer speed or acceleration. A hidden window on
  its own thread receives it and adds it up, as the pad readers already have their own threads (`ps2_host_pads.cpp`).
  One raw-input registration counts for the whole program, and raylib makes its own when it disables the cursor
  (`DisableCursor`) [R], so the port uses **either** ours **or** raylib's. Ours: raylib's is only read once per drawn
  frame.
- **Sensitivity**: degrees per mouse count, default 0.04 (about 29 cm of desk for a full turn at 800 DPI) [U: to be
  tried]. Shown as a multiplier, 1.0 = default, 0.1 to 10; a separate vertical factor, default 1.0. **Invert Y** off by
  default. No smoothing and no acceleration.
- **Capture**: with free-look on, in the walking context and with the window in front, the pointer is hidden and held
  inside the window. It is let go at once on focus loss, Alt, the Windows key, any menu, and when the game closes.
  When the player comes back, the click that brings the window to the front is not passed to the game.
- With free-look off the pointer is never held; mouse buttons and wheel count only over the window while it is in front.
- **On focus loss every key and mouse button is released.** Pads keep working in the background, as today.

### 3.5 Below 60 FPS

- The port runs one step per drawn frame and falls to 30 or 20 steps a second in heavy places. Movement is **added up**
  between steps, so the angle for a given hand movement never changes; only the delay grows (up to 33 or 50 ms).
- **Short presses are kept**: a key or click that went down and up between two steps is given to the game for one step.
- Wheel notches are queued, so none is lost. A movement or wheel movement older than 250 ms is dropped, so a loading
  pause does not end in a spin.

### 3.6 Looking further up and down: 85 degrees, only after proof

LuciDin: "Allow the user to go up to 85, but first we need to prove both the mouselook works AND the limit can be altered
without any major issue". So the first version keeps the game's 57 degrees, and a later card (K5) tries 85.

- The limit is two constants in the middle of `func_00119FE0`: +1.0 loaded at 0x11AFF0 and -1.0 at 0x11B014 [R]. A hook
  in front of the function cannot pass them, because the game limits the angle again after us.
- The way: make those two loads in the generated `func_00119FE0` read a value of ours, 1.0 unless the option is on. This
  is one generated file, changed by a script after generation and noted in `patches/README.md`. Setting the option back
  is safe: the game limits the angle to 57 again in its next step.
- What could go wrong, so what K5 looks at: missing ceilings, floors and sky; things disappearing near the top and
  bottom of the picture; the weapon model; sprites seen from above; magic cast almost straight up or down; looking at an
  object and talking while tilted; scripts that turn the view.
- If it fails anywhere that matters, the limit stays at 57, or at the largest angle that is clean.

## 4. Wheel and 1 to 5 for the rings

| Input | What it does |
|---|---|
| 1 to 5 | selects slot 1 to 5 directly. An empty slot, or the one already selected: nothing happens |
| Wheel down, R | the next filled slot, exactly what Circle does |
| Wheel up | the previous filled slot (new: the game only steps forward) |

- **How:** in the same hook, under the game's own conditions (player not locked, menu not opening, a ring in the slot):
  write 0x1FFAF1, then do what `func_0017A298` does (show the ring window; if the slot changed, set the charge 0x1FF8A4
  to 0; remember the slot in `D_003496C0`+4). These are the values the game itself would write after pressing Circle
  often enough.
- **The charge still restarts at every change**, so scrolling past a ring costs its charge. That is the game's rule and
  stays.
- Several notches in one step move several slots.
- The plain alternative (pressing Circle for the player, up to four times) ends in the same state but takes two steps
  per slot. It is not needed.

## 5. Rebinding

### 5.1 What can be rebound

| Device | Inputs | Bound to |
|---|---|---|
| Keyboard | every key except F1, F9, F12, the Windows keys and Alt | the actions of 2.2, separately for walking and menus |
| Mouse | left, right, middle, the two side buttons, wheel up, wheel down | the same |
| Pad | the 16 buttons (Sony and Xbox share one list, by position) | the 16 pad buttons of the DualShock 2 |

Pad rebinding is **button to button**, not action to action: the game's own Controller Configuration already works
below it, and a pad then behaves the same in menus and when walking. By default every button is itself.

Rules:

- Several inputs may share one action. One input has one action per context; giving it a second one asks, and moves it.
- A layout that could lock the player out is refused on saving: in menus, Move, Choose and Back must each keep at least
  one key. If a hand-edited file breaks this, the defaults for those three apply as well, with a log line.
- "Reset to defaults" per device. "Unbound" is allowed for everything else.
- The bindings screen belongs in the launcher (ER-345). The game's own menus are not changed.

### 5.2 What this needs from the settings file (ER-345)

ER-345's proposal (`ringsmith.ini`, sections `[input]`, `[keyboard]`, `[mouse]`, `[pad]`; comma-separated lists; a
missing key = default, an empty value = unbound; `docs/launcher_design.md`) fits. No second file. Names and values:

| Section | Key | Values | Default | Environment variable |
|---|---|---|---|---|
| `[input]` | `keyboard_mouse` | `on`, `old`, `off` | `on` | `PS2X_KBM` |
| | `free_look` | `on`, `off` | `off` | `PS2X_FREELOOK` |
| | `mouse_sensitivity` | 0.1 to 10.0 | 1.0 | `PS2X_MOUSE_SENS` |
| | `mouse_vertical` | 0.1 to 10.0 | 1.0 | `PS2X_MOUSE_SENS_Y` |
| | `mouse_invert_y` | `on`, `off` | `off` | `PS2X_MOUSE_INVERT_Y` |
| | `look_limit` | 57, or up to 85 (card K5, if it passes) | 57 | `PS2X_LOOK_LIMIT` |
| | `pad_stick_controls` | `on`, `off` (card K4) | `off` | `PS2X_PAD_STICKS` |
| | `pad_look_speed` | 0.1 to 5.0 (card K4) | 1.0 | `PS2X_PAD_LOOK_SPEED` |
| | `pad_look_invert_y` | `on`, `off` (card K4) | `off` | `PS2X_PAD_LOOK_INVERT_Y` |
| | `pad_lightbar` | `off`, `health` (card K6) | `off` | `PS2X_PAD_LIGHTBAR` |
| `[keyboard]`, `[mouse]` | one line per action: `walk.forward`, `walk.attack`, `walk.ring1`, `menu.choose`, ... | input names | 2.2 | none |
| `[pad]` | one line per DualShock 2 button: `cross`, `l1`, ... | pad button names | itself | none |

- Key names in the file are the US names of the key positions (`W`, `LeftShift`, `Num1`), in plain ASCII and the same
  on every PC; the launcher shows the player's own.
- The section already says which device it is, so `[mouse]` reads `walk.attack = Left`, `walk.ring_next = WheelDown`.
- The existing `PS2X_PAD_*` options go into `[input]` under ER-345's names.
- Read once at the start. Bindings have no environment variables; tests pass a file.

### 5.3 Pads: stick controls and the lightbar

Nothing here changes a pad's behaviour by default. LuciDin wants both extras; both are options, off by default.

**Stick controls** (LuciDin: "we should find a way to enable right-stick look and left-stick movement"). The game never
reads the sticks, but the port already has their raw values (`ps2_host_pads::read`), in digital mode as well, so the
ANALOG button does not matter:

| Stick | How | Detail |
|---|---|---|
| **Right: look** | the hook and guards of section 3.2 | full tilt = 150 degrees a second sideways, 100 up and down [U: to be tried]; a round dead zone of 12%; a gentle curve, so small tilts aim finely; invert Y and speed as settings. Counted in real time, so it does not slow down below 60 FPS |
| **Left: walk** | presses the game's own forward, back, **step left and step right** masks (0x1FF504 to 0x1FF51C) | a small tilt walks slowly, a large one at full speed, with 2.6's split (so it never opens a door). Eight directions, two speeds |
| **Left, in menus** | presses the d-pad | one press per tilt, repeating as the game repeats |

- **Finer walking speed exists in the game**: with its option "DUALSHOCK 2 Analog" on, walking follows the pressure of
  the button [R]. With that option on and the pad in pressure mode, the left stick can send its tilt as pressure, and
  the game does the rest. With the option off, two speeds is what the game has.
- The d-pad and L1 / R1 / L2 / R2 keep working beside the sticks. The present `PS2X_PAD_STICK_AS_DPAD` stays as it is
  (its left and right turn instead of sidestepping).

**Lightbar** on DualShock 4 and DualSense (LuciDin: "for now we will have it follow the player's health: Green for full
going closer to full red when at 10% or less"; more factors may follow):

- Health is the halfword 0x1FF894 and its maximum 0x1FF896 (`D_001FF890`+4 and +6; death sets the first to 0 and a full
  heal copies the second into it) [R]. The port only reads them.
- Full health = pure green, then evenly through yellow and orange; 10% or less = full red. Outside a running game
  (title, movies) the port leaves the colour alone.
- It goes into the report that already carries vibration, for the pad that is driving the game, and is sent only when
  the colour changes. The exact bytes for each pad and connection are the card's first task: the DualShock 4 can be tested
  here, the DualSense not yet.

### 5.4 Rebinding inside the game: later

LuciDin: a page in the game's settings menu "would require some rework, not necessary at this time"; to be looked at
again if the Ultra plan is renewed. The launcher page comes first.

## 6. Build plan

K1 first; the table's last column says what each other card waits for. Every card: its own switch, the original path kept, offline tests first, then one
short live run with LuciDin.

| Card | Contents | Files | Proof | Size |
|---|---|---|---|---|
| **K1. Playable keyboard and mouse** (ER-429) | raw keyboard and mouse reader; actions, contexts and the 2.2 layout; kept presses; focus and capture; the `func_00119FE0` hook with free-look (`PS2X_FREELOOK=1`), sensitivity and invert Y; interact and slow walking split (2.6); wheel, R and 1 to 5; Esc no longer closes the game; `docs/controls.md` brought up to date | new `ps2_host_kbm.cpp/.h` (Windows), `kbm_map.cpp/.h` (pure logic, no Windows), `er_free_look.cpp` (the hook); changes in `ps2_pad.cpp`, `ps2_runtime.cpp`, `CMakeLists.txt`; tests in `ps2xTest` | offline: recorded event lists give the expected button word per step, at 60, 30 and 20 steps a second; the hook against a small memory image (every guard, yaw wrap, pitch limit, five ring slots with gaps, the two meanings of Cross); with `PS2X_KBM=off` both table slots are the originals. Live, about 10 minutes: walk, fight, cast, all five rings, a conversation, the menus, Alt+Tab | Opus, high; the largest: one long session, about 800 lines plus tests |
| **K2. Settings and rebinding in the port** (ER-430) | reads `[input]`, `[keyboard]`, `[mouse]`, `[pad]`; conflict and lock-out rules; pad button remapping | `kbm_map.*`, `ps2_host_pads.cpp`, the ER-345 reader | offline: good, bad, empty and missing lines; the default file equals no file | Opus, medium; half a session. Needs ER-345's file reader and K1 |
| **K3. The bindings page** (ER-431) | "press a key" capture, conflict question, reset, sliders | the launcher (ER-345) | write, read back, compare; LuciDin tries it | Opus, medium; one session. Needs the launcher program and K2 |
| **K4. Stick controls** (ER-432) | right stick looks, left stick walks and sidesteps, d-pad in menus (5.3) | `kbm_map.*`, the hook, `ps2_pad.cpp` | offline: stick values to buttons and angles, dead zone, three frame rates. Live: five minutes on the DualShock 4 | Opus, medium; half a session. Needs K1 |
| **K5. The look limit** (ER-435) | 85 degrees behind `PS2X_LOOK_LIMIT`, only after LuciDin has signed off K1's mouse look (3.6) | the generated `func_00119FE0` through a script in `tools/recomp/` | offline: with the option unset, the same results as before for recorded inputs; at 85, the limit holds. Live: the list in 3.6, in a cave, outdoors, in a fight and in a conversation | Opus, high; half a session |
| **K6. Lightbar** (ER-436) | colour follows health (5.3) | `ps2_host_pads.cpp` | offline: the report's bytes and checksum, the colour at 100, 55, 10 and 0%. Live on LuciDin's DualShock 4, Bluetooth and USB | Opus, medium; a small card. Needs only patch 15 |

K4, K5 and K6 do not depend on each other or on the settings file (until K2 they use the environment variables of 5.2). K1 can be cut if a session runs long: buttons, contexts and Esc first, then
the hook. The first half alone is playable with the arrow keys for turning.

Recorded input: K1 adds `PS2X_KBM_RECORD=<file>`, which writes the host events with their step number, so that LuciDin's
live run becomes the next offline test. The file holds key presses made in the game window only.

## 7. LuciDin's answers (Sat 12 Dec 2026)

| # | Question | Answer |
|---|---|---|
| Q1 | The default layout | as proposed, plus: Esc and Tab for the menu, **R steps through the rings** (1 to 5 go straight to a slot) |
| Q2 | Esc opens the menu, goes back in menus, never closes the game | yes |
| Q3 | Wheel up = previous ring, 1 to 5 = a slot directly; the charge restarts as shipped | yes, both |
| Q4 | Slow walking and interacting share Cross | **split: Shift walks slowly, E interacts** (2.6) |
| Q5 | The look limit | **up to 85 degrees**, after proof that mouse look works and that the limit can be changed without major issues (3.6) |
| Q6 | Where rebinding lives | **the launcher**; in the game's settings menu later, if the Ultra plan is renewed (5.4) |
| Q7 | Pad extras | **stick controls: right stick looks, left stick moves; the lightbar follows health** (5.3) |

## 8. Not verified

- **Nothing was run.** Addresses and values are from the decomp's matching C; the meanings are readings.
- That plus pitch is up (1.2), and which of the screen's left and right belong to which mask. K1's first minute shows it.
- That a message can appear while the player can still move (2.1).
- Whether the enemy or object code that reads buttons ever runs (1.3).
- Who reads the old-angle copy `D_001FF7A0`. No reader of its angles was found by name; the hook changes the angles
  before that copy is made, so the copy and the angles agree.
- The word at 0x1FF4FC: the game tests and counts it down, but no writer was found. The guard copies the game's test.
- The default sensitivity, the stick speeds, and all sizes in section 6.
- That nothing between the two hooks of 2.6 reads Cross. None of the known button readers is called there by name.
- What looking past 57 degrees shows (3.6), and the lightbar's report bytes (5.3).
- That our function runs exactly once per step (3.2). The runtime may pause just before a call and come back through the
  same table slot; by reading, ours has not run yet then. K1's offline test counts the calls against the steps.
- How raw input behaves beside raylib's own message handling on LuciDin's PC (3.4).

## 9. Card K1 is built (ER-429, Sat 12 Dec 2026)

Patch 51, record in `docs/recomp_spike.md` section 68. Where it differs from the text above:

- 2.1: held movement keys and Shift go on when walking starts again; everything else held counts as released.
- 2.5: with Alt or a Windows key held no key reaches the game (not only Enter).
- 3.2: the input pause counts as over at 1, because the game counts it down before its own test.
- 2.2: middle click is one step of both look buttons, however long it is held.

Answered by the runs: plus pitch is up; the masks of 1.2 are right; our function runs once per step; a text can show
while the player can walk (the name of a gem picked up).

Card K5 (3.6, ER-435) is built: patch 57, `PS2X_LOOK_LIMIT` = 57 to 75, off by default; nothing is missing in pictures at 85
degrees (spike 74); after his check LuciDin set the top to 75 (Tue 15 Dec 2026).

LuciDin's wishes from the live run, for later cards: point at menu entries with the mouse (2.3: each screen's line
positions are needed; the wheel already scrolls menus), and a mouse sensitivity slider in the launcher, later in the
game's own menu (5.2, 5.4).
