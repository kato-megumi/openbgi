# Vendor opcode handlers — Grp2 (0x92) and Snd0 (0xA0) sub-opcodes in `amachoco.exe`

All handlers are `__cdecl void handler(Thread_t* th)`; operands come from the VM stack.
`Pop()`  = `FUN_0044c2e0` (first pop = rightmost script operand).
`PopStr()` = `FUN_00498dc0` = Pop + `FUN_00498c70` resolve tagged value → native address
  (tag 0x00 = global mem `DAT_0053ec94`+off, 0x10 = thread local, 0x11 = code, 0x20+ = aux slots).
  The resolved pointer is a *writable VM memory buffer*, so "write N bytes to PopStr() value"
  below is a legit engine-side memory write into VM space.
`Push(v)` = `FUN_0044c300`. Error throw = `FUN_0046efd0(fmt_str, th)` (longjmp-style abort of handler).
`RetObj(obj)` = `FUN_004c8e3d(size)` alloc + ctor + `FUN_0044c3f0(th, obj)`
  (stores obj at thread+0x5c, ORs flag at thread+0x74|=1). Handler returns EAX=2 → VM converts the
  stored object into a script handle and pushes it. Handler EAX=0 otherwise.

Bitmap manager: `DAT_0053e96c`; entry lookup `FUN_00408c60(mgr,id)` = `base[id]`, `0 < id < mgr+0xc`,
entries are 0x48 bytes:
```
+0x00 surface obj   +0x04 bits ptr   +0x08 pitch      +0x0c width     +0x10 height
+0x14 mode/bpp      +0x18 bpp2       +0x1c page       +0x20 movie-id  +0x28 int A
+0x2c int B         (A/B = the two script-set ints, see Grp2 0x12 / 0x16)
```
Info fill `FUN_00408c90(mgr,out,id)` → out[0]=bits,[1]=pitch,[2]=width,[3]=height,[4]=mode,[5]=bpp2.
Alloc/resize `FUN_00408b30(mgr,id,w,h,mode)` (mode 7 normalizes to 1; modes >7 rejected).
Object manager `DAT_0053e968`; object type getter `FUN_00420100` → 1..10.

---

## Grp2 sub-opcodes (master 0x92)

### Grp2 0x12 (FUN_00490390) — BmpSetUserPair
- Pops: pop1 = int B, pop2 = int A, pop3 = int bitmap id (all scalar).
- Pushes: success flag (1/0).
- Reads: none.
- Does (updated 2026-10-08, Ghidra + btn2_adv):
  ```c
  e = FUN_00408c60(bmpMgr, pop3);        // allocated entry or NULL
  if (e) { *(int*)(e+0x28)=pop2; *(int*)(e+0x2c)=pop1; return 1; }
  return 0;
  ```
  Stores two 32-bit ints into the game-bitmap-manager entry (`DAT_0053e96c`,
  stride 0x48) at +0x28/+0x2c. **Pair lifecycle (A2, 2026-10-08)**: the
  CompressedBG loader ALSO writes the pair — header flag u16@0x1A == 1 →
  stores (u16@0x1C, u16@0x1E) (`FUN_00402790`→`FUN_00408e00(param_6)`);
  bg31DAY (1320x760) carries (660,380), bg31DAY_ex (1980x1140) carries
  (990,570) = logical w/2,h/2 for 2x assets. The free path `FUN_00408a90`
  poisons the pair to −1/−1; the allocator `FUN_00408b30` never touches
  +0x28, so no-flag loads keep the poison. 0x12 overwrites unconditionally
  on an allocated entry.
- Returns: 0
- Strings: none

### Grp2 0x13 (FUN_004903D0) — BmpColorReplace
- Pops: pop1 = dst color (32-bit), pop2 = src color (32-bit), pop3 = bitmap id.
- Pushes: status.
- Reads: none.
- Does: `FUN_00402900(pop3, pop2, pop1)`:
  ```c
  if (!FUN_00402bd0(&bi, id)) return 1;          // bitmap missing
  if (bi.bpp2 != 4) return 2;                    // only 32bpp surfaces
  for each pixel p:
    if (bi.mode == 1)  if ((p & 0xffffff) == (src & 0xffffff)) p = dst & 0xffffff;      // alpha zeroed
    if (bi.mode == 2)  if (src <= 0xffffff) { if ((p&0xffffff)==(src&0xffffff)) p = (p&0xff000000)|(dst&0xffffff); }
                       else        if (p == src) p = dst;                                // exact 32-bit match
  return 0;
  ```
- Returns: 0
- Strings: none

### Grp2 0x14 (FUN_00490410) — NewImageSynthProc (DCProcPreloadBmp)
- Pops: pop1 = string (source/file name — also passed to the image-synth setup), pop2 = string (archive/context name). Both addresses.
- Pushes: nothing directly (RetObj arms the object-return slot; VM pushes handle).
- Reads: none.
- Does:
  ```c
  obj = alloc(0x678);
  FUN_0045a1a0(obj, th, pop2, pop1);
    // FUN_00440ba0: CProcLoad-style base, stores both strings (archive name must be non-NULL,
    // else VM error "ファイル名へのポインタにNULLが指定されています")
    // FUN_00458f30(+0x650, 0, pop1, th): image synth from pop1
    // vftable := DCProcPreloadBmp
  RetObj(obj);   // deferred background process object
  ```
- Returns: 2 (object handle pushed by VM)
- Strings: "ファイル名へのポインタにNULLが指定されています" (via base, on NULL archive name)

### Grp2 0x16 (FUN_004904B0) — BmpGetUserPair
- Pops: pop1 = bitmap id (int), pop2 = address (VM buffer).
- Pushes: success flag (1/0).
- Reads: none.
- Does:
  ```c
  e = FUN_00408c60(bmpMgr, pop1);
  if (e) { *(int*)(buf+0) = *(int*)(e+0x28); *(int*)(buf+4) = *(int*)(e+0x2c); return 1; }
  return 0;
  ```
  Writes 8 bytes into the VM buffer at pop2. **Gate (A2, 2026-10-08)**: pushes
  1 for ANY allocated entry — the pair holds loader value / 0x12 value /
  free-path poison −1; there is no "pair was explicitly set" state. Port:
  former shadow-table `filled` gate removed; pair lives on
  `Bitmap_t.userPairA/B` (`src/renderer.h`), written by
  `Renderer_ParseCompressedBG` + Grp2 0x12, 0xFFFFFFFF at all other
  Bitmap_t creation sites. btn2_adv: `0x9216` pair-read on bg31DAY_ex now
  pushes 1 and the script builds the 0x5C bind from the buffer.
- Returns: 0
- Strings: none

### Grp2 0x17 (FUN_004904E0) — BmpGetPixel
- Pops: pop1 = y, pop2 = x, pop3 = bitmap id (ints), pop4 = address (out buffer).
- Pushes: status.
- Reads: none.
- Does: `FUN_00402a60(buf, pop3, pop2, pop1)`:
  ```c
  if (!FUN_00402bd0(&bi, id)) return 1;
  if (bi.mode >= 5) return 2;                       // unsupported mode
  if (x < 0 || x >= bi.width || y < 0 || y >= bi.height) return 3;
  FUN_004d4020(buf, bits + bi.mode*x + pitch*y, bi.mode);  // convert mode bytes -> RGBA, write 4 bytes
  status = 0;                                       // (pixel left in buf)
  ```
  Handler pushes the low dword = status; converted pixel (4 bytes) lands in the VM buffer.
- Returns: 0
- Strings: none

### Grp2 0x1A (FUN_004905E0) — BmpComposite (2-source blend onto bitmap)
- Pops: pop1 = mode, pop2 = src2 id (-1 = none), pop3 = src1 id, pop4 = y, pop5 = x, pop6 = dest id.
- Pushes: nothing.
- Reads: none.
- Does: `FUN_00404360(pop6, pop5, pop4, pop3, pop2, pop1)`:
  ```c
  if (!FUN_00408c90(bmpMgr,&src1i, pop3)) return 0x8000000a;        // src invalid
  if (pop2 != -1 && !FUN_00408c90(bmpMgr,&src2i, pop2)) return 0x8000000b;
  FUN_00449e70(objMgr, &sw, &sh);                                    // screen size
  if (!FUN_00408b30(bmpMgr, pop6, sw, sh, 3)) return 0x80000009;     // create/resize dest (screen-sized, mode 3)
  FUN_00408c90(bmpMgr, &dsti, pop6);
  r = FUN_0041d680(&dsti, x, y, &src1i, (pop2!=-1)? &src2i : 0, mode);
      // translate src rect by (-x,-y), clip against dest, blend via FUN_0041d830(dst,src,opts,pop1),
      // then mark dirty rects (FUN_0040b1c0)
  if (r == 0) return 0;
  if (r == 1) return 0x8000000c;                                     // pixel modes differ
  return pop5;                                                       // quirk: returns x for other r
  ```
  Handler formats the code into a VM error message and throws for 0x80000009/0a/0b/0c.
- Returns: 0
- Strings: "生成先に指定されたビットマップ [ %d ] は無効です", "参照元に指定されたビットマップ [ %d ] は無効です",
  "参照元に指定されたビットマップ [ %d ] 及び [ %d ] のピクセルモードが一致しません"

