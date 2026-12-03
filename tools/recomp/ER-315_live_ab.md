# ER-315: the Hardware renderer live on the CONTINUE route and the gameplay A/B (how it was run)

Written by ER-315, Thu 3 Dec 2026. No change to PS2Recomp and no code in this repository: this note lists the
scripts (all outside git, in `C:\rs\recomp\`) and how to rerun the live check and the A/B. Results: `docs/recomp_spike.md`
section 44.

## Scripts

| Script | What |
|---|---|
| `scripts\er315_run.ps1` | `er280_run.ps1` with logs in `work_er315\logs\live\er315_<tag>_*`, shots `shots\er315_<tag>_*`, pipeline cache `work_er315\pipecache.bin` (no first-start compile); clears patch 33 / 34's diagnostics (`PS2X_GS_HW_ZPAGES`, `_RECSET`, `_CMDPROF`, `_BLOCKCAP`) |
| `work_er315\scripts\watchdog.ps1` | ER-305's watchdog (driver event or `DEVICE_LOST` in a log -> kill every GPU job); prove it with a planted line first |
| `work_er315\scripts\matrix.sh`, `agg.py` | ER-305's replay matrix and its aggregation |
| `work_er315\scripts\cross.sh` | cross replays of live captures: Software thread 0 / 1, Hardware thread 1 |
| `work_er315\scripts\er315_diag.py` | `apply` / `restore` / `check` ER-272's temporary counters (`[ER272D]` lines every second); backups in `work_er315\pre_diag` |
| `work_er315\scripts\ab.py` | the counters per second, or averaged over named windows (`name:t0-t1`) |
| `work_er315\scripts\sheet.ps1` | a contact sheet of a run's screenshots, labelled by second, to find the scene windows |
| `work_er315\scripts\build.bat` | build the game exe only, or every target with `all` (run from PowerShell through `cmd.exe /c`) |

## Rerunning

1. Watchdog armed and proven; nothing else on the GPU.
2. Live check: `er315_run.ps1 -Tag L1 -Pad -Renderer hardware -Arith hf -GsThread check -Mc1 C:\rs\captures\cards\p.ps2`
   (add `-Capture <folder>` for F9 captures, then `cross.sh` on them). Read the `[er141] progress` lines (`0 mismatches`).
3. A/B: `er315_diag.py apply`, `build.bat`, then the same route with `-Renderer software -Stats` and
   `-Renderer hardware -Arith hf -Stats`, `-Step 2` for the screenshots; `sheet.ps1` and `ab.py` for the windows.
   Press START on the title's first pass (ER-288's attract-loop freeze).
4. `er315_diag.py restore`, `build.bat all`, check the sources' SHA-1 against `pre_diag_sha1.txt`; stop the watchdog.
