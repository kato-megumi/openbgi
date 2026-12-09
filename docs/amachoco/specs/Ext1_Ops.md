# Ext1 (`0xC0`) — particle screens, rain screens, splines, wind tables

amachoco.exe only. Ghidra VAs; port refs are `src/vm/ops_ext1.c` unless noted. Method bodies of
the particle/rain engines (`FUN_00448xxx`, `FUN_00455xxx`, `FUN_004576xx`-`FUN_00458xxx`) are out
of scope except where an op's contract depends on them.

## 1. Dispatch

Master-table slot `0xC0` → `FUN_004825C0` → subtable `0x004FB368` (see `specs/Master_Ops.md`).
45 populated slots: `0x00-0x10`, `0x18-0x1B`, `0x1F-0x20`, `0x24-0x25`, `0x28-0x29`,
`0x2C-0x2D`, `0x40-0x4F`, `0xC0-0xC3`, `0xF0`. Handlers sit in block `0x0047f3f0` (census row
73); stubs are the same thin pop/resolve/impl/push glue as every family.

**Port coverage: 43/45.** Vendor-only ops: `0x1A`, `0x1B` — the 2026-11-28 wave took `0x06` and `0xC0-0xC3`. All shared ops have identical arg counts; semantic spot-checks found parity (below)
plus two deltas (`0x20/0x28` error plumbing, `0xF0` stack layout — §6).

## 2. Shared argument validators (stub level)

| helper | check | failure |
|---|---|---|
| `FUN_004A3AB0` | value < `0x10000` | throw (alpha/level) |
| `FUN_004A3CC0`, `FUN_004A3D10` | value < `0x101` | throw (priority; pattern-extra in `0x1A`/`0x1B`) |
| `FUN_004A3B40` | value ∈ {`0x00`-`0x09`, `0x20`-`0x27`, `0x40`, `0x41`, `0x80`, `0xC0`, `0xC1`, `0xF0`, `0xFF`} | throw (effect mode) |

These are the port's `CheckAlpha`/`CheckPriority`/`CheckEffectMode`.

## 3. Particle screens (ops `0x00`-`0x2D`)