### Grp2 0x1B (FUN_004906F0) — BmpBlurMask (the stamp kernel)
- Pops: pop1 = radius (must be 1..3), pop2 = src bitmap id, pop3 = dest bitmap id.
- Pushes: raw status (0 = success).
- Reads: none.
- Does: `FUN_00404460(pop3, pop2, pop1)`:
  ```c
  if (!FUN_00408c90(bmpMgr,&srci, pop2)) return 0x8000000a;
  if (pop1-1u > 2) return 0x80000018;                 // radius outside 1..3
  if (!FUN_00408b30(bmpMgr, pop3, srcw+0x10, srch+0x10, 3)) return 0x80000009; // dest = src + 16px margin
  FUN_00408c90(bmpMgr, &dsti, pop3);
  r = FUN_00412880(&dsti, &srci, pop1);               // the stamp kernel (radius) — the 2026-11-28 note below: per alpha≠0 source pixel a saturating (r+5)×(2r+1) byte-add rectangle at (+4, +8−r)
  if (r == 0) return 0;
  if (r == 0x15) return 0x80000011;                   // unsupported pixel mode
  return -1;
  ```
  Handler throws formatted VM errors: 0x80000009/0a (bitmaps), 0x80000011 formats src pixel mode
  via `FUN_00408c90(mgr,&m,pop2)` into "ピクセルモード [ 0x%X ] はサポートされていません", 0x80000018 (radius).
- Returns: 0
- Strings: "無効な輪郭の幅 [ %d ] が指定されました", "参照元に指定されたビットマップ [ %d ] のピクセルモード [ 0x%X ] はサポートされていません",
  plus the 0x80000009/0a bitmap messages above.

Port `Opcode_Gfx2_BmpBlurMask` ✓ (ops_gfx2.c:925, 2026-11-28 wave).

### Grp2 0x31 (FUN_00490CC0) — ObjDelete
- Pops: pop1 = object handle (scalar).
- Pushes: bool (1 = deleted, 0 = handle unknown).
- Reads: none.
- Does: `FUN_0046c1b0(h)` → `FUN_0044ad90(DAT_0053e968, h)`:
  finds object `FUN_0044a330`, dispatches on type (`FUN_00420100` → 1..10) to a per-type
  release routine (FUN_00446f70/00446b40, 00445870, 004478e0, 00448420, 00448b50, 004465d0,
  004462f0, 00449760, 00449380). Returns 0 = deleted, 0xff = not found.
- Pushed value = (1 if deleted, else 0) — corrected 2026-11-28; the wave's test pins it (the negation of FUN_0044ad90's 0/0xff).
- Returns: 0
- Strings: none

Port `Opcode_Gfx2_ObjDelete` ✓ (ops_gfx2.c:926, 2026-11-28 wave).

### Grp2 0x3D (FUN_00490CE0) — PickObjectUnderCursor
- Pops: pop1 = address (out buffer; resolved value passed in ECX to the delegate).
- Pushes: object type (FUN_00420100) or -1.
- Reads: none.
- Does: `FUN_004788b0(buf)` (ECX = buf):
  ```c
  if (!FUN_00499bc0() && !FUN_00475940()) return -1;   // engine/window active checks
  if (!FUN_004a6a30()) return -1;
  FUN_004994d0(&cur);                                   // cursor position
  for each object obj in snapshot (FUN_0044a3b0):      // topmost first
    if (!obj->vtbl[+0x08]() ) continue;                 // visible/alive?
    if (!FUN_0041fe50(obj)) continue;
    obj->vtbl[+0x24](&pos);                             // get position
    if (!obj->vtbl[+0x64](cur.x - pos.x, cur.y - pos.y, 1)) continue;  // hit test
    *(int*)buf = FUN_00420f60(obj);                     // write object id (4 bytes) to buffer
    return FUN_00420100(obj);                           // type code 1..10
  return -1;
  ```
- Returns: 0
- Strings: none


### Grp2 0x88 (FUN_00490D00) — WindowParamOp
- Pops (2): pop1 = param, pop2 = window handle `0xB0000000|slot`
  (slot < 0x10, `FUN_004478B0`).
- Pushes: nothing.
- Does: `FUN_0046CD10` → `FUN_00447CC0(handle, param)`: resolve the window;
  store the param at `+0x16C` (`FUN_00430230`) and rerun the layout chain
  `FUN_004318D0` (→ `FUN_00431900` when `+0x14C != 0`; inside it `+0x16C`
  gates the layer-0 framed-draw branch that consumes the `+0x174..+0x188`
  rect); then vt+8, and vt+0xC if vt+8 returned nonzero.
- Errors: unresolvable handle → handler fatal `DAT_00511CA0`.
- Port: stores the register; the text-renderer layout is not ported, a
  resolved window (live renderer screen) completes silently.

### Grp2 0x8A (FUN_00490E50) — WindowDrawOp2
- Pops (2): pop1 = param, pop2 = window handle.
- Pushes: nothing.
- Does: `FUN_0046CD20` → `FUN_00447D00(handle, param)`: resolve the window;
  `FUN_00430250`: when the interior is open (`+0x14C != 0`) apply the param
  to the `+0x174` rect (`FUN_0040B320`) and rerun `FUN_004318D0`; a closed
  interior is skipped (return value dropped). Resolve failure returns 0xFF
  which the delegate maps to −1.
- Errors: unresolvable handle → handler fatal `DAT_00511CA0`.
- Port: stores the register (rect/layout consumers unported).

### Grp2 0x8C (FUN_00490E90) — WindowEffectOp
- Pops (2): pop1 = param, pop2 = window handle.
- Pushes: nothing.
- Does: `FUN_0046CF60` → `FUN_00447F60(handle, param)`: resolve the window;
  store the param at `+0x18C` (`FUN_004303E0`; `+0x18C` gates the layer-1
  sub-object branch of `FUN_00431900`); rerun `FUN_004318D0`; then the
  vt+8 / vt+0xC rebuild bracket.
- Errors: unresolvable handle → handler fatal `DAT_00511CA0`.
- Port: stores the register (layout consumers unported).

### Grp2 0x8E (FUN_00490FE0) — WindowClearContents
- Pops (1): window handle `0xB0000000|slot` (slot < 0x10, table `mgr+0x8F4`
  via `FUN_004478B0`)
- Pushes: nothing
- Does: `FUN_0046D150` → `FUN_00448110(handle)` — tears down the window's
  CONTENTS; the window object itself SURVIVES in the table:
  1. `FUN_00431490`: snapshot the draw state into `+0x390/+0x394`
     (mode-dependent, from `FUN_00431160`/`FUN_00431430`).
  2. `FUN_00430800`: clear `+0x194` (`FUN_0040B1C0`) + `FUN_004318D0`.
  3. `FUN_00430A90`: clear all 8 sub-slots (`+0x1D8`, stride `0x2C`), each
     through the `FUN_00431BD0` vt+4 apply bracket (arg 0 then 1).
  4. `FUN_00430AB0(this, 0)`: release + free every child display object
     (array `+0x33C`, count `+0x338`; deleting-dtor slot 0 per child) and
     the draw manager `+0x368`; zero count/array/manager.
  5. NeedsRefresh (`vt+8`) → Commit (`vt+0xC`) bracket redraws.
- Errors: unresolvable handle → handler fatal `DAT_00511CA0`
  (non-returning `FUN_0046EFD0`).
- Port note: the port previously called `Renderer_DestroyScreen` here —
  destroying the surface made every subsequent draw recreate it (the
  scrmsg2 0x8E delete/recreate churn). The port now clears the screen
  bitmap + window record and keeps the surface alive, matching the vendor
  contents-only teardown.

### Grp2 0x90 (FUN_00491010) — WindowDrawTextAsync (arms message-window text wait)
- Pops (15): 13 scalar ints (pop1 = pushed first in script order ... pop13),
  pop14 = string (resolved via `FUN_00498DC0` PopStr), pop15 = window handle
  `0xB0000000|slot`. No push from the handler itself.
- Pushes: object handle pushed later by the VM via the RetObj convention
  (`FUN_0044C3F0` stores the armed process object at thread+0x5C;
  dispatcher `FUN_0046D6C0` converts it to a script handle).
- Reads: a scratch struct built by `FUN_0043A320` (same ctor shape used by
  the analysis paths).
- Does: `FUN_0049BE70(th, handle, str, pop13, pop12, pop11, pop10, 0, ecx,
  pop4, pop3, pop2, pop1, 1)`:
  - Resolve window `FUN_004478B0` (tag 0xB0, slot < 0x10): NULL → return
    `0xFFFFFFFF` → handler fatal `0x00511CA0`.
  - `FUN_004312F0(window) == 0` → return `0x80000001` → handler fatal
    `0x00511F38`.
  - mode arg 1 → `FUN_00431430` picks ctor `FUN_0043F4D0` or `FUN_00439460`
    (both size 0x118); then setters:
    `FUN_0043A2D0(obj, pop13, pop11)` = `FUN_00438760(obj, pop13)` +
    `obj+0xF8 = pop11` (color field; passed as the color argument of the
    draw vcall vt+0x38 in `FUN_0043A8D0`),
    `FUN_0043A2F0(obj, ecx)`,
    `FUN_0043A280(obj, str, pop12, pop10, 0)` = reset + layout
    `FUN_0043A8D0` (draw-time reads the runtime-filled record
    `DAT_0052EFF0`, here zeroed in the static image),
    then the four scalar setters `FUN_00438770/80/90/A0(obj, pop4, pop3,
    pop2, pop1)`.
  - `FUN_0044C3F0(th, obj)` arms the object; return 0 → handler returns 2
    (thread suspends until the armed message-wait completes — released by
    input, see the vendor-trace park behavior at tick 1216993).
- Returns: 2
- Strings: fatals `0x00511CA0` (invalid window), `0x00511F38`
  (`FUN_004312F0 == 0`).
