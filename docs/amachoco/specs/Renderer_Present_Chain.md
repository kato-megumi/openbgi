# Renderer Present Chain & Main Frame Loop

Static Ghidra decompile of `amachoco.exe`. Decodes the request→present pipeline:
`Grp0.0x00` (request-render) → dirty flag → present tick → device present → render body,
plus the **main frame loop** that drives it (`FUN_00497540`).

Companion docs: `bgi_reverse_engineering.md` (Grp0 overview), `Transition_Engine.md`
(per-frame transition apply), `Input_Event_Model.md` (registry pump called from this loop).

## 1. Request-render chain (Grp0.0x00)

`Grp0[0x00] = FUN_00484bb0` (subtable 0x004FBF68 slot 0):

```
flag = PopStack()
flag != 0 → FUN_0046be20() → FUN_0046bdd0(1)   # sync request
flag == 0 → FUN_0046be30() → FUN_0046bdd0(0)   # async request
opcode returns 0 (no push)
```

Setter `FUN_0046bdd0(mode)` (critical-section guarded via `FUN_0046f200/0x0046f220(2)`):

- dirty already set → `DAT_00525c1c |= mode` (modes merge);
- else `DAT_0053c924 = 1` (dirty), `DAT_00525c1c = mode`.

Mode semantics (from present-tick branch): `mode == 0` → **queued/message present**
(`FUN_0046bb60`, carries a dirty-rect array); `mode != 0` → **immediate present**
(`FUN_0046bb00`). `[INFERENCE]` sync flag = draw this frame without the message round-trip.

## 2. Present tick `FUN_0046bc10` (called from main loop each frame)

```
if FUN_0049a280() != 0:                    # exclusive/lockout state
    FUN_00469640() && FUN_00499ea0(); return -1
needRestore = FUN_0046bb50()
skip = dirty==0 && !needRestore            # → tail
if dirty: require FUN_0046bd60() && FUN_0046bd80()  (device ready) else → tail
now = FUN_004a4fc0()                       # timeGetTime
if (!dirty || now < DAT_0053c90c):         # not due yet
    if needRestore: FUN_0046bac0(1,0,0,0)  # full redraw (count=1, no rects)
else:
    DAT_00525c1c == 0 → FUN_0046bb60()  (message/queued present)
    else             → FUN_0046bb00()  (simple present)
    DAT_0053c920++                        # frame counter
    DAT_0053c924 = 0                       # clear dirty
    if DAT_00525c24 != 0:                  # frame-limit interval (ms)
        DAT_0053c90c += ((now - DAT_0053c90c)/DAT_00525c24 + 1) * DAT_00525c24   # next due tick
tail:
if FUN_004694e0() == -0x7fffffff:          # device-lost marker
    if device ready (FUN_0046bd60 && FUN_0046bd80):
        DAT_0053c928 = GetTickCount() + 1 + 3000 / FUN_00468400()   # recovery deadline
return result (-1 when nothing presented)
```

`DAT_0053c928` = watchdog deadline (3000 ms / rate) `[INFERENCE: reset-detection timeout]`.

## 3. Present variants

- `FUN_0046bb60()` (mode 0): `FUN_0044a160(&count, buf[4096])` under
  `FUN_00401970/0x004019b0` lock — fetch a queued present message
  (count + rect array). `count == 0` → device-check path (`FUN_0046bb50()`,
  then `FUN_0046bac0(1,0,0,0)`); `count == -1` → nothing; else
  `FUN_0046bac0(count, buf, 0, 0)` — **partial-dirty-rect present**.
- `FUN_0046bb00()` (mode ≠ 0): `FUN_0044a120()` then `FUN_0046bac0(1,0,0,0)` —
  simple full present.

## 4. Core present `FUN_0046bac0(count, rectArray, p3, p4)`

```
FUN_00469660(count, rectArray, p3, p4)   # render frame body (§5)
FUN_00469e80(&result)                    # device present
FUN_0046ba70()                           # post-present
FUN_004350c0()
return result
```

## 5. Render body `FUN_00469660`

### 5.0 Device layer = Direct3D 9 (resolved 2026-09-21)

Init `FUN_004692c0(param_1)`:
- `DAT_0053c7e0 = Direct3DCreate9(0x20)`; fail → error 1. Cleanup `FUN_00469220`
  releases the whole object set (`DAT_0053c7e8/7fc/c2dc/c844/7f0/7ec`, each via
  vt+8 = `Release`).
- `param_1` selects windowed/fullscreen (`DAT_0053c828 = (param_1 == 0)`).
  Presentation-params block at `DAT_0053c808`: backbuffer fmt/w/h from config
  (`DAT_0053c2e4/2e8/2ec/2f0`, zeroed when windowed), `SwapEffect =
  windowed*2 + 1` (windowed→3 COPY, fullscreen→1 DISCARD), `hDeviceWindow =
  DAT_0053ec84` (main hWnd), field +0x28 = 0x50.
- **`DAT_0053c7ec` is the raw `IDirect3DDevice9*`** from `IDirect3D9::CreateDevice`
  (vt+0x40): first try `D3DDEVTYPE_HAL` + behavior `0x44` (hardware vertex
  processing | multithreaded), on failure retry with `0x24` (software vertex
  processing | multithreaded); both fail → error 3.
- Then `FUN_00468e00(0)`/`FUN_00468fc0` resource creation, initial render states
  via vt+0xE4 (`SetRenderState`): RS 0x16=1, RS 7=0, RS 0x89=0, RS 0x1B=1
  (AlphaBlendEnable), `FUN_00468cc0`; vsync query `FUN_00469fb0`; fullscreen +
  no-something → vt+0x50 (`SetDialogBoxMode(1)`).

Hence every "vtable slot" in the render body is a **D3D9 method**:

| slot | method | render-body use |
|------|--------|-----------------|
| +0xA4 | `BeginScene` | scene gate (returns HRESULT) |
| +0xA8 | `EndScene` | scene end |
| +0xAC | `Clear` | (previously mislabeled begin-gate) |
| +0xE4 | `SetRenderState` | RS 0xAB=1 (BlendOp=ADD), 0x14=6 (SrcBlend=InvSrcAlpha), 0x13=5 (DestBlend=SrcAlpha) |
| +0x10C | `SetTextureStageState` | stage0: ColorArg1=Texture, ColorArg2=Diffuse, AlphaOp=Disable, AlphaArg1/2=Diffuse, … |
| +0x104 | `SetTexture(0, DAT_0053c7fc)` | bind stage-0 texture |
| +0x5C | `CreateTexture` | `FUN_00468e00`: `(dev, w, h, 1, 0x200, 0x16, 0, &DAT_0053c2dc, 0)` — X8R8G8B8 (0x16) **dynamic** texture (usage 0x200 = D3DUSAGE_DYNAMIC, DEFAULT pool) → `DAT_0053c2dc`. Runtime-verified 2026-09-29: LockRect on it returns a fresh write-only buffer (dumps all zero), GetRenderTargetData stays INVALIDCALL — it is NOT a render target |
| +0x114 | `DrawPrimitive` ×2 | quad draws |

### 5.0a Shader object `DAT_0053c7f4` = compiled HLSL effect (resolved 2026-09-21)

Built by `FUN_0046a330` (from selector `FUN_0046a460(mode)`: mode 0 → free
`FUN_0046a310` + `DAT_0053c748 = 0` (fixed-function); mode 1 → compile, on success
`DAT_0053c748 = 1`):
- Gates: pixel-shader caps version from `FUN_0046a4a0()` must exceed 0xFFFF02FF
  (i.e. ≥ ps_3_0-class, D3DPS_VERSION 2.x rejected) and bool cap `FUN_0046a4b0()`;
  else returns 0xF.
- Source = **embedded Win32 resource**: `FindResourceA(hInst, MAKEINTRESOURCE(0x81),
  "SHADER")` → `LoadResource/LockResource/SizeofResource`.
- If `FUN_0049dbf0(buf)` sniffs it as compressed (0), it is run through the
  **archive sniff/extract core `FUN_0046fe20`** (same §Archive §4 pipeline:
  DSC/CompressedBG codecs) into a 0x10000 scratch; else decoded via
  `FUN_0049dba0` (plain text form).
