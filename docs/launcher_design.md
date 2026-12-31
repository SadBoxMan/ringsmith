# A basic launcher, window modes and the settings file (ER-345, step 1)

Written by ER-345 (Opus 5.5, medium), Sat 12 Dec 2026, from 13:52 Eastern. **Design only: nothing was built, run or
changed.** Read: `C:\rs\recomp\game_build` (patches 1-48), the raylib 5.5 / GLFW sources it links, `run_live.ps1`,
the Decided entries in the decomp's `docs/handoff.md`.

Marks: **[R]** read directly in code, a file or a log. **[U]** Unconfirmed: a reading, an estimate or general
knowledge that no run has tested. File paths without a folder are under `ps2xRuntime\`; `rt` =
`src/lib/ps2_runtime.cpp`.

## 0. Short answer

- **The game has one window today, in one form:** 640 x 448, resizable, opened at a fixed place (2020, 100) that only
  exists on a desk with a second monitor. No Borderless, no Fullscreen, no vsync, no aspect choice, no settings file.
- **Recommended launcher:** one small C++ program with raylib and Dear ImGui, the two libraries the port already links.
  Colours, font and pictures come from a `theme` folder, so a restyle does not touch the logic.
- **One settings file,** `ringsmith.ini`, beside the launcher. The launcher writes it, the game reads it. The existing
  variables always win, and **a run started by our scripts never sees the file**.
- **The launcher can be built now,** with no build tree. It is useful before any runtime patch, because it can already
  set the renderer and the title counter. Window modes need one runtime patch, the picture options a second.
- **Found on the way:** Esc closes the game at once, while the keyboard mapping also uses Esc as Circle **[R, not run]**.

## 1. What exists

"File key" is the name proposed for the settings file (section 3).

| Setting | Today | Variable | Code | Proposed file key |
|---|---|---|---|---|
| Renderer | Hardware by default, Software; falls back to Software if Hardware cannot start | `PS2X_GS_RENDERER` | `src/lib/gs/gpu/gs_gpu_backend.cpp:71` | `[video] renderer` |
| Hardware arithmetic | `hf` by default; `sf` is far slower, same picture | `PS2X_GS_HW_ARITH` | `gs_gpu_backend.cpp:1652` | `[advanced] hw_arith` |
| Graphics card | first discrete Vulkan 1.3 device, or a device number | `PS2X_GS_HW_DEVICE` | `gs/gpu/er277_vk.cpp:342` | `[advanced] gpu` |
| Shader cache file | none unless named; with it pipelines take 0.04 s instead of 0.24 s here **[R, ER-414 logs]** | `PS2X_GS_HW_PIPECACHE` | `er277_vk.cpp:622` | set by the launcher, not shown |
| Window size | 640 x 448 physical pixels; the player can drag the edges | none | `rt:55`, `rt:748` | `[window] size` |
| Window mode | window only | none | `rt:745-757` | `[window] mode` |
| Monitor, position | fixed (2020, 100) | none | `rt:750` | `[window] monitor` |
| Pacing | game clock 59.94 fields a second from the host clock; the window redraws on a 60 FPS timer; vsync off | none | `EeScheduler.cpp:66`, `rt:757` | `[video] vsync` |
| Scaling filter | nearest (raylib's default for a new texture), at any scale | none | `rt:2379`, `rt:2466` | `[video] filter` |
| Aspect | square pixels, so the picture is 640:448 = 1.43, about 7% wider than 4:3; black bars around it | none | `rt:2453-2466` | `[video] aspect` |
| FPS in the title | on | `PS2X_FPS_TITLE=0` | `src/lib/er347_fps.cpp:33` | `[window] fps_title` |
| Sound on / off | off; `1` opens the device but nothing plays yet (ER-384 is building it) | `PS2X_AUDIO=1` | `rt:753` | `[sound] enabled` |
| Volume | none | none | ER-389 | `[sound] volume` |
| Internal resolution | native only | none | ER-218 | `[video] internal_scale` |
| Pad options | start in analog, trigger travel, stick as d-pad (EX, off) | `PS2X_PAD_*` | `docs/controls.md` | `[input]` (ER-419) |
| Key and mouse bindings | fixed keys | none | `src/lib/ps2_pad.cpp:40-75` | `[keyboard]`, `[mouse]`, `[pad]` (ER-419) |
| Memory cards | `mc0`, `mc1` folders beside the game files | (imports: `PS2X_MC*_IMPORT`) | `rt:1083`, `Stubs/MemoryCard.cpp` | none: shown as a folder button |

Everything else that starts with `PS2X_` is a proof or diagnostic switch. It stays a variable and is never shown.

Useful facts about the window code:

- **The game does not run on the window's thread [R].** It runs on `GameThread`, paced by the host clock. The main
  thread only copies the newest frame and draws it. Dragging or resizing therefore stops the picture, not the game.
- **The Hardware renderer has no swapchain [R].** It computes headless in Vulkan; the finished frame comes back through
  memory and is drawn with OpenGL. Window changes cannot invalidate its resources.
- The window works in physical pixels: GLFW makes the process per-monitor DPI aware **[R]**. At 200% Windows scaling,
  640 x 448 is a very small window.

## 2. What each missing piece needs

### 2.1 Window modes, size and monitor (patch W1)

**Do not use raylib's two toggles.** Read in raylib 5.5 and GLFW **[R]**:

- `ToggleBorderlessWindowed` makes the window *topmost*: on one monitor it would cover everything after Alt+Tab.
- `ToggleFullscreen` uses the window's own size as the video mode, so a 640 x 448 window asks the monitor for its
  closest mode. It also asks for the highest refresh rate that mode has, which can switch a monitor's rate.
- While raylib's fullscreen flag is set, its size callback stops updating `GetScreenWidth`, which the presenter uses.

Instead, a new file `src/lib/er345_window.cpp` calls GLFW directly on the main thread (raylib already contains GLFW;
`glfwGetCurrentContext()` gives its window):

| Mode | What it does |
|---|---|
| Windowed | title bar, resizable, the chosen size, centred on the chosen monitor. A size too large for the desktop is reduced to fit |
| Borderless | no frame, exactly the monitor's area, **not** topmost; stays visible when another window gets the focus |
| Fullscreen | GLFW full-screen at the **desktop's current resolution and refresh rate**, so no mode switch; minimises when it loses focus |

| Case | Design |
|---|---|
| Alt+Enter | Windowed to the last full mode (Borderless if none), on the monitor the window is on, and back. Not saved: only the launcher writes the file. Enter is START, so while Alt is held the keyboard code must ignore Enter (shared with ER-419) |
| Focus loss | the game keeps running, as today. One "has focus" flag for ER-419's mouse capture. Keys are released by GLFW; pads still work without focus, as today |
| Monitor choice | the file stores `primary` or the monitor's top-left corner (`1920,0`), because monitor numbers can change. If no monitor is there: the primary, with a log line |
| Monitor unplugged while playing | move to the primary monitor, same mode |
| Mouse pointer | hidden over the game in Borderless and Fullscreen |
| Screen saver | GLFW already blocks it in Fullscreen **[R]**; do the same in the other modes, since a pad does not count as activity to Windows **[U]** |
| Title counter | a title still exists but is not visible in the full modes. No on-screen counter in this step |

**As-shipped rule.** With no window setting given, the window opens exactly as today, with one exception: if
(2020, 100) is on no monitor, it is centred on the primary. Our scripts keep their behaviour.

New variables, so that tests can set everything: `PS2X_WINDOW_MODE` (`windowed`, `borderless`, `fullscreen`),
`PS2X_WINDOW_SIZE` (`1280x960`), `PS2X_WINDOW_MONITOR` (`primary` or `x,y`).

Size: about 250-350 lines, two small hooks in `rt` (`initialize`, `run`). Risk: low to medium. Nothing touches the
game, GS or VU1 threads. The unknown is how the NVIDIA driver treats a borderless window that covers the monitor: it
may promote it to exclusive presentation, which can flash on Alt+Tab **[U]**; a one-pixel change avoids it **[U]**.

### 2.2 Picture: aspect, filter, vsync (patch W2)

- **Aspect.** `4:3` (as a TV showed it), `square` (today), `stretch` (fill the window). One line of arithmetic at
  `rt:2457`. Whether the console's exact shape was 4:3 or a few percent narrower (the picture does not fill the whole
  NTSC line) is **[U]**; 4:3 is what emulators usually offer.
- **Filter.** `sharp` (nearest, today), `smooth` (bilinear, raylib's `SetTextureFilter`), `crisp` (a small shader:
  sharp pixels of even width at any size). Nearest at a size that is not a whole multiple makes some pixel columns
  wider than others, and 4:3 is never a whole multiple in both directions, so 4:3 wants `crisp`. The texture is 512
  lines tall with 448 used: the source must stop half a pixel short, or a filter pulls in the black line below.
- **Vsync.** `off` (today's timer) or `on`. With `on` the 60 FPS timer must be off, since two waits in one loop miss
  refreshes. On a 144 Hz monitor the loop then runs at 144 and redraws the same frame; only a new game field is copied
  **[R]**. If the driver ignores vsync the loop would run free, so the timer returns when the rate is far above the
  monitor's. The game's speed never depends on this: it has its own clock.
- **Mixed refresh rates** (a 60 Hz beside a 144 Hz monitor, as here): the rate that counts is that of the monitor the
  window is on, read again when it moves. What Windows does for a window lying across both is **[U]**.
- ER-200 tried vsync for the menu shake and it settled nothing (spike 22; draft in
  `work_er200\patch_draft\`). It is offered here against tearing, not as a fix for the shake.

Variables: `PS2X_ASPECT`, `PS2X_FILTER`, `PS2X_VSYNC`. Unset = today. Size: about 120-180 lines in `rt` and the new
file. Risk: low. Cost on the GPU-bound spots: one scaled quad a frame, expected far under 0.5 ms even at 1080p
**[U]**; W2 measures it.

### 2.3 The others

| Piece | Needs | Who |
|---|---|---|
| Settings file reader | section 3; about 60 lines plus the shared parser; `src/main.cpp`. Low risk | W1 |
| Sound on / off | nothing: `PS2X_AUDIO` is enough once sound plays | launcher, after ER-384 |
| Volume | a 0-100 factor on the port's own output, after ER-384's recording point so that recordings stay exact | ER-389 |
| Internal resolution | the presenter copies at most 640 x 512 (`rt:465-466`) and its texture is that size: both must grow | ER-218; after W2, same lines |
| Input | bindings and mouse | ER-419's cards |

## 3. The settings file

**Place.** `ringsmith.ini` beside the launcher. Portable, easy to find, gone when the folder is deleted. If that folder
cannot be written (Program Files), the launcher says so and asks the player to move it.

**Format.** UTF-8 INI: `[section]`, `key = value`, whole-line comments with `;`. A parser of about 150 lines, one
source file used by both programs. JSON allows no comments and is easy to break by hand; TOML needs another library in
the runtime. INI is enough for key lists too: `cross = X, Space`. Key names may
contain dots (`walk.attack`, ER-419).

```ini
; Ringsmith settings. The launcher writes this file; you can also edit it by hand.
[file]
version = 1