- Color note: the vendor trace (thread 2, ticks 1216707/1216993) popped
  pop11 = pop13 = `0xFEFB8F` and pop12 = 1 — the color is a SCRIPT operand,
  not engine-computed (no static `8F FB FE` immediate exists in the image,
  as expected for script data). The engine stores pop11 → `obj+0xF8`
  (passed as the draw vcall color argument) and pop13 → `obj+0x2C`
  (`FUN_00438760`).

### Grp2 0x94 (FUN_004911E0) — TakeStoredData (detach capture blob by id)
- Pops: pop1 = int id, pop2 = address (out buffer).
- Pushes: dword count copied (0 = id not found).
- Reads: none.
- Does: `FUN_0043a6b0(buf, id)`:
  walks linked list `DAT_0058d894` for node[2]==id; if found and buf != 0:
  `FUN_004d4020(buf, node[3], n*4)` (copy n dwords of stored pixel data into VM buffer),
  unlink node, `FUN_0043ef50(node+3)` + free; returns element count; 0 if absent.
- Returns: 0
- Strings: none

### Grp2 0x95 (FUN_00491210) — GetWindowProp
- Pops: pop1 = window handle (0xB0000000|slot, slot < 0x10).
- Pushes: value of window field +0x3a0.
- Reads: none.
- Does:
  ```c
  w = FUN_004478b0(h);            // tag 0xB0, slot<16 -> FUN_0044a320 -> table mgr+0x8f4+slot*4
  if (!w) -> FUN_0046d1b0 returns -1 -> VM error
  v = FUN_00431480(w);            // *(int*)(w + 0x3a0)
  Push(v);
  ```
  Invalid handle (bad tag / slot / not found) → `FUN_0046efd0` throw.
- Returns: 0
- Strings: "無効なウインドウハンドルが指定されました"

### Grp2 0x99 (FUN_004913B0) — TextGlyphMetrics
- Pops: pop1, pop2, pop3, pop4 = ints (pop4 = font registry id; pop3/pop2/pop1 = font params),
  pop5 = string (text), pop6 = address (out: dword char count), pop7 = address (out: 3 dwords/glyph).
- Pushes: status.
- Reads: none.
- Does: `FUN_00404240(buf7, buf6, text, pop4, pop3, pop2, pop1)`:
  ```c
  err = FUN_00403a20(&glyphs, pop4, pop3, pop2, pop1);
      // FUN_004733e0(pop4): global string registry (DAT_0053d0dc) -> font spec name
      // FUN_00409ce0(bmpMgr, out, name, ...): select/create font; error codes shifted -1 (1..3)
      //   height outside 4..200 -> pushed 0x80000001; widthPct outside 25..200 -> 0x80000002;
      //   face missing/too long -> 0x80000003 (decompile-verified 2026-09-24)
  if (err) return err;
  for each WCHAR c in text:
    FUN_004337d0(font, out11, c);         // glyph entry (Font doc §9: out[7..9] = ABC floats)
    rec[0] = (int)(out[7] + 0.5);         // A: GetCharABCWidthsFloatW abcfA / supersample
    rec[1] = (int)(out[8] + 0.5);         // B: abcfB / supersample  (FUN_004c9700 = ftol2,
                                          //   converting the SAME stack float — NOT a clock)
    rec[2] = (int)(out[9] + 0.5);         // C: abcfC / supersample
    rec += 3;
  *(int*)buf6 = charCount;
  return 0;
  ```
  Per-glyph record = 12 bytes: {A, B, C} — the GDI ABC widths in px, rounded
  half-up (disasm 0x004042ba-0x00404301: CVTTSS2SI of [EBP-0x24]+0.5,
  ftol2([EBP-0x20]+0.5), CVTTSS2SI of [EBP-0x1c]+0.5 — three consecutive
  metrics floats, no timestamp anywhere). FUN_00432da0's tail sets them:
  out[7]=abcfA/SS, out[8]=abcfB/SS, out[9]=abcfC/SS; space/ideo-space
  (0x20/0x3000) → {0, advance, 0}. CORRECTED 2026-10-04: the 2026-09-24
  reading called rec[1] a tick — ftol2 misread; it is B. A live-only defect
  proved it: the config marquee (cnfgsmpltxt2._bp threads 16/17) uses rec[1]
  as the per-char x step, so a tick value (≈18000 ms) exploded tile spacing
  640x while replay PUSH adoption masked it (tiles at x=217+18026i vs vendor
  221+28i; only あ visible on screen).
  (Glyph LRU cache / rasterizer internals: `docs/amachoco/specs/Font_Text_Engine.md` §9-10.)
- Port (2026-10-04): implemented in `src/opcodes_grp2.c` — Ext0 registry id →
  face name → `Font_Acquire`; same 4..200 / 25..200 validation with the -1
  remap pushed. stbtt has no ABC split: A = xoff (left bearing), B = ink
  width, C = advance − xoff − width (clamped ≥ 0); spaces → {0, advance, 0}.
  Live marquee now steps 28 px/tile (vendor 27-31, GDI ABC per-char variance
  = remaining unhinted-metrics drift class).
- Returns: 0
- Strings: none

### Grp2 0x9B (FUN_00491420) — GetSystemParam
- Pops: pop1 = int param id, pop2 = address (out buffer).
- Pushes: nothing.
- Reads: none.
- Does: `FUN_00439720(buf, pop1)`:
  ```c
  if (id == 0x100) { *(int*)buf = DAT_0052efe8; *(int*)(buf+4) = DAT_0052efec; }  // 8 bytes
  else if (id == 0x101) { *(int*)buf = DAT_0052f020; }                            // 4 bytes
  else return 0x80000007;                                                        // -> VM error
  ```
  The globals are written by the draw-at-point routine (FUN_0043a090: `DAT_0052efe8/efec` =
  last draw position pair) and by text-draw paths (DAT_0052f020). Treat as "last draw position
  (x,y)" and "last draw scalar".
- Returns: 0
- Strings: "無効なパラメータ番号 [ %d ] が指定されました"

### Grp2 0x9D (FUN_004916C0) — AnalysisRegisterRequest (named request with bounded params)
- Pops: pop1, pop2 = free ints, pop3 = int pB (0 or 25..200), pop4 = int pA (0 or 4..200),
  pop5 = int registry id (resolves to a name string via global registry DAT_0053d0dc).
