# Bitmap Blit & Transfer Modes (FUN_0040b0f0 / FUN_0040b6b0 family)

All engine bitmap composition funnels through one dispatcher. Callers include the
transition engine's surface blit (`FUN_00430450`, see `Transition_Engine.md` §7a),
screen/sprite compositing, and glyph painting.

## 1. Entry — rect pipeline `FUN_0040b0f0(dstRect, offX, offY, srcRect, mode, alpha)`

Both rect params are 8-dword descriptor blocks `{ptr, pitch, w, h, fmt}` (+ tail).
1. Copy descriptors; `FUN_00409be0` init two work rects from the {x,y,w,h} words.
2. Offset dst-rect by `(−offX, −offY)` (`FUN_00409bc0`), test overlap
   (`FUN_00409b60`) — no overlap → return **4** (fully clipped; callers remap,
   e.g. `FUN_00430450` maps 4→7).
3. Intersect (`FUN_00409c00`), re-offset, delegate to the dispatcher below.

Error codes crossing this boundary: `1` format-incompatible, `2` unsupported mode,
`3` alpha > 0x100, `4` no overlap.

## 2. Format model

Descriptor `+4` (index 4) = format id: `0`, `1`, `2`, `3` (leaf workers exist for
0/1/2 pairs; `3` accepted only vs `2` in the compat matrix — `[INFERENCE]` 0=8bpp
palette, 1=16bpp, 2=32bpp, 3=32bpp-variant). Compatibility `FUN_0040b660(dst,src)`:
allowed pairs are (x,x), (1,2), (2,1), (2,3), (3,2); everything else → error 1.

Every mode worker re-dispatches per (srcFmt, dstFmt) onto a leaf rasterizer, e.g.
mode 0 `FUN_0040bf20`: 0→0 `FUN_0040bf70` (same-format copy), 1→1 `FUN_0040bae0`,
1→2 `FUN_0040bd70`, 2→1 `FUN_0040bfe0`, 2→2 `FUN_0040c160`.

## 3. Mode dispatcher `FUN_0040b6b0(dst, src, mode, alpha, allowSimd)`

- Compat check fails → `1`; `alpha > 0x100` → `3`; unknown mode → `2`.
- If `allowSimd != 0`: first try `FUN_0041ebe0(FUN_0041eec0, &args, 2, src, 0, 0,
  &opts)` — CPU-feature dispatch (MMX/SSE rasterizer selection); nonzero → done,
  C path skipped.
- Otherwise per mode:

| mode | worker | semantics (named where decoded) |
|------|--------|----------------------------------|
| 0x00 | `FUN_0040bf20` | plain copy (no alpha) |
| 0x01, 0x20 | `FUN_0040c3a0` | **alpha-over** (dispatcher decompile-verified 2026-09-25); α=0 → mode-0 family `FUN_0040bf20` — 2→2 leaf `FUN_0040c160` is a FULL src-α blend (op-independent), 2→1 `FUN_0040bfe0` blends and copies verbatim at srcA≥0xFE; α=0x100 → falls through without calling any leaf (**no-op**); 32bpp leaf `FUN_0040ca80` below |
| 0x02 | `FUN_0040d940` | **additive** (加算); α=0 → no-op; 32bpp leaf `FUN_0040dee0` below |
| 0x03 | `FUN_0040e1c0` | **subtractive** (減算): `out = psubusb(dst, src·α)` — 32→16 leaf `FUN_0040e1f0`, 128-entry ramp LUT or `DAT_0052b4b0` when α≥0x100 |
| 0x04 | `FUN_0040e3c0` | **multiply** (乗算): `out = dst + α·(src·dst/255 − dst)` (`pmulhuw` core); leaves `FUN_0040e430` (1→1), `FUN_0040e550` (1→2), `FUN_0040e660` (2→1), `FUN_0040e840` (3→3) |
| 0x05, 0xC0 | `FUN_0040e9b0` | **scalar alpha-over, inverse-α** (resolved 2026-09-21, 2→2 leaf `FUN_0040eca0`): with `sA=srcA`, `wD=(0x100−sA)·dstA`, `tot=sA·0x100+wD`, `wS=sA·(0x100−α)·0x10000/tot`, `outC=(srcC·wS + dstC·wD·0x10000/tot)>>0x10`, `outA=tot>>8` — non-premultiplied α-blend where α *reduces* the source weight (scalar twin of mode 0x21). α=0 → `FUN_0040bd20(dst,src,0)` (plain scalar α-over); 1→1 α≥0x100 → `FUN_0040b1c0(dst,0)`; other leaves `FUN_0040ea40`/`FUN_0040eb20`/`FUN_00411ab0` |
| 0x06 | `FUN_00416330` | **screen** (スクリーン): `out = dst + s − (s·dst)>>8` where `s = src·α` (ramp LUT); leaves `FUN_00416370` (1→1), `FUN_004164c0` (2→1) |
| 0x07 | `FUN_00417750` | **destination-alpha attenuation**: `outA = (0x100 − srcA·α)·dstA` (`pmulhuw`), RGB untouched; leaves `FUN_004177c0` (2→1), `FUN_004179a0` (2→2), `FUN_00417b10` (2→2, α≥0x100), `FUN_00417c60`/`FUN_00417da0` (2→3) |
| 0x08 | `FUN_004166f0` | **overlay** (オーバーレイ): branch on **dst**≥0x80 — dark: `(s·d)>>7`; light: `2s+2d−255−(s·d)>>7` (16→16 core `FUN_004168b0`/full-α inline, 32→16 `FUN_00416a60`) |
| 0x09 | `FUN_00416d00` | **hard-light**: same integer core as 0x08 but branch on **src**≥0x80 (leaves `FUN_00416ec0`, `FUN_00417070`) |
| 0x21..0x27 | same workers | **inverted-alpha aliases** of 0x01..0x09 (α → 0x100−α; 0x22–0x27 pass the inverted value directly) |
| 0x40 | `FUN_0040edd0` | **key-mask clear**: zero dst where src is nonzero/opaque — fmt0: src≠0; fmt1: RGB sum≠0; fmt2: `param==0 ? srcA==0xFF : srcA≠0` |
| 0x41 | `FUN_0040b620` | **rect fill zero**: intersect test (`FUN_00409b60`) then `FUN_0040b1c0(dst, rect)` clears the dst rect |
| 0x80 | `FUN_0040bd20(dst, src, 0)` | fixed-α instance of the 0x05/0xC0 subfamily |
| 0xC1 | `FUN_00411a60(dst, src, tint, α)` | **tint blend**: tint=0 → falls to 0x05/0xC0; same-fmt only, leaves `FUN_00411ab0` (fmt 0) / `FUN_00411bb0` (fmt 1/2) |
| 0xF0 | `FUN_0040ccd0` | alpha-blend variant: α=0 → `FUN_0040bd20(…,0)`; fmt1/2 → the mode-0x01 leaf `FUN_0040c530`; fmt0 → `FUN_0040cd20` (8bpp path) |
| 0xFF | `FUN_00412180` | **channel-select copy 16→32bpp** with 4 submodes (α arg < 4): 0 = low byte \| 0xFF000000; 1 = low 16 bits \| 0xFF000000; 2 = high 16 bits \| 0xFF000000; 3 = src byte[3] splat to R=G=B (+same as α); α≥4 or other fmt → plain copy |

`FUN_00430450` (transition surface blit) passes mode from its caller and alpha
`0x100 − DAT_00525bb8` for the fade pass, `0` for the base pass.

## 3a. Grp0.0x19 fallback kernel `FUN_0040d4a0` (decoded 2026-10-03)

Not part of the mode dispatcher above: the Grp0.0x19 handler's fallback (src2
slot unresolvable) reaches `FUN_0040d1d0(dst, dst, src1, opacity, flag 1)`
directly; the flag-1 path queues the identical call through
`FUN_0041ebe0`/`FUN_0041ef00` (worker recurses with flag 0 → inline kernel).
Fmt 2 dst → `FUN_0040d4a0(dst, src, src, opacity)`:

- Source lanes weighted by the **RAW opacity**, dst lanes by `0x100 − opacity`
  (`pmaddwd`), normalized by the total alpha (`rcpps` + the 129-entry stack
  ramp `local_830`), deltas applied `psraw 7` + `packuswb` saturating write.
- **opacity 0 = identity (no effective write), opacity 0x100 = verbatim
  copy incl. alpha** — the inverse of the dispatcher's 0x01 op convention
  (op 0 = full, op 0x100 = no-op). Grp0.0x19 callers therefore cannot use
  the main dispatcher semantics.
- Fill sibling `FUN_0040b430` (Grp0.0x13): stores the raw u32 per pixel —
  vendor pixel layout is BGRA, so the script word is AARRGGBB.

## 3b. Grp0.0x19 masked two-surface kernel `FUN_004188e0` (decoded 2026-10-03)

src2 resolvable → `FUN_004186e0` (gates: src2 fmt == 3, src1/src2 dims equal,
opacity ≤ 0x100) → `FUN_00418c10` → `FUN_00418890` (dst fmt == src1 fmt,
blend < 8) → scalar kernel `FUN_004188e0`. Per pixel over the overlap:

- `w = (src2 byte0 << blend) + (0x100 − (opacity << blend) − opacity)`
  (src2 read ONE byte per pixel, row stride = its pitch; byte0 = blue lane)
