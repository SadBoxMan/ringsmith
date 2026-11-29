# ER-276: float / double inventory of the CPU GS rasteriser draw paths (as shipped)

Written Sat 28 Nov 2026 19:37 Eastern (-05:00) by an ER-276 fan-out helper.

Object: `gs_cpu_backend.cpp.obj` (MSVC 14.41 x64, `/O2 /Ob2 /EHsc /Zi -std:c++20 -MD /DNDEBUG`, /fp:precise, SSE2 baseline).
Exe: `er142_gs_replay.exe` (+ .pdb). ucrtbase.dll on this machine: 10.0.26100.7623.

## Method

All commands run through `cmd.exe /c "<vcvars64.bat> >nul && dumpbin ..."` in `C:\rs\recomp\work_er276\inv`:

- `dumpbin /disasm gs_cpu_backend.cpp.obj /out:full_obj.asm` (74436 lines; relocations are shown by name, so calls and
  `__real@` / `__xmm@` constants are named).
- `dumpbin /symbols gs_cpu_backend.cpp.obj /out:symbols.txt`
- `dumpbin /imports er142_gs_replay.exe /out:imports.txt`, `dumpbin /disasm er142_gs_replay.exe /out:exe_full.asm`
  (for `__std_min_f`, `__std_max_f`, the floorf / ceilf thunks).
- `dumpbin /exports` and `dumpbin /disasm /range:...` on `C:\Windows\System32\ucrtbase.dll` (question j).
- `full_obj.asm` split into one file per function: `asm\<Name>_<psm>.asm` (raw) and `asm\<Name>_<psm>.clean`
  (address + instruction only). `sig\*.sig` = the float-op signature (mnemonics + constant names, registers removed)
  used to compare instantiations. `tri0_fp.txt` = filtered float lines of `Er143DrawTriangle<0>`.

Template suffixes (MSVC decoration): `_0A` = 0 (PSMCT32), `_00` = 1 (CT24), `_01` = 2 (CT16), `_09` = 10 (CT16S),
`_0BD` = 0x13 (T8), `_0BE` = 0x14 (T4), `_0BL` = 0x1B (T8H), `_0CE` = 0x24 (T4HL), `_0CM` = 0x2C (T4HH),
`_0PP` = 0xFF (no texture). Er143DrawTriangle / Er143DrawSprite exist for all ten; Er143Sample / Er143SamplePoint for
the nine textured ones.

GSVertex offsets (gs_types.h, read from source): x 0x00, y 0x04, z 0x08 (double), r g b a 0x10..0x13, q 0x14,
s 0x18, t 0x1C, u 0x20, v 0x22, fog 0x24; size 0x28 (v1 = +0x28, v2 = +0x50).

Notation: `w0 w1 w2` the weights, `cvt(x)` = int -> float (`movzx` + `movd` + `cvtdq2ps`, or `cvtsi2ss r32`; both are
exact for these 8/16-bit ints). `minss a,b` = `(a < b) ? a : b`, `maxss a,b` = `(a > b) ? a : b` (second operand on
NaN or equal). "commuted" = the operands of one IEEE add or mul are swapped versus the source; that is bit-exact for
every non-NaN input (only the payload of a NaN-and-NaN case could differ).

## Global findings (whole object)

- No FMA, no x87 (`fld`/`fstp`/`fistp`), no `rcpss`/`rsqrtss`/`sqrtss`/`roundss` anywhere in the .obj (grep count 0).
- Every `cvttss2si` in the draw functions writes a 32-bit register (307 cases); every `cvttsd2si` writes a 64-bit
  register (44 cases); every `cvtsi2ss` reads a 32-bit register. No `cvtsi2sd`, no `cvtsd2ss`.
- float -> double: `cvtss2sd` and `cvtps2pd` (MSVC picks either; on lane 0 they give the same value).
- `fabs` is always `andps` with `__xmm@7fffffff...` (inline; never a call).
- The only CRT math imports of the exe (api-ms-win-crt-math-l1-1-0): `floorf`, `ceilf`, `lroundf`
  (+ `__setusermatherr`). There is no `expf`, `floor`, `ceil`, `lround` (double) import.
- `std::min({a,b,c})` / `std::max({...})` on float are calls to the STL's `__std_min_f` / `__std_max_f`
  (vector_algorithms, linked statically into the exe), not inline code.