- Pushes: mapped status.
- Reads: none.
- Does: `FUN_0046d3c0(pop5, pop4, pop3, pop2, pop1)`:
  ```c
  name = FUN_004733e0(pop5);                       // registered string (NULL ok)
  st = FUN_004339e0(name, pop4, pop3, 1);          // validate: strlen(name) < 0x60,
                                                   // pA==0 || 4<=pA<=200 -> else 0x80000002,
                                                   // pB==0 || 25<=pB<=200 -> else 0x80000003
                                                   // name too long -> 0x80000004
  if (st == 0) {
     memset(&DAT_0052f040, 0, 0x74);               // global request block
     strcpy_ish(&DAT_0052f040, name);              // FUN_004a04a0
     DAT_0052f0a0 = pop4; DAT_0052f0a4 = pop3;
     DAT_0052f0a8 = pop2; DAT_0052f0ac = pop1;
     return 0;
  }
  return st;                                       // 0x80000002/03/04
  ```
  Handler maps result: 0→0, 0x80000004→1, 0x80000005→2, 0x80000006→3, else -1.
  (The delegate's 0x80000002/03 arrive pre-mapped to 0x80000005/06.)
- Returns: 0
- Strings: none

### Grp2 0x9E (FUN_00491790) — AnalysisDrainData (fetch 128-byte data blocks)
- Pops: pop1 = address (out buffer).
- Pushes: block count n (0 if none).
- Reads: none.
- Does: `FUN_0043e8d0(buf)`:
  ```c
  n = DAT_0052f0cc;                       // pending 128-byte block count
  if (n) {
     FUN_004d4020(buf, DAT_0052e6e8, n << 7);   // copy n*128 bytes of analysis data
     FUN_0043e810();                            // clear pending count
  }
  return n;
  ```
  Data producer lives in the 0x43e800 module (sound/pitch analysis — same subsystem as the
  "音階チャンネル" validator); 0x9F arms/disarms it.
- Returns: 0
- Strings: none

### Grp2 0x9F (FUN_004917B0) — AnalysisSetFlag
- Pops: pop1 = int flag.
- Pushes: nothing.
- Reads: none.
- Does: `DAT_00525be8 = pop1;` (thunk_FUN_0043eaa0). Global flag read at 0x43eab0 by the
  0x9E data producer module.
- Returns: 0
- Strings: none

### Grp2 0xF0 (FUN_004917D0) — MovieOpen (DirectShow)
- Pops: pop1 = int height, pop2 = int width, pop3/pop4 = ints (popped, unused),
  pop5 = string (movie file name), pop6 = string (alternate/fallback file name).
- Pushes: string (movie name, `local_10c` — the resolved pop5 buffer pointer) or 0.
- Reads: none.
- Does:
  ```c
  if (pop2 <= 0 || pop1 <= 0) throw "無効な動画ウインドウサイズ [ %d, %d ] が指定されました";
  ok = FUN_0049a060(&local_10c, pop6, pop5);
      // FUN_004711f0/FUN_00470f50(pop5): locate movie file (cwd, then dir lpPathName_0053e098),
      //   else FUN_00472330 combines pop6+pop5 and FUN_00454680 opens it from the archive
      // build DirectShow filter graph (CLSID {78757B74-8C82-11CF-AA00-0CBCF674AC00} media-time),
      //   render to main window hWnd_0053ec84, set rate 1.0, query duration, store duration/10000 (ms)
      // sets DAT_00585948 = 1 (movie active)
  Push(ok ? local_10c : 0);
  ```
- Returns: 0
- Strings: "無効な動画ウインドウサイズ [ %d, %d ] が指定されました"

### Grp2 0xF1 (FUN_00491880) — MovieStartLoad (create loader proc)
- Pops: pop1 = int kind flag, pop2..pop5 = strings (pop5/pop4 = names stored as ints by ctor,
  pop3 = file name, pop2 = archive name — see below).
- Pushes: nothing directly (RetObj → VM pushes handle). 
- Reads: none.
- Does:
  ```c
  if (pop1 == 0) {                       // full Buriko .MV loader
     obj = alloc(0x65c);
     FUN_0045a000(obj, th, pop5, pop4, pop3, pop2);
       // FUN_00440a40/CProcLoad base: fileName=pop3 (+0x28), archiveName=pop2 (+0x334, must be
       // non-NULL else VM error "ファイル名へのポインタにNULLが指定されています"),
       // 64MB load buffer, archive open ('bw ')
       // +0x650 = pop5, +0x654 = pop4, +0x658 = 1; vftable := DCProcLoadBurikoMV
  } else {                               // BMV header loader
     obj = alloc(0x80);
     FUN_00459cf0(obj, th, pop5, pop4, pop3, pop2);
       // vftable := DCProcLoadBMVHeader; +0x20 = pop5, +0x24 = pop4,
       // +0x28 = strdup(pop3) (or NULL), +0x2c = strdup(pop2), +0x30 = 1
  }
  RetObj(obj);
  ```
- Returns: 2 (object handle pushed by VM)
- Strings: "ファイル名へのポインタにNULLが指定されています" (kind==0 path)

### Grp2 0xF2 (FUN_00491960) — MovieBindToBitmap (start stream into bitmap slot)
- Pops: pop1 = int, pop2 = int, pop3 = string (alt name), pop4 = string (movie file name),
  pop5 = int (bitmap slot).
- Pushes: status 0..4 (raw delegate code otherwise).
- Reads: none.
- Does: `FUN_0049a3a0(pop5, pop4, pop3, pop2, pop1)`:
  ```c
  path = FUN_00470f50(pop4, dir1) or FUN_00470f50(pop4, dir2 DAT_0053d3f0);
  if (!path) { if (!pop3) return pending; FUN_00472330(pop3, pop4); }   // combined fallback name
  FUN_00408a90(bmpMgr, pop5);                       // reset slot
  r = FUN_004096a0(&handle, bmpMgr, pop5, path, 0, 0, pop2, pop1);      // open movie into slot
  if (r == 0) bitmapEntry[pop5].+0x20 = handle;     // movie bound to bitmap entry
  return r;
  ```
  Handler mapping: 0→0, 0x80000001→1, 0x80000002→2, 0x80000003→3, 0x80000004→4 (else raw).
- Returns: 0
- Strings: none

### Grp2 0xF4 (FUN_00491A30) — MovieSeek / PositionControl
- Pops: pop1 = int timeMs (negative = query current), pop2 = int bitmap slot.
- Pushes: status 0/1/4/5 (raw delegate code otherwise, e.g. 0x80000007 on seek failure).
- Reads: none.
- Does: `FUN_0049a4a0(pop2, pop1)` → `FUN_00409370(slot, t)`:
  ```c
  if (slot out of range) return 0x80000004;
  movieId = bitmapEntry[slot].+0x20; if (movieId == -1) return 0x80000004;
  if (entry bits == 0 || !(movie = FUN_00409890(movieId))) return 0x80000001;
  if (FUN_004550b0(movie, t)) return 0x80000005;    // IMediaSeeking SetPositions(t*10000, media time);
                                                    // t<0 -> GetCurrentPosition; 0x80000007 on failure
  return 0;
  ```
  Handler mapping: 0→0, 0x80000001→1, 0x80000004→4, 0x80000005→5, else raw.
- Returns: 0
- Strings: none

### Grp2 0xF5 (FUN_00491AC0) — MovieGetPosition
- Pops: pop1 = int bitmap slot, pop2 = address (out buffer).
- Pushes: status 0/1/4 (raw otherwise).
- Reads: none.
- Does: `FUN_0049a4b0(buf, slot)` → `FUN_004093e0(buf, slot)`:
  same slot/movie guards (0x80000004 invalid slot, 0x80000001 no movie);
  `FUN_00455150(movie, buf)`: IMediaSeeking GetCurrentPosition + GetDuration, divide by 10000 →
  `*(int*)buf = position_ms` (4 bytes), returns 0 (high dword = duration ms).
  Handler pushes: 0→0, 0x80000001→1, 0x80000004→4, else raw low dword.
- Returns: 0
- Strings: none

### Grp2 0xF6 (FUN_00491B30) — MovieSetVolume
- Pops: pop1 = int volume (0..128), pop2 = int bitmap slot.
- Pushes: status 0/1/3/4.
- Reads: none.
- Does: `FUN_0049a4c0(slot, vol)` → `FUN_00409450(slot, vol)`:
  ```c
  slot/movie guards -> 0x80000004 / 0x80000001
  r = FUN_00455200(movie, vol);
      // vol > 0x80 -> 0x80000003
      // DS attenuation: vol==0 -> -10000 else -( (12800 - vol*100 [+frac]) / 2.6667 )
      // IBasicAudio::put_Volume (this+0x24); unsupported -> 0x80000003, other error -> 0x80000001
  ```
  Handler mapping: 0→0, 0x80000001→1, 0x80000003→3, 0x80000004→4.
- Returns: 0
- Strings: none

---

## Snd0 sub-opcodes (master 0xA0)

Validators (throw on failure, message = `FUN_00401f00(fmt, value)` + `FUN_0046efd0`):
- `ChkVol(v)`  = FUN_004a38c0: `0 <= v <= 0x80` else
  "無効なヴォリューム（音量） [ %d ] が指定されました"
- `ChkCh (v)`  = FUN_004a3920: `v < 0x10` else
  "無効な音階チャンネル番号 [ %d ] が指定されました" (BGM/pitch channel 0..15)
- `ChkSe (v)`  = FUN_004a3810: `v < 0x80` else
  "無効な効果音番号 [ %d ] が指定されました" (SE number 0..127)

Sound engine entry points take a global critical section (FUN_004c2c50/004c2c60 on 0x5281a8).

### Snd0 0x1C (FUN_00492190) — SetPitchChannelVolume
- Pops: pop1 = int volume (ChkVol 0..128), pop2 = int channel (ChkCh 0..15).
- Pushes: nothing.
- Reads: none.
- Does:
  ```c
  ChkVol(pop1); ChkCh(pop2);
  FUN_004c1c00(pop2, pop1);   // lock; FUN_004c0150(ch, vol); unlock
  ```
  `FUN_004c0150` (decompile 2026-09-23): device gate → 0x14; ch > 15 →
  0x15; clamp vol ≤ 0x80; write the channel volume block's contribution
  **B (+0x10)** at `0x0052a3d8 + ch*0x44`; recombine via `FUN_004c18d0`
  and apply through voice vt+0x18. B is a SEPARATE register from 0x08's
  A (+0x0C): the combiner subtracts BOTH, so 0x08 and 0x1C attenuations
  stack rather than overwrite.
- Returns: 0
- Strings: the two validator messages above

### Snd0 0x23 (FUN_00492390) — SeNewLoadSound (CProcLoadSound, fixed float2 = 2.0)
- Pops: pop1 = int vol16.16 (divided by 65536.0 → float), pop2 = int param (→ +0x654),
  pop3 = string archive name, pop4 = string file name, pop5 = int SE number (ChkSe 0..127).
- Pushes: nothing directly (RetObj → VM pushes handle).
- Reads: none.
- Does:
  ```c
  ChkSe(pop5);
  obj = alloc(0x670);
  FUN_00441250(obj, th, pop5, pop4, pop3, pop2, pop1/65536.0, 2.0);
    // CProcLoad base: fileName=pop4 (+0x28), archiveName=pop3 (+0x334, non-NULL enforced),
    // +0x650 = pop5 (SE number), +0x654 = pop2, +0x658 = pop1/65536.0 (volume, float),
    // +0x660 = 2.0 (fixed second float), +0x668 = 0; vftable := CProcLoadSound
  RetObj(obj);
  ```
- Returns: 2 (object handle pushed by VM)
- Strings: "無効な効果音番号 [ %d ] が指定されました", "ファイル名へのポインタにNULLが指定されています"

### Snd0 0x27 (FUN_00492560) — SeNewLoadSound2 (CProcLoadSound, both floats from script)
- Pops: pop1 = int f2 16.16 (→ +0x660 float), pop2 = int f1 16.16 (→ +0x658 float),
  pop3 = int param (→ +0x654), pop4 = string archive name, pop5 = string file name,
  pop6 = int SE number (ChkSe 0..127).
- Pushes: nothing directly (RetObj → VM pushes handle).
- Reads: none.
- Does:
  ```c
  ChkSe(pop6);
  obj = alloc(0x670);
  FUN_00441250(obj, th, pop6, pop5, pop4, pop3, pop2/65536.0, pop1/65536.0);
  RetObj(obj);
  ```
  Identical to 0x23 except the second float (+0x660) comes from pop1 instead of the 2.0 default.
- Returns: 2 (object handle pushed by VM)
- Strings: same as 0x23

### Snd0 0x28 (FUN_00492650) — SeRegister (DCProcRgstrSound)
- Pops: pop1 = int f2 16.16 (→ +0x30 float), pop2 = int f1 16.16 (→ +0x0c float),
  pop3 = int (→ +0x28), pop4 = string (→ +0x24), pop5 = int SE number (ChkSe 0..127).
- Pushes: nothing directly (RetObj → VM pushes handle).
- Reads: none.
- Does:
  ```c
  ChkSe(pop5);
  obj = alloc(0x48);
  FUN_0045a440(obj, th, pop5, pop4, pop3, pop2/65536.0, pop1/65536.0);
    // FUN_00444360 base (queued deferred proc, FUN_00444440 enqueue);
    // vftable := DCProcRgstrSound; +0x08 = pop5 (SE number), +0x0c.. = pop2/65536.0,
    // +0x24 = pop4 (string), +0x28 = pop3, +0x30 = pop1/65536.0, +0x38 = 0
  RetObj(obj);
  ```
  Smaller registration object (48 bytes) vs the full loader (0x670) — registers an already
  present SE with volume/param floats rather than loading from archive.
- Returns: 2 (object handle pushed by VM)
- Strings: "無効な効果音番号 [ %d ] が指定されました"

### Snd0 0x2C (FUN_00492730) — SetSeVolume
- Pops: pop1 = int volume (ChkVol 0..128), pop2 = int SE number (ChkSe 0..127).
- Pushes: nothing.
- Reads: none.
- Does:
  ```c
  ChkVol(pop1); ChkSe(pop2);
  FUN_004c1c90(pop2, pop1);          // lock; FUN_004c01c0(seNum, volume); unlock
  ```
- Returns: 0
- Strings: the volume/SE validator messages

### Snd0 0x2F (FUN_00492770) — SeGetPlayDuration
- Pops: pop1 = int SE number (ChkSe 0..127 via `FUN_004a3810`).
- Pushes: **one word** = `(u32)(FUN_0049e6a0(se) >> 16)` — the speed-
  scaled **total play duration** of the registered SE, NOT a running clock.
- Does (disassembly 0x0049e6a0..0x0049e710, verified 2026-09-23):
  ```c
  ChkSe(pop1);
  PushStack((int)FUN_0049e6a0(pop1));   // low dword after SHR 16
  ```
  `FUN_0049e6a0(se)`: registry slot `0x00585c00 + se*0x40`; if rate
  (slot+0x10) == 0 → 0; else `(u64)((d3·1000.0/rate)·stamp)` with
  d3 = slot+0x0C (PCM sample count), rate = slot+0x10, stamp = slot+0x3C
  = `(u32)(65540.0/f2)` captured at registration (`FUN_0049e5a0`).
  ≈ `samples·1000/(rate·f2)` ms — the f2 speed factor comes from the
  load opcodes (0x23 fixes it at 2.0; 0x20/0x21 use 1.0; 0x27 pops it).
- Returns: 0
- Strings: "無効な効果音番号 [ %d ] が指定されました"
- History: 2026-09-22 corrected the two-word push misread; 2026-09-23
  disassembly showed the value is a fixed duration (slot fields only —
  no clock read), so 0x24 and 0x2F both push the SAME per-slot constant
  while the SE stays registered.

---

## Notes
- No handler in this set is a pure stub; the closest are 0x9F (single global store) and the
  two-channel volume setters (0x1C/0x2C), which are one engine call each.
- Handlers returning EAX=2 (0x14, 0xF1, Snd0 0x23/0x27/0x28) follow the RetObj convention:
  object stored at thread+0x5c, flag thread+0x74|=1, VM converts to a script handle.
- Fixed-point: Snd0 0x23/0x27/0x28 float operands are 16.16 (value / 65536.0).
- Inline bytecode reads (ReadCode8/16/32): none in any of these 28 handlers — all operands
  are stack pops.
- Error-code mapping helpers: Grp2 0x9D maps {0,4,5,6}→{0,1,2,3} (else -1); 0xF2/0xF4/0xF5/0xF6
  pass movie status codes {0x80000001..0x80000005} through nearly verbatim (n where code = 0x8000000n).

---

## Snd0 complete subtable (amachoco.exe, base 0x4FCB68 — dumped 2026-09-10)

Subtable spans 0x4FCB68..0x4FCF68 (256 entries, immediately before the Sys0
subtable). Non-empty slots:

| Sub  | Handler      | Semantics (pops in pop order) |
|------|--------------|-------------------------------|
| 0x00 | FUN_00491c30 | push 0x14 (subsystem probe) |
| 0x08 | FUN_00491c50 | (vol ChkVol, ch ChkCh) -> FUN_0049dda0 set BGM channel volume |
| 0x09 | FUN_00491c90 | (vol ChkVol, se ChkSe) -> FUN_0049ddd0 set SE engine volume |
| 0x10 | FUN_00491cd0 | (vol ChkVol, file, ch ChkCh) -> FUN_0049de50(ch, file, vol) = stop ch's voice (FUN_004c2390) then PLAY `file` at vol, center pan 0x40 (0xC/0xE fatal) |
| 0x11 | FUN_00491d80 | (pan ChkFade, vol ChkVol, file, archive, ch ChkCh) -> FUN_0049e050 play BGM: C=vol, D=0x80, ramps cleared, pan via FUN_004c1070 ((pan-0x40)*2 -> SetPan). NO fade-in on any play path; loop flags 0 (FUN_004c05a0 param_6 bit0 clear = no loop config = play once); deferred CProcLoadBgm(0x64c) via FUN_0045a600 when FUN_00497ea0()!=0 |
| 0x12 | FUN_00491f10 | (pan, vol, loopFlag, fileB, fileA, archive, ch) -> FUN_0049e370 -> FUN_004c0850: fileA==fileB -> single source (FUN_004c05a0); else dual-OGG PAIR (FUN_004c0d60, one 0x9b8 decoder for both sources); loopFlag -> FUN_004c0850 maps 0 -> param 1 / nonzero -> 3, and FUN_004c05a0 param_6 bit0 = configure / bit1 = loop enable stored by FUN_004c5bb0 at decoder +0x68 — so 0 = NO loop, nonzero = loop; pan as 0x11 |
| 0x14 | FUN_00492020 | (value, ch) -> FUN_004c1a50(ch, value==0) pause |
| 0x15 | FUN_00492060 | (file, ch) -> push FUN_0049e530(ch, file) is-file-playing |
| 0x16 | FUN_004920a0 | (fadeMs, vol ChkVol, ch ChkCh) -> FUN_004c2200(ch, vol, fadeMs) arm ramp 1 on C (from cur C to clamp(vol), gated on active channel; fade NOT validated; status discarded) |
| 0x17 | FUN_004920f0 | (pan ChkFade, ch ChkCh) -> FUN_004c2100(ch, pan) pan register (clamp 0..0x80, apply (pan-0x40)*2 via CDSStreamSpeaker vt+0x14 = FUN_004c4630 -> IDirectSoundBuffer8::SetPan((v/128)*10000 hundredths-dB); 0x40 = center — decompile 2026-09-24; was misread as a rate/fade) |
| 0x18 | FUN_00492130 | (fadeMs, ch) -> FUN_004c16e0 -> FUN_004bfd30 arm ramp 2 on D, target 0x80 (NOT loop control) |
| 0x19 | FUN_00492160 | (fadeMs, ch) -> FUN_004c1770 -> FUN_004bfd90 arm ramp 2 on D, target 0 (voice stays alive, silent) |
| 0x1C | FUN_00492190 | (vol, ch) -> FUN_004c0150 write channel block contribution B (+0x10), recombine — SEPARATE from 0x08's A (+0x0C); FUN_004c18d0 subtracts both |
| 0x20 | FUN_004921d0 | (file, archive, se ChkSe) -> CProcLoadSound(se, archive, file, 0, 1.0, 1.0) RetObj |
| 0x21 | FUN_00492280 | (vol16.16, param, file, archive, se ChkSe) -> CProcLoadSound(..., vol, 1.0) RetObj |
| 0x22 | FUN_00492360 | (se ChkSe) -> FUN_0049e630 full unregister: memset registry slot + release voice |
| 0x24 | FUN_00492470 | (fade ChkFade, vol ChkVol, se ChkSe) -> FUN_0049e660 play; err!=0 && err!=0x14 -> push 0; ok or 0x14 -> push (u32)(FUN_0049e6a0(se)>>16) = the per-slot DURATION constant (see 0x2F) |
| 0x25 | FUN_00492500 | (se ChkSe) -> FUN_0049e680 cancel current voice only (no state cleared) |
| 0x26 | FUN_00492530 | (fadeMs, se ChkSe) -> FUN_0049e690 arm ramp 2 on the SE block, target 0 (SE twin of 0x19) |
| 0x27 | FUN_00492560 | (f2 16.16, f1 16.16, param, file, archive, se ChkSe) -> CProcLoadSound(..., f1, f2) RetObj |
| 0x28 | FUN_00492650 | (f2, f1, param, name, se ChkSe) -> DCProcRgstrSound register existing SE, RetObj |
| 0x2C | FUN_00492730 | (vol, se) -> FUN_004c0290 write SE volume block A (+0x0C), recombine; 0 stored as mute |
| 0x2F | FUN_00492770 | (se ChkSe) -> push (u32)(FUN_0049e6a0(se)>>16) = speed-scaled total play DURATION (one word; no slot check; NOT a clock) |
| 0x30-0x7F | NULL (padding) | verified by raw dump of subtable 0x004FCB68 (2026-09-12): slots 0x30..0x7F are all-zero; dispatch hits the guarded fatal 無効なサウンド制御命令 $A0%02X (FUN_00492840). The earlier "0x60/0x61/0x64/0x65/0x66 = FUN_004927a0..00492800 pitch-analysis" mapping was wrong: those VAs are the CD handlers at slots 0x80/0x81/0x84/0x85/0x86 (CdOpen..CdGetMode); the pitch-analysis producer is Grp2 0x9D/0x9E/0x9F (FUN_0043e800 module) |
| 0xC0 | FUN_00492820 | (file) -> push FUN_0049e790(file) loose-file play result |

Validators: FUN_004a38c0 ChkVol 0..0x80, FUN_004a3920 ChkCh <0x10,
FUN_004a3810 ChkSe <0x80, FUN_004a3860 ChkFade 0..0x80 (same range as volume).

**String operand order (decompile-verified 2026-09-22: `FUN_00491d80` +
`FUN_0049e050`):** the first string pop is the file name, played directly
against the sound root (`FUN_0049df30(ch, DAT_0053d0e0, file, ...)`); the
second string pop is an archive path, used only as fallback (play result
0xC → open `archive` via `FUN_004730c0`+`FUN_00407730` and load the same
file name inside, primary root `DAT_0053d0e0` then `DAT_0053dd20`). Same
order for the SE loaders (0x20/0x21/0x23/0x27).

**Audio data format:** BGI "bw " blob = 64-byte header (u16 0x40, "bw  ",
u32 payload size, u32 uncompressed size, u32 rate 44100, u32 channels)
followed by **raw OggS** (BGM/SE alike). SE blobs may additionally be
wrapped in "DSC FORMAT 1.00" (out size at +0x14).

## Port implementation (updated 2026-09-23 — vendor volume-block model)

`src/audio.c` + `src/audio.h`: SDL audio device (44.1 kHz float stereo) with
a software mixer mirroring the vendor volume blocks — 16 BGM blocks
(`s_bgmVol`, vendor 0x0052a3c8) and 128 SE blocks (`s_seVol`,
0x005281c8), each with contributions A/B/C/D, two GetTickCount ramps
(stepped every mix callback), and the `FUN_004c18d0` combiner
(`atten = (0x200-A-B-C-D)/2.66666666` dB, any contribution ≤ 0 → mute,
`gain = 10^(-atten/20)`). Blocks boot at the vendor element-ctor defaults
(`FUN_004bf9a0` via dynamic initializer 0x004010c0/0x004010f0: A/B/C/D = 0x80
= unity, ramps inactive — see Sound_Subsystem_Internals.md §5 Boot state);
`Sound_Init` seeds every block accordingly. Play writes C=volume,
D=0x80, kills both ramps — no fade-in (matches vendor). Loop encoding
(FUN_004c05a0 param_6 bit0 = configure, bit1 = loop enable, stored at
decoder +0x68 by FUN_004c5bb0): 0x10/0x11 play once, 0x12's pop 0 = no
loop / nonzero = loop. Loop contract fully resolved 2026-09-26
(Sound_Subsystem_Internals.md): fill driver FUN_004c58d0 stops at
end-of-stream iff the loop query (box+0x68 for single; raw pair pop via
FUN_004c80f0 for pairs) reads 0, else rewinds to loop-start frame +0x6C
(always 0). The port's `loop = (pop != 0)` is exact for every pop value
on both 0x12 paths. Snd0.0x12 dual-source pairs chain intro A once →
body B in the mixer (`s_bgmPairWait`; [APPROXIMATION: the vendor keeps
both sources in one 0x9b8 decoder whose sequencing is not decoded]).
Pan register `(pan-0x40)*2` is stored (`s_bgmPan`) and the mixer folds it
into per-side gains exactly like the vendor: FUN_004c4630 applies
`IDirectSoundBuffer8::SetPan((v/128)*10000)` (hundredths of a dB; pan>0
attenuates the LEFT side, pan<0 the RIGHT; decompile-verified 2026-09-24
— the register is a STEREO PAN, not a playback rate; earlier
"resamples at 1 + stored/128" revisions were wrong). SE registration
captures the duration
scale `(u32)(65540.0/f2)`; 0x24/0x2F push `(u32)(duration>>16)`.
Decoders: bw->OggS via stb_vorbis (stb_vorbis_impl.h), RIFF WAV fallback,
DSC unwrap, linear resample safety path. Wired in `src/opcodes_snd0.c`
(PlayBgm 0x11/0x12 with pan operand, stop+replay 0x10, pause 0x14,
is-playing 0x15, A/B volumes 0x08/0x1C, ramp arms 0x16/0x18/0x19,
pan 0x17, SE load 0x20/0x21/0x23/0x27 with archive reads + f2, SE
stop 0x22 vs voice-cancel 0x25, SE play 0x24, duration 0x2F, SE fade-out
0x26, probe 0x00 -> 0x14, loose-file 0xC0 via Engine_PlaySound).
Vendor-byte oracle (2026-09-25): `tools/amachoco/oracle/vendor_oracle.py` +
`tests/test_oracle.c` pin the combiner (div 2.66666666 @0x004f0c08,
thresh 48.0 @0x004f0c10), the ramp stepper (1.0 clamp @0x00514cb8,
negative t allowed) and the Eval0 quantizer against 2289 generated
vectors; VolGain/StepRamp became vendor-exact that day (total-atten
clamp and now<t0 clamp removed).

## Grp2.0x9C TextDrawBitmapOp3 (2026-09-13, build 1140+)

Vendor slot VA 0x00491490 -> FUN_00491490: pops 21 words, validates bitmap
(FUN_004a3a50) then font (FUN_004a39d0), runs FUN_00404120 ->
FUN_0043a090 -> FUN_0043a140 -> FUN_0043ab20 (layout: SJIS/UTF-8 decode,
head control codes 0x02/0x03/0x0B flags, quote normalizers 0x04..0x08,
`<...>` tag skip, '\n' line break, kinsoku wrap) -> FUN_0043e6a0 (align
1=center 2=right) -> FUN_0043e3d0 (blit loop).
(Font selection/cache/rasterization beneath FUN_00404120:
`docs/amachoco/specs/Font_Text_Engine.md` — glyph masks are 8bpp gray cells.)

**PUSH contract (decompile-verified):** the pushed value is the LINE count
(FUN_0043ab20 writes its line counter local_1d60 through param_4 -> handler
local_110 -> FUN_0044c300), NOT the glyph count.
Pop order (disassembly-re-verified 2026-09-29; the decompiler DROPS pop14 —
its [EBP-0x130] store feeds FUN_00404120's [EBP+0x40] arg — so the earlier
decompile-based table was missing the color):
pop1 discard; pop2 cfg opacity 0..256; pop3 cfg SHADOW/OUTLINE color; pop4
cfg y%; pop5 cfg x%; pop6 cfg mode 0/1/2 (plain/shadow/outline); pop7-10
vendor params; pop11 font width %; pop12 font height px; pop13 font id
(ext0 registry); **pop14 FACE COLOR**; pop15 RESOLVE style spec; **pop16
draw-now flag** (FUN_0043a140 "if (param_8 != 0)" gates the FUN_0043d770
draw pass; layout always runs — NOT line spacing); pop17 ruby WCHAR*;
pop18 RESOLVE text; pop19 Y; pop20 X; pop21 bitmap id.

**Color plumbing (decompile-pinned 2026-09-29):** FUN_00491490 builds the
cfg record via FUN_0043a320(out, mode=pop6, a=pop5, b=pop4, c=pop3, d=pop2)
→ cfg[0]=mode, [1]=x%, [2]=y%, [3]=shadow color, [4]=opacity. The face
color pop14 flows FUN_00404120 -> FUN_0043a090 (param_14) ->
FUN_0043a140 (param_16) -> FUN_0043d770 (param_3), which passes it per
glyph to the tint kernel FUN_00409d60. Global overrides: DAT_00525bd4 !=
0xFFFFFFFF replaces the face color; DAT_00525bd8 != -1 replaces the shadow
color. **The tint kernel is 0xRRGGBB**: the 32bpp path stores
`color & 0xffffff` verbatim into the A8R8G8B8 glyph surface (bits 16-23 =
R), for both the face pass (FUN_0043d770) and the shadow pass
(FUN_0043ff80 cfg[3]). 0x90's traced 0xFEFB8F therefore renders cream
(254,251,143). The earlier "0xBBGGRR" label was wrong.

**Measured (capture 2026-10-01, traces/capture; supersedes the 2026-09-29
read):** all six menu-caption 0x9C calls (ticks 953894 etc., PUSH 1 each)
OBSERVED (two captures agree; second = traces/capfix 2026-10-02 with the
corrected l-hook columns): the glyph tint kernel FUN_00409d60 never fires
(g rows = 0); the l rows show FUN_0043e3d0 running per call against a
work surface (336/288/384/144/336/264 x24, fmt 2) with a first line node
at x=y=0 whose EMBEDDED surface (node+0x24) is an allocated 48x36 fmt-2
cell — pitch 192, exactly the font-engine standard cell (2-em width 48,
h*3/2 height 36). The cell's pixel CONTENTS were not logged (unknown
whether coverage was staged into it); the first capture's "w=h=0" reading
was a snooper l-hook misread (np[9] dereferenced as a struct pointer —
fixed; np[9..13] now log pixels/pitch/w/h/fmt, validated by capfix).
MECHANISM (consistent with every observable): the resolved GDI face has
no SJIS kana/kanji coverage, so no tinted glyph ever reaches the work
surface — the blit contributes nothing.
Result: slots 6154..6179 stay empty, the caption sprite blits an
empty bitmap, and the strip shows base art only (numeric band analysis:
non-glyph strip pixels = the same left→right art gradient as the port's
background). Root cause of the old 2237-px strip diff: the PORT resolved
the same face to msgothic.ttc and rasterized the kana. Port fix:
`Font_HasGlyph` coverage gate in Opcode_Grp2_TextDrawBitmapOp3 — when the
resolved face covers no printable codepoint, skip rasterization and push
the decoded line count (font.c maps the OEM "Terminal" face to the
kana-less consola.ttf; a missing file degrades to the same no-op).

