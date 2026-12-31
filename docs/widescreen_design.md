# Widescreen (ER-434, design)

Written by ER-434 (Opus 5.5, medium), Sun 13 Dec 2026, from 19:03 Eastern. **Design only: no build, no GPU work, no live
run, no code changed.** One offline measurement was made on the CPU from GS captures that already existed (section 2).

Marks: **[R]** read directly in code. **[M]** measured by this card's script. **[U]** Unconfirmed: a reading, an estimate
or general knowledge that no run has tested. `func_...` and `D_...` are the game's addresses; their C is in the decomp
(`Decomp\src\`; `main.c` below stands for `text_001000C0.c`, `ui.c` for `text_00150878.c`, both Unofficial short names).
`rt` = `ps2xRuntime\src\lib\ps2_runtime.cpp` in `C:\rs\recomp\game_build`,
line numbers as of patch 57 (ER-427 is changing that file now).

**State (Wed 16 Dec 2026):** cards WS1 and WS2 are built: ER-445, patch 62, `PS2X_WIDE=16:9` (spike 79); ER-446, patch 65, the 2D (spike 82). WS4 is built (ER-448, Thu 31 Dec 2026: the launcher's
picture shape and HUD position); LuciDin's look at it is still to come, at the start of WS3 (the tour), which is open.

## 0. Short answer

- **A true wider view is possible, and it is small.** The whole 3D picture gets its width from one number in one matrix.
  Make that number smaller by a quarter and the game draws a 16:9 view into its own 640-wide picture; the window then
  shows that picture at 16:9. Same height, 80 degrees across instead of 64.
- **The sides are not empty.** In 28 captured 3D frames the game already sent the world past both edges: of 1.3 million new
  side pixels, 15 were uncovered. The game throws nothing away by viewing angle; its tests work on the projected
  picture, so they follow the wider view by themselves.
- **The frame buffer does not need to grow**, and cannot: the game's textures start right behind it.
- **The real work is the 2D**: HUD, text and menus must be narrowed back to their shape. They go through four drawing
  functions. Fades and full-screen effects already span the picture and stay as they are. Title, logos and movies stay 4:3.
- **Cost:** the same number of pixels, about a fifth more visible triangles. Expected well under 1 ms **[U]**.
- **One weakness:** at native resolution the HUD and text lose a quarter of their columns. Widescreen looks right
  together with 2x or more (ER-218), and is usable but coarser without it.
- **First prototype:** one session, with the 3D view right and the HUD still stretched.

## 1. How the game builds its picture

### 1.1 The view (EE)

| Step | Where | What |
|---|---|---|
| Projection, once at boot | `func_00100F70`, `main.c:803` | `sceVu0ViewScreenMatrix` (`func_001D7B18`) into `D_001FF100`: distance 512, x scale 1.0, y scale 0.5, centre 2048 / 2048, near 1, far 65536 **[R]** |
| A second one | same, `main.c:804` | `D_001FF140`, x 0.04, y 0.02; used by `func_0010D340` only. What it draws is not known **[U]** |
| Zoom by event script | `func_001BF260`, `text_001BE7A0.c:448` | writes x scale = v and y scale = v / 2 straight into `D_001FF100`. Which events use it is data **[U]** |
| Camera, each frame | `func_00119FE0` (walking), `func_0011CB58` (called from it), `func_0011BB90` | view matrix `D_001FF180`, then `D_001FF200` = projection x view. `D_001FF240` is the same with another eye height, used by the visibility tests **[R]** |

So x on screen = 2048 + 512 * x / z. The picture is 640 wide: **64.0 degrees across, 47.3 up and down**. The y scale is half
because the game draws fields of 224 lines. The GS window starts at 1728 / 1936 (`gs_compute_design.md` 3.2), so the centre
of the picture is the centre of the projection, and a wider view grows equally to both sides.

### 1.2 Who transforms and who clips

| Part | Runs on | What it drops |
|---|---|---|
| Rooms, objects, most enemies, the player's arm and weapon (that the model at `D_00204360` is the arm is a reading **[U]**) | VU1, sent by `func_001082A0`, `func_00107F50`, `func_00107BF8` with `D_001FF200` as the first matrix | a triangle with a corner outside the GS's whole 4096 x 4096 area, nearer than 1 unit, or beyond the far plane. Read from the VU1 listing: `CLIP` against 2048 +- 2047 and 0 to 16777216, `FCAND` 0xF810 **[R]**. Nothing is cut at the screen's edge |
| Blended and special models | EE with VU0: `func_00104D48`, `func_00106230`, `func_00106A38` | the same test per corner; and the **whole part** when every corner lies outside the picture plus 30 pixels at the sides and 38 lines (0x6A20-0x95E0, 0x76A0-0x8960) **[R]** |
| Sprites and particles in the world | EE: `func_0010DB58`, `func_00177098` and others, all with `D_001FF200` | the 4096 area |

There is **no side clipping plane and no cutting of triangles at the near plane**: a triangle with one corner behind the
camera vanishes whole. The level's triangles are small enough that this rarely shows.

### 1.3 What is skipped before drawing

`func_00117630` and `func_00117FC0` walk the object lists. Besides flags, they ask:

| Test | Used for | Rule |
|---|---|---|
| `func_0010FF30` | rooms and map pieces, some effects | further than the map's view distance (`D_0035B838` = a map byte x 300) in x or z: skipped. Behind the camera: skipped; just beside it: skipped when more than about 2,000 units to the side. Beyond 1,200 units: skipped when its centre projects outside 0-4096; beyond 1,800: outside 1024-3072 |
| `func_00110198` | the second object list | the same, with slightly different distances |
| `func_00110418` | enemies and people | the same two steps, no distance limit |

1024-3072 is 1,024 pixels to each side of the centre; the picture's edge is at 320, a 16:9 edge would be at 427. **No test
uses the viewing angle, and there is no room-to-room visibility list in these functions [R].**

### 1.4 Tests that are not about drawing

`func_0012C098` ("is this point within n pixels of the centre?") decides what one enemy type does (`func_00147018`,
`func_00147100`, limits 80 and 300 pixels). A wider view would change that enemy's behaviour, so it needs a correction
(section 4, H3). `func_0012E750` gives a point's screen position; its one caller uses only left / right. `func_001BEF68`
stores a screen position for an event script; what reads it is not known **[U]**.

## 2. What is already there at the sides [M]

`C:\rs\recomp\work_er434\er434_sides.py` and `holes.py` read the ER-142 captures (ER-144's walker), take all triangles of
the captured frame, also those outside the picture, and draw them into a picture 4/3 as wide, without textures. 28
captures with a 3D scene: Worshipping Area, save room, corridor, caves, beach, opening cutscenes, in-game menus.

| Measured | Result |
|---|---|
| New pixels without any opaque triangle | **27 of 28 frames: none.** Worshipping Area: 15 pixels in the bottom left corner |
| Old picture, same count | 1 pixel in 2 frames, none in the others (edges of this simple rasteriser) |
| Visible triangles, wide against old | +4.5 % to +47.8 %, median **+19 %**; Worshipping Area **+16.7 %** (22,147 -> 25,851) |

The sky is drawn geometry and reaches past both sides. Limits of this: single frames, not every place; models that the game
dropped (1.2, 1.3) are missing from the strips, and would be drawn once the view really is wider; colours only, so a wrong
texture would not show.

## 3. The options

K is the widening: new shape / old shape. 4:3 to 16:9 is K = 1.333; half the picture is then 320 x K = 427 units.

| | A. Stretch | **B. Squeeze, then show wide** | C. A wider frame buffer |
|---|---|---|---|
| What | the 4:3 picture pulled wide (ER-428) | x scale of the projection divided by K; the 640-wide picture shown at 16:9 | a picture 854 wide |
| More to see | no, people get wider | **yes: 79.6 degrees** | yes, the same |
| Game's own tests | unchanged | **follow by themselves**: they use the squeezed coordinates | `0x6A20` / `0x95E0` would drop models that are still visible at the sides; the constants sit in three large functions |
| Memory | - | none | does not fit: frame, frame, Z take 3 x 70 pages, textures start at page 210 (block 0x1A40, `func_00112160`). 854 wide needs 3 x 98 pages. Only a picture outside GS memory could do it |
| 2D | stretched | must be narrowed | stays as it is, in the middle; full-screen parts must be widened |
| Pixels to draw | same | **same** | +33 % |
| Sharpness | 640 columns over the whole width | the same 640 columns | 854 columns |
| Both renderers | yes | **yes, untouched** | changes to both |

**Recommendation: B.** It leaves the GS code, the VU1 programs and the replay proofs alone. Its one cost is sharpness from
side to side, and ER-218 solves that: at 2x the picture has 1280 columns, at 4x 2560.

**Other shapes** need only another K: 16:10 = 1.2 (74 degrees), 21:9 = 1.75 (95 degrees). 21:9 has not been measured;
wide angles also pull things at the edge apart, as in any game.

**What is the old shape?** With 4:3 as the base (ER-345 Q4: the first start is 4:3), K = 1.333. With square pixels
(640:448), it would be 1.244 and 75.7 degrees. This design uses 4:3.

**Frame:** the wide view is an option. 4:3 with the game's own matrix stays the default.

## 4. Hooks

All with `PS2Runtime::replaceFunction` (`rt:1115`), installed as free-look does it
(`er_free_look_install.cpp:99`). The game's calls go through that table (`dispatchGuestBranch`; proven live by ER-429 for two
functions). Nothing in the generated code changes. Setting unset: no slot is touched, and the log says so.

| Hook | Function | What ours does |
|---|---|---|
| H1 view | `func_001D7B18` | divides the x scale (register f13) by K, then runs the original. Two calls at boot, so both matrices are covered |
| H2 event zoom | `func_001BF260` | runs the original, then divides the first float of `D_001FF100` by K |
| H3 enemy rule | `func_0012C098` | divides the x limit by K, then runs the original: 80 -> 60, 300 -> 225, both exact at 16:9. The enemy decides as shipped, up to a pixel of rounding |
| H4 2D | `func_00178700`, `func_0017B000`, `func_0017B380`, `func_0017ADC0` | x' = 2048 + (x - 2048) / K for the corners, then the original. The caller's numbers are put back afterwards |
| H5 shape | `func_00101A58` (menu loop: 2 = from the title), `func_001000C0`'s game loop through `func_00117630`, the movie player `func_001C5120` | tell the presenter "wide" or "4:3" for the coming frames |
| Presenter | `rt:2453-2466` | the target rectangle: 16:9 when wide, 4:3 when not. The same lines as ER-428 |

Not chosen: one hook where packets are sent (`func_00104478`). It carries 3D and 2D alike, so it cannot tell them apart.

`func_0017ADC0` takes whole pixels, not corners; ours has to round or build the rectangle itself. H5 has a small open point: the
frame reaches the screen a field or two after the game drew it, so a change could show one frame in the wrong shape. Most
changes happen on a black screen **[U]**.

## 5. The 2D parts

| Part | How it is drawn | In the wide view |
|---|---|---|
| HUD: compass, bars, rings | `func_00178C60` and helpers, through H4's functions | narrowed to its shape; by default moved out to the corners, with a setting for the 4:3 middle (question 2) |
| Text, dialogue boxes, pick-up lines | `func_00177858`, `func_00175DD8`, `func_00176410` -> `func_00178700` | narrowed, middle |
| In-game menu | background = a copy of the last game picture over the whole width (`func_0010F768`, `func_00101C00`); panels through H4 | the background stays wide, the menu sits 4:3 in the middle. Nothing to do at the sides |
| Fades, flashes, screen colours | `func_0010E350`, `func_0010E3C0`, `func_00108E00`: the full width, 0x6C00-0x9400 | already cover everything **[R]** |
| Cutscene bars | `func_0010E550`: full width | already right |
| Under-water wobble, blur | `func_00128A18`, `func_0010E468`: the whole picture onto itself | already right; the wobble's 8 pixels look 11 wide |
| Sky glow | `func_0010AAA0`, fixed to the camera, uses `D_001FF100` | follows H1; whether it reaches the new sides is **[U]** |
| Arm, sword, magic | `func_0011C858`: 3D with `D_001FF200` | right shape and place. **An arm that simply ends just outside the old edge could show its end [U]** |
| Screen-space sparkles (`func_00158AD8`, flag 0x20) | sprites at random screen places | fill the whole width, a third too wide. Harmless; can be corrected later |
| Title, logos, memory card screens | `func_00101F20`, `func_00103160`: pictures over the full width | 4:3 with black sides (H5) |
| Movies | their own player and set-up (`recomp_spike.md` 16.1) | 4:3 with black sides (H5) |
| In-engine cutscenes | the game's normal 3D | wide. People waiting outside the old picture may be seen **[U]** |

**Sharpness of 2D at native resolution.** A 12-pixel letter gets 9 columns instead of 12. LuciDin already finds some text hard to
read (ER-218), and this makes it worse; the GS also places sprites on whole pixels, so letter widths will be uneven.
At 2x and above the letter has 18 or more columns and the problem is gone.

## 6. Cost

| Where | What changes | Expected |
|---|---|---|
| GPU | the same 640 x 224 per field; about a fifth more triangles in the picture (2) | Worshipping Area has 8.1 ms per frame (spike 66.5); under 1 ms more **[U]** |
| VU1 | the same batches for everything within 1,200 units; some far objects more, since 1,024 pixels now mean 69 degrees to each side instead of 63 | small **[U]** |
| EE | models at the sides that are no longer dropped; the hooks run tens to a few hundred times a frame | small **[U]** |
| Presenter | one rectangle | none |

The tight place is the **game thread in Worshipping Area: 14 to 15.5 ms of 16.7** (spike 66.5), not the GPU. So the first
prototype measures game CPU ms there, wide against 4:3, on the same spot. ER-254 would add room. Looking down there
is slow already, and that is GPU-bound (ER-444): measure that view too.

## 7. With the neighbours

- **ER-427 (window modes) and ER-428 (picture options)** come first: same presenter lines. ER-428's shapes become one
  list: 4:3, 16:9 wide view, square, stretch. Names: `PS2X_WIDE=16:9` (unset = off), file key `[video] wide_view` (both
  Unofficial proposals).
- **ER-218 (resolution):** independent. B changes only vertex positions, so a scaled renderer needs nothing for it. GS
  positions have 1/16 pixel, fine up to 8x.
- **Mouse in menus (ER-439):** must undo H4's narrowing for the pointer's x.
- **Free-look:** no change; the turn per mouse movement is an angle.
- **GS captures and replay:** a capture made in wide replays like any other.

## 8. Build cards, in order

| Card | Work and files | Proof | Size |
|---|---|---|---|
| **ER-445 (WS1). The wide view** (first prototype) | new `er434_wide.h` / `.cpp` (setting, H1-H3), the install line, the presenter's shape; one patch | unset: the same slots, start-up log and matrix as before; on: the matrix float = 384.0; H3 checked offline against the original for a grid of points; a capture in wide: no bare pixels (`holes.py` with K = 1). Live: LuciDin walks save room, corridor, Worshipping Area, beach; game CPU and GPU ms wide against 4:3 on one spot | about 150 lines; 1 session; Opus, medium. After ER-427; best after ER-428 |
| **ER-446 (WS2). The 2D** | H4 and H5 in the same files; the HUD at the corners by default, the 4:3 middle as a setting (question 2) | offline: every corner through H4 against the formula, the caller's memory unchanged; pictures of HUD, text, menu, shop, ring screen, title, movie, card screen in both shapes. Live: one tour | about 250 lines; 1-2 sessions; Opus, medium |
| **ER-447 (WS3). Tour and corrections** | LuciDin plays wide through several maps and the opening; a list of what looks wrong at the sides (arm, sky, cutscene extras, vanishing near walls); fixes for what is cheap, the rest listed | each item fixed or its cause written down | 1-2 sessions, depends on the list; Opus, medium (high if a near wall must be cut properly) |
| **ER-448 (WS4). Launcher** | the choice in the launcher's Picture page | its offline tests; LuciDin picks, launches, sees it | a few hours; may go into ER-428's launcher step; Sonnet or Opus, medium |

**What the prototype (WS1) shows:** the real wide 3D view, arm and cutscenes included, with a HUD that is a third too wide and
a stretched title. Enough to decide whether the wider view feels right, before the 2D work is paid for.

## 9. Questions for LuciDin

1. **Which way?** Recommended: the true wider view (more to see left and right, same height), as an option; 4:3 stays the
   default.
   **Answered** (LuciDin, Mon 14 Dec 2026, 13:36, in ER-428's live run): "For "Fullscreen", we want to avoid stretching the
   image and instead expand the camera to show more of the game." The wider view, built by ER-445.
2. **Where should the HUD sit?** Recommended: the 4:3 middle first.
   **Answered:** "Give players a choice of where the HUD should be (Default is edges/corners when in widescreen, it'll be an
   opt-out)". So in the wide view the HUD goes out to the corners by default, and a setting puts it back in the 4:3 middle
   (ER-446; the corner positions are ours, Unofficial).
3. **Title, logos and movies:** **Answered:** 4:3 with black sides, as recommended.
4. **Cutscenes drawn by the game:** **Answered:** wide, with what looks wrong listed on the tour (ER-447), as recommended.
5. **Which shapes?** **Answered:** 16:9 first, as recommended; 21:9 and 16:10 later.
   5b. **A wide window too, or only the full modes?** **Answered:** every mode (Windowed, Borderless, Fullscreen) follows the
   window's shape, with one switch for the wide view, as recommended.
6. **When?** **Answered:** ER-445 right after ER-428 and before ER-218, as recommended.

All answers: LuciDin, Tue 15 Dec 2026, about 11:50-12:05 Eastern, in ER-434's session (question 1: 14 Dec, see above).

## 10. Not verified

- Nothing was run with a wider view. Every "already right" in section 5 is read from code.
- The captures are single frames from a few places; most maps are not among them. Near walls at the far left and
  right are the likeliest place for a hole (1.2).
- What draws with `D_001FF140`; which events zoom (`func_001BF260`) or store screen positions (`func_001BEF68`).
- 14 functions of the two main files are still assembly. Those in the menu code draw through H4's functions as far as their
  calls show. Other 2D paths with their own packets may turn up in WS2.
- All costs in section 6; line counts and session numbers in section 8.
- The console's exact picture shape on a TV (`launcher_design.md` 2.2).