- `er143Lerp4`, `fabsQ`, `Er143Sample<psm>`, `Er143SamplePoint<psm>` are inlined at every use; their out-of-line
  COMDAT copies in the obj have no call site in the obj. `lerpChannel` is called (4x from SampleTexture).

## Constants (bit patterns, from the relocation names)

| Name | Value | Used for |
|---|---|---|
| `__real@3f000000` | 0.5f | `+ 0.5f` pixel centres, `- 0.5f` bilinear, `+0.5f` fixed U/V, lerpChannel `>= 0.5f` |
| `__real@3f800000` | 1.0f | `1.0f / x`, `1.0f - w0 - w1`, fabsQ fallback, winding +1, spriteW floor |
| `__real@bf800000` | -1.0f | winding -1 |
| `__real@3d800000` | 0.0625f | `/ 16.0f` (replaced by `* 0.0625f`, exact) |
| `__real@41800000` | 16.0f | `texUf * 16.0f` (sprites) |
| `__real@b8d1b717` | -1.0e-4f | `-kEdgeEpsilon` (folded constant; +1e-4f would be 0x38D1B717) |
| `__real@3a83126f` | 0.001f | `fabs(denom) < 0.001f` |
| `__real@322bcc77` | 1.0e-8f | fabsQ threshold |
| `__real@3fe0000000000000` | 0.5 (double) | `z + 0.5` |
| `__xmm@7fffffff x4` | abs mask | every fabs |
| `__xmm@3f000000 x4` | 0.5f x4 | er143Lerp4 `cmpge 0.5` |
| `__xmm@00000001 x4` | int 1 x4 | er143Lerp4 rounding increment |

## Er143DrawTriangle<psm> (er143_gs_raster.inl 557-690), listing asm\Er143DrawTriangle_0A.clean

Register map in <0>: xmm8 = v0.x, xmm7 = v1.x, xmm9 = v2.x, xmm6 = v0.y, xmm11 = v1.y, xmm12 = v2.y.