[game]
files = D:\Games\EternalRing
program = ps2EntryRunner.exe

[window]
mode = windowed
size = 1280x960
monitor = primary
fps_title = on

[video]
renderer = hardware
aspect = 4:3
wide_view = off
wide_hud = edges
filter = crisp
vsync = off

[sound]
enabled = on
volume = 100

[input]
; ER-419
[keyboard]
; ER-419
[mouse]
; ER-419
[pad]
; ER-419

[advanced]
hw_arith = hf
gpu = auto
```

**Who reads it, and when.** The game reads the file in two cases only:

1. `PS2X_SETTINGS=<path>` is set. The launcher does this.
2. The program is started with **no arguments** (a double click). Today that is an error, because it needs the path of
   the player's `SLUS_200.15`. Then it reads the file beside itself and takes `[game] files` from it.

All our scripts pass the path and no `PS2X_SETTINGS`, so a settings file lying in a build folder changes no test.

**Order.** Variable, then file, then built-in default. The reader runs as the first thing in `main`. For each key on
its own list it checks the variable; if that is unset, it sets it from the file. All existing code keeps using
`getenv` and needs no change. Keys without a variable (bindings) are read through a small read-only function.

**A trap to keep out of.** Five switches are read before `main` starts (`PS2X_SPEEDUPS`, `PS2X_XGKICK_PATH`,
`PS2X_VIF1_UNPACK`, `PS2X_VU1_BULK`, `PS2X_VU1_CAPTURE`) **[R]**. The file cannot reach them. They are diagnostics,
so they are not in the list; a new player setting must be read inside a function.

| Case | What happens |
|---|---|
| A key is missing | built-in default, no message |
| A value is not known (`mode = big`) | that key's default; a log line; the launcher marks the setting, and keeps the line until the player picks a value |
| An unknown key or section | ignored by the game, kept by the launcher when it saves (so an older launcher does not eat new settings) |
| The file cannot be read as text, or is over 256 KB | the game uses defaults and logs it; the launcher renames it to `ringsmith.broken.ini` and starts a new one |
| `version` is newer than the program | known keys are read; the launcher warns and makes a copy before its first save |
| `version` is older | the launcher converts it and keeps a copy. A key never changes its meaning: a new meaning gets a new name |
| Power loss while saving | it is written to a temporary file, then swapped in |
| A variable overrides a setting | the launcher shows that control greyed, with the variable's name |

**What the file's defaults are.** The built-in defaults stay as they are today. The launcher writes its own starting
values into a new file (section 6, Q4), so a player can get a better first picture while every test keeps the old one.

## 4. The launcher

### 4.1 Toolkit

| Option | For | Against |
|---|---|---|
| **raylib + Dear ImGui (C++)** | already in the port: same versions, same licences (zlib, MIT; both fit GPL-3.0), sources on disk. One exe, about 2-4 MB **[U]**. Shares the settings code with the game, and lists monitors as the game does. Free drawing: pictures, any font. Could run elsewhere later | looks like a tool until styled; weak screen-reader support |
| WPF (C#, .NET Framework, part of Windows) | the best split of looks and logic (XAML); a very small exe | Windows only; a second language; a second settings parser that must agree with the first |
| Qt 6 (LGPL) | complete, styleable | tens of MB of DLLs for a dozen controls |
| Plain Win32 dialogs | smallest, native | the hardest to restyle, which is the one thing already planned |
| Python + tkinter (as our trackers) | quickest to write | a bundled Python of 10 MB or more, slow start, false virus alarms **[U]** |

**Recommendation: raylib + Dear ImGui.** It adds nothing new to the port's licences, and the settings code is written
and tested once. WPF is the honest second choice if looks mattered more than one shared code base.

**Decided: raylib + Dear ImGui** (LuciDin, 12 Dec 2026, "If raylib is best then so be it"). LuciDin will theme the
launcher later with in-game assets and their own graphics. raylib suits that, since it draws like a game does.
**In-game assets may not be shipped** (our rule), so a theme names them and the launcher reads them from the player's
own files; only LuciDin's own graphics go in the theme folder. Which asset formats that needs is a later card.

### 4.2 The screen

One window, about 760 x 520, usable with mouse, keyboard or pad.

```
+--------------------------------------------------------------+
|  ETERNAL RING                                     (picture)  |
|--------------------------------------------------------------|
|  [ Play ]   Display   Sound   Controls   Game files          |
|                                                              |
|  Renderer        ( Hardware v )   recommended                |
|  Window          (o) Windowed  ( ) Borderless  ( ) Fullscreen|
|  Window size     ( 1280 x 960 v )                            |
|  Monitor         ( 1: 1920 x 1080, main v )                  |
|  Picture shape   ( 4:3 v )                4:3 or 16:9         |
|  Scaling         ( Crisp v )                                 |
|  Vsync           [ ]                                         |
|  FPS in title    [x]                                         |
|                                                              |
|  Advanced...                          [ Reset to defaults ]  |
|--------------------------------------------------------------|
|  Game files: found (US, SLUS-20015)            [   PLAY   ]  |
+--------------------------------------------------------------+
```

- A control appears only when the installed game program supports it. No Sound page before sound plays, no internal
  resolution before ER-218, no Controls page before ER-419's cards.
- `Advanced` holds the soft-float arithmetic ("exact, very slow") and the graphics card.
- It redraws only on input, so it costs the GPU nothing while idle.
- The word "ETERNAL RING" is plain text. No logo or art from the game is shipped.

**Play** saves the file, starts the game with its console hidden, and **closes the launcher** (LuciDin, 12 Dec 2026).

**Crashes** (LuciDin, 12 Dec 2026): save a log, show a window that says briefly why the game crashed, and give the
launcher a **Crash list** page to open old crash logs quickly.

- Each crash gets a file in `crashes\`: date and time, the exit code in words, the last error line, the settings used,
  then the game's log. The page lists them with Open, Open folder and Delete. The newest 20 are kept.
- Normal exit is code 0 without an error line. The log must be read too: today the program also ends with code 0 when
  the game's own thread stops on an error (`rt`, `run()`; `src/main.cpp`) **[R]**.
- If the log says Hardware fell back to Software, the launcher says so at its next start.
- **Who watches.** A sudden crash cannot report itself, so something must outlive the game: a separate tiny program,
  `ringsmith_watch.exe`, with no window, no raylib and no OpenGL, asleep until the game ends. The launcher itself is
  then really gone. **Decided: yes** (LuciDin, 12 Dec 2026, after ER-424's measurement with a stand-in for the game:
  1.2 MB of its own memory, 6.6 MB counting shared Windows pages, 0.016 s of processor time in all, one thread, no
  wake-up between 30 and 60 s). At the end of a run it reads the log, so it briefly needs as much memory as the log.

### 4.3 The player's game files

No game data is shipped. The player points at their own copy:

1. **Extracted:** a folder with the disc's files. The launcher can make it from a disc or an ISO image (about 1.3 GB,
   card L3).
2. **From the disc:** the game reads the disc drive, or an ISO image mounted as a drive (LuciDin, 12 Dec 2026: the
   player's choice, if it keeps console speed; otherwise the launcher makes the player extract first).

Running from a disc does not work today: the game writes its memory cards beside its own files (`rt:1083`), and a disc
cannot be written. It needs a small patch (a save folder of its own) and a speed test against the extracted files: card
W3. LuciDin expects slower loading and the same game speed. The second half needs the test: the disc reads
happen inside the game's own call (`readCdSectors` in `Helpers/Support.h`) **[R]**, so a drive that spins up could also hold up the
game for that moment **[U]**.

| Check | Message if it fails |
|---|---|
| `SYSTEM.CNF` names `SLUS_200.15` | "This is another game, or another region. The port needs the US release (SLUS-20015)." |
| `SLUS_200.15` has the right SHA-1 (`6087a8ca...`, the `elf` line of the decomp's `tools/regress_baseline.txt`) | "The game's main file differs from the US release: modified or damaged." |
| `ERDATA.BIN`, `VOICE\VOICEALL.ADX`, `IOPRP165.IMG`, the nine files in `IOP\` | a list of exactly what is missing |
| the six `.PSS` movies | the same list |
| sizes of the files above | "This file is incomplete: copy it again." |
| the folder can be written (extracted files) | "The game saves here. Choose a folder you can write to, or let me copy the files." |
| the path is plain ASCII | the game's start-up reads its path in the system code page **[R]**, so other letters may fail **[U]**; say so until it is fixed |
| the game program itself is there | "The game program was not found" with a button to point at it |

A hash and file sizes are facts about the disc, not its data. `DUMMY.OUT` is on the disc but not in our boot folder,
and the port runs without it **[R]**.

**Not solved here: giving the game to others.** The game program contains code translated from the disc's executable,
so under our rules it cannot be published. The launcher never bundles it and works with a program the player has
built. How players other than LuciDin will get one is a separate decision.

### 4.4 Restyling later

| Layer | Folder | Knows about |
|---|---|---|
| Logic | `src/core/` (settings, file checks, starting the game) | no drawing at all; tested from the command line |
| Pages | `src/ui/` | asks the core for a list of settings and draws it |
| Looks | `theme/` beside the exe: `theme.ini` (colours, sizes, font), pictures | nothing |

Changing colours, the font, the background or button pictures means editing files in `theme`, without a rebuild. A
completely different layout replaces `src/ui/` and leaves `core` alone. If the theme folder is missing, a built-in
plain look is used. The plain look uses Windows' own Segoe UI from the player's system, so no font is shipped.

## 5. Build plan

The dispatcher gave the ER numbers on Sat 12 Dec 2026 (L4 gets its codes later). Session times are estimates **[U]**.

| Card | What | Files | Done when | Size, model | Offline? |
|---|---|---|---|---|---|
| **L1 = ER-424. Launcher core** | settings file (read, write, versions, odd values), game-file checks, starting the game, the crash watcher and crash list (4.2); a command-line test program | Recomp `tools/launcher/CMakeLists.txt`, `src/core/`, `tests/`, build script | tests pass for every row of both tables in 3 and 4.3, with made-up files; our own boot folder checks as complete, read only; crash cases proven with a stand-in program; the watcher's memory and processor time measured for LuciDin | 600-800 lines, 2-3 h, Opus medium | **yes, all** |
| **L2 = ER-425. Launcher window** | the screen, theme folder, Play, log and error handling. Until W1 is in, it passes today's existing variables (renderer, arithmetic, title) to the game | `src/ui/`, `theme/`, README | LuciDin picks each option, presses Play and sees it applied; closing and reopening keeps the choices; a missing file is named | 500-700 lines, 2-3 h, Opus medium | build and logic yes; its own window needs a moment of screen, the Play test a live run |
| **W1 = ER-427. Window modes and the settings reader. Built: patch 55, spike 72** | 2.1 and 3; the shared parser copied into the runtime | `game_build`: new `er345_window.*`, `er345_settings.*`, hooks in `main.cpp`, `ps2_runtime.cpp`; `ps2_pad.cpp` (Alt+Enter, with ER-419); one patch | unset = same start-up log and same window place as before; a table of modes, both monitors, Alt+Enter, Alt+Tab, driven by LuciDin; a variable beats the file; scripts ignore the file | 400-500 lines, 3-4 h, Opus medium | build and reader tests yes; modes need live runs |
| **W2 = ER-428. Picture options. Built: patch 60, spike 77** | 2.2 | `ps2_runtime.cpp`, `er345_window.*`; one patch | unset = the same presented picture; screenshots of each shape and filter; frame times with vsync off / on at one GPU-bound spot | 150-200 lines, 2-3 h, Opus medium | build yes; the rest live |
| **L3 = ER-426. Read an ISO** | copy the files out of the player's ISO image or disc, with progress and a check | `src/core/iso.*` | files copied from LuciDin's own ISO equal `disc\extract` byte for byte | 250-350 lines, 1-2 h, Opus medium | **yes, all** |
| **W3 (no code yet). Run from the disc** | a save folder apart from the game files; compare loading times and frame rate from disc, mounted ISO and extracted files | `ps2_runtime.cpp`, `main.cpp`; one patch; the launcher's file check | LuciDin sees the numbers and decides: allowed, or extract first | 60-100 lines, 2 h, Opus medium; needs a disc drive with LuciDin's disc | build yes; the test live |
| **L4. Later pages** | Sound (after ER-389), Controls (after ER-419's cards), internal resolution (after ER-218) | `src/ui/`, `src/core/` | each applied in the game | small, with or right after those cards | partly |

**Order.** L1, L2 and L3 need no build tree and can start at once, in that order (L3 only needs L1). W1 needs a build
tree; W2 follows W1; ER-218's build follows W2, because both change the presenter's copy and draw lines. W1 and
ER-419's keyboard card both touch `ps2_pad.cpp`: one after the other, or one card carries both changes.

**The GPU rule.** L1 and L3 never open a window. The launcher's window uses OpenGL, so its tests should not run while
another card measures frame times: take the slot for those minutes. Live Play tests follow the usual rules.

Library sources come from `C:\rs\recomp\PS2Recomp\out\rel\_deps`, read only, as the game builds do; the launcher builds
into its own folder, `C:\rs\recomp\launcher_build`.

## 6. LuciDin's answers (Sat 12 Dec 2026, about 14:05-14:12 Eastern)

| # | Question | Answer |
|---|---|---|
| Q1 | Toolkit | raylib + Dear ImGui; in-game assets and LuciDin's own graphics later (4.1) |
| Q2 | The form | one window with pages; it **closes when the game starts**; crash log, a short explanation window, and a Crash list page (4.2) |
| Q2b | A small unseen program that watches for crashes | measure its resources first; measured by ER-424, then **yes** (about 14:30) |
| Q3 | Settings file | beside the launcher |
| Q4 | First start | Windowed, 1280 x 960, 4:3, Crisp, vsync off. **Widescreen is to be pursued** (passed to the dispatcher) |
| Q5 | Fullscreen | the desktop's resolution |
| - | Picture shape (Thu 31 Dec 2026, in the Play test) | "The shape should be 4:3 and 16:9": ER-448. 16:9 is the wide view (`PS2X_WIDE`), not a stretched picture; square and stretch stay as variables only |
| - | Controls page (the same day) | says nothing about mouse and keyboard; a rebind menu comes after the debug tools |
| - | Theme (the same day) | later: like a menu of the game (cursor, sounds, borders) |
| Q6 | Esc | asked by ER-419: opens the menu when walking, goes back in menus, **never closes the game** (built by ER-419's first card, `docs/input_design.md`) |
| Q7 | ISO or disc | the player chooses: run from disc, or extracted. Test the speed first; if the disc is below console speed, extraction is required, with our extractor if needed (4.3, card W3) |

## 7. Not verified

- Nothing here was run. Esc closing the game is read from code (raylib's default exit key, and no `SetExitKey` in the
  runtime).
- How the driver and Windows treat the borderless window, vsync and two refresh rates; the cost of scaling to a full
  monitor.
- The exact TV shape of the picture (2.2).
- Paths with non-ASCII letters.
- Whether a pad alone keeps the screen awake.
- Running from a disc; the crash window itself (the tests run the watcher without it).
- Line counts and session times.