- Compiled through `DAT_0053c764(DAT_0053c7ec, src, data, 0, 0, 2, 0, &shader,
  &consts)` — `DAT_0053c764` is **resolved at startup as
  `GetProcAddress(LoadLibraryA("d3dx9_43.dll"), "D3DXCreateEffect")`**
  (`FUN_00469fc0`, module handle in `DAT_0053c75c`), i.e. the shader object is
  a genuine **`ID3DXEffect*`**; the constant-table out-param is discarded.
  Handle → `DAT_0053c7f4`.
- Consumer `FUN_00469660` uses it as an **ID3DXEffect**: vt+0xE8 (Begin?),
  vt+0xD0 (BeginPass/technique select), vt+0x80 = **SetVector-by-name**
  (`"g_f2SizeOfSourceTexture01"` = src texture size, `"g_f2AvailableAreaOfSourceTexture01"`
  = valid sub-rect, 2 floats), vt+0xFC = CommitChanges, vt+0x100 = pass 0 apply,
  vt+0x108 = EndPass, vt+0x10C = End. The named uniforms confirm the effect
  samples a *sub-rectangle* of the scene texture — matches the partial-present
  dirty-rect scheme.


### 5.0b D3D9 startup + adapter validation `FUN_00469fc0` (resolved 2026-09-21)

Retry loop (fatal → spaced-caps strings via `FUN_004a4230` → `FUN_0046edb0`;
first failure shows MessageBox retry/cancel `FUN_00466530`, IDRETRY=6 restarts
within a 2 s window):
- `DAT_0053c7e0 = Direct3DCreate9(0x20)`; NULL → `"DIRECT3DINITIALIZINGFAILED"`.
- `IDirect3D9.vt+0x20` = `GetAdapterDisplayMode(0, &DAT_0053c2e4)` (desktop
  resolution into config); fail → `"COULDNOTGETTHEDESKTOPRESOLUTION"`.
- `vt+0x14` = `GetAdapterIdentifier(0, 0, &0x44C block at DAT_0053c2f8)`;
  fail → block zeroed (non-fatal).
- `vt+0x38` = caps query into a stack block; requires bit `0x20000000` set
  (`uStack_134`) else `"DISPLAYADAPTORDOESNOTSUPPORTREQUISITEFUNCTION"`;
  `DAT_0053c840 = (uStack_138 >> 0x11) & 1` (bool from bit 17 of a caps dword).
- `vt+0x24` ×2 = `CheckDeviceFormat(0, 1, 0x16, 0x16, 1/0)` — X8R8G8B8
  (0x16) adapter/backbuffer checks → `"…PIXELFORMAT"`.
- `vt+0x28` = `CheckDeviceMultiSampleType(0, 1, 0x16, 0x200, 3, 0x16)` —
  multisample 3 on the 0x200-usage X8R8G8B8 target → `"…SURFACEFORMAT"`.
- **`DAT_0053c75c = LoadLibraryA("d3dx9_43.dll")`,
  `DAT_0053c764 = GetProcAddress(…, "D3DXCreateEffect")`** (non-fatal if
  missing — shader path just stays disabled).
- Then `FUN_0046b0f0(2, 1, 0)` = display-mode/device creation entry.
- `DAT_0053c760` **RESOLVED 2026-09-22** = staging-texture format selector.
  Sole reader `FUN_00468e00` (the staging CreateTexture): 
  `fmt = 0x16 + (DAT_0053c760 != 0 ? 0 : -1)` → **D3DFMT_X8R8G8B8 (22) when set,
  D3DFMT_A8R8G8B8 (21) when clear**, then
  `CreateTexture(w, h, levels=1, usage=0, fmt, D3DPOOL_SYSTEMMEM=2,
  &DAT_0053c7e8, NULL)` at `0x00468e55..0x00468e6b`. **No writer exists**
  (verified 2026-09-22: byte-exact sweep `60 c7 53 00` finds a single
  reference — the getter's own read at `0x004683f1`; all 192 `c7 53 00`
  cluster references accounted for: accessor/adapter-enum helpers
  (`FUN_00468420/80/d0`), the quad rebuild `FUN_00468fc0` (writes
  `c768..c7d8`), the timing probe `FUN_0047a430` (writes `c7d8`); `.data`
  boots 0). Effective behavior: **staging texture is always
  D3DFMT_A8R8G8B8 (21)**. The earlier "display-mode negotiation mirrors
  adapter alpha" hypothesis is retracted — no supporting evidence.

Other device objects: `DAT_0053c7e8` = **IDirect3DTexture9*, SYSTEMMEM composed
canvas** (see §5.1 identity resolution — its vt+0x54 IS a real D3D slot,
AddDirtyRect), `DAT_0053c7f0` screen quad (7 verts × 4 floats copied from
`DAT_0053c768`), `DAT_0053c7f4` shader interface (**ID3DXEffect***, §5.0a),
`DAT_0053c2dc` dynamic upload texture (§5.0 slot table), `DAT_0053c800` overlay.

### 5.0c Canvas persistence + D-line painter taxonomy (2026-10-05)

The composed SYSTEMMEM canvas `DAT_0053c7e8` is **persistent**: the render body
never clears it — dirty rects (§5.1) only mark regions for re-upload, and the
object funnel repaints inside them. The snooper's draw_log shows the
consequence: a **base painter object with handle 0** (CDspObj ctor default,
`FUN_00420f50(this, 0)` at `0x0041f4a7`), rect (0,0,1280,720), priority 0,
blend 1, drew 36,393 of the title_click_btn1 capture's D-rows (two runtime
dispatch tables, `0x00EEC4BC` ×33,680 opaque + `0x00EEC6EC` ×2,712 early-boot)
— i.e. the retained image keeps being re-presented as the bottom layer even
after the full-screen VM objects (sprite 0x80000002, window 0xB0000000)
retract to offscreen/strip rects.

Full-screen painter families in vendor D-rows (title_click_btn1, 20 s):

| family | rows | identity |
|--------|------|----------|
| handle `0x00000000`, vt `0x00EEC4BC` | 33,680 | base painter, opacity 0 opaque, blend 1, prio 0; opacity ladder 256→25 (×206/step) during the post-click fade |
| handle `0x00000000`, vt `0x00EEC6EC` | 2,712 | early-boot painter (objPtr `0x008BF330`, bmpId field = heap ptr) |
| handle `0x90000000\|slot` | 11,666 | **CDspObjFilter** (see below), blend 0xC0, prio 3328 (above the 1839–1950 S/W band), opacity ladder 256→135 |
| sprite `0x80000002` / window `0xB0000000` | 5,772 | full-screen only until they retract (matched by the port) |

**Filter objects** = `CDspObjFilter` (ctor `FUN_00425c00`: base
`FUN_0041f2c0(this, 7, serial, 1)`, then effect mode `FUN_00420690(this,
0xC0)`; up to 8 slots at sceneMgr `DAT_0053e968+0x864`, count +0x884, serial
+0x888; handles `0x90000000|slot` via `slot - 0x70000000`). Created by Grp0
opcode **0x60** (subtable slot `0x004fc0e8` → `FUN_004888b0` → thunk
`0x0046c5f0` → `FUN_004461e0`), destroyed by 0x61, source-bound by 0x0A
(`FUN_00436b10`). **Fade pipeline (decoded 2026-10-05, implemented)**:
the paint is CDspObjFilter slot 6 `FUN_00425d00(this, dst, clip)` — gate
`+0x144==0`, filter id `+0x148` case 0 → `FUN_00411a60(dst, dst, +0x14C,
effAlpha)`; unbound source (`+0x14C==0`) → `FUN_0040e9b0` → fmt-1 leaf
`FUN_0040ea40` = `out = dst·(0x100−α)>>8` (mode 0x05/0xC0 scalar
inverse-α), `α ≥ 0x100` → `FUN_0040b1c0` SSE zero-fill. The animation
driver is Grp0 **0x20** (`FUN_00485d70` → `FUN_0049c6b0`): builds a
`CProcCtrlDspObj` (ctor `FUN_00436d20`, vt `0x0050d00c`; the adjacent SJIS
string「フィルタ処理中にハンドルが削除」proves the family) whose RunStep
`FUN_00437060`/slot-7 `FUN_004372b0` lerps the target's 16.16 value
(`vt+0x50` = `FUN_004257b0` → `FUN_004207a0` stores `obj+0xC0`) as
`base + Δ·min(elapsed,duration)/duration` on the `FUN_004a4fc0` ms clock,
then parks the calling thread until completion and pushes
`(steps·1000/duration, 0|1)`. All five traced 0x90/0x20 sites pop
`(0, 0, 0xFA, 0x1F4, target, 0x90000000)`: duration 500 ms, target 256
(fade-out) or 0 (fade-in); the measured ladders 0→256 (24 presents) and
256→5 (17 presents) and completion counters 0x32/0x22 (= steps·1000/500)
match. Port: `Grp0Filter_t` fade lerp (`Grp0_ArmFilterFade` from
`Opcode_Grp0_Unknown_32`, params[5]/[3]/[4] = handle/duration/target),
`Grp0_FilterPresentAlpha()` stepped on the **trace-clock**
(`VendorTrace[].time`, not wall time — replay pacing stretches wall time).
Slot value **survives create** (window-5 fade-in ramps 256→0 from a filter
created 547 ms after the fade-out's completion — a fresh-zero create would
make every fade-in a no-op).