| Source line | Expression | Instructions (in order) | Semantics notes |
|---|---|---|---|
| 565-566 | `ofx >> 4`, `ofy >> 4` | `movzx word; shr ax,4; movzx` (integer) | 12-bit unsigned, exact |
| 568-573 | `fx0 = v0.x - (float)ofx` etc. | `movd; cvtdq2ps` (ofx, ofy once each); `subss` x6: fx2, fx0, fy2, fx1, fy0, fy1 | source operand order (v.x - ofx) |
| 575 | `floor(min({fx0,fx1,fx2}))` -> int | store fx0,fx1,fx2 to [rbp],[rbp+4],[rbp+8]; `call __std_min_f(first,last)`; `call floorf`; `cvttss2si r14d,xmm0` | min = chain of `minss` (see f); floorf = ucrt (see e) |
| 576 | `ceil(max({fx...}))` | `call __std_max_f`; `call ceilf`; `cvttss2si ebx` | |
| 577-578 | same for fy | `__std_min_f`/`floorf`/`cvttss2si r12d`; `__std_max_f`/`ceilf`/`cvttss2si ecx` | NaN / out of range -> 0x80000000 = INT_MIN, then clampInt |
| 580-583 | clampInt | integer `cmp`/`cmov` | |
| 585 | `denom = (fy1-fy2)*(fx0-fx2) + (fx2-fx1)*(fy0-fy2)` | e1y=`fx0-fx2` (subss), e0y=`fx2-fx1`, t=`fy0-fy2`, e0x=`fy1-fy2`; P2=`(fy0-fy2)*(fx2-fx1)` (mulss), P1=`(fx0-fx2)*(fy1-fy2)` (mulss); `addss P2,P1` | both products commuted and the sum commuted (P2 + P1): bit-exact |
| 586 | `fabs(denom) < 0.001f` | `andps abs`; `comiss xmm0(0.001f), |denom|`; `ja -> return` | return when 0.001 > |d|; NaN: unordered -> not taken -> continues with NaN |
| 589 | `winding = denom < 0 ? -1 : 1` | `xorps 0; comiss 0.0, denom; jbe -> +1.0 else -1.0` | -0.0 -> +1; NaN -> +1 |
| 590 | `1.0f / fabs(denom)` | `divss 1.0f, |denom|` (reuses the andps result) | real divss |
| 594-597 | e0x, e0y, e1x, e1y | e1x = `subss v2y', v0y'` (fy2 - fy0); others above | source order |
| 605-611 | er270 flags | integer byte compares; z: `ucomisd v0.z,v1.z; jp; jne; ucomisd v1.z,v2.z; jp; jne` | NaN z -> flag false |
| 615-618 | `py = (float)y + 0.5f; dy = py - fy2; row0 = e0y*dy; row1 = e1y*dy` | `movd; cvtdq2ps; addss 0.5; subss fy2; mulss dy*e0y; mulss dy*e1y` (once per row) | muls commuted |
| 622-623 | `px = (float)x + 0.5f; dx = px - fx2` | `xorps; cvtsi2ss xmm7,ecx; addss 0.5; subss fx2` | |
| 625 | `w0 = ((e0x*dx + row0)*winding)*invAbsDenom` | `mulss dx*e0x` (commuted); `addss +row0`; `mulss *winding`; `mulss *invAbsDenom` | evaluation order as source |
| 626 | w1 likewise | `mulss dx*e1x; addss +row1; mulss winding; mulss inv` | |
| 627 | `w2 = 1.0f - w0 - w1` | `movaps 1.0; subss w0; subss w1` | (1 - w0) - w1, no reassociation |
| 629 | `w0 < -eps || w1 < -eps || w2 < -eps` | `comiss xmm14(-1e-4f), w0; ja skip`; same for w1, w2 (in that order) | skip when -1e-4 > w; NaN w: not skipped |
| 632 | `z = v0.z*w0 + v1.z*w1 + v2.z*w2` | `cvtps2pd w1; cvtps2pd w0; mulsd (double)w1*v1.z; mulsd (double)w0*v0.z; addsd A1+A0; cvtss2sd w2; mulsd (double)w2*v2.z; addsd +A2` | sum done as (v1.z*w1 + v0.z*w0) + v2.z*w2: first add commuted, still left-to-right, bit-exact. er270Z: plain v0.z |
| 637-640 | `r = clampU8((int)(v0.r*w0 + v1.r*w1 + v2.r*w2))` (and g, b, a) | `cvt(v1.r)*w1; cvt(v0.r)*w0; cvt(v2.r)*w2; addss (A1+A0); addss +A2; cvttss2si eax` then `test eax; jns; 0 / min(eax,255)` | float sum (v1*w1 + v0*w0) + v2*w2 (commuted first add); clampU8: negative (incl. INT_MIN from NaN/overflow) -> 0, >255 -> 255 |
| 656-657 | `iu = (uint16_t)(v0.u*w0 + v1.u*w1 + v2.u*w2)` | `cvtsi2ss v0.u; cvtsi2ss v1.u; mulss *w0; cvtsi2ss v2.u; mulss *w1; mulss *w2; addss; addss; cvttss2si ecx` -> later `movzx eax,cx` | source order ((v0+v1)+v2); uint16 = low 16 bits of the 32-bit truncation |
| 664-666 | `is, it, iq` | per value: `mulss w0*v0.s` (commuted), `mulss w1*v1.s`, `mulss w2*v2.s`, `addss; addss` | sum in source order ((A0+A1)+A2) |
| 526-527 (inlined) | `texUf = (float)u / 16.0f` | `movzx cx; movd; cvtdq2ps; mulss 0.0625f` | divide replaced by exact multiply |
| 531 (inlined) | `invQ = 1.0f / fabsQ(q)` | `andps abs; comiss |q|, 1e-8f; ja keep q; else q = 1.0f`; `divss 1.0f, q` | divides by the SIGNED q (fabsQ returns q); NaN q -> 1.0 |
| 532-533 | `texUf = s*invQ*(float)texW` | `mulss invQ*s` (commuted), `cvtdq2ps texW` (int from memory), `mulss` | ((invQ*s)*texW) |
| 537 | point: `(int)texUf, (int)texVf` | `cvttss2si r9d, r8d` | |
| 539-546 | bilinear | `subss 0.5f; call floorf; cvttss2si` (u then v); `fx = sampleU - cvtdq2ps(u0)`, `fy` likewise | |
| 552 / 212-235 | er143Lerp4 (inlined) | `movd; punpcklbw 0; punpcklwd 0; cvtdq2ps` x4; `shufps fx,0`; `subps f10-f00; mulps *fx; addps +f00` (commuted); same for bottom; `subps bottom-top; mulps *fy; addps +top`; `cvttps2dq`; `cvtdq2ps; subps` (fraction); `cmpleps 0.5x4, fraction`; `andps 1x4; paddd; packssdw; packuswb; movd` | `cmpleps 0.5,frac` = `frac >= 0.5`, ordered: NaN -> 0. NaN or >= 2^31 -> 0x80000000 -> packs -> 0 (not 255) |
| 686 | fog | `cvt(v1.fog)*w1; cvt(v0.fog)*w0; cvt(v2.fog)*w2; addss; addss; cvttss2si ecx`; clampU8 | same order as r g b a |
| 687 | `(u32)(z + 0.5)` | `addsd z, 0.5(double)` (once per pixel); then at each use `cvttsd2si rcx, xmm12` and only `ecx` / `cx` / `r8d` are used | see c |

