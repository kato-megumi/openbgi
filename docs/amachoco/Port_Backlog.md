# Port backlog — amachoco profile on the upstream-shape tree (2026-10-11)

Machine audit of what an amachoco-profile run of this tree stubs. Three
sources joined per opcode: the generated availability bits
(`src/vm/opset.c`, compiled driver — no text parsing), the registration
rows of `src/vm/ops_*.c` (`OpEntry_t` ranges covering `GEN_1_669`), and
the vendor ground truth of the census dumps (`/tmp/tables.json`,
`/tmp/ext3_table.json`, extended for MASTER `0x60-0x7F` from
`Master_Ops.md`, whose rows are machine-diff-proven against the
decompile). Scratch: `/tmp/audit669.json`, `/tmp/opset669.txt`.

## Result

- **0 contradictions** between the opset bits and the amachoco census:
  no op the vendor binary executes is marked unavailable, and every
  "not implemented" stub below is an op the generation really defines.
- **201-op backlog** at the audit; **186 after 2026-10-11** (Grp0 −3,
  MASTER −15 — see the dated bullets below); **178 after the Sys0 leg
  of 2026-10-11** (Sys0 −8); **156 after the Sys1 leg of 2026-10-11**
  (Sys1 −22); **153 after the Grp0 leg of 2026-10-11**
  (Grp0 −3; the previously published "143" was an arithmetic slip —
  156 − 3 = 153, which is also what the family table sums to);
  **144 after the Grp1 leg of 2026-10-11** (Grp1 −9); **136 after the
  Grp2 leg of 2026-10-12** (Grp2 −8); **133 after the Snd0 leg of
  2026-10-12** (Snd0 −3); **129 after the Ext0 leg of
  2026-10-12** (Ext0 −4); **124 after the Ext1 leg of 2026-10-12**
  (Ext1 −5); **105 after the Eval0-A leg of 2026-10-12**
  (Eval0 −19, sub-system A only): vendor slot
  populated,
  engine serves the
  "not implemented" stub on the 1.669 profile. 40 of them are Ext3
  (whole family) plus Eval0 sub-systems B/C (`0x40 0x41 0x60-0x6A
  0x70-0x72 0x74 0x75 0x78-0x7B 0x80 0x81 0x84 0x87 0x88 0x8A 0x8C
  0x8D 0x8E` — the A-table is registered since the 2026-10-12 leg);
  the rest are scattered ops, most documented with
  full contracts in the census specs (`Master_Ops.md`, `Sys0_Ops.md`,
  `Sys1_Ops.md`, `Grp1.md`, `Sys0_Grp0.md`, `Grp2_Snd0.md`, `Ext0_Ops.md`,
  `Ext1_Ops.md`, `Eval0_Ops.md`, `Ext3_Ops.md`). The old flat-engine
  line (branch with the amachoco engine work) implemented many of these
  cherry-pick. The re-port wave of 2026-11-28 closed this tree's
  list: 109 registrations later (the wave bullet below), nothing
  stubs at 1.669 — `--list-missing` prints only the 38 vendor-empty
  slots of the no-op class; at 1.685, 95: those 38 plus every
  1.678/1.685 birth, none with a handler.
- Grp0's share dropped from 16 to 13 on 2026-10-11: `0x92`, `0xC4`,
  `0xC5` registered (`Transition_Engine.md` §12a).
- MASTER's share dropped from 16 to 1 on 2026-10-11: `0x44 0x45
  0x55-0x5B 0x5D-0x5F 0x64 0x65 0x7C` registered in `ops_base.c` with
  vendor semantics (disassembly-pinned pop orders, the CVTPS2DQ + 0x40
  snap finaliser, the Newton-refined reciprocals; `SnapFix`/`RefineRcp`
  in `ops_base.c`). ~~`0x77` (config getter, `FUN_0044a200`) stays
  unported: it reads the game-config block at `DAT_0053E968+0x85c..`
  that only the unported Sys0 `0x26`/`0x27` write — one cluster, port
  together.~~ Corrected 2026-10-11 (Sys0 leg): `Sys0 0x26/0x27` are
  file ops (ListDirs / MoveFile, now ported) and never wrote that
  block. `FUN_0044a200` actually reads **scene-controller internal
  counters** in `DAT_0053e968` (the 0xA40-byte display-object manager,
  ctor `FUN_00449940`): the live count of each family — id 0 sprites
  `+0x85c`, 1 filters `+0x884` (`Renderer_Present_Chain.md`), 2 effectors
  `+0x8ac`, 3 maps `+0x8d4` (`Sys0_Grp0.md`, the Grp0 0x70 gate), 4
  landscapes `+0x8ec` (`Grp1.md`, the Grp1 0x70 gate), 5 message windows
  `+0x934`, 6 screens `+0x95c`, 7 rain screens `+0x984`, 0x10 groups
  `+0xa0c`, 0x11 groups B `+0xa34`; unknown id → −1. Ported 2026-11-28:
  `Gfx_SceneCount` (gfxmgr.c) answers each id from the port's family
  counters (id 4 answers 0 — no instruction of the port creates a
  landscape). That closed the backlog on the module tree this census
  counted; in THIS tree the re-ports land one by one (`0x77`, then
  `0x44` `Opcode_VecLen` the same day), and `0x45 0x55-0x5B 0x5D-0x5F
  0x64 0x65 0x7C` are still to re-port. `0x7C` (Shift-JIS font chooser, `EnumFontFamiliesExW` +
  list dialog) logs and pushes 0 ("no selection") — no host font dialog
  in this tree. The same commit widened `0x43`/`0x7E` with single-gen
  1.669 rows: the amachoco census proves both exist there, upstream
  tags them 1.69/472 (see `Findings` in the census). Host smoke: all
  14 handlers exercised push-order-exact through the real handlers
  (harness `#include`d `ops_base.c`; "ALL PASS").