**Canvas model v2 — the filter DOES write the canvas (2026-10-05, build 1751;
corrects the "never touches the canvas" claim above).** The 11,666 filter
D-rows ARE canvas paints (the snooper dumps `DAT_0053c7e8`, and the dumped
canvas tracks the fade), and the filter's opacity column equals the 0x20
lerp alpha frame-for-frame (256 at frame 1 → 0 by frame 303 → 254 → 10 →
254 → 5 across the five arms). Decisive snap evidence: canvas band y360–540
156 (mid fade-in start) → 38 = 216·0.19 mid-reveal → 216 = capture·1 at
fade end; boot snap_001 = pure 0 despite 240 white-logo frames presenting
(the fade-out laddered the canvas to zero and the teardown left it black).

Port compose order in `Renderer_DrawScreen` (GPU path) now mirrors the
vendor priority order, all into the persistent `canvasTex`:

1. base painter: primary bitmap (0x80 fallback / `primaryBitmapSlot`)
   full-screen opaque — vendor handle-0 D rows, prio 0;
2. unified object pass (screens + sprites, priority ascending);
3. CDspObjFilter pass (prio 3328): fade-in (target 0) first **repaints the
   whole canvas from the latest Grp0.0x05 capture** — vendor
   `FUN_0044a000` → `FUN_00435f30` paints the capture into its transition
   objects at capture time — then every active filter multiplies
   `c = 255·(256−α)/256` (`SDL_BLENDMODE_MUL` fill; α≥256 → black
   `SDL_BLENDMODE_NONE` fill);
4. present = plain canvas copy (the old present-side Q multiply is gone —
   canvas+present double-darkening measured at snap_003 meanAbs 33.6 vs
   11.9 single-sided).

Supporting fixes the same day:

- **`Engine_FastForwardActive` sentinel inversion** (src/engine.c): the
  `UINT32_MAX` "disabled" sentinel made `t < limit` always true, so the
  replay gap-draw had never run — every prior replay compose was
  snap-forced. Now `limitUs != 0xFFFFFFFFu && traceTimeUs < limitUs`.
- **Frame-burst compose** (src/engine.c): inter-frame trace gaps >8 ms and
  <20 ms now draw once without sleeping, so parked 500 ms fades get ~20–40
  laddered composes like the vendor instead of one.
- **Private transition copy** `Renderer_t.transitionTex`: the script frees
  the Grp0.0x05 capture slot *before* the fade runs (measured:
  `bitmaps[0x0ED1]` NULL at fade #4 while `transitionSourceSlot` still
  pointed there, TS repaint dead). Capture now duplicates the pixels into
  an owned texture at capture time (vendor parity: the vendor's transition
  objects hold their own reference).
- **sceneFade overlay gated** on `!Grp0_AnyFilterActive()`: the invented
  1350 ms snapshot-0x82 crossfade painted the old scene over the new one
  during filter fades (snaps 4–6 meanAbs jumped to 191 with both active).
- `primaryBitmapSlot = -1` default restored in `Renderer_Init` (an edit had
  dropped it; garbage 0 made the 0x80 fallback dead and broke 8 render
  suite checks).

Evidence (title_click_btn1 replay, tolerance 8, build 1751; replay COMPLETE
fatal=0 adopt=13671 strict-diffs=0, TS rows 58, Q rows 159):

- snap_001 **0.00%**, snap_002 **0.73%** — unchanged.
- snap_003 11.89/16.22/17.28 meanAbs (>tol 78.87%) — the single-sided
  canvas multiply; remainder = α-phase quantization (present-quantized
  vendor steps) as before.
- snap_004–006 32.33/46.16/46.56 meanAbs (>tol 95.69%) — down from the
  191.7 double-layer regression and from 62/70/64 at build 1703. Port
  snap_004 IS the new scene (band-identity: nearest vendor snap is 004 at
  meanAbs 41.7; stale-title would be 72.3, mid-fade 183.1). Residual =
  structured per-pixel color offset (port +15 R/+34 G/+32 B; mean ratios
  1.11/1.21/1.15; R modal diff −8 at 46% of pixels) — the known
  Grp0.0x54/Grp2.0x90 color-class defects, not transition state.

**Two-manager base-painter split + retain-on-free (2026-10-06; census
corrected 2026-10-08).** The title teardown script issues **5,248
Grp0.0x12 frees** (2,161 unique slots, 11 contiguous runs, thread
scrmain, t=2.641–17.625 s; the runs include 0x0000–0x008F — **slot 0x0080
IS freed** at t≈10.77 s — plus 0x3FE, 0x57D–E, 0xEBD–E, 0xED0–2,
0x1800–0x1874, 0x18FC–E, 0x2000–0x23FF, 0x2900–0x295F, 0x2A00–0x2B00,
0x3100–0x32FF). An own-log replay census matches the vendor **exactly**
(5,248/5,248 frees, identical slot sequence, 0 tick mismatches) — the
earlier "~5,800 port vs 635 vendor, port-only divergence" claim was a
scan-window artifact (635 = one second's tail of the spread-out sweep;
the earlier window also missed the 10.77 s 0x80 free). The vendor base
painter keeps painting slot 0x80's content straight through (handle-0 vt
0x00EEC4BC D-rows continuous to t=30.11 s). Ghidra: the BackF draw (slot
33 `FUN_00422770`; slot 6 `FUN_00421500` is the class-id getter) reads
the bitmap through the **display manager** (`DAT_0052cd24` +
`FUN_00408c90`), a separate table from the game bitmap manager
(`DAT_0053e96c`) the 0x12 sweep clears — so the base repaint source
outlives the game-slot free (and on display-lookup failure the draw
returns 0 without painting). Port: `Renderer_RetainPrimary` deep-copies
the primary bitmap's pixels when Grp0.0x12 frees the slot;
`Renderer_PrimaryBitmap` = live slot first, retain fallback; base paint
gated on `!Grp0_AnyFilterActive()` while the BackF layer is disarmed
(vendor base-painter D-row gaps 11.516–12.344 s and 17.469–17.891 s
coincide with transition composes).
B rows 390 → 1,546 per replay.

**CDspObjBackF transition layer (2026-10-08) — A1 closed.** The
"unmodeled 0x82 transition window" is the vendor **CDspObjBackF**
background layer (vt `0x0050c4bc`, ctor `FUN_004223d0`; persistent object
at `sceneMgr DAT_0053e968+0x50`, created by mode-4 factory `FUN_00445430`;
doc Class_VTable_Slot_Map.md). It is BOTH the settled base painter
(main=0x80 plain opaque) and the transition holder. Draw = vtable slot 33
`FUN_00422770`: mask bitmap blitted opaque (mode 0x80) at −(+0x15c),
−(+0x160), then main bitmap at blend-1/eff-transparency at −(+0x14c),
−(+0x150); specials p6=0x7000 (black fill + mode 0xC0) / 0x7001 (white
fill + 0xC1) / 0x7FFF (plain opaque main). Transition recipe (Grp0 0x43,
9 pops reversed into `FUN_004449f0`; pops verbatim in
Transition_Engine.md): 0x09(0x480) arms the layer → capture current scene
into 0xED2 → create 0x82 → copy 0xED2→0x82 (old-scene hold) → create
0xED0 + 0x13 fill BLACK → 0x43#1 (main=0xED0) = **canvas blackout** →
capture black 0xED1 → create 0x80 → copy 0xED1→0x80 → 0x43#2 (main=0x82)
= old scene re-held over the black → 0x43#3 (main=0x80, mask=0x82,
flag=0x100) + 0x28 spawn = fade state → completion at +duration (0x5DC
ms) → 0x09(0) disarms (class swaps out, canvas persists) → later
0x43(main=0x80, 0x7FFF) re-settles. Port: `backFActive` +
`Renderer_ConfigBackF` replace the old sceneFade overlay AND the live
primary base paint (compose draws mask+main from the BackF config while
armed; disarmed = old live/retained primary path — visually identical at
settle, so suite scenarios that never arm keep their behavior). Fade
timing = the 0x28 root-handle proc (duration pop5), resolved on the
**trace clock during replay** (`Grp0_TransitionNowMs` — wall pacing
drifts completion PUSH rows one tick). Result: title_click_btn1 snaps =
99.13 (pre-existing boot-era defect, unchanged) / 0.73 / **0.00**
(meanAbs 1.9, was 33.6) / **2.47/2.47/2.47** (was 34/52/53); btn2_adv
and config traces unchanged from baseline (0.00/0.00 + the boot-era
99.13 class + 0.45 class); replay fatal=0 all three; suite 18/18.

