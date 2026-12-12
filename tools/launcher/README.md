# The launcher (ER-345, ER-424 onwards)

Design and LuciDin's decisions: `docs/launcher_design.md`. Licence: GPL-3.0, as the port. No game data here.

| Part | What | State |
|---|---|---|
| `src/core/ini.*` | the settings file's text: reads it, changes values in place, keeps everything else | ER-424. The game will use the same file (ER-427) |
| `src/core/settings.*` | the list of settings, their values, variables and defaults; odd, broken and newer files | ER-424 |
| `src/core/gamefiles.*` | is this the player's complete US copy? Sizes, one SHA-1, disc drives | ER-424 |
| `src/core/run.*` | starts the game with a log, judges how it ended, keeps the crash list | ER-424 |
| `src/watch/` | `ringsmith_watch.exe`: starts the game, sleeps, reports a crash | ER-424 |
| `tests/` | offline tests with a stand-in for the game | ER-424 |
| `src/ui/`, `theme/` | the window | ER-425 |

**Build and test** (PowerShell; no game build tree, no GPU, no window):

```powershell
& "tools\launcher\build_launcher.bat"
```

Output: `C:\rs\recomp\launcher_build`. The tests write only below a fresh folder there and remove it.

Read-only checks on real files:

- `launcher_tests.exe --check-folder <folder>`: what the file check says about a game folder.
- `launcher_tests.exe --judge <log> <exit code>`: what the crash check says about a game log.

**Adding a setting:** one line in `kSettings` (`settings.cpp`). The switches the game reads before `main` can never be
settings; the test names them.

**Beside the launcher at run time:** `ringsmith.ini`, `logs\last_run.txt` and `previous_run.txt`, `crashes\crash_*.txt`
(the newest 20), `cache\shaders.bin` (the graphics driver's compiled shaders).