Screens: max 8 (lookup `FUN_004483F0`: handle must carry the heap tag `0xC0000000`, index via
`FUN_0044A320` < 8, screen = gfx root `DAT_0053E968`+`0x93C`+idx·4). `0xFF` = the port's
`NO_OBJECT`. The animation-mode global is `DAT_00585998` (port `gPtclAnimMode`), set by `0x1F`
(mode < 3 accepted).

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x00 | `FUN_00480de0` | `FUN_0049B980` | `w, h` → handle; errors 1/2 → throw | `PtclCreate` ✓ |
| 0x01 | `FUN_00480e80` | `FUN_0049B990` | `handle` | `PtclDelete` ✓ |
| 0x04 | `FUN_00480eb0` | `FUN_0049B9A0` | `handle, on` | `PtclShow` ✓ |
| 0x05 | `FUN_00480ef0` | `FUN_004A3AB0`+`FUN_004A3CC0`+`FUN_004A3B40` → `FUN_0049B9B0` → `FUN_004484F0` | `handle, x, y, effect, level, prio` | `PtclSetDraw` ✓ |
| 0x06 | `FUN_00480f90` | `FUN_0049B9D0` → `FUN_00448560` → `FUN_00429940` | `handle, id, ptr0, ptr1` → screen pattern-frame table: allocates `id` slots of `0x18` bytes at screen+`0x14c`, three parallel dword arrays (+`0x150` cumulative `0x40`-byte offsets, +`0x154`/+`0x158` per-slot values from the ptrs), count at +`0x148`; id==1 special-cases defaults `0x7fff`/0; result 0 → redraw-if-visible (screen vtable +8/+0xc) and return; 7 → throw `DAT_0050fbdc`; 8 → throw `DAT_0050fba0`; `0xff` → throw bad handle | `PtclSetLayers` ✓ (ops_ext1.c:1005, 2026-11-28 wave) |
| 0x08 | `FUN_00481040` | `FUN_0049B9F0` | `handle` | `PtclRedraw` ✓ |
| 0x09 | `FUN_00481070` | `FUN_0049B8D0` | `handle, ms` | `PtclSetAuto` ✓ |
| 0x0A | `FUN_004810b0` | `FUN_0049BA00` | `handle, limit` | `PtclSetRectLimit` ✓ |
| 0x0B | `FUN_004810f0` | `FUN_0049BA10` → `FUN_00448660` | `handle, x, y, z, a, b, c, dist, cx, cy` | `PtclSetCamera` ✓ |
| 0x0C | `FUN_00481200` | `FUN_0049BA40` | `handle, ms` | `PtclSetInterval` ✓ |
| 0x0D | `FUN_00481280` | `FUN_0049BA50` | `handle, ms` | `PtclPrerun` ✓ |
| 0x0F | `FUN_004812c0` | `FUN_0049BA60` | `handle` | `PtclClear` ✓ |
| 0x10 | `FUN_004812f0` | `FUN_0049BA70` | `handle, enable, 10 wind values` | `PtclSetWind` ✓ |
| 0x18 | `FUN_004813a0` | `FUN_0049BAA0` → `FUN_00455BA0` | `type, pattern, count, firstBmp, a, b, frames`: bitmap range loaded via `FUN_00408C90(DAT_0053E96C, …)` into a count×`0x18` array; rates from `DAT_00585998` exactly as the port (mode 0 `f/a`,`f/b`; mode 1 `f/a`,`f/(a+b)-·`; mode 2 `f/a`,`·b/a` via `__alldiv`; else `count`); type ∈ {0→`FUN_00458150`, 1→`FUN_00457690`} | `PtclAnimation` ✓ |
| 0x1A | `FUN_004814c0` | `FUN_004A3D10` → `FUN_0049BC00` → `FUN_00455C40` | **not in port.** `type, pattern, count, firstBmp, a, b, frames, extra(≤0x100)`: same rate math as `0x18`, but the type-B path only (`FUN_00455C40` rejects `type != 1` with `0x80000001`) and an 8th arg forwarded as the 7th `Pattern_SetAnimation` argument; throws on `0x80000001/2/4/6`, `0x80000005` via sprintf `DAT_0050fde8` | — |
| 0x1B | `FUN_00481610` | `FUN_004A3D10` → `FUN_0049BD70` → `FUN_00455CB0` | **not in port.** `type, pattern, extra(≤0x100, unused)`: drop a type-B pattern animation (`type != 1` → `0x80000001`; `FUN_00457710(pattern)` 0 / `0x80000002` / `0x80000007`); throws | — |
| 0x1F | `FUN_004816e0` | `FUN_0049BD80` | `mode`: < 3 accepted, sets `DAT_00585998`; else throw `DAT_0050fd28`. Port additionally gates mode 2 to `GEN_1_640`; vendor has no gen check here | `PtclAnimMode` ✓ (gate is port-side) |
| 0x20 | `FUN_00481740` | `FUN_0049BDA0` → `FUN_004487A0` | `handle, pattern, max, spawnEvery`; stub maps result 6 → `DAT_0050feb4`, `0xA` → `DAT_0050fee8`, `0xff` → bad handle | `PtclGroupA` ✓ shape; error plumbing differs (§6) |
| 0x24 | `FUN_004817f0` | `FUN_0049BAA0(NULL, pattern, 1, bmp, 0, 0, 0)` | `pattern, bmp`: single-bitmap type-A bind implemented through the `0x18` entry (count 1, zero rates) | `PtclBitmapA` ✓ |
| 0x25 | `FUN_00481890` | `FUN_0049BDC0` → `FUN_00455D00` | `pattern, 9 birth values, windWeightPtr` (ptr resolved) | `PtclParamA` ✓ |
| 0x28 | `FUN_004819b0` | `FUN_0049BDD0` | `handle, pattern, max, spawnEvery` (type B) | `PtclGroupB` ✓ shape; same error plumbing note |
| 0x29 | `FUN_00481a60` | `FUN_0049BDF0` → `FUN_00448860` | `handle, pattern, 14 values` | `PtclPatternBExtra` ✓ |
| 0x2C | `FUN_00481bd0` | `FUN_0049BAA0(type=1, pattern, 1, bmp, 0, 0, 0)` | `pattern, bmp` (type-B single bind) | `PtclBitmapB` ✓ |
| 0x2D | `FUN_00481c70` | `FUN_0049BE30` → `FUN_00455D10` | `pattern, 15 values, windWeightPtr, fadeIn, fadeOut, effect` (17 pops, 1 resolve) | `PtclParamB` ✓ |