**99.13 % class RESOLVED (2026-10-10):** the vendor snap_001 ground truth
was re-measured as PURE BLACK (mean RGB 0/0/0 after `--vendor-crop 0,0`),
not bright logo art. Mechanism: the T2 recipe's Grp0.0x05 capture
(0xED0/0xED1, ~9.75 s) is tag-filtered (§5.0d) to the prio-0 BackF base
only — black by construction — and the teardown snap at 12.032 s is the
snooper's FORCED fresh present (InvalidateRect+UpdateWindow → present
counter → canvas dump): base-only canvas = black. Port fix:
`Renderer_CaptureScreen(…, mode)` tag-mask render. btn1 compare after:
snap_001 0.00/0.00/0.00, snaps 2-6 0.43/1.88/2.11 (baseline 0.73/2.47/
2.47). The btn2_adv 003/004 + config 001 members of the class fall to the
same mechanism.

### 5.0d BackF alpha-over +0xB4 & the capture tag filter (2026-10-10)

**BackF effective opacity is `+0xB4` in the ALPHA-OVER convention**
(0 = opaque, 0x100 = invisible — same axis as windows/sprites):
- ctor `FUN_0041f2c0` → `FUN_004206b0(this, 0)` sets +0xB4 = 0 (OPAQUE).
  The old "arm resets to 256" model was wrong; the 256 fade starts seen
  in T2 recipes come from Grp0.0x43 pop-9 (config writer `FUN_00422520`
  → `FUN_004449f0` → vt+0x48 = `FUN_004206b0` writes p9 raw).
- effective alpha `FUN_00420810` = `0x100 − ((0x100−masterA)·(0x100−+0xB4)
  ·masterB)>>16` = +0xB4 at ctor defaults; the BackF draw `FUN_00422770`
  passes it to the mode-1 blit; D rows log it in the opacity column.
- root fades (CProcCtrlDspObj tick `FUN_004372b0`) lerp +0xB4 directly:
  vt+0x48 ← lerped opacity (disasm 0x00437454-0x0043747c), vt+0x50 ← the
  parallel 16.16 +0xC0 value — `+0xC0` is NOT the alpha source.
- Port: `Renderer_t.backFEffAlpha`, `Renderer_ConfigBackF` p9 write,
  `Renderer_SetBackFActive` arm resets 0, base paint uses
  `Renderer_VendorSdlAlpha(1, eff)` (BLENDMODE_NONE at 0x100, skip at 0).

**Grp0.0x05 capture tag filter** — `FUN_00435f30` draws only nodes with
`FUN_00420110(obj) <= mode<<16|0xffff`. Mode-0 tag (sort +0x28 = 0, the
ctor default) = `(min(kind +0x18, 7) + prio·8)·0x2000 + (+0x20 & 0x1fff)
+ +0x24`. With the traced mode 1136 (mask 0x0470FFFF) everything of
prio >= 0x471 is excluded: title sprites (1839-1940), windows (1872-1940),
the fade filter (3328, tag 0x0D000000) — only the prio-0 BackF base (tag
0) paints. Port approximation: tag = prio·0x10000 (low terms <= 0x1F000
only matter within 2 of the 0x470/0x471 boundary), implemented as
`Renderer_t.captureTagMask` gating the unified object pass, the software
fallback passes and the filter multiply. Grp0.0x04 (`FUN_00449f50`) keeps
the plain canvas-as-last-composed read (port passes mode = −1).

**Snooper snap semantics** — every vendor snap is a FORCED FRESH compose:
`InvalidateRect` + `UpdateWindow` (real WM_PAINT; bare PostMessage faults
the paint-path present) → wait present counter → main-thread WM_SNAP_DUMP
locks the canvas `DAT_0053C7E8` and writes the BMP. Vendor snaps are never
cached frames; port parity = compose at the snap input event.

### 5.1 Frame body pseudocode

```
if (**DAT_0053c7ec.vt+0xac)() < 0: return         # Clear gate (fails → skip frame)
if (rectArray == 0):
    FUN_00468580(); SetRect(0,0,w,h); (stage.vt+0x54)(&rect)  # full redraw
else for each of count rects ({x0,y0,x1,y1} stride 0x10):
    SetRect(...); (stage.vt+0x54)(&rect)          # mark dirty rect on the staging texture
(dev.vt+0x7c)(DAT_0053c7e8, DAT_0053c7fc)         # UpdateTexture: SYSTEMMEM staging → GPU scene texture
if (**vt+0xa4)() < 0: return                     # begin-scene gate
if DAT_0053c748 == 0:                            # FIXED-FUNCTION path
    (vt+0x114)(0,5,2); (vt+0x114)(0,6,2)         # SetSamplerState: MINFILTER/MIPFILTER = LINEAR
    (vt+0xe4)(0xab,1); (vt+0xe4)(0x14,6); (vt+0xe4)(0x13,5)  # SetRenderState: BLENDOP=ADD, DESTBLEND=INVSRCALPHA, SRCBLEND=SRCALPHA
    (vt+0x10c)(0,1,4); (0,2,2); (0,3,0); (0,4,2); (0,5,2); (0,6,0)  # SetTextureStageState: MODULATE × TEXTURE × DIFFUSE
    (vt+0x104)(0, DAT_0053c7fc)                  # SetTexture(0, scene GPU texture)
elif DAT_0053c748 == 1:                          # SHADER path
    (shader.vt+0xe8)(); (shader.vt+0xd0)(); FUN_00468580()
    FUN_004685a0(&sx, &sy)                       # source-size query (abs folded)
    (shader.vt+0x80)("g_f2SizeOfSourceTexture01", &sx)
    (shader.vt+0x80)("g_f2AvailableAreaOfSourceTexture01", &blk, 2)
    (shader.vt+0xfc)(&blk, 0); (shader.vt+0x100)(0)
(vt+0x164)(fvf)                                  # SetFVF (d3d9 idx: DP+8)
if (DAT_0053c7e4 || p3 || p4):                   # transform dirty
    FUN_00468b40(&m); FUN_00468580()
    scale = (w - x + 1) * p3 / (1.0 + abs(local_58))    # float math
    (quad.vt+0x2c)(0,0)
    copy 0x1c floats from DAT_0053c768 to local quad; offset verts by (+x, +sy)
    (quad.vt+0x30)()
    if (p3 || p4): DAT_0053c7e4 = 1
(vt+0x190)(0, DAT_0053c7f0, 0, 0x1C)              # SetStreamSource(0, quadVB, 0, 28B stride)
(vt+0x144)(5,0,2)                                 # DrawPrimitive(TRIANGLESTRIP, 0, 2)
if DAT_0053c748: (shader.vt+0x108)(); (shader.vt+0x10c)()
(vt+0xa8)()                                      # end-scene
if DAT_0053c800 != 0: (**DAT_0053c800.vt+0x18)() # overlay hook
```

Shader uniform names are literal strings in the binary: `g_f2SizeOfSourceTexture01`,
`g_f2AvailableAreaOfSourceTexture01`.