- Sys0's share dropped from 8 to 0 on 2026-10-11: `0x03 0x09` read the
  new frame-time diagnostics (`Display_FrameTick`/`Display_LastPresentMs`
  in `src/sys/present.c`, ticked once per pass from `Vm_FrameServices` —
  the vendor writes from its render loop); `0x26 ListDirs` mirrors
  `ListFiles` over `OS_FindFirst` (dirs only, "."/".." skipped, −1 at
  the first non-fitting name); `0x27 MoveFile` → `OS_FileMove`;
  `0x9E/0x9F` push 1 (the decode-request queue registry has no port
  counterpart — loads run synchronously, so every id is unknown, the
  vendor's own absent-id answer); `0xCF` logs once and continues (the
  original spawns a THREAD_PRIORITY_HIGHEST worker around the in-game
  text compiler; this tree has none — games ship `.bp`, bpasm builds
  offline); `0xEA` formats the uninstaller message with
  `Engine_ProductName` (no bounds check, as the original). Rows carry
  the opset spans (0x03 = 1.640+, 0x09 = 1.553+, 0x26 = 1.588+,
  0x27/0xEA = 1.494+, 0x9E = 1.616+, 0x9F = 1.653+, 0xCF = 1.588+).
  Host smoke: 14 checks through the real `ops_sys.c` + `present.c`
  (pop orders, ring newest-first + 600-wrap, overflow/NULL/max paths,
  move arg order, queue/decode stubs, message text) — "ALL PASS".
