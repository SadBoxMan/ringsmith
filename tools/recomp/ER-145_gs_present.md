# ER-145 local change to PS2Recomp: the presenter's latch with less work, the same frames (description only)

This file describes, in our own words, the twentieth local change to PS2Recomp (ran-j, GPL-3.0, commit `e5636981`),
made by ER-145 on Thu 26 Nov 2026. The diff is `patches/er145_gs_present.patch` (working copy
`C:\rs\recomp\patches\er145_gs_present.patch`), made on top of patch 19. Kind: speed-up, as-shipped path (every
presented frame unchanged, proven); default on. `PS2X_GS_PRESENT=0` runs the original latch, `PS2X_GS_PRESENT=check`
compares the two at every latch. It also adds two build options for the runtime library, both OFF by default (LTCG:
opt-in until ER-139 can compare VU1 under it, LuciDin, 26 Nov 2026; AVX2: an EX study), and a digest timer to the
replay tool.

Findings, proofs and numbers: `docs/recomp_spike.md` section 27.

## Files

| File | Change |
|---|---|
| `ps2xRuntime/src/lib/gs/er145_gs_present.inl` (new, included at the end of `gs_cpu_backend.cpp`) | the switch, the page set, the page snapshot, the fast conversion |
| `ps2xRuntime/src/lib/gs/gs_cpu_backend.cpp`, `include/runtime/gs/gs_cpu_backend.h` | the hook in `CopyFrameToHostRgba`, the buffer reuse in `PresentFromLocalMemory`'s single-source path, the declarations |
| `ps2xRuntime/src/lib/gs/gs_frontend.cpp`, `include/runtime/gs/gs_frontend.h` | `latchHostPresentationFrame` uses the new path (thread on and off), the GS-thread command `kEr145SnapshotPages`, check mode and its report, the `[er145] presenter:` start line |
| `ps2xRuntime/tools/er142_gs_replay.cpp` | each replay line also prints `digest <ms>`: the part of the latch time spent hashing the presented frame (the tool's own check, not presenter work); the `[er145]` check report |
| `ps2xRuntime/CMakeLists.txt` | `PS2X_RUNTIME_LTCG` (ps2_runtime `/GL`, the game and the replay tool linked `/LTCG`) and `PS2X_RUNTIME_AVX2` (ps2_runtime `/arch:AVX2`), both OFF |

## What it does

A latch (`GS::latchHostPresentationFrame`, once per guest VBlank tick the host presents) took a copy of all 4 MiB of
GS local memory at its point of the GS stream (with the GS thread on, a ring command run on the GS thread; with it
off, under the backend lock), then converted the displayed frame from that copy into a 640 x 512 RGBA buffer. Now:

- **Only the pages the conversion can read are copied** (`Er145PresentPages`, `Er145SnapshotPages`). For each frame
  `PresentFromLocalMemory` may read (each enabled display circuit's frame with its read origin and size, the
  preferred source if set, and the two context frames it falls back to when a display base is 0) every 8 KiB page
  under its pixel rectangle is marked, and the page after each one: a pixel's address is
  page x PixelsPerPage + table[block % 32][y][x], and a block base that is not page aligned reaches into the next
  page. Pages wrap at 4 MiB as the byte address does. Runs of marked pages are copied with one `memcpy` each into
  the same persistent buffer; the other pages in it are stale and never read. Only CT32 / CT24 / CT16 / CT16S frames
  mark pages (the conversion reads nothing for other formats). A local memory that is not 4 MiB is copied whole.
- **A faster conversion with the same bytes** (`Er145CopyFrame`, on the latch's own snapshot backend only): the
  local-memory path of `CopyFrameToHostRgba` reads each pixel with `PixelStorageTraits<psm>::Read` and the same table
  the psm's `ReadCT32` / `ReadCT24` / `ReadCT16` / `ReadCT16S` used (inlined instead of a call through
  `m_readVramFuncs` per pixel), stores the same four bytes (RGB, then alpha as before), and zeroes only the bytes it
  does not write instead of zeroing the whole buffer first. A width over 640 or a height over 512 takes the original
  code.
- **The frame buffer is reused**: the buffer the last presented frame lived in becomes the next latch's output buffer
  (single-source path; every byte is rewritten), so no 1.25 MiB allocation and page faults per latch.

Nothing else changes: the presentation request, the ER-142 capture hook and digest, ER-141's check against its shadow
backend, `UploadFrame`.

## The switch

| `PS2X_GS_PRESENT` | Latch |
|---|---|
| unset or `1` | the new path (default) |
| `0` | the original code (full snapshot, `Present` / `PresentFromSnapshot`) |
| `check` | the new path, plus a full snapshot taken at the same point (same GS-thread command; with the thread off, both under the state lock) converted by the original code; the frames (pixels, size, display and source base, preferred flag) are compared at every latch. The page snapshot is filled with `0xA5` first, so a read outside the page set shows as a mismatch. Mismatches print `[er145] CHECK MISMATCH` (first 10); a count line every 3,600 latches; the replay tool prints `[er145] replay: presenter check N latches, M mismatches` |

Any backend other than `GSCpuBackend` takes the original code.

## Build options (CMake, `ps2xRuntime/CMakeLists.txt`)

| Option | Effect | Default |
|---|---|---|
| `PS2X_RUNTIME_LTCG` | ps2_runtime compiled with `/GL` (librarian `/LTCG`), `ps2EntryRunner` and `er142_gs_replay` linked with `/LTCG`; `/fp:precise` and every other flag unchanged | OFF (opt-in until ER-139's compare mode checks VU1 under it) |
| `PS2X_RUNTIME_AVX2` | ps2_runtime compiled with `/arch:AVX2` (the exe then needs an AVX2 CPU) | OFF (EX study) |

`tools/recomp/build_game.bat` is unchanged (both OFF). To try one: add `-DPS2X_RUNTIME_LTCG=ON` (or `..._AVX2=ON`) to
its configure line; set it back to OFF to return (CMake keeps the value in its cache).