Font sizing: FUN_00403a20 builds the GDI font with (name, height=pop12,
width%=pop11); fullwidth advance = lineHeight (FUN_0043a420), halfwidth =
lineHeight/2; lineHeight = font[100]*font[0x60]/100 (FUN_0043d6f0).

**Port:** `src/font.c` (stb_truetype glyph cache; face name normalized
fullwidth->ASCII, mapped to msgothic.ttc/meiryo.ttc/msmincho.ttc/YuGothM.ttc
— and the OEM "terminal" face to kana-less consola.ttf per the staging
gate above — from OPENBGI_FONT_FILE / OPENBGI_FONT_DIR /
/mnt/c/Windows/Fonts / /usr/share/fonts; other unknown faces fall back to
msgothic.ttc) +
`src/textdraw.c` (decode, control codes, tag skip, per-glyph records with
absolute pen X, align modes, shadow/outline passes, straight-alpha RGBA
blend). Handler wired in `src/opcodes_grp2.c`; missing bitmap/font
degrades to decode-only line count.

**Layering fix (same build):** Renderer_DrawScreen now walks ONE unified
priority-sorted object list (sprites + window screens), priority ascending
and, on ties, older-created objects on top. The previous two-pass order
(sprites then ALL screens) let later-created screens cover older sprites.
Open item: sprite anchor semantics with flags=1 (`FUN_00445840`) not yet
decoded.