- Sys1's share dropped from 47 to 25 on 2026-10-11: 22 registered in
  `ops_sys81.c`. `0x04` stores the raw code page (accepted 50..0xEA60,
`FUN_004A50D0`); `0x07`
  serves the five 8-byte system strings (all 0xFFFFFFFF at rest, as in
  the original); `0x08/0x09` → `OS_UserName`/`OS_ComputerName` (0x101 /
  0x10 bytes, nothing pushed); `0x1B` stores the write-only 36-entry
  tuning table; `0x27` → `TextSniff`; `0x2C` fills three SYSTEMTIMEs
  from `OS_FileGetTime` (all three get the last-write time — the
  original reads creation/write/access separately; civil-from-days
  conversion in `ops_sys81.c`); `0x36` the 26 drive types remapped
  fixed 1 / removable 2 / remote 3 / CD-ROM 4 / RAM disk 5, pushing the
  known count; `0x38` the installer file dialog through
  `OS_FileDialog` (first description/pattern pair only — the OS layer
  takes one filter line; pop order `kind, dir, title, patterns, descs,
  count, out` is disassembly-pinned); `0x3C` → `FileExists(NULL, ·)`;
  `0x44/0x48` spawn a child thread on a copy of the boot thread's code
  image (a synthetic `ProgramHeader_t` over `min(codeSz, codeUsed)`
  bytes, start IP = the popped `ip`, `ref` ignored as in the original,
  sizes of 0 and `ip >= codeSz` are script errors); `0x61` reads the
  `0x63` fit mode; `0x68` stores the inactive-update flag (the tree
  always pumps); `0x69` consumes the PrintScreen hot-key call (no host
  hot-key layer); `0x6A/0x6B` keep and read the text of the first
  script error after the request (`Error_KeepText`/`Error_GetText` in
  `src/core/error.c`, captured in `ThrowScriptError` — the original
  captures it in its catch block); `0xB7` splits a string into 16-bit
  units through `TextGetCharMode` (codes beyond U+FFFF truncate to
  their low word, as in the original); `0xB8/0xB9` the memory search
  (`MemSearchMatch` mirrors `FUN_004A16D0`: sizes 1/2/4 compare as
  values, 8 compares its low dword plus a full-width equality test,
  sizeMode > 3 signs the ordered comparisons; ops 0 equal, 1 unequal,
  2/3 threshold bit clear/set, 4..7 less/less-eq/greater/greater-eq;
  bit 16 requires a non-zero element); `0xEC/0xED` the single-instance
  mutex (`OS_InstanceMutexCreate`/`OS_InstanceMutexRelease`, node
  registry, duplicate instance → 0). Rows carry the opset spans
  (0x04 = 1.662+, 0x07/0x36 = 1.616+, 0x08/0x09/0x2C/0x3C/0x69/0xB7 =
  1.573+, 0x1B/0x44 = 1.599+, 0x27/0x48 = 1.653+, 0x38 = 1.553+,
  0x61/0x6A/0x6B/0xEC/0xED = 1.547+, 0x68 = 1.535+, 0xB8/0xB9 =
  1.640+). Deferred 25, with blockers: `0x16/0x17` cursor-trail
  recorder (producer `FUN_00475ae0` on WM_MOUSEMOVE, definer
  `FUN_00475D10`, sampler `FUN_00475E40` — needs the input-layer hook);
  `0x1D` + `0xD0-0xD5` the object-property/stream-object subsystem
  (`FUN_0046add0` aggregates vtable+0x24 rect queries over
  `DAT_0053c904`; `FUN_0044EE80..0044F0E0` undecoded); `0x28-0x2B` the
  name registry + async read queue (`FUN_00431e20`/`FUN_00431ed0`/
  `FUN_004014e0` and the worker side undecoded); `0x2D` file-time set
  (needs an open-for-write-without-truncate OS API); `0x2F` temp path,
  `0x32/0x37` disk space, `0x3D` volume label, `0x3E` device power
  enumerate API); `0x80` gdb-3.00 image parse — DONE 2026-10-13:
  `src/sysobj/database.c` now reads and writes the `"BURIKO GDB 3.00"`
  layout (banks, thread names, counted flag groups) per
  `specs/BGI_gdb_Save.md`; `0xB0` char-pair matrix (`FUN_004A0A60` undecoded);
  `0xE0` elevated launcher (no OS API); `0xF2` installer object (13
  operands, out-of-scope internals); `0xEA` (`FUN_004AD8A0` scramble
  undecoded). Host smoke: 40+ checks through the real `ops_sys81.c` +
  `error.c` (pop orders incl. the disassembly-pinned `0x38`/`0x2C`/
  `0x44` orders, FILETIME→SYSTEMTIME for 1970-01-01 and 2024-01-01,
  drive remap, dialog arg pass-through, code-image child spawn +
  error paths, error-text first-wins, UTF-16 split, the full
  comparator matrix incl. signed/size-8/flag-16, mutex registry) —
  "SYS1 SMOKE ALL PASS".
- Grp0's share dropped from 13 to 10 on 2026-10-11: 3 registered in
  `ops_gfx0.c` (`GEN_1_669` spans, amachoco-only). `0xC1` is a
  name-availability check over an archive: 1 free, 0 taken with the
  stored entry name copied out, 0 with the buffer untouched when the
  archive cannot be opened (the original formats a `"#%03d"` name from
  an unpinned register there — documented divergence); needs the new
  `ArcMgr_EntryNameFor` in `arc.c`/`file.h` (list archives ask their
  members). `0xC2` recreates `dst` with `src`'s size and pixel mode and
  fills it: direction 0 = horizontal mirror, 1 = vertical flip (pinned
  from the `FUN_00406110` disassembly: per-pixel backwards walk vs
  whole-row bottom-up). `0xC3` recreates `dst` at half size with the
  2x2 box average `pavgb(pavgb(tl, bl), pavgb(tr, br))` (`FUN_00405c30`
  + `FUN_0041dd60`; pixel modes 1/2 only, other modes skip the copy
  silently; an odd width reads the next row's first byte exactly as the
  packed vendor rows do). Deferred (10): `0x5D` projection sprite
  (20-operand `FUN_00445E10` build undecoded); `0xC0`/`0xC7` BG-format
  file load / image load with cache-back (vendor's own 16-bit-header
  format + body decode `FUN_00402bc0` and the image-buffer parse
  `FUN_00402790` undecoded; the port's `BmpOp_LoadLocal` is
  Windows-BMP only); `0xC6` decode-request queue (`FUN_00458300`
  registers a block for the decode worker — same missing-subsystem
  blocker as Sys0 `0x9E`/`0x9F`); `0xC8` 18-operand generator
  (`FUN_004102d0` undecoded); `0xCA` aspect-preserving cover fit
  (needs the scaled-blit sampling rule of `FUN_00410f60`);
  `0xCC 0xCD 0xCE 0xCF` tone-curve / effect / encode pipeline (no port
  counterpart subsystem). Host smoke: 33 checks through the real
  `ops_gfx0.c` + `bmpmgr.c` + `bmpops.c` + `arc.c` + `file.c` +
  `error.c` (a real ARC20 archive on disk, the mirror/flip kernels on
  pixel data, the exact pavgb chain incl. the chained-rounding tell,
  odd-width/odd-height edges, the direction/too-small error paths) —
  "GRP0 SMOKE ALL PASS".