Instantiations: `Er143DrawTriangle_00, _01, _09, _0BD, _0BE, _0BL, _0CE, _0CM` have the same float signature as `_0A`
except (1) the order in which the four independent texel conversions of er143Lerp4 are scheduled (same operations,
same dependency graph; checked by eye for `_0BD`) and (2) the number of `cvttsd2si` copies (one per frame/Z-buffer
format branch of the inlined Er143Pixel). `_0PP` (no texture) has the identical prefix (setup, weights, edge tests, z,
colours, fog); it only lacks the sampling block (one `subss` scheduled one slot later).

## Er143DrawSprite<psm> (er143_gs_raster.inl 694-834), listing asm\Er143DrawSprite_0A.clean

| Source line | Expression | Instructions (in order) | Semantics notes |
|---|---|---|---|
| 704-707 | `(int)v0.x - ofx` etc. | `cvttss2si r32, dword ptr [v.x]` (memory operand), integer sub | |
| 708 | `z1 = (u32)v1.z` | `cvttsd2si rax, mmword ptr [v1+8]` (= [rdx+30h]); low 32 bits used | see c |
| 744-747 | `(float)(v0.u >> 4)` | integer shift, `movd; cvtdq2ps` | exact |
| 751-752 | `fabsQ(v0.q)`, `fabsQ(v1.q)` | `andps abs; comiss |q|,1e-8f; ja keep; else 1.0f` (each) | NaN -> 1.0 |
| 753-756 | `u0f = (v0.s / q0) * (float)texW` | `divss s,q0`; `divss t,q0`; `divss s1,q1`; `divss t1,q1`; `cvtsi2ss texW/texH`; `mulss` x4 | real divss, source order |
| 763-768 | spriteW / spriteH and `< 1.0f` | `cvtdq2ps spanX`; `maxss xmm(1.0f), spanXf` | = `(1.0 > w) ? 1.0 : w`: NaN stays NaN, as the source; w is an int >= 1 anyway |
| 781-786 (fst) | `tx = ((float)(x-ux0) + 0.5f) / spriteW; texUf = u0f + (u1f-u0f)*tx; fixedU = (int)(texUf*16 + 0.5)` | `subss u1f-u0f` (hoisted); `cvtdq2ps / cvtsi2ss; addss 0.5; divss spriteW; mulss tx*(u1f-u0f)` (commuted); `addss +u0f` (commuted); `mulss 16.0f; addss 0.5f; cvttss2si ecx`; clampInt 0..0xFFFF | real divss per column; loop unrolled 2x / 4x, same ops per column |
| 790 (!fst) | `texUf / (float)texW` | same tx, texUf; `cvtdq2ps texW; divss texUf, texWf` | real divss |
| 796-807 | rows: ty, texVf, fixedV / rowT | `cvtdq2ps; addss 0.5; divss spriteH; mulss *(v1f-v0f); addss +v0f`; fst: `mulss 16; addss 0.5; cvttss2si edx`; !fst: `divss texVf, (float)texH` | |
| 814 (fst) | Er143Sample(..., q = 1.0f, u, v) inlined | `cvtdq2ps u; mulss 0.0625f` (u and v) | |
| 816 (!fst) | Er143Sample(s, t, q = 1.0f) inlined | `cvtdq2ps texW; mulss texWf * s` (`invQ = 1/fabsQ(1.0)` constant-folded to 1.0 and the `* 1.0f` dropped) | value equal to (s*1.0)*texW for every input (a signalling-NaN s is quieted by the remaining mulss anyway) |
| bilinear | as in the triangle | `subss 0.5; call floorf; cvttss2si; cvtdq2ps; subss`; er143Lerp4 identical | |