## 4. Rain screens (ops `0x40`-`0x4F`)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x40 | `FUN_00481e10` | `FUN_0049D120` | `w, h` → handle | `RainCreate` ✓ (incl. the result-2 size quirk the port reproduces) |
| 0x41 | `FUN_00481eb0` | `FUN_0049D130` | `handle` | `RainDelete` ✓ |
| 0x42 | `FUN_00481ee0` | `FUN_0049D140` | `handle, prerollMs` | `RainStart` ✓ |
| 0x43 | `FUN_00481f20` | `FUN_0049D150` | `handle, bmp` (mask; errors 4/5) | `RainSetMask` ✓ |
| 0x44 | `FUN_00481fb0` | `FUN_0049D160` | `handle, on` | `RainShow` ✓ |
| 0x45 | `FUN_00481ff0` | `FUN_004A3AB0`+`FUN_004A3CC0`+`FUN_004A3B40` → `FUN_0049D170` | `handle, x, y, effect, level, prio` | `RainSetDraw` ✓ |
| 0x46 | `FUN_00482080` | `FUN_0049D190` → `FUN_00448D40` | `handle, xMin, yTop, zMin, xMax, yBottom, zMax` | `RainSetArea` ✓ |
| 0x47 | `FUN_00482100` | `FUN_0049D1B0` | `handle, n` | `RainSetFall` ✓ |
| 0x48 | `FUN_00482180` | `FUN_0049D1C0` | `handle, n` | `RainSetLength` ✓ |
| 0x49 | `FUN_00482200` | `FUN_0049D1D0` | `handle, argb` | `RainSetColour` ✓ |
| 0x4A | `FUN_00482240` | `FUN_0049D1E0` | `handle, n` | `RainSetPerStage` ✓ |
| 0x4B | `FUN_00482280` | `FUN_0049D1F0` | `handle, ms` | `RainSetStageMs` ✓ |
| 0x4C | `FUN_00482300` | `FUN_0049D200` | `handle, x, y, z` | `RainSetCamera` ✓ |
| 0x4D | `FUN_00482350` | `FUN_0049D220` | `handle, a, b, c` (0.1° units) | `RainSetAngles` ✓ |
| 0x4E | `FUN_004823a0` | `FUN_0049D240` | `handle, n` | `RainSetDistance` ✓ |
| 0x4F | `FUN_00482420` | `FUN_0049D250` | `enable, fps`: `fps-1 < 1000` (1..1000) else return 0 → throw; stores `DAT_005859ac = 0`, `DAT_00526b44 = 1000/fps` (integer division), `FUN_0042A190(enable)`, `FUN_0046BE20()` | `EffectFps` ✓ |

## 5. Splines (ops `0xC0`-`0xC3`) — ported 2026-11-28

