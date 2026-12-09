# Transition Engine — apply-side (CProcCtrlDspObjBC)

Static Ghidra decompile of `amachoco.exe`. Companion to `bgi_reverse_engineering.md` §9.1
(writer side, Grp0.0x98–0x9D global state). This document decodes the **object machinery
that applies transitions per frame**: the `CProcCtrlDspObjBC` display-controller class
(Ghidra-assigned vtable symbol), its command-stream pump, draw command, dissolve stepper,
and finish command.

All claims below are from decompiled code (`get_code`, program `amachoco.exe`) cited by VA.
`[INFERENCE]` marks interpretation not directly readable from a single function.

## 1. Two transition paths (overview)

| Path | Entry | State | Applier |
|------|-------|-------|---------|
| Keyframed object transition | **Grp0.0x29** = `FUN_004864f0` | per-object (this+0x40 command stream, this+0xa8 keyframe anim) | pump `FUN_00438850` → cmds below |
| Global fade/slide + dissolve list | Grp0.0x98–0x9D (§9.1) | globals `DAT_00525ba8..bcc`, `DAT_0052ceb0/e6e0/e6d0/d4`, `DAT_0052cebc` | same object: draw cmd `FUN_00438c00` reads the globals; stepper `FUN_004390f0` walks the list |

Both paths converge on the same CProcCtrlDspObjBC methods — the globals feed the draw
command's scroll/alpha, the surface list feeds the dissolve stepper.

## 2. Class CProcCtrlDspObjBC

- Vtable base `0x0050d060` (symbol `CProcCtrlDspObjBC::vftable`; RTTI-style slots precede).
- Ctor `FUN_004374a0(this, param_1, param_2)`: base ctor `FUN_00436d20(this, param_1, param_2)`,
  then `this->vt = 0x0050d060`, allocates 0x2638 bytes (`FUN_004c8e3d`), initializes via
  `FUN_0044b1c0`, stores at **this+0xa8** (keyframe/interpolation object).
- Scalar deleting dtor `FUN_00437530` (vtable slot 0) → real dtor `FUN_00437560`.
- Error string embedded after the vtable cluster at `0x0050d030` (Shift-JIS):
  `…展開中にハンドルが削除されました` ("handle was removed during expansion") —
  fatal raised by the dtor/teardown family.

### Vtable slots observed in use (attribution corrected 2026-09-22)

Raw cluster (`get_data_at 0x0050cfec..0x0050d0dc`): BC's vtable is **8 slots** (`0x0050d060..0x0050d07f`;
next COL `0x0051af60` at `0x0050d080`). The rows below used to attribute DspMsg/Sp-relative offsets to
this vtable — wrong, fixed here.

**BC vtable `0x0050d060` (8 slots):**

| Slot | VA | Handler | Meaning |
|---:|---|---|---|
| +0x00 | `0x0050d060` | `0x00437530` | dtor (real dtor `FUN_00437560`) |
| +0x04 | `0x0050d064` | `0x00437060` | **RunStep** (inherited CProcCtrlDspObj override) — the VM-procedure entry: re-resolves handle, polls skip cell, steps via slot 7, pushes results (§10a) |
| +0x08 | `0x0050d068` | `0x00436b40` | ArmTimer (shared root) |
| +0x0c | `0x0050d06c` | `0x00436b70` | GetTimeMs (shared root) |
| +0x10 | `0x0050d070` | `0x00436bc0` | Abort |
| +0x14 | `0x0050d074` | `0x00436c10` | IsAborted |
| +0x18 | `0x0050d078` | `0x00437200` | OnChildEvent (inherited) |
| +0x1c | `0x0050d07c` | **`0x00437700`** | **ApplyMotionFrame — the BC stepper (§5a)** |

**CProcCtrlDspObjSp vtable `0x0050d084` (8 slots):** same shape; dtor `0x004379f0`, own slot 7
`0x00437bf0`, slots 1..6 identical VAs to BC. The former "+0x28/+0x2c/+0x30" rows pointed into this
vtable (Sp slots 1/2/3), not into BC.