- `w ≤ 0` → no write; `w ≥ 0x100` → copy src1 u32 verbatim
- else read 4 u16 lanes at `DAT_0052b4b0 + (w>>1)·16`: entry = `{i,i,i,0}`
  ×2 with `i = w>>1` (runtime-filled by `FUN_00408550`); per lane
  `out = sat8(dst + ((src1 − dst)·lane >> 7))`; lane-3 multiplier 0 →
  **dst alpha unchanged**.

Blend ≥ 8 routes to `FUN_00418a00` (`blend & 7`); fmt-1 dst variants
`FUN_00418c80`/`FUN_00418e50` exist but are not trace-covered.

## 4. Decoded leaf formulas (32bpp→32bpp)

### 0x01 alpha-over `FUN_0040ca80`

Processes 2 pixels (8 bytes) per iteration; skips src pixels with α==0 (and a
transparent key compare). Per pixel (scalar tail, re-decompiled 2026-10-07 —
the `iVar35 = (uVar34 >> 0x18) * iVar28` line, with
`iVar28 = 0x100 − globalAlpha`):
- `wS = srcA × (0x100 − globalAlpha)` — the global factor is a TRANSPARENCY:
  0 = full effect, 0x100 = no-op (matches the dispatcher family semantics;
  the earlier "srcA × G" reading was inverted). snap_006 proof: the
  message-window skin blit 0x47F→0x4EE at script op 25 composes alpha
  255→230 (90% visible) in the vendor; `srcA × op` would give 10%.
- `wD = dstA × (0x10000 − wS) >> 8`
- `outC = (srcC × wS′ + dstC × wD′) >> 8`, clamped 0..255, where wS′/wD′ are the
  normalized weights; the `&tbl[(int)(w × f × 256.0) & 0xffff]` indexing reads the
  **`DAT_0052b4b0` u16 identity ramp** (§5: float-fraction → fixed-lane
  conversion for the SSE path, builder `FUN_00408550`); SSE `rcpps` approximates
  the reciprocal in the vector path.
- `outA = wS + wD`-composed — output alpha tracks the combined coverage.

### 0x02 additive `FUN_0040dee0`

Two paths gated by **`DAT_0052cd04 == 1`** (CPU MMX-capable flag):
- MMX: `out = paddusb(dst, (src<<4 ⊗ (α<<4)) >> 16)` ≈ `sat8(dst + src·α/256)`
  per channel, skipping α==0 pixels.
- C fallback: builds a 128-entry ramp LUT on stack (`entry[i] = {i·α>>16 …}`),
  `out = paddusb(dst, (src × ramp) >> 7)`.

Additive saturation via `paddusb`; `(0<v<0x100)` clamp idiom on every channel.

## 5. Unknowns

- Tint-family internals — **ALL RESOLVED** (2026-09-21):
  `FUN_0040bd20(dst, src, α)` = the mode-0x05 **cross-format router**
  (fmt-fmt → `FUN_0040bae0`; 1→2 `FUN_0040bd70`; 2→1 `FUN_0040be20`;
  3→2 `FUN_00411d20`). `FUN_0040ea40` = 32bpp **overwrite-attenuate**
  `out_c = src_c·(0x100−α)>>8` (dst ignored; 0x05's 32bpp leaf partner of
  `FUN_0040eca0`). `FUN_0040eb20` = 32bpp **ramp-weighted per-pixel-α blend**:
  `out_c = dst_c + (rampLane(α_src, c)·((src_c·(0x100−α))>>8 − dst_c))>>7`,
  weights from the runtime **`DAT_0052c4d0` identity ramp** (16-byte stride,
  row = src α>>1, 8×u16 lanes), pixels skipped by an 0x88 alpha-key gate
  `[INFERENCE: anti-aliased soft-edge compositing, e.g. glyph edges]`.
  `FUN_0040b1c0(bitmap, clip?)` = **SSE zero-fill clear** (16B-aligned row
  loops, u64/memset fallbacks, optional clip intersect `FUN_00409c00`) — the
  mode-0x41 core. `FUN_00411bb0(dst, src, tint, α)` = 32bpp fixed-α **tint
  lerp** (mode 0x80 leaf): `out_c = paddusw(src_c·(0x100−α), tint_c·α)>>8`
  (saturating), **alpha lane passes through unchanged** (×0x100>>8).
  `FUN_0040bae0` = same-format **plain block copy** (alignment-tuned: 16-byte
  SSE loop / u64 / dword / `FUN_004d4020` memcpy rows — no blending at all;
  the router only passes α to the 3→2 conversion path).