Object: `CSpline` (RTTI vtable name), `0x2638` bytes; ctor `FUN_0044B1C0`. Three parallel point
arrays (x at +`0x8`, y at +`0x14`, z at +`0x20`, each with end/capacity pointers and a `0x100`-
dword growth region), control fields +`0x2628` (base), +`0x262C` (extent), +`0x2630` (flag).
Registry: id counter `DAT_00526B5C`, node list head `DAT_00526B68` (`FUN_0049ED50` lookup).

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0xC0 | `FUN_00482490` | `FUN_0049ECC0` | 0 pops: create spline, push handle |
| 0xC1 | `FUN_004824b0` | `FUN_0049ED70` | `handle` → push 0 destroyed / 1 missing |
| 0xC2 | `FUN_004824d0` | `FUN_0049EDF0` | `handle, count, ptr, flag`: push 2 if count < 2, 3 if flag > 1, 1 if missing; else reset (`FUN_0044B400`), append `count` points — each point consumes 4 stack dwords from `ptr` (x,y,z used, 4th skipped; `FUN_0044B430`, per-array dword count > 99 rejects), finish `FUN_0044B4C0`; push 0 |
| 0xC3 | `FUN_00482520` | `FUN_0049EE70` | `ptrOut, handle, t`: push 1 missing, 4 if `t ≥` extent (`+0x262C`); else `FUN_0044B4E0` evaluates — returns the last point when past the end, first point when 1 point, linear interpolation when 2, `FUN_0044B650` (multi-segment) otherwise — writing (x,y,z) to `ptrOut`; push 0, or `-1` if the evaluator returns false |

Ported 2026-11-28 as `Opcode_Ext1_SplineCreate`/`SplineDelete`/`SplineSetPoints`/`SplineGetPoint`
(ops_ext1.c:1030-1033, GEN_1_616 — re-dated, §5.1); `tests/extsnd.c` drives the set/eval pair
through the evaluator (the 105-point collinear case caps `t ≥ extent` at the last point).

### 5.1 Re-dating (2026-11-29): born before 1.614, and `0xB0`-`0xB3` never existed