Staging-texture identity (resolved 2026-09-21, raw disasm `0x00468e40..0x00468e88`
and `0x004696b0..0x0046972e`): **`DAT_0053c7e8` is a plain
`IDirect3DTexture9*`** — created as the ppTexture out-param of the device
CreateTexture call `vt+0x5C(dev, w, h, 1, 0, fmt, pool=2, &DAT_0053c7e8, 0)`
(D3DPOOL_SYSTEMMEM = CPU-writable staging). Its "vt+0x54" (the per-dirty-rect
call after each `SetRect`) is the texture's **dirty-rect marking method**, and
device vt+0x7C is the **staging→GPU upload** taking both textures. So the
pipeline is: CPU bitmap → lock/dirty staging texture → upload → scene texture
`DAT_0053c7fc` bound by SetTexture(0, …) in both fixed-function and shader paths.

Runtime-verified 2026-09-29 (snooper build 1464, same-thread LockRect via the
window-subclass dump path — see `Input_Event_Model.md` §14): the canvas is
**2048x1024** while the client frame is 1280x720; the composed frame occupies
the canvas **top-left** (0,0)-(1279,719) and everything right of x=1280 or
below y=720 is black slack. GetLevelDesc (vt+0x44) + LockRect(Level 0,
D3DLOCK_READONLY 0x10) (vt+0x4C) returns real composed pixels — this is the
sanctioned vendor frame source for pixel comparison. Note
`D3DSURFACE_DESC` has NO size field (8 dwords) and LockRect takes 5 args
(this, Level, pLockedRect, pRect, Flags) — both DX8-relic traps.

### 5a. Dirty-rect queue (resolved 2026-09-21; direction corrected 2026-09-23)

- **Post side**: object mutations call `FUN_00435900` → `FUN_00435870` — which is
  the UNREGISTER half: an object whose `vt+0x10` state is nonzero is removed from
  the `mgr+0x14` subsystem structures (`FUN_004364b0` unlinks it from the
  `subsys+0x14` list); an inactive chain member is unlinked from the
  `subsys+0xC` anchor chain. `mgr+0x14` is the draw-subsystem object passed as
  `this` to the scene walk `FUN_00435f30` (see §5b), not a plain list.
- **Drain side**: `FUN_0044a160(&count, buf)` — lock mgr (`FUN_0044a080`),
  `FUN_004360d0(mgr+0x14, buf)` fills the rect array + returns count, unlock
  (`FUN_0044a0e0`); returns 1 when a message was fetched. Called only by present
  variant `FUN_0046bb60` (mode 0 = queued present) — the rects then drive the
  per-rect update loop in render body `FUN_00469660` above.
- Mode ≠ 0 (sync) presents bypass the queue entirely (`FUN_0046bac0(1,0,0,0)` =
  full redraw). `[INFERENCE] one redraw-request message can carry many rects; the
  4096-int buffer bounds 1024 rects.`

### 5b. Display-object compositing contract (CDspObj — resolved 2026-09-23)

All CDspObj-family display objects (sprite/window/group/back subclasses,
vtables `0x0050c210`+; `Class_VTable_Slot_Map.md` §11.3) share these fields
and rules (ctor `FUN_0041f2c0`):

| Field | Ctor default | Writer opcodes / methods |
|---|---|---|
| `+0x04` content flag, `+0x0C` hidden flag, `+0x14` active flag | 0 / 0 / 0 | activate `FUN_0041fd70(1)`; Grp1 0x19 `FUN_0044a4a0` sets `+0x0C` recursively |
| `+0x54/+0x58/+0x5C` position 16.16 (x,y,z) | 0,0,0 | `FUN_00420410` (vt+0x3C, slave-delta cascade) |
| `+0xB0` effect/blend mode | **0x80** | `FUN_00420690` (named prop 1, NO slave cascade); validated set {0-9, 0x20-0x27, 0x40, 0x41, 0x80, 0xC0, 0xC1, 0xF0, 0xFF} = `FUN_004a3b40` |
| `+0xB4` opacity 0..0x100 | 0 | `FUN_004206b0` (vt+0x48; **cascades to slaves** via their vt+0x48); transitions drive it through vt+0x48 too |
| `+0xB8` master fade | 0 | `FUN_004206f0` recursive; Grp0 0x34 (gate flag `+0x114&1`, set by default) |
| `+0xBC` master gain | 0x100 | `FUN_00420740` recursive; Grp0 0x39 |
| `+0xC0` uniform scale 16.16 | 0 | `FUN_004207a0` (vt+0x50); Grp0 0x35 (`value<<16`), selector 1 = raw (rotation) |
| priority (`FUN_00420950`, vt+0x54) | 0 | validated `< 0x10000` by `FUN_004a3ab0` |

**Drawability** — `FUN_0041fe90` (vt+2, exact):

```
drawable = (+0x14 != 0) && (+0x04 != 0) && (+0x0C == 0)
        && (+0xB8 < 0x100) && (+0xBC != 0)
```

Opacity 0 objects still DRAW (opacity is not a drawability input); the blit is
then an alpha-0 no-op. This matches the snooper draw logs showing opacity-0
scaffolding sprites.

**Effective opacity** — `FUN_00420810` (exact, all values 0x100-scale):

```
blend ∈ {1, 0x20..0x24}:  eff = 0x100 - (((0x100-+0xB8) * (0x100-+0xB4) * +0xBC) >> 16)
blend ∈ {2,3,4,0xC0,0xC1}: eff = ((0x100-+0xB8) * +0xBC * +0xB4) >> 16
default (incl. 0x80):      eff = +0xB4
```

The result feeds the blit as the global alpha; the pixel formula is the
`Blit_Transfer_Modes.md` mode worker for `+0xB0`.

**Draw order** — scene walk `FUN_00435f30(subsys, rect, param)` (single caller
`FUN_0044a000`, exposed to scripts as **Grp0.0x05** = composite the object
scene into a bitmap): locks, then per node of the `subsys+0xC` anchor chain
(insertion order): draws the anchor object, then `FUN_00436630` draws every
entry of the `subsys+0x20` priority-sorted list whose priority lies in
`[prio(anchor), prio(next anchor))` (ascending). Each node is first
**tag-filtered**: `FUN_00420110(obj) <= mode<<16|0xffff` (mode = the
Grp0.0x05 3rd pop; mode-0 tag = `(min(kind,7)+prio·8)<<13 + low terms`,
so with mode 1136 every prio >= 0x471 object — title sprites 1839+,
windows 1872+, fade filter 3328 — is EXCLUDED and only the prio-0 BackF
base paints; see §5.0d). Objects are drawn through
`FUN_00420020` (per-obj: vt+8 drawable gate — return 1 = skip, rect∩clip
test via `FUN_00409b60`, clip `FUN_00409be0`, `FUN_004212e0`, blit vt+0x18
with the effective opacity).
Sprite draw entry `FUN_0042ab40` (CDspObjSprite vt+0x18): skip when
`+0x158 != 0`; normalize blend (`FUN_004206a0` = read `+0xB0`); effective
opacity via `FUN_00420810`; dispatch on bitmap type `+0x144` (2/3/5) with
identity-scale fast paths checking `+0x2A4 == 0`, `+0x2B4/+0x2B8 == 0x10000`.

**Port mapping** (`src/renderer.c`, `src/renderer.h`):
- `blend`/`masterA`/`masterB` fields on Sprite_t/Screen_t/Group_t with ctor
  defaults 0x80/0/0x100; `Renderer_EffectiveOpacity` = FUN_00420810 exact;
  `Renderer_ObjectDrawable` = FUN_0041fe90 exact — gate suppresses PAINTING
  only; the draw log still records the object (vendor funnel `FUN_00420020`
  logs every entering object; trace fontdump2 shows 18k alpha-0 rows for
  masterA-killed sprites).
- Grp0 0x34 → `Renderer_SetObjectMasterA`, 0x39 → `Renderer_SetObjectMasterB`
  (deep cascade over `masterObject` links ≈ vendor slave chain; group handles
  forward to members). Grp0 0x32 → `Renderer_SetObjectOpacity` now also
  cascades (FUN_004206b0's recursive vt+0x48 walk, port `Renderer_OpacityCascade`
  2026-09-26); children may reference the master in either handle space
  (vendor 0xB windows vs port 0xC) and both match.