- Format ids **RESOLVED** (2026-09-21): **fmt 0 = 16bpp RGB555** — observed in
  tint leaf `FUN_00411ab0`: channel masks 0x7C00/0x3E0/0x1F, formula
  `out_ch = ((src_ch·(0x100−tintA) + tint_ch·tintA) >> 8) & mask` (channel-wise
  lerp toward a packed 5-5-5 tint, param_4 = α) — NOT an 8bpp palette format.
  **fmt 3 = 32bpp channel-symmetric** — multiply leaf `FUN_0040e840`: per-BYTE
  `out = dst + (src·dst/255 − dst)·α>>8` (SSE path pmovzxbd×4 lanes, scalar
  tail `(src·dst+1)·0x101>>16`), original alpha byte passes through untouched,
  i.e. all 4 bytes blended identically with no α special-casing
  `[INFERENCE: XRGB8888 / alpha-ignored variant; fmt 1 = RGB565, fmt 2 =
  ARGB8888 — 1/2 from the 16/32bpp leaf pairing]`.
- SIMD dispatch table behind `FUN_0041ebe0` / `FUN_0041eec0` — **RESOLVED as
  mislabeled** (2026-09-21): these are the **mesh/vector-object rasterizer**
  (the Grp1 type-4 "vector/wave mesh" bitmaps), not CPU-feature dispatch.
  `FUN_0041ebe0(mode, ctx, rectList, region, vertexFmt, out)` unions the clip
  rects (`FUN_00409be0`/`FUN_00409c00`/`FUN_0041e8e0`), generates spans
  (`FUN_0041e980`, 0x18/span), then fills via one of **5 scanline fillers
  selected by vertexFmt 1..5**: `FUN_0041ea10` (0x10 B/vert),
  `FUN_0041ea70`/`FUN_0041eac0` (0x8), `FUN_0041eb30` (0xC), `FUN_0041ebb0`
  (0x4); result submitted to the **`DAT_0052cd08` worker pool**
  (`FUN_0044d8b0` job + `FUN_0044d8f0` flush) — a second distributed-processing
  pool besides the BF_Movie one. `FUN_0041eec0(obj)` = small variant: build
  path (`FUN_0041ee40`) → render → **blit via the universal dispatcher
  `FUN_0040b6b0(dst, src, obj.mode, obj.mode2, allowSimd=0)`** — mode bytes
  live in the mesh object header at `[obj+5].0/.1`. CPU SIMD selection is
  inline in the blend leaves themselves (`DAT_0052cd04` MMX gate, `rcpps`
  paths); there is no separate dispatch table.
- Blend coefficient table `DAT_0052b4b0` **RESOLVED** (2026-09-21, builder
  `FUN_00408550`, run-once guard `DAT_0052c4c4`): it is NOT a reciprocal table —
  it is a **runtime-built u16 SIMD identity ramp** (0x1000 bytes at
  `0x0052b4b0..0x0052c4b0`, 16-byte vectors of consecutive u16 lane values).
  The same builder fills a second ramp `DAT_0052c4d0` (16B stride → 0x0052ccd0)
  and **`DAT_0052cd10[5]` = circular blur/convolution kernels** for diameters
  3,5,7,9,11: each kernel is size² dwords of 16.16 weights — 0x10000 inside the
  circle, fractional (via `FUN_004c98e1` double→u64) on the 1.0-wide edge ring,
  0 outside. The mode-0x01 `tbl[(w·f·256)&0xffff]` indexing reads 8 consecutive
  ramp u16s = float-fraction → fixed-lane conversion for the SSE path.
  `[INFERENCE] the blur kernels feed a display-object blur effect, not the blit
  dispatcher — xref-verified 2026-09-22: `DAT_0052cd10` is referenced ONLY by
  its lazy builder `FUN_00408550` (gate `DAT_0052c4c4`, called once from boot
  at `0x0047825a`; builds five size 3/5/7/9/11 circular distance-field masks,
  0x10000 inside radius, 0 outside, edge band between). No blit-dispatcher or
  opcode-layer reference exists in the static image.`
- Script-facing opcode exposure **RESOLVED** (2026-09-21): the mode numbers ARE
  script-visible — Grp1 effect opcodes validate the popped mode through
  `FUN_004a3b40(v)` (throw `"無効なエフェクトモード [%d]"`), whose accepted set
  `{0-9, 0x20-0x27, 0x40, 0x41, 0x80, 0xC0, 0xC1, 0xF0, 0xFF}` is **exactly**
  this table's mode set (e.g. Grp1.0x75 LandscapeSetEffect mode arg v3 →
  `FUN_00427D20(obj, …, mode, …)` configures the display-object effect, which
  later blits through this dispatcher). Companion validators:
  `FUN_004a3cc0` (effect level / opacity 0..0x100) and `FUN_004a3ab0`
  (priority < 0x10000). See `Grp1.md` §"Grp1 0x75".
