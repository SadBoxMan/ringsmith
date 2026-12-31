# The launcher (ER-345, ER-424 onwards)

Start `ringsmith_launcher.exe`, point it at your game files (or let it copy them from your own ISO or disc) and at the
game program, choose the settings, press PLAY.

Design and LuciDin's decisions: `docs/launcher_design.md`. Licence: GPL-3.0, as the port. No game data here.

| Part | What | State |
|---|---|---|
| `src/core/ini.*` | the settings file's text: reads it, changes values in place, keeps everything else | ER-424. The game has the same file (patch 55, ER-427) |
| `src/core/setting_values.*` | what one setting is and which values it takes; the game has the same file | ER-427 |
| `src/core/settings.*` | the list of settings, their values, variables and defaults; odd, broken and newer files | ER-424 |
| `src/core/gamefiles.*` | is this the player's complete US copy? Sizes, one SHA-1, disc drives | ER-424 |
| `src/core/run.*` | starts the game with a log, judges how it ended, keeps the crash list | ER-424 |
| `src/watch/` | `ringsmith_watch.exe`: starts the game, sleeps, reports a crash | ER-424 |
| `src/core/view.*` | what the window shows: pages, words, choices, notices; only settings the chosen game program knows (their variable names are in the exe) | ER-425 |
| `src/core/theme.*`, `theme/` | the looks: colours, fonts, pictures, size; edit `theme.ini` beside the exe, no rebuild | ER-425 |
| `src/core/extract.*` | copies the game's files out of the player's own ISO or disc | ER-426 |
| `tests/` | offline tests with a stand-in for the game | ER-424 |
| `src/ui/` | the window itself (raylib, Dear ImGui) and the few Windows calls it needs | ER-425 |

**Build and test** (PowerShell; no game build tree; the build and its tests open no window and use no GPU):

```powershell
& "tools\launcher\build_launcher.bat"
```

Output: `C:\rs\recomp\launcher_build`. The tests write only below a fresh folder there and remove it.

Read-only checks on real files:

- `launcher_tests.exe --check-folder <folder>`: what the file check says about a game folder.
- `launcher_tests.exe --supported <program>`: the settings a game program knows, as the window shows them.
- `launcher_tests.exe --extract <iso or drive> <folder>`: the copy, without the window.
- `launcher_tests.exe --judge <log> <exit code>`: what the crash check says about a game log.

**Adding a setting:** one line in `kSettings` (`settings.cpp`), one in `kWords` (`view.cpp`), one in the game's own list
(`er345_settings.cpp`, patch 55), there only once the game uses it. A change to `ini.*` or `setting_values.*` goes into the
game's copy too (`tools/recomp/build_er345_tests.bat` compares them). The switches the game reads before `main` can never be
settings; the test names them.

**Looking at the layout without a visible window:** `ringsmith_launcher.exe --settings <file> --shot <png> <page number>`
(uses the graphics card for a moment).

**The picture shape** (ER-448) is 4:3 or 16:9 (`[video] wide_view`, the wide view). Other shapes in an older file
(`aspect = square`, `stretch`) become 4:3; the variable `PS2X_ASPECT` still takes them. HUD position and the 16:9 window
sizes appear only with 16:9.

**Beside the launcher at run time:** `ringsmith.ini`, `logs\last_run.txt` and `previous_run.txt`, `crashes\crash_*.txt`
(the newest 20), `cache\shaders.bin` (the graphics driver's compiled shaders), and
`game\` after a copy from an ISO or disc.