- **Approximations (documented, not binary-proven)**: (1) the port draws one
  globally priority-sorted list and does NOT reproduce the anchor-band
  structure — band membership depends on the `subsys+0xC` insert path, not yet
  decompiled; equal-priority tie-break (port: creationSeq, older on top) is
  unproven against the vendor list insert. (2) Port sprite draws map the
  validated mode onto SDL blend state: **0x02 additive and 0x03 subtractive
  now render as custom SDL blend ops** (`(SRC_ALPHA, ONE, ADD)` /
  `(SRC_ALPHA, ONE, REV_SUB)`, `Renderer_SpriteSdlBlend` 2026-09-24; aliases
  0x21..0x27 invert the global alpha first). The remaining modes (0x04
  multiply, 0x06 screen, 0x08 overlay, 0x09 hard-light) are not expressible
  as fixed-function blend factors and stay alpha-over; the mode list still
  feeds the effective-opacity arithmetic exactly (FUN_00420810).
- **Screen style→opacity gate REMOVED 2026-09-24 (was an OPEN port-vs-vendor
  divergence)**: `Renderer_SetObjectOpacity` / `Renderer_SetScreenStyle` no
  longer force opacity 0 for styles 0/3. Vendor `FUN_004206b0` stores opacity
  unconditionally and `FUN_00430210` writes style/margin only — no gate
  exists. Port window screens still present opaque (independent vendor-trace-backed
  rule above); the stored opacity now round-trips through readback.
- **Window screens present opaque** (vendor-trace-backed): the vendor script sets
  Grp0.0x32 opacity 0 on a plainly displayed message window (vendor trace t=4.36s /
  15.55s), so port window screens ignore `opacity` at present time and force
  alpha 255; only a backing-bitmap capture keeps a fade of its own through the
  AssignBitmapToWindow snapshot (`Renderer_GetScreenTexture` path). Slave
  sprites keep their OWN opacity — the old "opacity-0 slave inherits master
  presentation" rule was a port guess, removed 2026-09-26 (trace fontdump2:
  vendor sprites 0x80000000/0x80000001 hold alpha 0 the whole capture =
  invisible; visible content lives on the window/screen objects). The
  master->slave coupling is the cascade family only: opacity FUN_004206b0
  (vt+0x48), master fade FUN_004206f0 (+0xB8), master gain FUN_00420740 (+0xBC).
- **Screen style field rule RESOLVED 2026-09-24** (decompile-checked 2026-09-23,
  port fixed 2026-09-24): port Grp0.0x87 writes `Screen_t.style` (vendor:
  `FUN_00430210` writes `obj+0x3e8`, window style/margin). The former port-only
  gate — `Renderer_SetObjectOpacity` / `Renderer_SetScreenStyle` forcing
  opacity 0 for styles 0/3 — is removed. The vendor has no such gate:
  CDspObjWindow vt slot 18 (vt+0x48, opacity setter) is the base
  `FUN_004206b0` unoverridden (Class_VTable_Slot_Map.md §11.3), and the window
  draw `FUN_0042ff80` reads only the +0x154 rect and the DAT_0052cd3c/d38
  globals — no +0x3e8 read.
- Fresh screens default `visible = 0`, `opacity = 0`, `style = 0`,
  `priority = 0` (vendor ctor `FUN_0041f2c0` sets opacity 0; objects are
  invisible until a script opcode raises visibility/opacity).


## 6. Main frame loop `FUN_00497540`

Allocates an 0x8C engine object (`FUN_0044b930(this,0,0,0,0,0,0)` ctor), runs init
sequence, creates window via `FUN_00497d80(local_630, local_324, 0x1000, 0x800000,
0x400000, this)` (two 780-byte name/class buffers), then loops:

```
per frame:
  if FUN_00436c10(engine) == 0: break                    # quit check
  if DAT_00540a98 == 0:                                  # normal mode
      if DAT_00526604: FUN_004088b0(DAT_0053e970)        # tracer/profiling gate
      r = FUN_00497a70(engine)                           # Win32 message pump
      r==1 → continue-frame; r==2 → reinit flag
      (tracer off FUN_004088b0(0))
  else:                                                  # benchmark mode
      if now >= DAT_00540a94: FUN_00497ee0(0)
  FUN_00401970(); FUN_004094c0(); FUN_00448260(); FUN_0049b800();
    FUN_00448940(); FUN_0049d0d0(); FUN_004019b0()       # [INFERENCE] draw-list rebuild under lock
  mode = FUN_004772f0()                                  # registry pump mode
  mode==0 → FUN_004773f0()   # nav controller pass  ── Input_Event_Model.md §"two-mode pump"
  mode==1 → FUN_00477430()   # posted-record dispatch
  FUN_004a1dc0(); FUN_00499710(); FUN_00499a70(); FUN_00478fa0(1)
  # FUN_00499710 = hover-dwell lerp state machine (cursor path globals DAT_00585904..85940:
  #   pos lerp FUN_004996a0 toward DAT_00585910/14 targets, dwell counter vs DAT_00585928,
  #   outside-rect × DAT_00585938 → auto-stop) + cursor show/hide (DAT_005858e8/e8 family,
  #   IsIconic-gated, dwell timer DAT_005858f0/f4).
  # FUN_00499a70 = tooltip follow-cursor: on move (vs DAT_00526b10/14) → clamp FUN_00449ea0,
  #   show FUN_00499b20, reposition via FUN_0046bfe0(DAT_005858e4, +DAT_0058593c/40),
  #   then FUN_0046be30() async present.
  # (inside the earlier locked block: FUN_00401970(); 004094c0(); 00448260(); 0049b800();
  #  00448940(); FUN_0049d0d0(); FUN_004019b0() — the draw-list rebuild, where
  #  FUN_0049d0d0 is the rate-limited BACKGROUND pass: if FUN_0042a1a0() and
  #  now >= DAT_005859ac → FUN_00448970() iterates the 8 bg-processor slots at
  #  mgr+0x964, and any activity requests an async present via FUN_0046be30()
  #  (= Grp0.0x00 flag=0 path); next deadline advances by DAT_00526b44 quantum)
  r = FUN_0046bc10()                                     # PRESENT TICK (§2)
  if r < 1 && FUN_00469630() != 0:                       # nothing presented + idle allowed
      FUN_00497ec0()==0 ? FUN_0046a260() : sleep via FUN_0049dd50(r)   # idle wait
  FUN_0046a980()                                         # frame end
  if FUN_004a6860() < 0: quit-flag
  FUN_0046b420()
  now = FUN_004a4fc0(); ring: idx = min(DAT_00541404-1, 599);
  DAT_00541404 = idx; DAT_00540aa0[idx*4] = now - frameStart   # 600-entry frame-time ring
  FUN_004a6a60(); FUN_0046dec0()
  if FUN_004772f0()==1: FUN_004773f0()                   # second registry pump pass
  if quit-flag && FUN_00444460()==0: FUN_004012c0(); FUN_0044bd40(engine)  # teardown
```