Instantiations: `_0BL, _0CE, _0CM` identical signature to `_0A`; `_00, _01, _09, _0BD, _0BE` differ only by duplicated
or rescheduled lerp conversions (`punpck`/`cvtdq2ps`/`subps` order). `_0PP` has no float ops except the five
`cvttss2si r32` / one `cvttsd2si r64` of the vertex conversions.

## Original paths (gs_cpu_backend.cpp)

### DrawTriangle (1433-1562), asm\DrawTriangle.clean

Same operation sequence as Er143DrawTriangle: `__std_min_f/floorf/cvttss2si`, `__std_max_f/ceilf`, denom
`(fy0-fy2)*(fx2-fx1) + (fx0-fx2)*(fy1-fy2)` (commuted), `comiss 0.001f,|d|; ja`, `comiss 0,d; jbe`, `divss 1,|d|`,
row terms hoisted out of the x loop (`mulss dy*e0y`, `mulss dy*e1y` per row), `w0 = ((dx*e0x + row0)*winding)*inv`,
w1 likewise, `w2 = (1 - w0) - w1`, `comiss -1e-4f, w; ja skip` (w0, w1, w2), z `((double)w1*v1.z + (double)w0*v0.z) +
(double)w2*v2.z` (`cvtss2sd`/`cvtps2pd`), colours and fog `(v1*w1 + v0*w0) + v2*w2`, uv `(v0*w0 + v1*w1) + v2*w2`
with `cvttss2si r32`, stq `(w0*v0.s + w1*v1.s) + w2*v2.s`, `call SampleTexture` (not inlined),
`addsd z,0.5; cvttsd2si rax` -> passed as the int z of `WritePixel`.

### DrawSprite (1309-1432), asm\DrawSprite.clean

`cvttss2si r32` for x/y, `cvttsd2si rax,[v1.z]` for z1, fabsQ inline (`andps; comiss 1e-8; ja`), `divss s/q` x4 then
`mulss *texWf/texHf`, `maxss 1.0f, spanf` for the `< 1.0f` floors, per pixel `((float)(x-ux0) + 0.5f) / spriteW`
(divss), `mulss *(u1f-u0f)`, `addss +u0f`, `mulss 16.0f; addss 0.5f; cvttss2si`; non-fst `divss texUf, texWf` and
`divss texVf, texHf`, then `call SampleTexture(state, s, t, 1.0f, 0, 0)` (SampleTexture then does `1.0f / 1.0f` at
run time, exact).

### SampleTexture (1192-1308), asm\SampleTexture.clean

fst: `cvtdq2ps u; mulss 0.0625f`. Else: `andps abs; comiss |q|, 1e-8f; ja keep q; else 1.0f; divss 1.0f, q`;
`texUf = (invQ*s)*texWf`, `texVf = (invQ*t)*texHf` (commuted first mul). Point: `cvttss2si` x2 -> lambda. Bilinear:
`subss 0.5f` (memory constant), `call floorf; cvttss2si` (u then v), `fx = sampleU - cvtdq2ps(u0)`, 4 lambda calls,
then 4 calls of `lerpChannel(c00,c10,c01,c11,fx,fy)` (r, g, b, a).

### lerpChannel (308-322), asm\lerpChannel.clean

`cvtsi2ss c00; cvtsi2ss c10; subss c10-c00; mulss *fx; addss +c00` (commuted add) = top; same for bottom with c01/c11;
`subss bottom-top; mulss *fy; addss +top`. ER-104 path (`er104speed::g_mode != 0`): `cvttss2si eax`; `cvtdq2ps;
subss value-trunc; comiss frac, 0.5f; setae` (frac >= 0.5; NaN -> 0); `add`. Other path: `call [__imp_lroundf]`.
Then clampU8 (`jns`; `cmovg 255`).

### fabsQ (24-27), asm\fabsQ.clean

`andps abs; comiss |q|, 1e-8f; ja -> return q; else return 1.0f`. Inlined everywhere it is used.

### DrawLine (1563-1629), asm\DrawLine.clean