**CProcDspMsg vtable `0x0050d0a8` (13 slots)** — the object whose methods `FUN_004390f0` and the
pump actually call (`param_1`'s own vtable in both decompiles):

| Offset | VA | Handler | Observed use |
|---:|---|---|---|
| +0x04 (slot 1) | `0x0050d0ac` | `0x004387b0` | RunStep: input-masked state refresher recomputing `this[9]` from `FUN_00478fa0(this[0x1E]) & (DAT_00525b98 \| 0x80000181)`, then `FUN_00438960(this,1)` / `FUN_00438970` on `DAT_0052e6c4` |
| +0x08 (slot 2) | `0x0050d0b0` | `0x00438910` | ArmTimer override — called with `DAT_00525bcc` (speed, §9.1) by the draw cmd and `FUN_004390f0`, with 0 at finish |
| +0x10 (slot 4) | `0x0050d0b8` | `0x00438950` | Abort override — `FUN_004390f0`'s end-of-pass hook |
| +0x24 (slot 9) | `0x0050d0cc` | **`FUN_00438850`** | the pump (§6) |
| +0x28 (slot 10) | `0x0050d0d0` | `0x00438a30` | AdvanceTextReveal — the cmd 0xC handler |
| +0x2c (slot 11) | `0x0050d0d4` | `0x004087b0` | empty virtual (CFG `_guard_check_icall_nop`) — the former "+0x2c stepper-finish" call is this no-op hook |
| +0x30 (slot 12) | `0x0050d0d8` | `0x004393c0` | ClearEvent(&record) — the former "+0x30 4-dword block" call from `FUN_004390f0` |

## 3. Creation — Grp0.0x29 → factory `FUN_0049c9a0`

`FUN_004864f0` (**Grp0[0x29]** in the subtable dump at 0x004FBF68) pops 12 values
(`FUN_0044c2e0` = PopStack; the 10th pop is popped-and-resolved inline through
`FUN_00498dc0` = resolve-address — the resolve is not an extra pop; corrected
from the earlier "13 values" count 2026-09-23), then:

```
FUN_0049c9a0(param_1=vm, uVar10, iVar9, uVar11, uVar8, pvVar7, uVar6, this, iVar5, iVar4, uVar3, iVar2, pvVar1)
```

Factory `FUN_0049c9a0`:
1. `param_10` (= pop4, the rate register) `== 0` → return `-0x7fffffff`
   ( clarified 2026-09-23 from the FUN_0049c8c0 sibling decompile: the
   checked arg is the rate register, not the handle).
2. `FUN_0044a330(DAT_0053e968, param_2)` must return nonzero, else `-1` → caller raises
   fatal `FUN_0046efd0(&DAT_00510e44, vm)`. Verified 2026-09-24: `FUN_0044a330`
   short-circuits id **0** — it returns `*(mgr+0x50)` without any lookup; the
   manager ctor `FUN_00449940` creates that root display
   object (0x154 bytes, `FUN_00423bc0`) unconditionally and anchors it into the
   draw chain (`FUN_004357e0`). So id 0 is ALWAYS valid (targets the root
   object); only nonzero ids walk the ten resolver families
   (FUN_00445840..FUN_00449730). Port: accepts handle 0 in all three spawn
   validators (transition.c) but has no movable root object — the tick skips
   the setters for handle 0 while timing/skip/completion still run.
3. Allocates **0xd8 bytes** (`FUN_004c8e3d`), ctor `FUN_004374a0(this, param_1, param_2)`.
4. `FUN_004375d0(this, param_3..param_11)` — keyframe init (§4). `0` → step 5;
   `-0x7fffffff` → dtor + return `-0x7ffffffd`.
5. `FUN_00436fd0(this, param_12, param_13)`; register via `FUN_0044c3f0(param_1, this)`;
   return 0.

Error-string mapping in `FUN_004864f0`: `-0x7fffffff` → `DAT_00510030`;
`-0x7ffffffd` → `DAT_00510dbc`; `-1` → immediate fatal `DAT_00510e44`; success →
opcode returns **2**.

## 4. Keyframe init `FUN_004375d0(this, count, frameArray, …)`

**Keyframe object (this+0xa8, 0x2638 bytes, ctor `FUN_0044b1c0`):** three parallel
deque-backed vectors (begin/end/cap triples at +8/+0xC/+0x10, +0x14/+0x18/+0x1C,
+0x20/+0x24/+0x28 — one per frame dword a/b/c, growth via `FUN_0044b780`);
**capacity 100 frames** (`(end−begin)>>2 > 99` → "full" return from `FUN_0044b430`);
+0x2628 = progress (reset by `FUN_0044b4c0`), +0x262C = total (0x10000 = 1.0 in
16.16), +0x2630 = dirty flag (cleared on append).

- `count <= 0` → return 0x80000001 (→ factory `-0x7ffffffd` path).
- Frames are 0x10-byte quads read from `frameArray` (`{a, b, c, d}` per frame).
- First frame seeds `FUN_00436ee0(this, f.a, f.b, param_3, param_4, param_5&0xFFFF,
  param_6, param_7, param_8, param_9)` (base-state init).
- `(**(this+0x24)vt+0x40)(&local_18)` returns a 4-dword block; then
  `FUN_0044b400(this->anim)` reset; **one `FUN_0044b430(this->anim, e0, e1, e2)` per
  frame** (first 3 dwords of each 0x10-byte frame, stride 4 dwords);
  `FUN_0044b4c0(this->anim, ecx, 0x10000)` sets total = 1.0 (16.16).
- Sentinels `this+0xac/+0xb0/+0xb4 = 0x80000000`; last frame dword-tail copied to
  `this+0xbc..+0xc8`.
- `param_5 >> 16` = speed in 16.16 (0 → treated as 0x10000 = 1.0);
  `this+0xd0` (u64) = 1 / speed via `__aulldiv`.

## 5. Object layout (offsets from decompiled methods)

| Offset | Type | Meaning | Evidence |
|--------|------|---------|----------|
| +0x00 | vt** | vtable `0x0050d060` | ctor |
| +0x08 | int | time budget end (`param_1[2]`) | `FUN_00436b90` compare |
| +0x20 | uint | **display-object HANDLE** (param_2 of ctor); resolved via `FUN_0044a330(DAT_0052cea0, h)` | base ctor `FUN_00436d20` |
| +0x24 | obj* | resolved display object in the render-device manager (`DAT_0052cea0`); `FUN_00431xxx` family operates on it (mode +0x37C, handle +0x378, pos limits +0x390/+0x394); its vt+0x40 → 4-dword block | init §4, draw/stepper |
| +0x2c | uint | param into `FUN_00409d20` draw-param build | draw cmd |
| +0x30 | int | flag checked by pump loop | `FUN_00438850` `[0xC]` |
| +0x34 | int | active flag | pump loop `[0xD]` |
| +0x40 | u8* | **command stream pointer** | pump `[10]` |
| +0x44 | int | wait flag | finish cmd `[0x11]` |
| +0x48 | u32 | wait deadline | finish cmd `[0x12]` |
| +0x5c | u32 | frame-limit deadline | finish cmd `[0x17]` |
| +0x60 | int | skip-all flag → `FUN_00438b30` | pump `[0x18]` |
| +0x64 | int | step counter (draw pass count / dissolve index) | `[0x19]` |
| +0x68 | int | fade-armed flag | draw/cmd1/cmd10 |
| +0x6c | int | delay-counter guard | cmd 1 `[0x1b]` |
| +0x70 | int | remaining delay frames | cmd 1 `[0x1c]` |
| +0x74 | int | flag (abort path) | pump `[0x1D]`, finish cmd |
| +0xa8 | obj* | keyframe anim (0x2638 B) | ctor/init |
| +0xac/b0/b4 | int | 0x80000000 sentinels | init |
| +0xbc..+0xc8 | 4×int | last keyframe copy | init |
| +0xd0 | u64 | 1/speed (16.16) | init |

### 5a. Move/slide init `FUN_00436ee0` + stepper `FUN_00437700` = BC vtable slot 7 `ApplyMotionFrame` (resolved 2026-09-21; slot tag 2026-09-22)

Init `FUN_00436ee0(this, dstX, dstY, p3, dstA, p5, dstS, p7, rate, timeMs)`
(first-keyframe seeding, called from §4):
- `+0x2C = 0` (elapsed), `+0x30 = p7 ? p7 : 1` (duration ticks), `+0x34 = 1`.
- Reads the display object (+0x24): `vt+0x30` → current (x,y) into `+0x44/+0x48`;
  stores **deltas**: `+0x4C = dstX − curX`, `+0x50 = dstY − curY`, `+0x54 = p3`;
  `vt+0x4C` → current value into `+0x58`, `+0x5C = dstA − cur`, `+0x60 = p5`.
- `FUN_004207e0(displayObj)` → current scalar → `+0x64`; `+0x68 = dstS − cur`
  (clamped to ≥ 0 when `dstS < 0` → 0).
- Sentinels `+0x6C/+0x70 = INT32_MIN`, `+0x74/+0x78 = −1`.
- `+0x38 = rate`, `+0x3C = timeMs`, `+0x40 = 0`;
  **`+0xA0 = +0xA4 = timeMs·1000 / rate`** (duration ticks from ms + rate).
- `+0x9C = FUN_004a4fc0()` (start tick; the perf clock also used by §6 wait
  deadlines), then own `vt+8(1)` = activate.

Stepper `FUN_00437700(this)` (per-frame advance, runs while `[+0x28]` paused-flag
and `[+0x98]` hold-flag are both 0):
- `elapsed = FUN_004a4fc0() − +0x9C`; if `+0x3C` (reverse window) ≠ 0 →
  `elapsed = min(elapsed, +0xA4)`, and `+0xA4 = +0xA0 + elapsed` (**ping-pong
  mirror**: the reverse leg counts up inside the same window).
- `elapsed = min(elapsed, +0x30 duration)` → `+0x2C`.
- `t = elapsed·0x1000000 / duration` (64-bit `__alldiv`), then
  **`FUN_0041f5d0(t_ecx, curveIdx_edx)` = easing evaluator** (§11: 15 curve
  leaves + **linear default** `round(t/256)`; after `__alldiv` the volatile EDX
  = high quotient word = 0 → wraps to −1 → this callsite takes the LINEAR
  curve; curve 1 = cosine ease-in-out, 6 = pow-2.5, 15 = degree-6 ease-out).
- `FUN_0044b4e0(+0xA8 anim, easedT, &out3)` → 3-int interp state; second eased
  value from `elapsed·0x100·(+0xD0 u64)/duration` drives two 16.16 lerps:
  `outA = +0x58 + ((+0x5C·eased)>>16)`, `outB = (+0x64·0x10000 + +0x68·eased·
  0x10000/duration)`.
- Commit gate: if the 5-tuple `(out3, outA, outB)` differs from `(+0xAC..+0xB4,
  +0x74, +0x78)` → store, then drive the display object: `vt+0xC` (detach?),
  `vt+0x1C` (state snapshot before), `vt+0x3C(out3)` (**set position**),
  `vt+0x48(out3[2])`, `vt+0x50(1, outB)` (**set alpha/scale 16.16**), `vt+0x1C`
  after — **state changed → `FUN_0044a3d0(DAT_0052cea0, obj)` = redraw post** —
  then `vt+0xC` again and own `vt+0x10` refresh.
- Always ends with own `vt+8(1)`.

This refines two weak rows in §5: **+0x2C = elapsed ticks** (not just
"draw-param") and **+0x30 = duration ticks** (the pump's nonzero check = "still
animating").

## 6. Pump `FUN_00438850` (CProcDspMsg vtable slot 9, +0x24 — corrected 2026-09-22)

```
while (active):                         # active = FUN_00436b90(this) || this[0xD] || this[0x17] (first entry adds this[0x1D])
    if (this[0x18]) { FUN_00438b30(this); break-flag }   # skip-all
    op = *(u8*)this[0x10]               # command byte at stream ptr (+0x40)
    switch (op):
      0x00 → FUN_00439000(this)         # finish/present (§9)
      0x01 → FUN_00438980(this)         # delay frames (§10)
      0x0A → FUN_00438af0(this)         # cancel/skip (§10)
      0x0C → (**vt+0x28)()              # slot 10 FUN_00438a30 (AdvanceTextReveal)
      else  → FUN_00438c00(this, stream)# draw one frame (§7)
    this[0x10] += bytes_consumed        # each handler returns stream advance
```

`FUN_00436b90(this)` = `(**vt+0xc)()` returns u64; active if `< 0x8000000000000000` and
(`> 0xFFFFFFFF` or `<= (u32)this[2]`). `[INFERENCE]` progress/time comparison against
the +0x08 budget.

**Driver (corrected 2026-09-22)**: the pump runs from its own class's `RunStep` — the VM procedure
pump `FUN_0044c420` calls slot 1 (`0x004387b0`) of the procedure object at `thread+0x5c`, which calls
slot 9 (this pump). The earlier claim that **Grp0[0x3F]** reaches it via `(**vt+0x6C)()` is **disproven**:
`search_bytes 50 88 43 00` has exactly ONE data hit in the binary (`0x0050d0cc` = DspMsg slot 9), and
DspMsg's vtable ends at +0x30 — no object's +0x6C slot holds the pump. `FUN_0044ac10` (decompiled)
does poll `(**vt+0x6C)()` on `DAT_0053e968`-resolved objects with the result mapping
0 → 0 (alive), 0x80000001 → 3 → fatal `0x00511070`, 0x80000002 → 4 → fatal `0x00511020`
(指定されたディスプレイオブジェクトは無効なイメージサイズが設定されています…), no-such-object
0xFF → fatal `0x00510e44` (無効なオブジェクトハンドル) — slot 27 (`+0x6C`) is an image-cache
status query and the constant `0x80000001` ("image cache unsupported") sits in ALL 25
CDspObj-family vtables, including the four RTTI-named handle families CDspObjFilter /
CDspObjEffector / CDspObjMap / CDspObjLandscape (individually dumped, `Class_VTable_Slot_Map.md`
slot 27). **Closed 2026-09-22: no resolvable handle yields poll results 0 / 0x80000002** —
Grp0.0x3F fatals on every valid handle in the shipped binary; treat it as a guarded trap /
legacy opcode `[INFERENCE]`. (The same correction voids the old "for CProcLoadSound +0x6C is
its state machine" clause — CProcLoadSound's vtable is 9-10 slots.)

## 7. Draw command `FUN_00438c00(this, stream)`

(Re-verified 2026-09-24 by fresh decompile — matches this section. The
same sweep decoded the `CProcDspMsgEx` ctor `FUN_00439460`: it
snapshots the five §9.1 globals into the object at construction —
`+0xE4 = DAT_00525ba8`, `+0xE8 = bac`, `+0xEC = bb0`, `+0xF0 = bb4`,
`+0xF4 = bb8` — so a started message keeps the shadow/fade config even
if the globals change mid-run. The only `DAT_00525ba8`/`DAT_00525bb8`
consumers are `FUN_00438c00` (this §), the ctor, and the §9.1
getter/setter pair `FUN_004386c0/d0`/`FUN_00438720`: no non-BC text
path reads them.)

Value decoder `FUN_00433950(&out, p)`: if `FUN_00433920(p[0])` nonzero → 2-byte form
`(p[0]<<8)|p[1]` (big-endian pair, 1 extra byte consumed); else single byte.

1. `local_34 = FUN_00433950(&local_30, param_1)` — first varint (used later as mode:
   `uVar2 = local_2c/2` when 0).
2. `(**vt+8)(DAT_00525bcc)` — pushes §9.1 speed global into slot +8.
3. `FUN_004312f0(this->surf)` → `FUN_00409d00(DAT_0052ceac, &local_138, …)`: fills a
   24-int block; `local_d8`×`local_d4` = surface dims (scroll % math below). Fail (0)
   → return 0.
4. `local_2c = (local_d4 * local_d8) / 100`; `FUN_004313d0(this->surf)` selects path:
   - 0: `local_40 = 0`; `uVar2 = local_2c` (halved when `local_34 == 0`).
   - ≠0: `FUN_0040a5c0(&params)` + `FUN_0040a260(params, local_d8)` → `local_40`;
     `uVar2 = local_90[0] + (local_40*2 - local_98) + 1`.
5. **First pass** (`this+0x64 == 0`):
   - `FUN_00431560(this->surf, uVar2)` — position query; 0 → arm fade (`local_5c[1]=1`)
     unless (`FUN_004313f0 == 0` || `FUN_00433980(local_30) == 0` || `this+0x68 != 0`),
     in which case `this+0x68 = 0` and `FUN_004314e0 == 0` → `FUN_00438b20(this)` +
     `__CxxThrowException_8` (fatal teardown).
   - `FUN_00431610(this->surf, &local_3c)` (get position x/y);
     `FUN_00430a00(this->surf, 0, &params)`; `FUN_004309b0(this->surf, 0,
     x+local_40, y, 0xAA)`; `FUN_00430980(this->surf, 0, 1)` (show);
     upload: `FUN_004311e0(surf, &tex, 0)` + `(**(surf)vt+0x1c)()` →
     `FUN_0044a310(DAT_0052cea0, texture, tex)`.
   - `this+0x64++`; `local_44 = 0`.
6. **Steady state** (`this+0x64 != 0`):
   - `local_3c += local_40`; `local_30 = (DAT_00525bac * local_d8)/100` (scroll X %
     of width), `local_2c = (DAT_00525bb0 * local_d8)/100` (scroll Y).
   - If `DAT_00525ba8 != 0` (transition enabled, §9.1 Grp0.0x9C):
     `FUN_0040b320(params2, 0, 0)`, `FUN_0040b6b0(params2, &params, 5, 0x100, 1)`,
     then **alpha draw** `FUN_00430450(surf, &tex, x+scrollX%, y+scrollY%, params2, 1,
     0x100 - DAT_00525bb8)` — draw alpha = `0x100 - fade_alpha`, exactly §9.1's table.
   - Base draw `FUN_00430450(surf, &tex, x, y, &params, 0, 0)`; hide
     (`FUN_00430980(surf,0,0)`); advance `FUN_004315c0(surf, uVar2)`;
     `this+0x64--`; `local_34 = (local_34 != 0) + 1` progression.
7. Both paths end with `(**vt+0x10)()` (end-of-pass hook) and `FUN_00438fbb()`.

`[INFERENCE]` steady-state draws the frame twice — scrolled copy at fade alpha over the
base copy — implementing the §9.1 fade/slide; `FUN_0040b6b0` builds a 5-entry ramp
param block.

### 7a. What gets drawn: per-character glyph masks (resolved 2026-09-21)

The "draw-param" built in step 3 is a **glyph**: `FUN_00409d20(out, glyphArr, code,
fontSrc, color)` first maps `code` through `FUN_004a0130` — a **CP932 character
decoder** (`MultiByteToWideChar(0x3A4)`, single char; SJIS-lead tagged `0xF000|low`;
codes 0xEF40..0xEFFF pass through). Then `FUN_00409d60(dest, glyphMetrics, wideChar,
fontSrc, color)` blits the glyph mask into the destination bitmap in one of three
modes (dest mode field `dest[4]`):

| mode | blit | meaning |
|------|------|---------|
| 2 | `((mask<<24) \| (color & 0xFFFFFF))` | 32bpp, solid color with mask-as-alpha (AA glyph) |
| 1 | per-channel `mask * (color>>n & 0xFF)` → 32bpp | 32bpp tint multiply |
| 0 | packed RGB565-style shifts → 16bpp | 16bpp tint multiply |

Clipping via `min()` on both axes; glyph metrics from `FUN_004337d0` (same family as
the Grp2.0x9C text-draw metrics; full CFontDx internals:
`docs/amachoco/specs/Font_Text_Engine.md`). **Conclusion: the CProcCtrlDspObjBC command stream
is an animated per-character text renderer** — each draw command carries a char code
(1–2 byte `FUN_00433950` form), keyframes drive reveal/scroll/fade per glyph, and the
§9.1 globals modulate scroll %/alpha globally.

`FUN_00430450` (surface blit method, both draw calls): copies rect template from
`this+0x194..+0x1AC` (8 dwords), merges with current rect (`FUN_00431180` +
`FUN_00409c00`), delegates to `FUN_0040b0f0(merged, x−offX, y−offY, params, flags,
alpha)`; error remap `1→4, 2→5, 3→6, 4→7`; on success writes the updated rect back,
marks dirty (`FUN_00409be0/9bc0/9b60`), calls vt+0x34, and `FUN_00431b90(surf, x, y,
params)`. The delegate `FUN_0040b0f0` and the full transfer-mode table are
documented in `Blit_Transfer_Modes.md`.

## 8. Dissolve stepper `FUN_004390f0(this)`

- First entry (`this[0x19] == 0`, +0x64): if `0 < DAT_0052e6e0 <= 7…` — max-reduction
  over the surface list `DAT_0052ceb0`, **stride 0x18**, first dword per entry
  (8-wide unrolled loop + tail) → `uVar11` = max entry value; SIMD guard
  `DAT_0052ab94 > 1`.
- `FUN_00431560(this->surf, maxVal)` == 0 and `FUN_00438640() != 2` (`DAT_0052cebc`
  phase getter) → `FUN_004314e0 == 0` → `FUN_00438b20(this)` return false; else
  `(**vt+0x2c)()`.
- State split on `this[9]` (+0x24) sign bit: `>= 0` → `FUN_00438960(this, 0)` +
  `FUN_00438770(this, 0)` + `(**vt+8)(DAT_00525bcc)`; `this[0x19]++`.
- Present pass: `FUN_004311e0` + vt+0x1c + `FUN_0044a310(DAT_0052cea0, …)` upload.
- If `this[9] == 0` (active): `(**vt+8)(DAT_00525bcc)`; when `0 < DAT_0052e6e0`:
  entry = `DAT_0052ceb0 + (step-1)*0x18`; step advances with wraparound
  (`step+1-count` when `step >= count`); `*entry == 0` → hide
  (`FUN_00430980(surf,0,0)`); else position: if `FUN_00438640() != 1`, y/x =
  `DAT_0052e6d0/e6d4` (§9.1 scroll steps) + `(**vt+0x30)(&blk)` block + current pos;
  `FUN_004309b0(surf,0,y,x,0)` + `FUN_00430a00(surf,0,entry)` + show. `[INFERENCE]`
  phase 1 = fixed base offsets `DAT_0052ceb4/b8`, phases other → stepped offsets.
- If `this[9] < 0` (sign set earlier via `uVar11 & 0x80000000`): hide + `this[0x19] = 0`.
- Second present pass, `(**vt+0x10)()`, return `this[9] != 0`.

## 9. Finish command `FUN_00439000(this)`

- `this[0xE] == 0 || this[0x1D] != 0` → done path: `FUN_004311e0(surf, &blk, 0)`
  (surface query); nonzero → snapshot state `surf.vt+0x1C`, post texture update
  `FUN_0044a310(DAT_0052cea0, snapshot, blk)`, hide (`FUN_00430980(surf,0,0)`);
  then `(**vt+0x10)()` refresh; return 1.
- Frame-limit global `DAT_0052e6c0 != 0` and first pass (`this[0x19]==0`):
  `this[0x17] = FUN_004a4fc0() + DAT_0052e6c8` (deadline).
- Wait gate: `this[0x11] != 0` → if `FUN_004a4fc0() < this[0x12]` and not
  `this[0xD]` (skip): return 0 (keep waiting); else clear `this[0x11]`.
- Active → `FUN_004390f0(this)` (§8).
- Frame-limit mode and stepper done → `FUN_004a4fc0() >= this[0x17]` →
  `FUN_00438970(this)` (flush/finish).

## 10. Commands 1 and 0xA

- **cmd 1 `FUN_00438980`** (delay): first call (guard +0x6c) computes
  `+0x70 = FUN_00431390(surf) - (pos.x == limit.x)` then decrements once per
  `FUN_004314e0(surf)` pending advance; while `+0x70 > 0`: decrement, call the
  surface blit `FUN_00430450` (§7a) — i.e. "hold N frames, keep drawing"; consume
  no stream bytes while pending.

## 10a. `FUN_00437060` = BC RunStep (vtable slot 1) — attribution corrected 2026-09-22

The decode below (2026-09-21) is kept verbatim, but its role is fixed: this is the **VM-procedure
step of the BC object** (driven by `FUN_0044c420` via slot 1), **not** the pump's cmd-0xC handler —
that is `FUN_00438a30`, CProcDspMsg slot 10 (`AdvanceTextReveal`; per-step arm, glyph progress
`FUN_004303f0`, texture post `FUN_0044a310`).

The **synchronous opcode-driven runner**: "drive the transition to completion,
 polling input for skip/abort, then push results to the VM stack".

- Resolves the render device via `FUN_0044a330(DAT_0052cea0, this[8])`; miss →
  fatal `DAT_0050d02c`.
- `FUN_00436c20(this)` time capture; `this[0x10]` (frame counter) reset to 0.
- Arming is `FUN_00436fd0(this, enable, keyGroup)` (called from both spawn
  wrappers, §5/§5a/§6 step 5): stores `enable` at `this+0x80`; on arm it
  releases the previous group mask (`+0x84<<16 | 0xffff` through
  FUN_004786f0/00478700), sets `+0x84 = keyGroup`, enables the new mask
  (`keyGroup<<16 | 0xffff` through FUN_00478630/00478680), snapshots
  `FUN_00479110(1)` → `+0x90` and `FUN_00479110(DAT_00525b98 | 0x180)` →
  `+0x94`, and sets `+0x7c = 1` (armed).
- If input polling armed (`this[0x20] != 0`): reads key state through
  `FUN_00479110(mask)` / `FUN_00478780` / `FUN_00478760(mask)` / `FUN_00478ed0`
  with edge detection against `this[0x22..0x25]` (prev state + frame stamps);
  sets `this[0x28/10]` = 1 (skip key), 0x100 (second key), or −0x80000000 (abort)
  `[INFERENCE: advance/fast-forward/abort bindings]`; consumes via
  `FUN_00478fa0(mask)`.
- While `FUN_00436af0(this)` active or input pending: `(**vt+0x1C)()` =
  `FUN_00437700` stepper; when it reports completion: push
  `(this[0x10]*1000)/this[0xC]` (elapsed ms; `[0xC]` = timebase/fps) then status
  (0 = clean finish, 1 = interrupted by input) onto **`this[1]` = the VM thread
  stack** via `FUN_0044c300` (`VMThread_PushStack`); return 1.

(Also resolved: `FUN_004387b0` = CProcDspMsg slot 1 `RunStep` — input-masked state refresher —
recomputes
`this[9]` from `FUN_00478fa0(this[0x1E]) & (DAT_00525b98 | 0x80000181)` with the
two enable flags, then `FUN_00438960(this, 1)` wake / `FUN_00438970` on
`DAT_0052e6c4`.)

## 11. Remaining unknowns

- **`FUN_00431xxx` display-object family RESOLVED 2026-09-22** (objects of the
  render-device manager `DAT_0052cea0`, reached from +0x20/+0x24 via
  `FUN_0044a330`). Display-object field map (all offsets in the display object):
  - `+0x1B0..+0x1BC`: 4-dword **bounds block** {b0,b1,b2,b3} — getter
    `FUN_00431160`; scroll travel limits use b2/b3 (`AtEnd`: pos+step ≤ b2+1
    on x / ≤ b3+1 on y); `FUN_00431390` = `(b3−b2+1)/div` = per-pass scroll
    budget (div from `+0x380`/`+0x388` via `FUN_00431370`/`FUN_0040a2d0`).
  - `+0x1D8 + slot·0x2C` (slot < 8): **sub-slot array** — visible `+0x00`,
    child/effect object `+0x08`, x `+0x20`, y `+0x24`, alpha `+0x28`.
    `FUN_00430980(obj,slot,vis)` writes visible; `FUN_004309b0(obj,slot,x,y,a)`
    writes x/y/alpha (transition draw passes 0xAA); both bracket the write with
    `FUN_00431bd0(obj,slot,0/1)` = invalidate-and-restore (queries child rect,
    offsets by current x/y, posts dirty via `FUN_00431900`).
  - `+0x378` handle, `+0x37C` mode (as before); `+0x380`/`+0x388` divisor inputs.
  - `+0x390/+0x394`: **scroll position x/y** — `FUN_00431610` getter;
    `FUN_004315c0(obj,delta)` advances the active axis only.
  - `+0x398`: **scroll axis** (`FUN_00431430`: 0 = x, 1 = y; other values make
    `FUN_00431560` return its argument unchanged).
  - `FUN_00431560(obj,step)` = **AtScrollEnd(step)** (limit test above);
    `FUN_004314e0(obj)` = **raster-wrap advance**: axis-x path resets
    `+0x390 = b0` and advances `+0x394 += d` while `(+0x394 + 2d ≤ b3+1)`
    (returns 1), axis-y path does `+0x390 −= d; +0x394 = b1` (returns 1),
    else 0 — the cmd-1 delay "pending advance" of §9a.
  - `FUN_004311e0(obj,outBlock,slot)` = **QueryScreenRect(slot)**: visible ∧
    child ≠ 0 → `(obj.vt+0x34)(&org)` origin + `FUN_00409be0/00409bc0` rect
    offset by x,y → 1; `FUN_00431b90(obj,x,y,child)` = invalidate rect.
- Resolved 2026-09-21: `FUN_00436ee0` base-state init + `FUN_00437700` stepper
  (§5a); `FUN_00409d00` = font-registry lookup (§7b).
- **`FUN_0041f5d0(value_ecx, curveIdx_edx)` easing evaluator RESOLVED**
  (2026-09-21): `dec edx; cmp edx,0xE; ja LINEAR; jmp [edx*4 + 0x0041fa38]` —
  **curveIdx 1..15** select 15 leaf functions (`0x0041f5ea, f63d, f681, f6d8,
  f720, f77b, f7c3, f803, f84b, f88b, f8d3, f913, f95b, f99b, f9e3`); anything
  else (incl. edx=0 wrapping to −1) → **linear** `round(ecx/256)`. Input scale
  x ∈ 0..2^24 (`t·0x1000000/duration`), output 0..~0x10004 (16.16). Constant
  pool: `0x514cb8`=1.0, `0x514d18`=π, `0x514e10`=180·65536 (deg-16.16→rad),
  `0x514e18`=2^24 (unit), `0x514df0`=65540.0, `0x514dd8`=32768.0, exponents
  `0x514cf0`=2.0, `0x514d00`=2.5, `0x514d10`=3.0, `0x514d20`=4.0,
  `0x514d28`=5.0, `0x514d30`=6.0. CRT: `0x004da4e0` = pow (xmm0 base,
  xmm1 exp), `0x004e9680` = sin, `0x004e8f50` = cos `[INFERENCE by usage]`,
  `0x004e7a20`/`0x004e7be0` = 64-bit mul/div helpers.
  **ALL 15 LEAVES DECODED** (2026-09-21, x = t normalized 0..2^24):

  | idx | leaf | formula (out ≈ 0..0x10004) | shape |
  |-----|------|------------------------------|-------|
  | 1 | `0x0041f5ea` | `(cos(π(1−x/0x100·…)) + 1)·0x8000` (numeric-checked) | cosine ease-in-out |
  | 2 | `0x0041f63d` | `sin(θ)·65540`, θ = x·90°/2^24 | sine ease-out |
  | 3 | `0x0041f681` | `(1 − sin(90°·0x10000−θ))·65540` = `(1−cos θ)·65540` | cosine ease-in |
  | 4 | `0x0041f6d8` | `x²/(2^24)²·65540` | quadratic ease-in |
  | 5 | `0x0041f720` | `(1 − (2^24−x)²/(2^24)²)·65540` | quadratic ease-out |
  | 6 | `0x0041f77b` | `x^2.5/(2^24)^2.5·65540` | pow-2.5 ease-in |
  | 7 | `0x0041f7c3` | `1 − ((2^24−x)/(2^24))^2.5 ·65540` | pow-2.5 ease-out |
  | 8 | `0x0041f803` | `x³/(2^24)³·65540` | cubic ease-in |
  | 9 | `0x0041f84b` | `(1 − (2^24−x)³/(2^24)³)·65540` | cubic ease-out |
  | 10 | `0x0041f88b` | `x⁴/(2^24)⁴·65540` | quartic ease-in |
  | 11 | `0x0041f8d3` | `(1 − (2^24−x)⁴/(2^24)⁴)·65540` | quartic ease-out |
  | 12 | `0x0041f913` | `x⁵/(2^24)⁵·65540` | quintic ease-in |
  | 13 | `0x0041f95b` | `(1 − (2^24−x)⁵/(2^24)⁵)·65540` | quintic ease-out |
  | 14 | `0x0041f99b` | `(1 − (2^24−x)⁶/(2^24)⁶)·65540` | degree-6 ease-out |
  | 15 | `0x0041f9e3` | identical to 14 (same 6.0 exponent, same tail) | duplicate |

  Shared tail `0x0041f75b` = `1 − a/b`, ×65540. **curveIdx source**: each
  caller loads EDX from an object field — transition object `+0x54` and
  `+0x60` (`0x0043738d`, `0x004373ea`), anim class `+0x2E8` (`0x0042e73c`);
  the `FUN_00437700` stepper passes the `__alldiv` high word (0 → linear).
- Resolved 2026-09-21: `FUN_00409d00(DAT_0052ceac, &blk, id)` = **font-registry
  lookup** — `DAT_0052ceac+4 → obj+0xF8` head of a node chain (next at node+0x78,
  `node[0]` = font id), copies **29 dwords** of per-font context into the draw
  block; the transition passes `*(this+0x2C)` as the id, so **this+0x2c = font id**
  of the animated text.
- Resolved 2026-09-21: keyframe object layout (§4), glyph decode + mask-blit
  semantics and `FUN_00430450` blit/dirty contract (§7a), blit delegate +
  transfer-mode table → `Blit_Transfer_Modes.md`, cmd 0xC body (§10a), pump
  callsite = Grp0.0x3F poll (§6), vt+0x54 state refresher (§10a).

Cross-references: §9.1 globals table in `bgi_reverse_engineering.md` (writers);
`DAT_0052cea0` = render-device sink of `FUN_0044a310` (same as screen present path);
`DAT_0052ceac` = dim/param source for `FUN_00409d00`.

## 12. Port implementation status (updated 2026-09-23, build 1080+)

- **Grp0.0x28, 0x29 and 0x2C spawn/tick are now live** (`src/transition.c`):
  all three opcodes store an animation record (`Grp0_MoveTransitionSpawn` /
  `Grp0_TransitionSpawn` / `Grp0_ShakeTransitionSpawn`), the engine main loop
  steps it each frame (`Grp0_TransitionTick`, now on the replay path too),
  and on finish the record arms (elapsed, status) on the owning thread;
  `Engine_ExecuteThread` delivers it as 2 PUSH rows with the queuePush
  tick trick (compared at tick-1, before the next R8 fetch — the trace-
  proven vendor position, thread 2 tick 287519) and yields the dispatch,
  so the next op's rows follow other threads' rows exactly like the
  vendor stream. Vendor error contracts are
  logged as vendor-fatal results (0x28: 0x80000001 / -1; 0x29: -1 /
  -0x7fffffff / -0x7ffffffd; 0x2C: -1 / 0x80000001..4) per the port's
  log-don't-throw convention. A second spawn on the same thread replaces
  the active record silently (vendor FUN_0044c3f0 re-registration).
  - **0x28 move/slide** (FUN_00486380 → FUN_0049c8c0, 0xa8-byte proc):
    no keyframes - position lerps to (pop11, pop10), alpha to pop8,
    scale to pop6, through the §5a stepper model.
  - **0x29 keyframed** (FUN_004864f0 → FUN_0049c9a0, 0xd8-byte proc):
    pop11 (a,b,c) triplets + spawn snapshot form the position track;
    alpha/scale lerp to pop8/pop6.
  - **0x2C shake** (FUN_00486670 → FUN_0049cad0, class CProcShakeDspObj):
    decaying wave offset on X or Y per mode (FUN_00443b10 tables,
    FUN_00443d80 stepper); vendor wave/decay tables rebuilt verbatim.
  All three complete through the shared BC RunStep contract (elapsed ms,
  status): §10a FUN_00437060; the 30 s trace (43, 0) / (15, 0) are
  elapsed-ms/status pairs.
- **0x28 duration corrected (2026-10-08, btn1 evidence)**: the title
  fades pass pops [0x710, 1, 0, 0xFA, **0x5DC**, 0, 0, 0, 0, 0, 0, 0]
  (spawn @5.500/9.235 s, completion +1500 ms = 0x5DC). Duration is
  **pop5** (init param_7 → +0x30; the §4 "+0x30 = p7 ? p7 : 1" row), NOT
  pop3 (→ +0x3C timebase). Handle = **pop12** (0 = root display object =
  `mgr+0x50`, the BackF layer while the transition mode is armed); pop1
  0x710 = key group, pop2 = input enable. The port now uses pop5 (with
  the `|| 1` vendor guard) and resolves finish on the **trace clock
  during replay** (`Grp0_TransitionNowMs`) — wall pacing drifted the
  completion PUSH rows one tick (btn1 thread-1 tick 380606/380607).
  Remaining approximations: the vendor's +0xA0/A4 rate/ping-pong
  registers are collapsed (pop4 must still be nonzero or the vendor
  error fires); keyframe dword c (vendor vt+0x48 target) is interpolated
  but not applied; the §10a input-skip is modeled as a single low-bank
  edge detector (see NOT ported below for the unmodeled parts).
- **CDspObjBackF transition layer (2026-10-08)**: Grp0 0x43 (9 pops
  reversed into `FUN_004449f0`) configures the persistent background
  layer created by the 0x09(0x480) arm (mode-4 factory `FUN_00445430`,
  class vt `0x0050c4bc`); the full pop-mapped recipe, draw semantics
  (slot 33 `FUN_00422770`), and the port model are documented in
  Renderer_Present_Chain.md §5.0c "CDspObjBackF transition layer".
  btn1 pops verbatim: 5.485 [0,0,-1,0x7fff,0,0,0xed0,0,0] /
  [..0x82..] / 5.500 [0x100,0,-1,0x82,0,0,0x80,0,0] / 7.063 settle
  0x09 arms: 0x480@5.407/9.157, 0@4.438/7.063/10.766/17.375.
  **Alpha-over correction (2026-10-10, see Present_Chain §5.0d)**: the
  0x43 pop-9 "flag" writes the BackF +0xB4 opacity raw (status-0 path
  `FUN_004449f0` → vt+0x48 `FUN_004206b0`); ctor default +0xB4 = 0 =
  OPAQUE, 0x100 = invisible. The 0x28 root fades drive +0xB4 directly
  (tick `FUN_004372b0` disasm 0x00437454-0x0043747c: vt+0x48 ← lerped
  opacity, vt+0x50 ← parallel 16.16 +0xC0 — +0xC0 is NOT the alpha).
  Port: `backFEffAlpha` (p9 write in `Renderer_ConfigBackF`, arm resets
  0 in `Renderer_SetBackFActive`, base paint alpha via
  `Renderer_VendorSdlAlpha(1, eff)`); the T2 recipe's fade-start 256 =
  the p9 0x100 write, not an arm default.
- **NOT ported**: the CProcCtrlDspObjBC command stream (§7/§7a per-glyph
  animated text) and the dissolve stepper (§8). The §10a input-skip IS
  ported in bounded form (2026-09-23): `Grp0_TransitionAlloc` arms
  `inputArmed` from pop2 and snapshots the engine's monotonic
  `keyTransitions[0..15]` sum (`Grp0_KeyEdgeMark`); each tick a changed
  sum finishes the proc early pushing (status 1, partial elapsed ms).
  Unmodeled: the vendor skip(1)/second(0x100)/abort(-0x80000000)
  three-value state, per-group key masks (`keyGroup<<16 | 0xffff`),
  and key consumption (`FUN_00478fa0`) - the port's skip read leaves
  the edges for the script's own key reads. The port record drives
  `Renderer_SetObjectPosition/Opacity/Scale` directly - no command
  stream, no glyph masks.
- `Grp1 0x8B/0x8C` (`SetWindowTransitionMode/Params`) store
  `Screen_t::transitionMode/transitionDuration/transitionParam`
  (`Renderer_SetScreenTransitionMode/Params`). **These fields are write-only in
  the current port** — no consumer. Vendor semantics for these Grp1 ops bound
  the per-window transition used by the BC renderer; the port has no BC
  renderer, so the state is kept for parity but has no visible effect.
- The visible full-screen transition in the port is the **CDspObjBackF
  layer** (`backFActive` / `Renderer_ConfigBackF` in `renderer.c`,
  2026-10-08): while armed, compose draws mask+main from the 0x43 config
  (slot 33 `FUN_00422770` semantics); fade timing = the 0x28 root-handle
  proc. The earlier invented `Renderer_SceneFade*` crossfade overlay was
  removed in the same cutover. Not modeled: per-glyph reveal, scroll
  steps (`DAT_00525ba8..bb8` globals unread), dissolve mosaic (§8).
- Remaining reimplementation work: BC command-stream decode (varint reader
  `FUN_00433950`, command set 0x00/0x01/0x0A/0x0C), the keyframe animation
  object applied through a BC-style draw pipeline (§4/§5), the glyph mask
  blit (§7a modes 0/1/2), and the §9.1 globals (Grp0.0x9C family) wired to
  scroll/alpha. Treated as an open feature
  gap, not a divergence fix — no bounded slice exists that does not
  require the BC draw pipeline as its consumer (the RunStep input
  protocol, the one self-contained piece, landed in bounded form; see
  the NOT-ported list above).

### 12a. Grp0 registration audit of the upstream-shape tree (2026-10-11)

Investigated a suspected Grp0 `0x92` / `0x98`–`0x9D` / `0xC4` / `0xC5`
registration divergence in the upstream-rebase tree (`src/vm/ops_gfx0.c`,
amachoco not its reference build). Findings, decompile-checked against
`FUN_00489640` / `FUN_00489710..830` / `FUN_0048a640` / `FUN_0048a6d0`:

- **`0x98`–`0x9D` are NOT a registration bug.** Vendor pop shapes and
  validation ranges match the tree's `TextSet*` handlers exactly —
  including `0x9D`'s coords `< 0x65` and density `≤ 0x100` throws
  (`0x00511fc8` 座標 / `0x00511fec` 濃度). The vendor ops write the §9.1
  transition globals; the tree's handlers write its text-engine config.
  Same stack protocol, different sinks: a functional re-modelling of the
  same reveal/cursor machinery, kept deliberately (rewriting them to
  write-only stores would remove working behaviour and gain nothing
  until the §7/§8 BC pipeline lands).
- **`0x92`** (clock gate, `DAT_0052e6dc`), **`0xC4`** (GDI+ image load,
  status push {0, 1 file-missing, 2 load-failed, −1}) and **`0xC5`**
  (GDI+ save, status push {0, 3, 4, 5, −1}; `fmt` 0 = image/bmp, 1 =
  jpeg with quality, 2 = gif, 3 = png) were registered in the tree for
  `GEN_1_669` only: `Text_SetClockGate` (`src/gfx/text/text.c`, write-only —
  the abort consumer is part of the unported message class),
  `Opcode_Gfx0_BmpImageLoad` (Windows-BMP decoder; other GDI+ formats
  fail with status 2) and `Opcode_Gfx0_BmpImageSave` (BMP writer
  `BmpOp_SaveBmp`, `src/gfx/bmpload.c`; other formats push −1).
  Other generations keep the "not implemented" stub — the opset bits
  still mark the ops defined there, but the semantics are verified for
  amachoco only (the `TextSet` renumber lesson: no cross-generation
  claims without binaries).

Correction 2026-10-13: those registrations happened on the since-deleted
`openbgi/` module tree. THIS tree has none of them — no `0xC4`/`0xC5`
rows in `ops_gfx0.c`, no `Text_SetClockGate`, no `BmpOp_SaveBmp`; the
pop orders and status pushes above remain valid contracts.
- Pop orders pinned: `0xC4` pops (mode, path, bmp) and `0xC5` pops
  (bmp, quality, fmt, path); the save DIB's negative biHeight in
  `FUN_004751b0` is in-memory GDI+ plumbing, the vendor's files are
  ordinary bottom-up BMPs.

## 13. Window present chain & alpha convention (2026-10-03, build 1581)

Decoded from the btn6 (設定/config) black-screen defect. Not part of the BC
transition machinery — this is the plain window object's draw path.

- **Grp0.0x80 window factory**: subtable slot 0x4FC168 → `FUN_00489050` →
  `FUN_0046c9c0` → **`FUN_00447790`**: allocates a 0x3F8-byte object, ctor
  **`FUN_0042fc90`** (class CDspObjWindow, vtable `0x0050CE84`, base ctor
  `FUN_0041f2c0`), init `FUN_00430000(w,h)`, handle = slot−0x50000000
  (slot 0 → `0xB0000000`), anchored via `FUN_004357e0`. B-window resolver
  `FUN_004478b0` (table mgr+0x8F4, 16 slots).
- **Fresh-window defaults** (window ctor + base ctor): blend +0xB0 = **1**
  (`FUN_00420690(this,1)`; base default 0x80 = fixed plain alpha-over),
  opacity +0xB4 = 0, masterA +0xB8 = 0 (base `FUN_00420780(this,0)`;
  the window's vt+0x50 override `FUN_004207a0` writes +0xC0 scale instead,
  so +0xB8 stays zero), masterB +0xBC = **0x100** (`FUN_00420740`,
  cascades to +0x13C children), and the object is **drawable at once**
  (base ctor activation) — a fresh window renders immediately.
- **Effective opacity `FUN_00420810`** (0x100 scale): blend 1/0x20-0x24 →
  `eff = 0x100 − ((0x100−mA)·(0x100−op)·mB >> 16)`; blend 2/3/4/0xC0/0xC1 →
  `eff = ((0x100−mA)·mB·op) >> 16)`; default (incl. 0x80) → `eff = op`.
  With window defaults (mA=0, mB=0x100, blend 1): **eff = op**.
- **THE alpha convention (kernel `FUN_0040c3a0`)**: the factor is
  **transparency** — `α=0` → plain opaque copy (`FUN_0040bf20`),
  `0<α<0x100` → `out = src·(0x100−α) + dst·α` (leaf `FUN_0040c430`;
  32bpp leaf `FUN_0040ca80` wS = srcA×(0x100−α)), `α=0x100` → nothing
  drawn. So **stored opacity 0 = OPAQUE/visible, 0x100 = invisible**.
  Alias modes 0x21..0x27 pre-invert in the dispatcher (`FUN_0040b6b0`);
  mode 0x80/0x00 pass literal α=0 to `FUN_0040bd20` (factor ignored,
  always opaque). See Blit_Transfer_Modes.md §3/§4.
- **Window Draw `FUN_0042ff80`** (vt+0x18): guard `DAT_0052cd3c≠0`; surface
  at +0x154..+0x164; `blitAlpha = 0x100 − ((0x100−eff)·(0x100−DAT_0052cd38)
  >> 8)`; `FUN_0040b6b0(dst, surf, blend(+0xB0 via FUN_004206a0),
  blitAlpha, 1)`.
- **Config-open fade** (vendor_draw.log, title_click_btn6_snaps): the old
  title window's +0xB4 ramps 3→256 over 15 frames (16.672–16.828 s) — a
  fade-OUT to invisible. Writer: controller 0x173C8EA0 written by caller
  **0x00837465** (CProcDspMsg scalar-setter family, ~`FUN_00438740`),
  cascading `FUN_004206d0` → parent → window 0x1754BC18. Exact easing
  unresolved (deferred — no snap inside the 0.16 s window).
- **Port fix (src/renderer.c, build 1581)**: screen creation defaults now
  vendor-exact (`visible=1`, `blend=1`; opacity/masters were already
  correct), and a new `Renderer_VendorSdlAlpha(blend, eff)` converts the
  effective factor to an SDL source alpha per family (0x00/0x80 → opaque;
  1/0x20/0x22-0x24/0x26/0x27 → 0x100−eff; others → eff), applied at all
  four draw sites (sprite texture + surface, screen texture + surface).
  The stale gates/special cases (op-0 skip, backing-assigned opIn=256,
  master-occlusion `opacity<=0` conjuncts) were removed. The port
  previously applied `eff` directly as SDL alpha — inverted at the draw
  boundary; sprites at op 256 rendered port-opaque while the vendor drew
  them invisible, and windows at op 0 rendered port-invisible while the
  vendor drew them opaque (the config black screen).

### 13a. Follow-up fixes (build 1594): Uint8 saturation, Grp0.0x53/0x56/0x58

The alpha conversion alone still left the config screen black — four more
defects stacked on top:

1. **Uint8 saturation**: `Renderer_VendorSdlAlpha` legitimately returns
   0x100 (= fully opaque) for every settled op-0 sprite/window, but the two
   sprite draw sites cast it `(Uint8)vAlpha` → 256 truncated to **0** =
   fully transparent. Every settled sprite was invisible while the debug
   log printed `vA=256 opaque`. Fix: clamp `vAlpha > 255 ? 255 : vAlpha`
   at both sprite sites (the screen sites already did).
2. **Grp0.0x53 SetSpriteRect is NOT geometry** (port `Opcode_Grp0_Unknown_83`
   → `Renderer_SetSpriteRect`): vendor chain subtable 0x004FC0B4 →
   `FUN_00487760` → `FUN_00446130` builds `{x, y, x+w−1, y+h−1}`, then
   **`FUN_0042f230`** translates the rect into world space (sprite
   position vt+0x24 + rect, modes 0/1/3) and `FUN_0042dcd0` registers it
   via vt+0x1C + **`FUN_0044a310(DAT_0052cd0c, state, worldRect)`** — a
   repaint/damage-region hint for the presenter. Object bounds never
   change: vendor D-rows keep sprite 0x80000016 at (0,0,1280,960) across
   every 0x53 (the script feeds it hit-probe rects like (909,161,10,10)).
   The old port reading (dst x/y/w/h) shrank the config art layer to a
   10×10 patch. Port: `Renderer_SetSpriteRect` no longer touches geometry;
   sizing comes from the bound bitmap (fallback `sp->width > 0 ? … : bmpW`).
3. **Grp0.0x56 stores the blend** (`FUN_0042bec0`: `FUN_00420690(this,
   blendMode)` writes +0xB0). The port never stored sprite blend, leaving
   the 0x80 default (opacity ignored). Port: `Renderer_SetSpriteBlend`
   called from 0x56; sprites now honor the blend-1 fade ramps.
4. **Grp0.0x58 SetSpriteTransformCross** (`FUN_0042bf10` → **`FUN_0042c410`**):
   requires both bitmaps alive with equal dims, then arms cross mode
   (+0x144 = 1), +0x160 = bmp1, +0x164 = bmp2, +0x250 = cross position
   (the 4th pop), +0x254 = blend operand, sizes the sprite via vt+0x74,
   and the outer core then forces blend = 1 (`FUN_00420690(this,1)`),
   opacity vt+0x48, priority vt+0x54. Draw: sprite slot-6 update
   `FUN_0042ab40` → mode-1 worker 0x0042aef9 → **`FUN_0040ce20`** →
   **`FUN_0040ce70`** cross-dissolve kernel: per-pixel lerp of the
   alpha-premultiplied sources by `+0x250/0x100`, both weights scaled by
   `(0x100−eff)>>8`, composited over dst. At cross position 0x100 and
   eff 0 the kernel reduces to **a plain opaque blit of bmp2**; at 0 it is
   a plain blit of bmp1. Port: `Renderer_SetSpriteCross` +
   `Renderer_CrossBlend` (mid positions: straight-alpha lerp; endpoints
   exact — mid values never occur in this trace, cross stays 256).
   Note: a later plain 0x56/0x57 rebind clears cross mode (port: cross
   fields reset in `Renderer_SetSpriteBitmap`).

**Verification** (trace `title_click_btn6_snaps`, replay 127,395,499
entries consumed, fatal 0): snaps 3–5 (config screen) went from pure black
(mean 0.00) to **mean|d| 6.38 vs vendor, 9.4 % of pixels over tol 8**
(residual: knob/slider block x 920–1140 y 200–300, bottom strip y 660–720,
top band). snap_002 (settled title) mean|d| 0.33 / 0.73 % over. snap_001
stays divergent (99.99 %): vendor is mid fade at click time, port already
settled — the engine-side fade easing (writer 0x00837465, §13 above)
remains unimplemented. Regression `title_hover_v5`: 7/7 snaps
pixel-identical. Full suite: 2920 checks, 0 failed (12 render tests
re-pinned to the vendor alpha convention and the 0x53 no-geometry rule).

### 13b. Follow-up fixes (build 1600): Grp0.0x19 fallback, FillBitmap channels

1. **Grp0.0x19 TwoSurfaceBlit fallback** (`FUN_00402cb0` → `FUN_0040d1d0` →
   `FUN_0040d4a0`): every title-config call carries src2 = slot −1, so the
   vendor takes the single-surface fallback where the RAW opacity scales the
   source (0 = identity, 0x100 = copy — inverse of the 0x1D op convention).
   The port's blend-0 fold had blitted src1 at full strength: the slider
   panel showed the gray mask (0x13AD) instead of the cyan art (0x13AC), and
   the 247 gradient strips (op ramp 2…0xFD) rendered fully opaque. Fixed via
   `Renderer_BlitBitmapSrcMix`; the resolvable-src2 masked kernel
   (`FUN_004188e0`, LUT `DAT_0052b4b0`) is implemented as
   `Renderer_BlitBitmapMasked` but trace-uncovered. Details:
   `Sys0_Grp0.md` §Grp0 0x19, `Blit_Transfer_Modes.md` §3a/§3b.
2. **Grp0.0x13 FillBitmap channel order** (`FUN_0040b430`): the raw u32 is
   AARRGGBB (vendor pixels BGRA); the port wrote it little-endian into RGBA
   storage, swapping red/blue on non-gray fills (hover-tint knobs
   0xFFFEFB8F → cyan instead of yellow). Fixed in `Renderer_FillBitmap`;
   `Grp2.0x17 BmpGetPixel` repacks back to AARRGGBB.

**Verification** (replay fatal 0, 127,395,499 entries): snaps 3–5 now
mean|d| 4.41–4.52, **6.2–6.3 % over tol 8** (was 9.4 %); right slider band
64.7 % → 7.7 %, knob band 22 % → 3.1 %. Status of the residuals named here
at the time: the caption band and the 66×72 warm block at x1114-1179
y247-319 CLOSED by the manager-item landing (Input_Event_Model.md §16 —
slider sub-panel art, items 0x13C0/0x13C5); the vendor mechanism that
paints them into the window surface before the `AssignBitmapToWindow`
snapshot is the 3-layer composite `FUN_00431900`, now decoded
(Input_Event_Model.md §16b — text α-table blend + dual-pass child
punch-through, switched per window by Grp0.0x87). Still open: the two
4-px marks at x≈540/690 y48-58, and the port's plain blit where the
vendor composites. snap_002 unchanged 0.33 / 0.73 %. Suite all-green.

## 14. Grp0.0x29 spawn contract refined + sprite-scroll animation (2026-10-09)

btn2_adv message scene (sprite 4 = bg31DAY_ex 2x, sprite 5 = bg31day):

- **Duration = pop5** (ms). `FUN_004375d0(this, count, frames, p3..p9)` maps
  p7 = factory param from **pop5** into `FUN_00436ee0` p7 → `+0x30`
  duration, compared against the `FUN_004a4fc0` ms clock; pop3 is the
  reverse/ping-pong window. Ground truth: sprite-5 spawn
  `pops=[1808 0 0 250 1000 256 0 256 4 addr 1 0x80000005]` faded its
  opacity 0→253 **linear over exactly 1000 ms** (38 D-row samples, best-fit
  SSE 165, all curved models >16k). Port had used pop3 as the timeline —
  pop3=0 spawns finished instantly with no animation (`transition finished
  (0 ms)`).
- **Curve pop is inert on the stepper**: the ApplyMotionFrame easing
  callsite passes the curve index in volatile EDX which the preceding
  `__alldiv` clobbers → `FUN_0041f5d0` takes the LINEAR leaf (§5a note;
  empirically confirmed by the linear fade with pop9=4).
- **SOLVED (2026-10-10): the position track DOES reach the quad — via the
  keyframe-eased pan.** The 2026-10-09 reading ("commits land in
  unconsumed fields") was wrong: sprite 4's rect pans because the 0x29
  track itself drives +0x34, not a mode-2 velocity scroll (the 0x42/
  0x80-0x8F SetParam arm sequence only clears/seeds the affine fields).
  Measured law over 72 D-row step points (RMS 0.285 px, max 0.94):
    rect(u) = viewCenter + round((density·sq(u) − en) / 65536)
    sq(u)   = e0 + (en − e0)·sin(u·π/2)      [curve pop9 = 2 → FUN_0041f5d0
                                              jump-table case, sine]
    density = bitmapWidth / userPairA = 2    [CompressedBG pair = (w/2,h/2)]
    u       = (t − t_spawn) / pop5
  For S4 (E = (−25,150) Q16): track(0) = 2·(−25) − 150 = −200 px → rect
  440.36 = the vendor's frozen bind-time value; amplitude 2·175 = 350 px
  (NOT 525 — the old linear fit mis-extrapolated the end). Constant
  frames collapse: e0 = en → track = (d−1)·e0 = −640 for S5's
  (−640,−360) → rect (0,0), the frozen fade — same law, no special case.
  NOTE: this CONTRADICTS the "curve pop is inert" finding above for the
  POSITION track (sprite-5's linear ALPHA fade stands — alpha stays
  linear; the curve feeds the keyframe interpolant, not the vt+0x48
  alpha commit).
- **View center** = the REAL presentation rect (FUN_00449e70 on
  DAT_0052cd0c; D-rows pin +0x38 = 360 = 720/2): the port uses the SDL
  window size. displayWidths[currentDisplayMode] drifts with Sys0/Sys1
  mode ops (btn2_adv ran mode ≠ 6 → center (320,240) → ×2/3 error).
- **Painted dst = rect − anchor** (0x5C p7/p8; S4 anchor (990,570)) —
  see Renderer_Present_Chain.md §11.
- **RESOLVED (2026-10-11, decompile-verified): there is no density multiply
  and no −en re-base — the fitted law was an artifact of the track shape.**
  Chain, with real field/ABI readings:
  - Applier `FUN_00437700` (per frame): eased fraction
    `w = FUN_0041f5d0(anim+0x54 curve table, (t·0x1000000)/pop5)` — the curve
    IS applied here (EDX carries the table; the "curve inert" EDX-clobber note
    above applies only to the ApplyMotionFrame callsite) — then
    `FUN_0044b4e0(anim object, w, out[3])`, then sprite vtable slots
    +0x0c `FUN_0041fec0`, +0x1c `FUN_00420110`, **+0x3c `FUN_0042d2d0(x, y,
    z)`** (writes the +0x54 family via `FUN_00420410`, then mode-5 rebuild
    `FUN_0042e990` → commit `FUN_0042eaf0`), +0x48 `FUN_0042d410(z)`,
    +0x50 `FUN_0042d500(1, alpha)`. The evaluator output goes to the commit
    RAW — no scaling anywhere in the applier.
  - `FUN_0042eaf0` (+0x294≠0 branch): `+0x34/+0x38 = viewCenter +
    q16((+0x54fam + +0x64fam + +0x74fam) · R)`, where
    `R = FUN_0041fa80(composed.z, (+0x28c·+0x288)>>16)` (y uses
    `+0x290·+0x288`). `FUN_0041fa80` is a Z-PARALLAX factor, regcall
    (ECX=out, EDX=num=z, stack=den): z==0 ∨ den==0 → 0x10000 (exactly 1.0);
    z>0 → `den/(den + z/2^16)`; z<0 → `1 + |z|/(2^16·den)`. Keyframe arrays
    are [0]=x, [1]=y, [2]=alpha-track; both btn2_adv sprites carry z ≡ 0, so
    R ≡ 1.0 and the ratio never produced the pan's "2.0". Correction to the
    superseded reading below: the ratio args are `+0x28c/+0x290` (NOT
    `+0x29c`), and ca00 seeds `+0x258 = p5<<16`, `+0x25c = p6<<16`,
    `+0x260 = p7`, while `+0x29c/+0x2a0/+0x2a4/+0x2b4/+0x2b8` are
    `FUN_0042e6f0` outputs (not direct pop stores).
  - `+0x28c/+0x290` (the ratio denominators): sprite ctor `FUN_0042a910`
    seeds both to 0x10000 via `FUN_0042d3c0`; `SetParam 0x28`
    (`FUN_0042d640` case 0x28 → `FUN_0042d3c0`, range gate 0x1000..0x100000)
    rewrites both. `+0x288` = 0x5C ca00 param_8 (zeroed when
    `FUN_00421010(this) != 0`). ca00 additionally stores the same ratio with
    den = raw `+0x288` into `+0x274/+0x278`.
- **Frame format**: 0x10-byte quads {a,b,c,d}; only {a,b,c} consumed
  (stride 4 dwords, `FUN_004375d0`). Values 16.16 (sprite-4 frames
  `(-25,0,0),(150,0,0)`; sprite-5 `(-640,-360,0)` = −canvas/2); the
  scripted keys land in arrays [x][y][z] = [a][b][c] behind the snapshot.
- **Interpolator fully decoded (2026-10-11)**: `FUN_0044b4e0` weight =
  `(w − base)/span` (base `anim+0x2628`, span `anim+0x262c`); N = entry count
  of the three component dword arrays at `anim+8/+0x14/+0x20`. u past
  base+span → last entry (clamp); N==1 → entry[0] constant; N==2 → plain
  per-component lerp (NOT through the ease — the ease is already inside `w`);
  N>2 → `FUN_0044b650`: lazy `FUN_0044aed0` build = NATURAL CUBIC SPLINE
  (second-difference×3 setup, tridiagonal Thomas sweep with 4-diagonal,
  natural end conditions), converted to per-segment cubic Bézier controls
  (C1 = Δ/3, C2 = tangent − C1), evaluated by `FUN_0044b130` →
  `FUN_004e9950` at the fraction. Sprite-4's track is
  [snapshot −200, −25, 150] — three collinear, equally spaced points (Δ =
  175) → all second derivatives 0 → the spline degenerates to the exact line
  `snap + 350·w`. The fitted "density 2 = width/userPairA" and "−en re-base"
  were artifacts of that line: slope = 2(en−e0), intercept = the snapshot
  (which for this scene's staging equals 2e0 − en = −200). userPairA is in
  nothing of the position chain. Track E[0] = the vt+0x40 16.16 position
  snapshot.
- **Port** (`src/transition.c`): pop5 timeline (fallback pop3), stride-4
  frame copy, kind-1 records animate alpha (linear) + the anchor-window
  pan (this section). Position pan = snapshot-prepend + the decoded
  interpolator: [snapshot] + scripted keys, weight = curve-eased
  (t·2^24/pop5) through `FUN_0041f5d0`, then 1-entry const / 2-entry lerp /
  N-entry natural cubic spline (degenerates to a line for collinear keys).
  Do NOT model a density/userPairA term — none exists in the vendor chain;
  `Renderer_CopyBitmap` preserving userPairA/B stays correct for the
  Grp2 0x12 pair semantics, but it carries no pan density.