Init sequence (**fully annotated 2026-09-22**; decompiled each callee):
`FUN_004a68d0(1)` = disable the SC_CLOSE system-menu item while `DAT_0053e844 == 0`
(windowed) + set `DAT_00525f4c`;
`0046b750(0,0)` = clear the ≤16-dword boot-arg word list (`DAT_0053e770`, flag
`DAT_0053e7b4`);
`0046bd50(1)` = `DAT_00525c20 = 1` (present-mode sibling flag);
`0046bd90(0xfa)` = SetFrameRateLimit 250 fps;
`00401f30(0)` = clear deferred-manager flag `[DAT_0053e96c+0x14] = 0`;
`004021c0` = flush the deferred pair list at `DAT_0058d8a0` (`FUN_00458450` drain loop);
`0049dd60` = **volume defaults**: 16 BGM volumes `DAT_00585bc0[i] = 0x80` +
128-entry SE volume table `DAT_005859c0[i] = 0x80`, then `FUN_0049de10` applies them
(`FUN_004c1d20` ×16 BGM / `FUN_004c1db0` ×128 SE);
`0049e580` = **memset the SE registry** (`DAT_00585c00`, 0x2000 = 128×0x40);
`00498a60` = free the four BGI global pointer banks (`0x5414e0/0x5814e0/0x5854e0…`,
guarded by `DAT_00541454`) + the 0x10/0x20-entry side tables;
`004a5240` = free all 240 entries of the worker pair table `DAT_00588d90`;
`0046db60` = **free the input-target list `DAT_0053c95c`** (unregister per node,
then clear capture via `FUN_0046dcd0(NULL)`);
`0046dd60` = free list `DAT_0053c948`; `0046dd40(1)` = `DAT_00525c28 = 1`;
`004a1c20` = **flush the event queue** `DAT_00588c48` (`FUN_004a1cb0` dequeue+free);
`004785c0` = **reset input registries and register the root layer 1** into lists A+B
(`FUN_004785a0` + `FUN_00478630(1)` + `FUN_00478680(1)` — see Input_Event_Model §13);
`004a6830` = free list `DAT_00589178`; `004a1e80` = free list `DAT_00588c74` + reset
`PTR_DAT_00526b84`;
`00478a10` = **zero the keyboard state/transition table** (`DAT_0053ed60..`
region, the Sys0.0x12 counter block `DAT_0053ed6c`, propagated across ~6 KB);
`00499c10(0)` = cursor mode `DAT_005858e0 = 0` (valid 0/1);
`0046afd0` = `FUN_00449cf0` (**deferred-object manager `DAT_0053e968` full reset**:
render list, dirty marks, ~12 display-object type pools, clip/bounds) +
`FUN_00408a60` (reset each tagged-memory bank of manager `DAT_0053e96c`);
`00406ae0` = free every object in list `DAT_0052b4a0`; `00408840(0)` =
`DAT_0052c4cc = 0` (blit-region sibling flag);
`00475fb0(1)` = `DAT_005262a0 = 1` (cursor subsystem flag);
`004789b0` = `DAT_00526558 = arg` (**master input gate** — see `FUN_00478760`);
`004789c0`/`004789d0(0)` = `DAT_0052655c`/`DAT_0053ed58 = 0` (input flags);
`004769b0` = **flush the Sys0.0x94 record registry** (`DAT_0053ecf4` list, cap/count
reset); `00476f40` = free list `DAT_0053ecb0`;
`004a0f80(0)` = **timer registry clear** (`DAT_00526b70` walk; nodes marked
`0x80000000` survive when arg = 0);
`004a1a00` = free event list `DAT_00588c34`; `00475430` = free list `DAT_0053e730`;
`004773c0` = free list `DAT_0053ed00`; `0049b7d0` = free sound-side list
`DAT_005859a8`;
`0046fd80(1)` = `DAT_00525c3c = 1`; `0046fd90` = free pointer list `DAT_0053dd18`;
`0046d460(0)` = reset the three window/class-manager subsystems
(`FUN_004416c0`/`FUN_00442780`/`FUN_0044f700`);
`0046df70` = `DAT_0053c964 = arg` + `DragAcceptFiles(hWnd, arg)` + clear the
0x30C-byte drag state `DAT_0053c968`;
`00436ae0(1)` = `DAT_00525b9c = 1` (transition-engine enable);
`00436b10(0)` = `DAT_00525b94 = 0` (+ `DAT_0052cea4`);
`memset(DAT_00540aa0, 0x960)` = 600×4 = frame-time ring init;
`FUN_0046fc00(arg, arg)` = **pre-mount `system.arc` and `ipl.bp`**
(`FUN_004a04a0(x, "system.arc")` + `FUN_004a04a0(x, "ipl.bp")` — the boot archive
and the IPL script entry).

`memset(DAT_00540aa0, 0x960)` = 600×4 = frame-time ring init;
`FUN_0046fc00(buf1, buf2)` = **string materializer** (`FUN_004a04a0` = overlapping-
safe strcpy): writes `"system.arc"` into `buf1` and `"ipl.bp"` into `buf2` — the
boot archive + IPL script names handed to the VM bootstrap.

## 7. Globals

| Global | Meaning | Writer / reader |
|--------|---------|-----------------|
| `DAT_0053c924` | screen dirty flag | set `FUN_0046bdd0` (Grp0.0x00), cleared present tick |
| `DAT_00525c1c` | present mode (0 = queued/message, ≠0 immediate) | `FUN_0046bdd0` merge |
| `DAT_0053c920` | presented frame counter | present tick ++ |
| `DAT_0053c90c` | next present due tick (ms) | frame limiter |
| `DAT_00525c24` | frame-limit interval (ms), 0 = unlimited | `FUN_0046bd90` (Grp0.0x02 + boot 250 fps) |
| `DAT_0053c928` | device-recovery deadline | lost-device path |
| `DAT_0053c7ec/e8/f0/f4/fc/800` | renderer device / SYSTEMMEM staging tex / **quad vertex buffer (28B stride)** / ID3DXEffect / state / overlay | render body |
| `DAT_0053c748` | render path select: 0 fixed-function, 1 shader | render body |
| `DAT_0053c7e4` | quad-transform dirty flag | render body |
| `DAT_0053c768` | screen-quad float template (0x1c floats) | render body |
| `DAT_00540aa0` + `DAT_00541404` | 600-entry frame-time ring (ms) + index | main loop |
| `DAT_00540a98` / `DAT_00540a94` | benchmark-mode flag / deadline | main loop |

## 8. Unknowns

- Device vt slots **FULLY RESOLVED 2026-09-22** — `DAT_0053c7ec` **IS the
  raw `IDirect3DDevice9*`** (no vendor wrapper). Every observed call offset
  matches the canonical dumped D3D9 vtable exactly (uniform shift 0); the
  earlier "wrapper" suspicion came from a from-memory table that dropped the
  light/material block (vt 49–54) and the scissor/software-vertex block
  (vt 74–80). Confirmed anchors (disasm `0x00469860..0x00469b54` +
  `0x00468e40..0x004688`, `0x004696b0..0x0046972e`):
  `+0x5C` CreateTexture(23), `+0x78` UpdateSurface(30), `+0x7C`
  **UpdateTexture**(31) — the staging→GPU upload (2 args + self;
  pDst = scene GPU texture `DAT_0053c7fc`, pSrc = SYSTEMMEM staging), `+0xA4`
  BeginScene(41), `+0xA8` EndScene(42), `+0xAC` Clear(43), `+0xE4`
  **SetRenderState**(57) — calls `(D3DRS_BLENDOP=0xAB, D3DBLENDOP_ADD=1)`,
  `(D3DRS_DESTBLEND=20, INVSRCALPHA=6)`, `(D3DRS_SRCBLEND=19, SRCALPHA=5)`
  (classic pre-multiplied alpha setup), `+0x104` **SetTexture**(65)
  `(0, DAT_0053c7fc)`, `+0x10C` **SetTextureStageState**(67) ×6 —
  `(0,COLOROP=1,MODULATE=4)`, `(0,COLORARG1=2,TEXTURE=2)`,
  `(0,COLORARG2=3,DIFFUSE=0)`, `(0,ALPHAOP=4,SELECTARG1=2)`,
  `(0,ALPHAARG1=5,TEXTURE=2)`, `(0,ALPHAARG2=6,DIFFUSE=0)`,
  `+0x114` **SetSamplerState**(69) ×2 — `(0,MINFILTER=5,LINEAR=2)`,
  `(0,MIPFILTER=6,LINEAR=2)`, `+0x144` **DrawPrimitive**(81)
  `(D3DPT_TRIANGLESTRIP=5, 0, 2)`, `+0x164` **SetFVF**(89),
  `+0x190` **SetStreamSource**(100) `(0, quadVB DAT_0053c7f0, 0, stride
  0x1C)`. Shader class `DAT_0053c7f4` RESOLVED = ID3DXEffect (§5.0a).
  Surface wrapper `DAT_0053c7e8` RESOLVED = IDirect3DTexture9* SYSTEMMEM
  staging texture (§5.1).
- Dirty-rect producers (resolved 2026-09-21): `FUN_00435900(obj, rect)` =
  `FUN_00435870` clip test → `FUN_004357e0` merge into the object's rect →
  `FUN_00420f70` post to the redraw list. Its 26 callsites are exactly the
  display-object mutation methods in `0x00444590..0x0044a3d0` (show/hide/move/blit
  — the Grp1/Grp2 screen-slot ops), incl. `FUN_0044a3d7` (inside the
  texture-upload path) and `FUN_00445960/f9` — so every bitmap-slot update
  (incl. 0x0080 copies) posts its own dirty rect; `FUN_0044a160` drains them into
  the present message.
- `DAT_00525c24` config site **RESOLVED** (2026-09-21): written only by
  `FUN_0046bd90` = **SetFrameRateLimit(fps)** — `fps` clamped to 1..1000
  (`fps > 1000 → return 0`, `fps < 1 → interval 0` = unlimited), stores
  `interval = 1000 / fps` ms and resets `DAT_0053c90c` (next-due) to 0.
  Script exposure: **Grp0.0x02** (`FUN_00484c00`, slot VA 0x004FBF70) pops
  fps → `FUN_0046bd90`; failure (fps > 1000) raises fatal string
  `0x00510030`. Boot default: engine init `0x00497608` calls it with
  `ECX = 0xFA` = **250 fps (4 ms)**.