`cvttss2si r32` from memory for x0, y0, x1, y1; integer abs / max; `totalSteps == 0 -> 1` (integer); `cvtdq2ps
totalSteps` (hoisted); per step `cvtdq2ps step; divss step/totalSteps` = t. Colour:
`movzx v0.r, v1.r; sub eax,ecx` (v1.r - v0.r in INT), `cvtdq2ps diff; cvtdq2ps v0.r; mulss diff*t; addss +v0.r`
(commuted add); `cvttss2si eax`; clampU8. Fog the same. z: `movsd v1.z; subsd v0.z; cvtps2pd t; mulsd; addsd +v0.z`
(commuted add); `cvttsd2si rax` -> int z.

### DrawPrimitive point path (961-969), asm\DrawPrimitive.clean

`cvttsd2si rcx, mmword ptr [v.z]` (64-bit, low 32 passed), `cvttss2si r9d,[v.y]`, `cvttss2si r8d,[v.x]`.

### WritePixel (975-1148) and er143WritePixel<fmt>

No xmm register or float instruction at all (int z parameter; all blending is integer).

## Answers a-k

a. `static_cast<int>(float)` is `cvttss2si r32` everywhere (307 + 50 memory-operand cases, none 64-bit): truncation
   toward zero, NaN / |x| >= 2^31 -> 0x80000000. Line path: v0.r and v1.r are zero-extended, `v1.r - v0.r` is an
   integer `sub`, the int difference and v0.r are each converted with `cvtdq2ps`, then `diff*t + v0r`.

b. `static_cast<uint16_t>(float)` (triangle UV): `cvttss2si ecx` (32-bit), and the consumer takes `cx`
   (`movzx eax,cx`). So result = low 16 bits of the int32 truncation: -1.5 -> 0xFFFF, 70000.7 -> 70000 & 0xFFFF,
   NaN / >= 2^31 -> 0x80000000 -> 0x0000.

c. `static_cast<u32>(double)`: always a single `cvttsd2si r64` (no two-range sequence, no 2^63 fixup), and only the low
   32 bits are used (`ecx`, `cx`, `r8d`, `eax`). Results: in [0, 2^32): exact truncation; negative > -2^63: low 32
   bits of the negative int64 (-1.0 -> 0xFFFFFFFF, -0.7 -> 0); [2^32, 2^63): truncated value mod 2^32; >= 2^63,
   <= -2^63 or NaN: 0x8000000000000000 -> low 32 = 0. Triangles add 0.5 first (`addsd`, double constant
   0x3FE0000000000000).

d. uint8 r g b a / fog and uint16 u v: zero-extended (`movzx`) then `movd + cvtdq2ps` or `cvtsi2ss r32` (no tables).
   `v0.z * w0`: w0 widened with `cvtps2pd` / `cvtss2sd`, then `mulsd w, v.z` (commuted). Sums: z, colours and fog are
   computed as `(v1*w1 + v0*w0) + v2*w2` (first add commuted, still left-to-right: bit-exact); u, v, s, t, q as
   `(v0*w0 + v1*w1) + v2*w2`. No reassociation.

e. `std::floor(float)` / `std::ceil(float)` are calls to the CRT `floorf` / `ceilf` (exe thunk `jmp [__imp_floorf]`,
   import from api-ms-win-crt-math-l1-1-0.dll -> ucrtbase.dll). On this CPU ucrtbase's floorf dispatches
   (`cmp [isa level],2; jge`) to `roundss xmm0,xmm0,9` (round down, precision exception suppressed) and ceilf to
   `roundss xmm0,xmm0,0Ah`. Exact; -0.0 kept; NaN returned quieted. A CPU without SSE4.1 takes a software path
   (ucrtbase 0x1800DF254 / 0x1800DEE7C), not disassembled. The result is then `cvttss2si r32`.

f. `std::min({a,b,c})` -> `__std_min_f(&a, &a+3)`. For 12 bytes (< 16) it takes the scalar loop:
   `m = a; m = minss(b, m); m = minss(c, m)` with `minss xmm0(elem), xmm1(m)` = `(elem < m) ? elem : m`. So NaN in a
   propagates, NaN in b or c is ignored, and on equal values (incl. +0 / -0) the earlier element is kept.
   `std::max` -> `__std_max_f`, `maxss xmm0(elem), xmm1(m)` = `(elem > m) ? elem : m`, same NaN / zero rules.

