# Project Ringsmith: port repository (Recomp)

This is the recompilation / PC port repository of Project Ringsmith (split out by ER-110, Sun 22 Nov 2026).
The project's rules, handoff note, roadmap, tracker and usage log live in the decomp repository beside this one:
read `..\Decomp\CLAUDE.md` and `..\Decomp\docs\handoff.md` at session start (the parent folder's `CLAUDE.md` loads
the rules automatically; the paths in them are relative to `..\Decomp`).

Port-repository specifics:
- GPL-3.0 (`LICENSE`). No game data, ever: the boot files, captures and the generated C++ stay in `C:\rs\recomp`.
- The scripts read the decomp's outputs from `..\Decomp` (`README.md`, "What it needs"); run Python with
  `..\Decomp\.venv\Scripts\python.exe`.
- Patches to PS2Recomp: the working copies are in `C:\rs\recomp\patches\`; a card that changes one copies the new
  file into `patches/` and updates `patches/README.md` (order, base, SHA-1) in the same commit.
- No pre-commit gate here (nothing in this repository changes the decomp build). Commit only your own files, LF
  except the `.bat` files and `patches/*.patch` (kept byte-exact). Pushes need LuciDin's yes in that session.