- Grp1's share dropped from 24 to 15 on 2026-10-11: 9 registered in
  `ops_gfx1.c` (`GEN_1_669` spans, amachoco-only attestation).
  `0x03` appends to the vendor trace stream (`FUN_0048B900`,
  `DAT_0052F0D0`); the port logs through `Dbg_Log` and pushes 0, the
  same treatment as Grp0 `0x7C`. `0x0A` is a magic-key config setter
  (`FUN_004088D0`): exactly two keys exist — `0x01220000` → the MMX
  blend gate `DAT_0052CD04`, `0x80111600` → the MMX bilinear-scaler
  gate `DAT_0052CCE0` (both stored-only statics here; the port has no
  SIMD paths) — push 1 stored, 0 for any other key (vendor returns
  `0x19`). `0x0B` stores the present-chain tracer gate
  `DAT_00526604` (`FUN_00497F20`), `0x0C` the CFontDx rasterizer
  selector `DAT_0052CD40` rejecting values ≥ 2 (`FUN_004325A0`,
  push 1/0). `0x17` is the lens distortion generator
  (`FUN_0048C1B0` → `FUN_00405780` → `FUN_004055B0`): the kernel was
  pinned from the disassembly after the decompile dropped the sqrt —
  denom = `sqrt((cx−ax)² + (cy−ay)²) + strength + (strength < 0 ?
  2³² : 0)` (the constant table `0x00515310`), then per pixel
  u = `sin(sqrt(dx² + (cy−row)²)·π/2/denom)·(x−cx) + ay − col`
  truncated and stored `<<4` (16-bit wrap), v = `(ax−cy) << 4`
  everywhere; errors: empty slot `0x80000001`, non-vector map
  `0x80000003`. `0x31` stores a value on the object and recursively on
  its children (`FUN_0041FDD0` via `FUN_0044A4A0`, vendor CDspObj
  `+0xC`, gate `+0x10`); no reader exists anywhere in the binary (ctor
  + this opcode only write it), so the port keeps it in
  `DispObj_t.pad84[1]`. `0x3D` is the draw position (`FUN_0048CBA0` →
  `FUN_0044AC60` → `FUN_004202E0`): the vendor pops the scalar handle
  FIRST, then the out pointer (the disassembly-pinned order; `FUN_0044C2E0`
  before `FUN_00498DC0`), and reads the raw position + offset fields
  rather than a sprite override — the base `DispObj_GetDrawPos`
  matches exactly; unknown handle throws. `0x69` sets a live
  effector's level then priority with repaint + re-sort
  (`FUN_0048DC90` → `FUN_0046C6F0` → `FUN_00446920` → `FUN_00425720`
  setParam `0x6B`), validators shared with the other effect setters;
  unknown handle throws. `0xDB` pushes the drag-record id
  (`FUN_0046DEB0` reads `*DAT_0053C960`, 0 when null): the port's
  input model has no generic-object drag registrar, so the record
  stays empty and 0 is pushed. Deferred (15): `0xBB` needs the vendor
  type-`0x80` icon-grid registry (the port's icon select is
  wait-object based); the landscape cluster `0x70 0x71 0x73-0x76
  0x78-0x7F` has no port counterpart subsystem at all (handles
  `0xA1000000|slot`, `FUN_0048DCF0`/`FUN_0048DD60`/`FUN_0048DD90`/
  `FUN_0048DE00` et al. undecoded beyond their census contracts).
  Host smoke: 37 checks through the real `ops_gfx1.c` + `checks.c` +
  `vecmaps.c` + the full gfx closure as objects (the exact lens kernel
  against a Python-computed oracle incl. the negative-strength 2³²
  fixup, the two magic keys, the 0/1/≥2 font-engine gate, the stored
  field reads on a live effector, the draw-position pop order, every
  error path's message text) — "GRP1 SMOKE ALL PASS".

- **Grp2's share dropped from 10 to 2 on 2026-10-12**: 8 registered in
  `ops_gfx2.c` — `0x13` colour replace (`FUN_004903D0` → `FUN_00402900`
  re-pinned: RGB32 compares/replaces the colour and zeroes the alpha,
  ARGB32 with a zero-alpha source keeps the pixel's alpha, any other
  ARGB32 source is an exact-word replace; the code is pushed raw:
  1 no bitmap, 2 not 32-bit), `0x1B` drop-shadow mask (`FUN_004906F0` →
  `FUN_00412880`/`FUN_004128f0`: dst is a fresh GRAY8 16 px larger on
  every side, every alpha≠0 source pixel stamps a saturating
  (r+5)×(2r+1) rectangle at (+4, +8−r) — the disassembly-pinned SSE
  geometry (r=1 6×3, r=2 7×5, r=3 8×7) — then the FUN_0040b6b0 dispatch
  case 7 tail at level 0x100 erases the mask by the source's own alpha
  (the gray view of the alpha erase; `FUN_0040b1c0` is the explicit
  clear); guards 0x8000000a/0x80000018/0x80000009/0x80000011),
  `0x31` generic delete (`FUN_00490CC0` → `FUN_0046c1b0` →
  `FUN_0044ad90`: push 1 deleted / 0 unknown; the port dispatches the
  nine class tables in `Gfx_FindObject` order in the new
  `Gfx_ObjDelete`), `0x94` take stored data (`FUN_0043a6b0` walks the
  capture-blob store `DAT_0058d894`): the port has no capture
  subsystem, so the store is empty and 0 is pushed with the buffer
  untouched (the vendor's own not-found path; the Grp1 `0xDB`
  precedent), `0x99` glyph metrics (`FUN_004913B0` → `FUN_00404240`:
  pop order bold, widthPct, size, fontNo, text, &count, &recs; codes
  0x80000001/2/3 for size ∉ 4..200, width ∉ 25..200, unopenable face —
  `BmpOp_FontOpen` maps them identically; the port measures with its
  own rasteriser: A = first inked column, B = inked width, C =
  gap − gap/2 of `Font_GapFor2`, spaces {0, cw/2 or cw, 0} — a
  documented divergence: the vendor reads GDI's unhinted ABC),
  `0x9B` get system param (ids 0x100/0x101 read the last-draw pair and
  scalar, `DAT_0052efe8/efec`/`DAT_0052f020`): the port's draw paths
  keep neither, so statics read 0; unknown id throws 無効なパラメータ番号
  (new `MSG_BAD_PARAM_NUM`), `0xF5`/`0xF6` movie position/volume: the
  no-video stubs push 1 (the vendor's 0x80000001 "no texture", as
  `92 F2`/`92 F4`). All eight sit in a `{GEN_1_669, GEN_1_669}` block
  (amachoco attestation only). Deferred (2): `0x3D` pick-object-under-
  cursor needs the vendor's z-ordered all-object snapshot
  (`FUN_0044a3b0`) — the port compositor exposes no object iteration;
  `0x95` window property +0x3a0 is written only by the window text
  draw (`FUN_0043a8d0`, from the last glyph's ABC record; ctor stores
  0) and the port's window text layer does not maintain it. Host
  smoke: 40 checks through the real `ops_gfx2.c` + `checks.c` + the
  full gfx closure as objects (the exact stamp grid on a hand-built
  source, all four 0x1B guard messages, the 0x13 three-branch
  behaviour on ARGB32/RGB32, the delete/idempotence of `0x31`, the
  empty-store `0x94`, exact ABC records {2,8,2}/{1,14,1}/{0,8,0}
  against a fake OS font with deterministic glyphs, the 0x9B
  ids and its error, both stubs) — "GRP2 SMOKE ALL PASS".

- **Snd0's share dropped from 6 to 3 on 2026-10-12**: 3 registered —
  `A0 1C` SetPitchChannelVolume (`FUN_00492190` → `FUN_004c0150`),
  `A0 2C` SetSeVolume (`FUN_00492730` → `FUN_004c01c0`), `A0 2F`
  SeGetPlayDuration (`FUN_00492770` → `FUN_0049e6a0`). Key decode:
  the vendor's four-register combiner (`FUN_004c18d0`:
  attenuation `(0x200 − Σregisters) · 0.375`, forced to 0x80 when
  any register ≤ 0) was already ported exactly as `Record_Level`
  (`src/snd/wm/record.c`) — `A0 1C` writes the second master
  register (vendor block +0x10) that the port modelled as the
  never-written `aux` field of `WmRecord_t`; landed as
  `Wm_BgmSetAuxVolume` (wm/bgm.c) + `Bgm_SetAuxVolume` (sound.c,
  remembered `gBgmAuxVolume[]` across the mute, reset with the
  other masters). `A0 2C` is `Se_SetMasterVolume` verbatim.
  `A0 2F` = `(frames·1000/rate)·stamp >> 16` with the registry
  stamp `(u32)(65540.0/f2)`; the tree's loads are all f2 = 1.0
  (the 2.0-speed `A0 23` is deferred), stamp 65540 — landed as
  `Se_GetPlayDuration` (sound.c) computed from `gSeDesc` doubles,
  vendor-exact. Deferred (3): `A0 23`/`A0 27` deferred-proc SE
  loads with a playback-rate factor (2.0 fixed / script-set) the
  port's BW loader has no rate knob for, plus the vendor's 0..127
  SE numbering vs the 64-slot pool; `A0 28` SeRegister
  (`DCProcRgstrSound`, `FUN_00492650`) registers an already-present
  SE — no port counterpart concept. Host smoke: 26 checks through
  the real `ops_snd.c` + `sound.c` + `record.c` + `checks.c`
  (table rows, pop orders, all four validators, the 0.375 combiner
  values 0/24/0x80, the 2F pushes 1000/500/0, the mute/restore
  interplay of the aux register) — "SND0 SMOKE ALL PASS".

- **Ext0's share dropped from 11 to 7 on 2026-10-12**: 4 registered —
  `B0 06` CursorVisible (`FUN_00483B00` → `FUN_00499bc0`), `B0 22`
  EditWidthPct (`FUN_00484330` → `FUN_0046e7e0`), `B0 2A` EditAlign
  (`FUN_00484430` → `FUN_0046e970`), `B0 83` SetMsgBoxCaption
  (`FUN_00484570` → `FUN_004768e0`). Decodes: `0x06` returns the
  current HCURSOR handle (truthy) when a cursor sprite is installed
  (`DAT_005858E4` = the `B0 04` sprite, `DAT_0052660C` = the engine's
  HCURSOR), else `GetCursorInfo`'s CURSOR_SHOWING flag; ported as
  `Cursor_SpriteSet()` + `Cursor_IsShown()` (pushed as 1 where the
  original returns the handle). `0x22` is the edit font width as a
  percent of the size — `(uint32_t)(id − 25) < 0xB0` accepts 25..200,
  and the `B0 20` impl computes `id · size / 100` into CreateFontW's
  width (0 = GDI default); landed as `Edit_SetWidthPct` +
  `OS_EditSetFont(face, size, width)` (width 0 keeps each back end's
  `size / 2` default; win32 / posix / wasm threaded). `0x2A` sets the
  control's text alignment for the next `B0 20` ({left, centre,
  right}[mode] ORed into the EDIT style); the port's control is always
  centred, so the value is stored, not acted on (`gEditAlign`, the
  `B0 28` precedent), pushing 1 for modes 0..2. `0x83` is the message
  box caption: the original frees and heap-copies into `DAT_0053E848`
  and the shared box impl (`FUN_00466530`) uses it whenever its
  caption argument is NULL — which is how `B0 80`..`B0 82` call it;
  landed as `gMsgBoxCaption` consulted by all three box handlers.
  Deferred (7): `0x86` (wide-string one-field modal, template 0x7D
  via `DialogBoxParamW`, int < 0 negated with sign flag
  `DAT_0053C214` and clamped ≤ 0x20), `0x87` (the 12-operand
  full-parameter two-field dialog), `0x8C` (the selection-list dialog
  core MASTER `0x7C` wraps — the port's `0x7C` is a log+0 stub),
  `0xA0`..`0xA3` (the modeless-dialog API: `CreateDialogParamA`
  nodes with message queues — no OS modeless-window model in the
  port). Host smoke: 25 checks through the real `ops_ext0.c` +
  `sys/edit.c` + `checks.c` with recorded OS stubs (the 06 truth
  table, the 22 range 24/25/200/201 plus the width arithmetic
  100%/150%/25% through `Edit_Setup` into `OS_EditSetFont`, the 2A
  bounds, the 83 caption on all three boxes plus the NULL fallback
  and re-set free) — the smoke caught a real bound bug (175 vs
  0xB0) before it landed — "EXT0 SMOKE ALL PASS".
- **The re-port wave of 2026-11-28: 109 opcodes, the backlog closed.**
  Scope: the blockers of the 34-game sweep ([library.md](../dev/library.md))
  — 108 defined at 1.669 plus `B0 8C`. The contracts were
  disassembly-pinned on the flat line (branch `x`) and re-ported per
  family: MASTER `0x45 0x55-0x5B 0x5D-0x5F 0x64 0x65 0x7C` (14,
  `ops_base.c`), Sys0 `0x03 0x09 0x26 0x9F 0xCF 0xEA` (6, `ops_sys.c`),
  Sys1 `0x07-0x09 0x1D 0x27 0x2C 0x2D 0x32 0x36 0x37 0x39 0x3D 0x3E
  0x48 0x61 0xB0 0xB7-0xB9 0xD0-0xD5 0xE0 0xEA 0xEC 0xED 0xF2` (30,
  `ops_sys81.c`), Grp0 `0x92 0xC1 0xC2 0xC6-0xC8 0xCE 0xCF` (8,
  `ops_gfx0.c`), Grp1 `0x03 0x0A 0x0B 0x0C 0x17 0x3D 0x69 0x70 0x71
  0x73-0x76 0x78-0x7D 0x7E 0x7F 0xBB` (22, `ops_gfx1.c`), Grp2 `0x13
  0x1B 0x31 0x3D 0x94 0x95 0xF6` (7, `ops_gfx2.c`), Snd0 `0x23` (1,
  `ops_snd.c`), Ext0 `0x83 0x86 0x8C 0xA0-0xA3` (7, `ops_ext0.c`),
  Ext1 `0x06 0xC0-0xC3` (5, `ops_ext1.c`), Ext3 `0x00 0x40 0x80 0x90
  0x92 0x94 0x96 0xC0 0xC2` (9, the new `ops_ext3.c` behind
  `vm.optableE0`); `opnames.c` carries the names (96 new rows, 13
  corrected). `B0 8C` replaces the mis-port with the four-pointer
  selection dialog (`Opcode_Ext0_ShowMessageBox`). Per-op contracts
  live in the census specs beside this file; the rows the wave proved
  wrong carry the 2026-11-28 correction. Host tests: eight new family
  suites plus the `asm.c` name pins drive the real handlers through
  the real thread, object and file machinery; `bpasm` round-trips the
  wave's program byte-identical. Measured end state: `--list-missing`
  = 0 at 1.599, 38 at 1.669 (all vendor-empty — the no-op class
  below), 95 at 1.685 (those 38 plus every 1.678/1.685 birth, no
  handlers). The sixteen remainder ops of the family table below are
  the only parity work left at 1.669.

## Backlog per family — re-measured 2026-11-28, after the wave

Nothing answers "not implemented" at 1.669 except the 38
vendor-empty slots (the checked no-op class below — parity stubs).
The remaining rows are ops this tree's upstream handlers serve with
no disassembly-pinned audit: parity-audit work, not missing handlers.

| Family | n | Ops |
|---|---|---|
| MASTER | 0 | — (the wave took the last fourteen `0x45 0x55-0x5B 0x5D-0x5F 0x64 0x65 0x7C`; `0x77` and `0x44` had landed 2026-11-28) |
| Sys0 | 0 | — (the wave took `0x03 0x09 0x26 0x9F 0xCF 0xEA`) |
| Sys1 | 8 | `0x16 0x17 0x28-0x2B 0x2F 0x80` — upstream serves them (`TouchTracking`, `TouchHistory`, the file ops, `DirWritable`, `GdbMerge`); no vendor audit |
| Grp0 | 5 | `0x5D 0xC0 0xCA 0xCC 0xCD` — upstream serves them (`SpriteSetProjected3D`, `BmpCreateLikeFile`, `FitBicubic`, the tone-curve pair); no vendor audit |
| Grp1 | 0 | — (the wave took the landscape cluster and `0xBB`) |
| Grp2 | 0 | — (the wave took `0x3D 0x95`) |
| Snd0 | 2 | `0x27 0x28` — upstream serves them (`SeLoadRate`, `SeLoadMem`); no vendor audit |
| Ext0 | 1 | `0x87` — upstream serves it (`DialogInput2Ex`); no vendor audit |
| Ext1 | 0 | — (the wave took `0x06 0xC0-0xC3`) |
| Eval0 | 0 | — (the family port landed in commit `660ebc8`; only the 1.685-born `C0-C8` stay handlerless, out of amachoco scope) |
| Ext3 | 0 | — (the wave registered all nine 1.669 slots in `ops_ext3.c`) |

Correction 2026-10-13 (path map): this doc set was written against the
pre-rearch flat tree; every "Port: src/<flat>.c" citation in these files
refers to that tree, whose content survives on branch `local`. In THIS
tree: `src/opcodes_ext0.c`→`src/vm/ops_ext0.c`, `opcodes_grp0/1/2`→
`src/vm/ops_gfx0/1/2.c`, `opcodes_sys0.c`/`opcodes_sys.c`→`src/vm/ops_sys.c`,
`opcodes_snd0.c`→`src/vm/ops_snd.c`, `src/gdb.c`→`src/sysobj/database.c`,
`src/os.c`→`src/os/posix/*`, `src/font.c`+`src/textdraw.c`→`src/gfx/text/*`
+`src/gfx/bmpops.c`, `src/renderer.c`→`src/gfx/*`+`src/sys/present.c`;
Eval0 / Ext1 / Ext3 have no counterpart file here at all. The dated
"ported" additions in these rows and the per-leg body paragraphs above
(Sys0/Sys1/Grp0/Grp1 2026-10-11, Grp2/Snd0/Ext0/Ext1/Eval0 2026-10-12)
were implemented on the since-deleted `openbgi/` module tree (only empty
dirs remain) and are NOT in this tree (verified: `ops_sys.c` lacks the
Sys0 legs `0x03 0x09 0x26 0x27 0x9E 0x9F 0xCF 0xEA` and the Sys1 legs
`0xB7-0xB9`; `ops_gfx1.c` lacks `0x03/0x31/0x69/0xDB`,
`ops_gfx0.c` lacks `0xC1-0xC3`,
`ops_snd.c` lacks `0x1C/0x2C/0x2F`, `ops_ext0.c` lacks `0x22/0x2A/0x83`,
`vm_optable_D0` is filled NULL in `ops_base.c` so every Eval0 op fatals
`MSG_UNDEF_EVAL`, Grp2 `0x99` was absent); branch `local` carries the
Grp2/Ext0 legs under the flat names and the old handler ABI
(`Thread_PopStack` etc.). Re-ported into this tree so far: Grp2 `0x99`
TextGlyphMetrics (`ops_gfx2.c`, ink-box + OS-advance ABC model) and Ext0
`0x06` cursor-visible (`ops_ext0.c` + `CursorSprite_Active`,
`GEN_1_669` spans). Before citing any other leg as done for this tree,
re-check `src/vm/ops_*.c` directly.

MASTER class note: `0x60-0x71/0x74/0x75/0x77-0x7F` memory, string and
dialog helpers and the family dispatchers are served — on the module
tree this census counted. In THIS tree `0x77` landed 2026-11-28
(`Gfx_SceneCount` in gfxmgr.c behind `Opcode_SceneCount` in
ops_base.c) and `0x44` the same day (`Opcode_VecLen`); the re-port
wave later the same day took the remaining fourteen (`0x45 0x55-0x5B
0x5D-0x5F 0x64 0x65 0x7C`) — nothing of MASTER stubs at 1.669 now.

## No-op classes (checked, no action)

- **Defined-but-vendor-empty** (engine stubs an op the vendor binary
  also lacks — both fatal, parity holds): MASTER `0x0F 0x12 0x18-0x1F
  0x2C-0x2F 0x3B 0x3C 0x46 0x47 0x73`, Sys1 `0x01-0x03 0x34 0x6C 0x8C-0x8F`,
  Grp1 `0x04 0x05 0xF8-0xFB`, Grp2 `0x0E`, Ext0 `0xB0 0xB1 0xB4 0xB8 0xC8`,
  Ext3 `0x3F`. The opset generation bit-set is a superset taken over the
  sibling builds of a generation; amachoco's own tables are narrower.
- **Ghosts** (registered, defined, vendor-empty): Sys1 `0x66 0x67`.
  Harmless by construction.
- **Dead ranges**: four registration rows declare ranges covering 1.669
  for ops the opset marks undefined there — `ops_gfx1.c` `0xF4-0xF6`
  (VideoTexture*) and `ops_sys.c` `0xEF` (`Opcode_Sys_MachineKeyXor`).
  `Vm_FillTable` gates them on the bits, so nothing is served; recorded
  as an upstream inconsistency, not patched (upstream owns those rows).

## Profile note

The built-in games table gained an amachoco entry (2026-10-13,
`src/core/version.c`: "AmairoChocolate" → the 1.669 profile), so an
amachoco directory boots without `--engine` / `BGI_ENGINE`.  Note the
entry is still required even with `--engine=1.669`: the boot script also
gates on the product name ("80 E8"), which falls back to
PRODUCT_NAME_DEFAULT without the table row.  The audit and the
`0x92/0xC4/0xC5` registrations assume the 1.669 profile.