g. All compares are `comiss` (no `ucomiss` in these paths; `ucomisd` only for the er270 z equality):
   - `fabs(denom) < 0.001f`: `andps 0x7FFFFFFF; comiss 0.001f, |d|; ja return` -> NaN continues.
   - `denom < 0.0f`: `comiss 0.0, d; jbe -> +1` -> NaN and -0.0 give +1.
   - `w < -kEdgeEpsilon`: `comiss -1e-4f (0xB8D1B717 constant), w; ja skip` -> NaN not skipped.
   - fabsQ `fabs(q) > 1e-8f`: `comiss |q|, 1e-8f; ja keep` -> NaN gives 1.0.
   - `spriteW < 1.0f`: no compare, `maxss 1.0f, w` (NaN kept, as the source).
   - er143Lerp4 `fraction >= 0.5`: `cmpleps 0.5x4, fraction` (LE ordered: NaN -> false).
   - lerpChannel `>= 0.5f`: `comiss frac, 0.5f; setae` (NaN: CF = 1 -> false).

h. Every source division is a real `divss`: `1.0f / fabs(denom)`, `1.0f / fabsQ(q)`, `v.s / q`, `/ spriteW`,
   `/ spriteH`, `texUf / texW`, `texVf / texH`, `step / totalSteps`. Only `/ 16.0f` becomes `* 0.0625f` (exact).
   No `rcpss`. One fold: in Er143DrawSprite's inlined non-fst sample `1.0f / fabsQ(1.0f)` is folded to 1.0 and the
   multiply by it removed (exact).

i. No FMA, no x87, no `cvtsd2ss`. Packed ops only in er143Lerp4 (and inside `__std_min_f`'s >= 16-byte path, not
   taken). `w2 = 1.0f - w0 - w1` is `(1 - w0) - w1`. The only order differences from the source are commuted
   single operations (listed per row above) and loop-invariant hoisting of whole expressions (row terms, `u1f-u0f`,
   `(float)texW`), which do not change any value. `cvtps2pd` is used for float->double in places (same lane-0 value).

j. No `expf` is imported or called. The CRT math calls in the triangle path are `floorf` (bbox, and 2 per bilinear
   texel sample per pixel) and `ceilf` (bbox), plus the statically linked `__std_min_f` / `__std_max_f`. In
   ucrtbase.dll 10.0.26100.7623 the exports `floorf` (RVA 0xF7050) and `ceilf` (0xF7030) are jump stubs; the
   SSE4.1 bodies they reach are at RVA 0xA8110 (`roundss ...,9`) and 0xA8130 (ceilf), which lie after the export
   `expf` (0xA7F90) with no export in between (next is `fmod`, 0xA81E0). A profiler naming ucrtbase code by the
   nearest preceding export reports them as `expf`. So ER-272's `expf` was almost certainly floorf (per-pixel, in
   the bilinear sample) and ceilf.

k. See the constants table: 0.5f 0x3F000000, 1.0f 0x3F800000, -1.0f 0xBF800000, 16.0f 0x41800000, /16 as 0.0625f
   0x3D800000, -1e-4f 0xB8D1B717, 0.001f 0x3A83126F, 1e-8f 0x322BCC77, 0.5 double 0x3FE0000000000000, abs mask
   0x7FFFFFFF (x4), 0.5f x4, int 1 x4.

## Not verified

- The instantiations other than `_0A` were compared by their float-op signature (mnemonics + constants), not line by
  line; the reported differences are scheduling (checked by eye only for Er143DrawTriangle_0BD's lerp block).
- NaN payload propagation (which NaN is returned when both operands of a commuted op are NaN) is not modelled.
- MXCSR is assumed default (round to nearest, FTZ/DAZ off); nothing in these functions changes it (not checked
  elsewhere in the program).
- ucrtbase's non-SSE4.1 floorf / ceilf path and lroundf's out-of-range result: not disassembled (Unconfirmed that
  they equal roundss bit for bit, though floor/ceil are exact operations).
- The expf explanation assumes ER-272's profiler resolved ucrtbase by exports (Unconfirmed: the profile itself was
  not read).
- Operand loads that are identified by offset (which vertex a `movzx byte ptr [rsi+38h]` reads) were checked for
  the colour, fog, z, u and s/t/q blocks of Er143DrawTriangle<0>; elsewhere they are read from the matching
  pattern.