The first registration tagged the four ops `GEN_1_668` ("1.668 on"); that was wrong, and the
"`C0 B0..B3` born 1.665, renumbered to `0xC0..0xC3` at 1.668" narrative of
docs/dev/conflicts.md / docs/dev/versions.md never happened. Census of the Ext1 subtable
(the dispatcher's `MOV EAX, [subop*4 + base]` dword table) in six era-verified staged engines:

| engine | version | subtable base | `0xC0`-`0xC3` | `0xB0`-`0xB3` |
|---|---|---|---|---|
| サクラノ詩 | 1.614.1 | `0x4FAEF0` | `0x4719A0`, `0x4719C0`, `0x4719F0`, `0x471A40` | all 0 |
| あまいろショコラータ | 1.655.2 | `0x4FB368` | populated (§5 stubs above) | all 0 |
| jeweha | 1.665 | `0x501818` | `0x485830`, `0x485850`, `0x485870`, `0x4858C0` | 0 (`0x501AD8`-`0x501AE4`) |
| arcana | 1.667 | `0x502818` | populated | all 0 |
| koiniha | 1.668.4 | `0x507808` | `0x489BA0`, `0x489BC0`, `0x489BE0`, `0x489C30` | 0 (`0x507AC8`-`0x507AD4`) |
| amachoco3 | 1.678 | `0x518A88` | populated | all 0 |

Koiniha's four stubs lead to `FUN_004A7240` (create, 0 pops), `FUN_004A72F0` (delete, 1),
`FUN_004A7370` (setpoints, 4: id, count, &keys, extent), `FUN_004A73F0` (getpoint, 3: &out,
id, t); jeweha's to `FUN_004A2B60`/`FUN_004A2C10`/`FUN_004A2C90`/`FUN_004A2D10` — the same
four contracts the 1.655 stubs of §5 implement, and the 1.614 stubs match too. Consequences:

- the port rows now start at `GEN_1_616` — the first generation at or after the oldest
  measured table (1.614.1); docs/dev/opcodes.md's survey date `C0:1.535.1` (Gackoh) can be
  neither confirmed nor denied (nothing older than 1.614 is staged);
- `src/vm/opset.c` family C0 needs `0xB0`-`0xB3` → `0x000000` (line 356) and
  `0xC0`-`0xC3` → `0x7FFF8000`, bits `GEN_1_616`..`GEN_1_685` (line 358; both rows are
  parent-owned survey artifacts — reported, not edited);
- there is no "`C0 B0..B3`" to port: the slots are empty in every recoverable binary,
  including jeweha (1.665) and arcana (1.667), the two engines that story cites as their
  birth.

## 6. Wind tables (`0xF0`) and deltas

`0xF0` (`FUN_00482560` → `FUN_00407400` → finder `FUN_00470DD0` + reader `FUN_00470620` +
parser `FUN_00407380`): pops 1, resolves 4. **Stack (bottom→top): `out`, `&count`, `path`,
`name`, `base`** — the two pointers are pushed FIRST, opposite to the port handler's
`arc, name, out, &count, base` (pops base, count, out, name, arc). **This is a script-visible
stack-layout delta** unless the port's order was written for a different engine generation.
Format: magic `"bwef    "` (dwords `0x66657762`, `0x20202020`), entry count at header dword 5,
a common dword at header dword 6 copied into every entry's second dword, file size must equal
`count·4 + 0x120`; entry = `dword + base`, 8-byte stride. Vendor pushes 0 ok, `0x80000001`
missing/empty, `0x80000002` bad magic, `0x80000003` size mismatch — matches the port's value
set. The vendor also accepts `path == NULL` (plain root lookup, with a second root retried when
`FUN_0046F580(&DAT_0053D3F0)` says so).

Other deltas found:

1. **`0x20`/`0x28` error plumbing**: vendor group ops return 6 (→ `DAT_0050feb4`) and `0xA`
   (→ `DAT_0050fee8` = the bad-pattern message, shared with `0x24`'s `0x80000002` arm); the
   port maps 5 → bad-pattern, 6 → bad-max. Both sides throw, so scripts never see the codes —
   plumbing-only, but the port's error-code set does not match amachoco.
2. **`0x1F` gen gate**: vendor accepts modes 0..2 unconditionally; the port rejects mode 2
   before `GEN_1_640`. amachoco carries mode 2 with no visible gen check.
3. **`0x1A`/`0x1B`**: whole ops missing from the port (type-B animation set-with-extra /
   clear). `0x06` (screen pattern-frame table) and `0xC0`-`0xC3` (splines) likewise.

## 7. Ext1 port 2026-10-12 — 5 registered, 1 deferred

**Census correction (2026-10-12, decode of `FUN_00457710`/`FUN_00455cb0`):** `0x1B` is **not**
a drop of the animation. The op resolves its first argument (the value the earlier table
called "extra, unused"), requires a type-B animation to exist (`FUN_00457740`, else
`0x80000005` → the op layer throws `DAT_0050fd58` "タイプ [ %d ] のパターン [ %d ] には別イ
メージが設定されていません"), and then stores that value as the pattern's blend weight
(`0x534ad0[pattern] := arg`). `0x1A` sets the same weight after a successful set (`FUN_004576c0`
stores it, count 0 included); `FUN_00457760` is the bulk zero reset. The weight is read by the
animated type-B pattern's draw pass `FUN_004577b0`, which cross-fades two frames by it — a
pass the port does not implement, so both ops store the weight only
(`gPatternAnimExtraB`, `Pattern_SetAnimationBlend`/`Pattern_SetAnimationBlendB`).

Registered in `src/vm/ops_ext1.c` + `src/gfx/particle/{patterns,spline}.c`, rows
`{GEN_1_669, GEN_1_669}`:

Correction 2026-10-13: the registrations above were made on the
since-deleted `openbgi/` module tree. In THIS tree `ops_ext1.c` has none
of `0x1A`/`0x1B`/`0xC0`-`0xC3` (its table is the tayutama-era
particle/rain set) and `src/gfx/particle/spline.c` does not exist; the
contract decodings above remain valid.

- `0x1A` `Opcode_Ext1_PtclAnimationEx`: type 1 only (`MSG_BAD_PTCL_TYPE`), blend ≤ `0x100`
  (`MSG_BAD_BLEND_RATIO`, new message, = `DAT_0051482c` 無効な混合比), then the `0x18` flow
  with the vendor's flat 64-pattern bound (= `PtclPatterns()` on 1.669) and the same error
  arms as `0x18` (verified identical message addresses `DAT_0050fca8/fc74/fb24/fde8/fdb4`);
  stores the blend on every success, count 0 included. Rate math shared with `0x18` via
  `Ext1_AnimRates`; the result mapping shared via `Ext1_AnimResult`.
- `0x1B` `Opcode_Ext1_PtclAnimBlend`: blend ≤ `0x100` → type 1 → `Pattern_SetAnimationBlendB`
  (`0x80000002` → `MSG_BAD_OBJ_PATTERN`, `0x80000007` → `MSG_NO_PATTERN_IMAGE`, new message =
  `DAT_0050fd58`). Pushes nothing, like the vendor op layer.
- `0xC0`-`0xC3` the splines (`src/gfx/particle/spline.c`, public API in
  `bgi/gfx/screens.h`): a registry of {id, spline, extent, next} nodes, ids counting from 0
  (`DAT_00526b5c`/`DAT_00526b68`); `Spline_SetPoints` mirrors `FUN_0049edf0` (count < 2 → 2,
  extent > 1 → 3, missing → 1; reset `FUN_0044b400`; appends of x, y, z with the 4th dword of
  each point skipped, storing stops at 100 points `FUN_0044b430`; finish sets base 0 and
  extent = the 4th argument and caches it in the node `FUN_0044b4c0`); `Spline_Evaluate`
  mirrors `FUN_0049ee70` + `FUN_0044b4e0` (missing → 1, t ≥ the node's extent → 4, empty →
  −1; past base+extent the last point, one point, a linear interpolation of two, else the
  per-axis cubic). The coefficients (`FUN_0044aed0`) are ported op-for-op: m[0] = m[n] = 0,
  m[i] = 3 (p[i−1] − 2 p[i] + p[i+1]), a 4/1 tridiagonal solve with 1/(4 − β) multipliers and
  the m[j] −= β[j] m[j+1] back-substitution, d = (m[i+1] − m[i])/3, b = Δ − m − d; the
  evaluation is ((d u + m) u + b) u + c0 of segment floor(u·n) clamped to [0, n−1], truncated
  to int (`FUN_0044b130`). Verified against a tool-computed double oracle (knots exact,
  `t=999/1000` → (199, 9, −74) on the test vector); smoke `spline_direct` (21 checks) and
  `ext1_smoke` (48 checks) ALL PASS.

Deferred:

- `0x06` (screen pattern-frame table, `FUN_00480f90` → `FUN_0049b9d0` → `FUN_00448560` →
  `FUN_00429940`): the writer is pinned (three parallel dword arrays at screen+`0x150`/
  `+0x154`/`+0x158` with the count at +`0x148` and `0x18`-byte slots at +`0x14c`, `id==1`
  defaulting `0x7fff`/0), but the port has no consumer for the table: the vendor's screen
  draw path reads it, and porting it without the consumer would be state nothing observes.
- The blend-weight draw pass itself (`FUN_004577b0`) and the spline consumers
  `FUN_00437700`/`FUN_0045d160` (the particle/rain internals that create and sample splines
  with unbounded extents — through the ops the extent is ≤ 1, so t is 0) stay unported; the
  stored weights and the spline objects are inert until those are decoded.