---

## Grp2 closure 2026-10-11 — the last 15 slots

All 44 populated slots of subtable `0x004FC768` now have stated contracts. The sections above
covered 29 (28 headers + the 0x9C section); `0x97` was contracted via the `Grp1.md` cross-ref
(identical storage to Grp1's text-layout op). The 15 below were decoded from a fresh dump
(`/tmp/grp2_table.json`) — every handler VA dump-verified, machine-checked zero mismatches.
Port refs are `src/vm/ops_gfx2.c`; the port registers all 15.

### Ripple / vector-distance definitions

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x00 | `FUN_004900B0` | `FUN_0046BF60` → `FUN_0040A630` | `no, period, amplitude, count, rings`: define radial ripple; impl result `0x10` → throw `DAT_005136FC` | `DefineRipple` ✓ shape; port clamps zero period/count/rings to 1, vendor has the `0x10` throw arm (trigger unverified — probe before relying) |
| 0x01 | `FUN_00490160` | `FUN_0046BF80` → `FUN_0040A800` | `no, period, amplitude, fadeIn, fadeOut, count, rings` (7); same `0x10` throw | `DefineRippleEx` ✓ shape |
| 0x10 | `FUN_00490230` | `FUN_004059B0` | `slot, type, cx, cy, range`: fill radial vector-distance map; errors `0x80000001` → `DAT_0051083C` (no bitmap), `0x80000003` → `DAT_00513670` (not a VD map), `0x80000009` → `DAT_00513644` (bad type) | `VecDistRadial` ✓ exact |
| 0x11 | `FUN_00490300` | `FUN_00405B50` | `slot, type`: linear variant; errors `1/3/0xA` → `DAT_0051083C`/`DAT_00513670`/`DAT_00513618` | `VecDistLinear` ✓ (note: linear's bad-type code is `0xA`, radial's `0x9`) |

### Image-synth helpers

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x15 | `FUN_004904A0` | bare `CALL FUN_004021C0` → `FUN_00458450(&DAT_0058D8A0)`, `XOR EAX; RET` | no operands, no result, returns 0: clears the image-synth cache area | `PreloadClear` ✓ (port is a documented no-op; vendor actually clears) |
| 0x18 | `FUN_00490530` | `FUN_00404340` | `dst, src`: new 8-bit gray bitmap of src's luminance; errors `9` → `DAT_00513810`, `10` → `DAT_005137DC` | `ToGray` ✓ shape |
| 0x19 | `FUN_004905B0` | `FUN_00404350` | `slot` → ok: invert 8-bit gray in place | `InvertGray` ✓ |
| 0x1C | `FUN_00490820` | `FUN_004A3A50`+`FUN_004A39D0` → `FUN_00403AA0` | `bmp, x, y, str, fontNo, size, widthPct, bold, prop, colour` → measure; errors `1/2/3/4` → `DAT_0050FAA8`/`DAT_005103E0`/`DAT_005103B4`/`DAT_0050FB24` | `Text` ✓ exact |
| 0x1D | `FUN_00490990` | `FUN_00403B20` | as `0x1C` + `spacingPct` (11 operands) → line count; same error map | `TextEx` ✓ exact |
| 0x1E | `FUN_00490B20` | `FUN_00403F60` | `bmp, x, y, str, fontNo, size, bold, spacing, colour` (9) → width; errors `0x80000000` → `DAT_00513894` (direct throw), `1/3/4` as above | `TextMono` ✓ (vendor's extra `0x80000000` arm is not in the port's switch) |
| 0x1F | `FUN_00490C90` | `FUN_00402540` | `slot, path` → r: decode a loose Windows BMP into the slot (64 MiB scratch, `FUN_00470530` decode, `FUN_00402590` install); raw decoder result pushed, `-1` unreadable | `LoadLocal` ✓ exact |

### Window layer draws and styled text

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x89 | `FUN_00490D40` | `FUN_004A3A50`+`FUN_004A3B40`+`FUN_004A3CC0` → `FUN_0046CD50` | `h, x, y, bmp, effect, level`: blit into the frame layer; errors `1` → `DAT_0050FB24` (bmp), `2` → `DAT_00513848` (screen-mode mismatch), `0xFFFFFFFF` → `DAT_00511CA0` (bad window) | `WindowDrawToFrame` ✓ exact |
| 0x8D | `FUN_00490ED0` | `FUN_0046CF70` | identical shape into the text layer | `WindowDrawToText` ✓ exact |
| 0x91 | `FUN_00491110` | `FUN_0043A320` (Text_MakeStyle) → `FUN_0046D100` | `h, str, colour, parseTags, rubyColour, hang, shadowOn, shadowDx, shadowDy, shadowColour, shadowLevel` (11): immediate styled window text draw; errors `1` → `DAT_00511F38` (window has no font), `0xFFFFFFFF` → `DAT_00511CA0` | `DrawTextStyled` ✓ exact |
| 0x98 | `FUN_004912B0` | `FUN_0046D220` → `FUN_00437FA0` | `code, bmp, x, y, w, h`: give private text code `0xFF01-0xFFFF` a picture region; all six operands forwarded (disassembly-proven — the decompiler hides two in EDX/ECX); errors `0x80000002` → `DAT_00511668`, `0x80000006` → `DAT_00513944` (sprintf takes code+bmp), `0x80000007` → `DAT_00513910` | `TextSetCharImage` ✓ exact |

## Grp2 port 2026-10-12 — 8 registered, decode corrections, 2 deferred

All eight land in `ops_gfx2.c` in one `{GEN_1_669, GEN_1_669}` block
(amachoco-only attestation), with support code in `bmpops.c`
(`BmpOp_ColorReplace`, `BmpOp_ShadowMask`), `mgr/generic.c` +
`gfxcall.c` (`Gfx_ObjDelete` / `GfxCall_ObjDelete`), and three new
messages in `msg.h` / `tools/messages.txt` (`MSG_BAD_OUTLINE_WIDTH`,
`MSG_BMP_SRC_PIXEL_MODE`, `MSG_BAD_PARAM_NUM` — JA bytes taken from the
binary at 0x1122B8 / 0x112128 / 0x1122E0).

- **0x13** `FUN_00402900` kernel pinned: mode 1 (RGB32) compares
  `(p & 0xffffff) == (src & 0xffffff)` and writes `dst & 0xffffff`
  (the alpha is zeroed); mode 2 (ARGB32) with `(src & 0xff000000) == 0`
  is a 24-bit match that keeps the pixel's alpha; any other ARGB32
  source is an exact 32-bit word compare/replace. The handler pushes
  the raw kernel result (1 no bitmap, 2 not a 32-bit mode).
- **0x1B** the stamp kernel geometry is disassembly-pinned
  (`FUN_004128f0`, the decompile loop attribution is garbled): per
  alpha≠0 source pixel, a saturating byte-add rectangle of (r+5)×(2r+1)
  at (+4, +8−r) — r=1 6×3, r=2 7×5, r=3 8×7 (lane pattern verified by
  the PSRLQ/PSLLQ shift arithmetic). The tail is the FUN_0040b6b0
  dispatch (the vendor's own effect table) case 7 at level 0x100: the
  mask is erased by the source's own alpha, so the result is the glow
  around the sprite. `FUN_0040b1c0(dst, NULL)` is the explicit
  clear-to-0 (the port's `BmpMgr_Create` does not zero — caught by the
  smoke). `FUN_00412880` guard returns, mapped by the handler:
  missing source 0x8000000a, `r−1 > 2` unsigned 0x80000018, dst not
  GRAY8 → 7, size guard → 8, src not ARGB32 0x80000011.
- **0x31** `FUN_0044ad90` returns 0 deleted / 0xff not found; the
  handler pushes the negation. The port tries the nine class tables in
  `Gfx_FindObject` order (sprite, filter, effector, map, window,
  particle, rain, knob, group).
- **0x94** `FUN_0043a6b0` walks the capture store `DAT_0058d894`; no
  port capture subsystem exists, so the store is empty and 0 is pushed
  (buffer untouched) — the vendor's own not-found path.
- **0x99** pop order pinned (4 scalars `FUN_0044C2E0` then 3 resolves
  `FUN_00498DC0`): bold, widthPct, size, fontNo, text, &count, &recs;
  `FUN_00403A20` remaps the inner codes to 0x80000001 (size ∉ 4..200),
  0x80000002 (width ∉ 25..200), 0x80000003 (face), pushed raw. The
  port measures with its own rasteriser (A = first inked column, B =
  inked width, C = `Font_GapFor2` gap − gap/2, spaces {0, cw/2 or cw,
  0}): documented divergence — the vendor reads GDI's unhinted ABC.
- **0x9B** ids 0x100 (the last-draw pair `DAT_0052EFE8/EFC`, writer
  `FUN_0043A090`) and 0x101 (the scalar `DAT_0052F020` of the text-draw
  paths); the port has no writers, so statics read 0; unknown ids
  throw 無効なパラメータ番号 [ %d ] (new `MSG_BAD_PARAM_NUM`).
- **0xF5 / 0xF6** slot guards map 0x80000001 → pushed 1, 0x80000004 →
  pushed 4; with no video playback every slot is "no texture", so the
  stubs push 1 (the `92 F2`/`92 F4` convention).
- **Deferred**: `0x3D` (pick under cursor: the vendor walks a z-ordered
  snapshot `FUN_0044A3B0`; the port compositor exposes no object
  iteration) and `0x95` (window property +0x3a0: single reader
  `FUN_00431480`, single writer `FUN_00431470` at 0x00431476; the two
  callers are the `CDspObjWindow` ctor `FUN_0042FC90` (stores 0) and
  the window text draw `FUN_0043A8D0` (the last glyph's ABC record ×
  `FUN_00431370`/`FUN_00431610`, gated by `DAT_0052F030`) — the port's
  window text layer does not maintain it).

Host smoke `/tmp/grp2_smoke.c` → `/home/khoi/grp2_smoke` (real
`ops_gfx2.c` + `checks.c`, gfx closure as objects, a fake OS font with
deterministic glyphs): 40 checks — "GRP2 SMOKE ALL PASS".

## Snd0 port 2026-10-12 — 3 registered, combiner already exact, 3 deferred

- **The four-register combiner was already ported.** The vendor's
  per-channel level is `FUN_004c18d0`: attenuation =
  `(int)((0x200 − A − B − C − D) / 2.66666666)` (= ×0.375, 0.375 dB
  per step), forced to 0x80 (silence) when any register ≤ 0; the
  registers are the block at 0x0052a3c8 + ch·0x44 — A=+0x0C ("A0 08"
  master), B=+0x10 ("A0 1C"), C=+0x28, D=+0x40. The port's
  `Record_Level` (`src/snd/wm/record.c`) implements the same law over
  `master/aux/volume/fadeLevel`, including the ≤0 force as the
  `level < 0x30 → 0x80` clamp (a zero register contributes
  128·0.375 = 48 ≥ 0x30). No new combiner work was needed — only the
  missing writer.
- **0x1C** `FUN_00492190`: pops (vol, ch) via `ChkVol`/`ChkCh`, then
  `FUN_004c0150` clamps vol ≤ 0x80 and writes register B (+0x10 of
  the block, `DAT_0052a3d8` = base + 0x10). Ported as
  `Wm_BgmSetAuxVolume` (`src/snd/wm/bgm.c`, writes the previously
  never-written `aux` field) + `Bgm_SetAuxVolume` (`src/snd/sound.c`)
  remembering `gBgmAuxVolume[BGM_CHANNELS]` across the mute, reset by
  `Sound_ResetVolumes`, re-pushed by `Sound_ApplyMasterVolumes` —
  mirroring the A0 08 master exactly. Handler
  `Opcode_Snd_SetPitchChannelVolume` (`src/vm/ops_snd.c`).
- **0x2C** `FUN_00492730`: pops (vol, se) via `ChkVol`/`ChkSe`, then
  `FUN_004c01c0` writes the SE slot's master register — the same
  register "A0 09" writes. Ported as `Opcode_Snd_SetSeVolume` →
  `Se_SetMasterVolume` verbatim.
- **0x2F** `FUN_00492770` pushes `(u32)(FUN_0049e6a0(se) >> 16)`;
  `FUN_0049e6a0` reads the SE registry at 0x00585c00 + se·0x40
  (d3 = sample count, d4 = rate; +0x3C holds the duration stamp
  `(u32)(65540.0/f2)` set at load) and computes
  `(u64)((d3·1000.0/rate)·stamp)`. The tree's SE loads are all
  "A0 20"/"A0 21" (f2 = 1.0, stamp 65540: f = 1.000061, so a 1-second
  effect pushes exactly 1000). Ported as `Se_GetPlayDuration`
  (`src/snd/sound.c`), computed from the public `gSeDesc` doubles
  (frames d[3], rate d[4]; rate 0 → 0) — vendor-exact, no int-ms
  truncation delta. Handler `Opcode_Snd_SeGetPlayDuration`.
- **Table rows**: `0x1C 0x2C 0x2F` in `{GEN_FIRST, GEN_LAST}` — the
  A0 family never changed across generations.
- **Deferred**: `A0 23` `SeNewLoadSound` (`FUN_00492390`, speed fixed
  2.0 → +0x660) and `A0 27` `SeNewLoadSound2` (`FUN_00492560`, both
  floats from the script): the vendor's deferred-proc loader
  (`CProcLoadSound` base `FUN_00441250`) plays at a script-set rate;
  the port's BW loader burns gain/fade into samples and has no rate
  knob. `A0 28` `SeRegister` (`FUN_00492650`, DCProcRgstrSound)
  registers an already-present SE object — the port has no
  registration-only model. All three also assume the vendor's 0..127
  SE numbering; the port pool is 64 slots (`SE_SLOTS`, `CheckSeSlot`
  raises above 63 — the standing pool decision).

Host smoke `/tmp/snd0_smoke.c` → `/home/khoi/snd0_smoke` (real
`ops_snd.c` + `sound.c` + `record.c` + `checks.c`, Wave Master entry
points as recorded stubs): 26 checks — table rows, pop orders, all
four validators, the 0.375 combiner values (0 / 24 / 0x80 / 0x80),
the 2F pushes (1000 / 500 / 0), and the mute/restore interplay of the
aux register — "SND0 SMOKE ALL PASS".

## Grp2 of the Aokana line (aokana_1685.exe, x64) — 0E, 0F

The per-font extended glyph information: the x64 font manager
(`DAT_1401e8d58`, the inner manager at +8) keeps a list of 0x80-byte
entries at mgr+0x190 — the face name at +0, the two 16.16 scales at
+0x60 / +0x64, the two 16.16 offsets at +0x68 / +0x6c, the spacing at
+0x70, next at +0x78 — and its window list at mgr+0x110 (a window's
face name at +8). Handler VAs: the subtable-92 slots at
`0x1401625d0`; master dispatcher `0x1400e4fa0`.

| Op | Handler | Stack (script order) | Contract |
|---|---|---|---|
| 0E | `0x1400e4d10` | name, count, rec → | count other than 4 / 5 → fatal 0x80000009 無効なパラメータ数 [ %d ] が指定されました; a count of 5 reads rec[4] as the spacing, a count of 4 stores 0. Validation `FUN_140069890`, in order: the spacing (uint)(v + 0x10000) > 0x20000 → 0x80000007 無効な文字間隔の調整値 [ %.03f ] が指定されました (the 16.16 value as a float); all-zero (sx, sy, dx, dy) is the plain default; the scales (uint)(v − 0x10000) > 0x10000 → 0x80000005 無効な倍率 [ 0x%05X , 0x%05X ] が指定されました (rec[0], rec[1]); the offsets above (int)(65536.0 − 2^32 / scale) → 0x80000006 無効な座標 [ 0x%05X , 0x%05X ] が指定されました (rec[2], rec[3]), the x bound from the y scale when the x scale is 0. Then `FUN_14006c040`: an unknown name CREATES the entry; an equal one is re-applied (`FUN_14006bf70`); a changed one updates and rebuilds the matching windows (their +0x78 text state destroyed, rebuilt by `FUN_14006b730` / `FUN_14006ab30`). Void |
| 0F | `0x1400e4c50` | name, spacing → | The spacing part alone: checked as 0E's (0x80000007) BEFORE the lookup, then `FUN_14006bf70` → `FUN_14006bf20` — an unknown name is the fatal 0x80000008 指定されたフォント [ %s ] の拡張情報は登録されていません; else the spacing is set and applied to the matching windows (`FUN_140069a90`). Void; the face must have been registered by an earlier 0E |

Port (`src/vm/ops_gfx2.c`): the values live in a process-global store
(the vendor's manager is process-global too); the port's windows hold
font numbers, not face names, so there is nothing to rebuild — the
update path just stores. 0E creates on any name exactly as the vendor
does. The scale / offset checks are 91 0E's (`MSG_BAD_FACE_SCALE` /
`MSG_BAD_FACE_COORDS`, the same [ 0x%05X , 0x%05X ] messages); the
spacing, the count and the not-registered fatals are literal English
messages (the vendor's 無効な文字間隔の調整値 [ %.03f ], 無効なパラメータ数
[ %d ] and 指定されたフォント [ %s ] の拡張情報は登録されていません).

Mask spans (`kOpset`): 0E 0x7c000000 = GEN_1_667 .. GEN_LAST, 0F
0x40000000 = GEN_1_685 .. (one generation).