## 9. CDspObjSprite paint source = +0x160, last writer wins (2026-10-07)

snap_006 window-body divergence root cause. Vendor evidence:

- **SetSpriteBitmap** Grp0.0x57 (FUN_004879c0→FUN_0046c590→FUN_00445f10→
  FUN_0042c260 kind-0 → FUN_0042c370): display-mgr lookup by slot, then
  `this+0x160 = slot`, `this+0x168 = FUN_004090b0(mgr, slot)` (cache), kind=0.
- **SetSpriteTransform** Grp0.0x56 (FUN_0042bec0) calls THE SAME FUN_0042c370
  for its bitmap operand, then sets blend (+0xB0 via FUN_00420690), opacity,
  priority — so 0x56 and 0x57 write the same +0x160; last writer wins.
- **Paint**: FUN_00420020 funnel → vt+0x18 = FUN_0042ab40 (mode gate at
  +0x158, jumptable 0x0042be9c) → mode-0 body 0x0042ac31 reads the blit
  source as `[edi+0x160]` (lookup FUN_00408c90) with cache check `[edi+0x168]`
  — re-read every frame.
- **Grp0.0x5C** (FUN_0042a370 — attribution superseded 2026-10-08: the full
  0x5C chain is FUN_00488220→FUN_0042ca00, see §10; FUN_0042a370 is the
  sibling writer of this field group, exact opcode not yet re-attributed)
  writes a DIFFERENT field group (+0x144 kind, +0x148, +0x14C, +0x150,
  **+0x154 extra-blit source**, +0x158 paint-inhibit) and cascades to
  children at +0x1A0. +0x154 ≠ the primary source; +0x158 != 0 suppresses
  the paint entirely.

Port fix (src/renderer.c sprite draw): dispSlot = `sp->bitmapSlot` (the
+0x160 model). The old code latched `blitSlot` (a port field ≈ +0x154) at
first draw, so the message-window sprite kept painting the transform-era
0x47F after SetSpriteBitmap(0x4EE) swapped in the composed skin — snap_006
band 14.63%→2.44%, window skin rows pixel-exact (vendor (116,66,38) =
0x4EE RGB × α230 over the light window base).

Remaining snap_006 residual (2.47%, meanAbs≈2.1) after the 2026-10-08 text
fix = glyph raster bearing only: the window text wrap engine is now ported
(Font_Text_Engine.md §14 — per-window pen +0x390/+0x394, rect-set pen reset,
cell = pen+adv/2, wrap gate on cell right edge vs rect.x1−fontH+1 = 1014,
pitch 43, record-y-once blit contract), both lines render with identical
run structure (41/24 runs, spans/heights/pitch equal) offset a uniform
−2 px from the vendor on both axes (window frame itself aligns meanAbs
0.0). The −2 px mechanism is NOT yet located (hypothesis: GDI-hinted
GetGlyphOutlineW origin vs stbtt outline box — see Font_Text_Engine.md
§14 open item); title_click_config snaps 3-5 moved 0.19%→0.45% because
the pre-fix double-record-y blit had accidentally masked the same −2 px
on single-line labels.

## 10. A2 message-scene BG actors (2026-10-08)

btn2_adv snap_005 72.59%→0.76%; three layered opcode defects, all
Ghidra-verified:

1. **Grp2.0x16 user-pair gate** — vendor `FUN_004904b0`→`FUN_004028d0`
   pushes 1 for ANY allocated game-bitmap-manager entry (stride 0x48) and
   reads +0x28/+0x2c; the CompressedBG loader writes that pair itself
   (header flag u16@0x1A==1 → (u16@0x1C, u16@0x1E) = logical w/2,h/2 of
   2x assets; free path poisons −1/−1). Port had a shadow-table `filled`
   gate that missed loader-written pairs → the script's `0x9216` check
   failed → the whole BG bind chain skipped. Pair now lives on
   `Bitmap_t.userPairA/B` (renderer.h; written by ParseCompressedBG + Grp2
   0x12, 0xFFFFFFFF elsewhere). See Grp2_Snd0.md 0x12/0x16.
2. **Grp0.0x5C bitmap bind (p13 → sprite +0x160)** — already ported via
   `Grp0_ApplyObjectTransform` params[12]; the A2 scene rides it for
   bg31DAY_ex (slot 0x20, sprite 0x80000004) and bg31day (slot 0x2A,
   sprite 0x80000005). Full 17-pop map: Sys0_Grp0.md 0x5C. p9/p8
   (+0x258/+0x25C map size) do NOT change the painted rect.
   SUPERSEDED 2026-10-09 by §11: all[12] → +0x298 (effect id); the draw
   slot is all[3] = display-manager slot.
3. **Grp0.0x35 uniform scale is draw-inert** — vendor `+0xC0` has no
   reader in the CDspObj draw family; the script's
   `SetObjectScaleX(0x80000005, 0)` must not zero the port dstW. Port
   handler is log-only now. See Sys0_Grp0.md 0x35.

Residual snap_006 (89.11%, unchanged class) = **vendor transition engine**
(FUN_004390f0 family, the standing next-build target): after
CaptureScreenWithTransition(0x0ED1)→BlitBitmap(0x80)→BackF(0x80/0x82,
flag 0x100), `MoveTransitionSpawn(dst=(0,0), 2000ms, dstA=0, dstS=0)`
drives (a) sprite-4 dest-quad pan 440→595 (vendor settled (595,360,1980,1140)
vs port (0,0,1980,1140) — size now matches, pan missing) and (b) sprite-5
opacity ramp 12→253 (port stuck 0; at 253 the 1320x760 bg31day covers the
canvas, hiding sprite 4 — why the S4 variant barely moves the pixel score).
W0 message-window texture: 85.3% sample match, minor.

## 11. snap_006 residual root cause: S4 = the panned bg31DAY_ex window (2026-10-10)

The §10 residual paragraph and the 2026-10-09 "display slot 1" quad theory
below are SUPERSEDED. The theory's "regenerated display-manager surface" does
not exist: snap_006 converged to 1.89% with three corrections, no display-slot
space needed.

**(a) Anchor window (Grp0.0x5C p7/p8).** The 0x5C x/y args (990,570 for S4)
are a PAINT ANCHOR, not a position: vendor painted rect = viewCenter +
track, screen dst = rect − anchor, full bitmap 1:1 (S4: 1980x1140, anchor
(990,570); D-rows srcOffset = anchor − rect). Port: `Sprite_t.anchorX/Y`
set by ApplyObjectTransform params[8]/params[7], applied at all three draw
sites (texture ~2911, surface ~3135, software ~2170).

**(b) S4 IS painted pre-arm** (bind 24.719s → spawn 36.359s) at rect (0,0)
dst (−990,−570): correct — vendor D-rows also hold S4 from 24.719s, the
anchor puts only the bottom-right quadrant on screen and the day scene's
own layers cover it (snap_005 stays 0.77%). No visibility gate needed.

**(c) The pan (0x29 kind-1) law, solved empirically** (see
Transition_Engine.md §14; mechanism decoded 2026-10-11): rect = viewCenter +
(density·sq(u) − en) with sq eased by curve1 (sine for index 2),
density = width/userPairA = 2, round-half-up. Center = the SDL window size,
NOT displayWidths[mode] (mode-ops drift it; vendor view = real 1280x720,
D-row y = 360). The vendor mechanism behind that law is NOT a density
multiply: the track is the natural cubic spline through [bind-time snapshot
−200, −25, 150] (Transition_Engine.md §14), which for these collinear keys
is exactly that line — userPairA is not in the position chain.

Port consequence: `Renderer_CopyBitmap` must PRESERVE userPairA/B (slot
0x20 reaches its painted state through the Grp1.0x1F chain 0x20→0x2900→
0x20; the pair feeds the Grp2 0x12 semantics, not the pan). Final compare
(build this session):
0.00 / 0.00 / 99.13 / 99.13 / 0.77 / **1.89** (snaps 3/4 = the separate
pre-existing white-canvas defect). btn1 and config replays unchanged.
