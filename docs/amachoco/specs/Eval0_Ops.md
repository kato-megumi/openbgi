# Eval0 (`0xD0`) — object-handle op families

amachoco.exe only. All addresses Ghidra VAs; port refs are `src/ops_base.c` unless noted.
Method-body internals (`FUN_0045B2C0`…`FUN_0045F700`, `FUN_00461220`…`FUN_00461750`,
`FUN_0044DD50`, `FUN_004632E0`) are **out of scope** — this spec fixes the op-level contract:
stack shape (push order = script push order), impl chain, and result mapping.

## 1. Dispatch

Master-table slot `0xD0` → `FUN_004838D0` (`docs/amachoco/specs/Master_Ops.md`). The dispatcher
fetches the sub-op byte (`FUN_0044C230` = FetchU8) and indexes `PTR_FUN_004FB768[sub & 0xFF]`;
a NULL slot formats the sub-op through `FUN_00401F00` with `DAT_00510118` and throws via
`FUN_0046EFD0`.

Subtable `0x004FB768`: 256 slots, **50 populated** (`0x00-0x2D`, `0x40-0x41`, `0x60-0x7B`,
`0x80-0x8E`; empty otherwise). Handlers are contiguous `0x00482630`-`0x00483890`, block
`0x0047f3f0` per `Function_Coverage.md` row 74.

**Port status.** 2026-10-12: sub-system A (ops `0x00`-`0x2D`) is ported —
`inc/bgi/gfx/gradfield.h`, `src/gfx/gradfield.c` (the object model), `src/vm/ops_eval0.c`
(the 19 handlers + `Vm_OptableD0Init`), wired in `ops_base.c` (`Vm_OptableD0Init()` after
`Vm_Optable81Init()`). 2026-10-13: sub-system B (`0x40`/`0x41`, `0x60`-`0x7B`) is ported —
`inc/bgi/gfx/spc.h`, `src/gfx/spc.c` (the object model), 21 handlers in `ops_eval0.c`.
Sub-system C (`0x80`-`0x8E`) remains `MSG_UNDEF_EVAL`.

Correction 2026-10-13: the ported claims above describe the since-deleted
`openbgi/` module tree. In THIS tree `ops_base.c` fills `vm_optable_D0`
with NULL — all 50 sub-ops fatal `MSG_UNDEF_EVAL`; `src/vm/ops_eval0.c`,
`src/gfx/gradfield.c` and `src/gfx/spc.c` do not exist. The contract
decodings below remain valid.

## 2. Common infrastructure

Every handler is a thin `__cdecl(thread*)` stub: pop `N` words (`FUN_0044C2E0` = PopStack),
resolve pointer args (`FUN_00498DC0`), call one impl, push the impl's return (`FUN_0044C300`).
"pops/resolves" below are machine-counted from the stub decompiles.

`FUN_004A1FA0` is the **status translator**: vendor symbolic results → the int the stub pushes.
Mapping (exact switch arms):

| vendor status | pushed int |
|---|---|
| `0x00000000` | 0 |
| `0x00000001` | `0x1d` |
| `0x80000000` | 1 |
| `0x80000001` | 2 |
| `0x80000002` | 3 |
| `0x80000003` | 4 |
| `0x80000004` | 5 |
| `0x80000005` | 6 |
| `0x80000006` | 7 |
| `0x80000007` | 8 |
| `0x80000008` | 9 |
| `0x80000009` | 10 |
| `0x8000000a` | `0xb` |
| `0x8000000b` | `0xc` |
| `0x90000002` | `0x10` |
| `0x90000003` | `0x11` |
| `0xa0000000` | 1 |
| `0xa0000001` | `0x12` |
| `0xa0000002` | `0x13` |
| `0xa0000003` | `0x14` |
| `0xa0000004` | 8 |
| `0xa0000005` | `0x15` |
| `0xa0000006` | `0x16` |
| `0xa0000007` | `0x18` |
| `0xa0000008` | `0x19` |
| `0xa0000009` | `0x1a` |
| `0xa000000a` | `0x1b` |
| `0xa000000b` | `0x1c` |
| `0xffffffff` | -1 |
| `0xfffffffe` | -2 |
| anything else | -1 (`0xffffffff`) |

Missing-object convention: a failed id lookup calls `FUN_004A1FA0(0x80000000)` (status 1) for
the GrdFld family and `FUN_004A1FA0(0xA0000000)` (also 1) for the Spc family.

## 3. Sub-system A — `DCTELgclGrdFldMngr` (ops `0x00`-`0x2D`)

Object: `0x498` bytes (tool-checked: ctor writes 256 dword LUT entries ending at byte
`0x494`). Ctor `FUN_0045C7F0(arg)`: base init `FUN_0045AFA0`; builds a 16×16 radial-distance
LUT at +`0x94` — entry = `sqrt(i²+j²)` truncated, `<< 5`, over an 8…-8 mirrored window — then
clears +`0x494`. RTTI vtable name `DCTELgclGrdFldMngr` (read from the ctor store).

Registry: singly-linked list, head `DAT_00588CCC`, node = `{id, obj, next}` (`0xc` bytes),
monotone id counter `DAT_00588CC4`. Lookup `FUN_004A21E0(id)` → obj or NULL.

| Op | Handler | pops/res | Impl chain | Contract |
|---|---|---|---|---|
| 0x00 | `FUN_00482630` | 2/1 | `FUN_004A2130` → ctor `FUN_0045C7F0` | `ptr, flag, arg`: flag==0 → alloc+ctor, register, `*ptr = id`; push 1 on success, 0 otherwise |
| 0x01 | `FUN_00482670` | 1/0 | `FUN_004A2210` | `id`: unlink, `vtable[0](1)` scalar-dtor, free node; push 1 if found else 0 |
| 0x04 | `FUN_00482690` | 3/1 | `FUN_004A2290` → `FUN_0045B2C0` | `ptr, id, a, b` |
| 0x05 | `FUN_004826E0` | 1/2 | `FUN_004A22D0` → `FUN_0045B370` | `ptr0, id, ptr1` (u64 method result) |
| 0x10 | `FUN_00482720` | 1/1 | `FUN_004A2310` → `FUN_0045B3F0` | `ptr, id` |
| 0x11 | `FUN_00482750` | 2/0 | `FUN_004A2340` → `FUN_0045B460` | `id, a` |
| 0x12 | `FUN_00482780` | 2/0 | `FUN_004A2370` → `FUN_0045B4D0` | `id, a` |
| 0x14 | `FUN_004827B0` | 4/0 | `FUN_004A23A0` → `FUN_0045B510` | `id, a, b, c` |
| 0x15 | `FUN_00482800` | 4/0 | `FUN_004A2420` → `FUN_0045B610` | `id, a, b, c` |
| 0x16 | `FUN_00482850` | 2/1 | `FUN_004A2460` → `FUN_0045B660` | `ptr, id, a` |
| 0x17 | `FUN_00482890` | 3/0 | `FUN_004A24A0` → `FUN_0045B690` | `id, a, b` |
| 0x18 | `FUN_004828D0` | 3/0 | `FUN_004A23E0` → `FUN_0045B590` | `id, a, b` |
| 0x20 | `FUN_00482910` | 6/0 | `FUN_004A24E0` → `FUN_0045B6E0(…, 1)` | `id, a, b, c, d, e` |
| 0x21 | `FUN_00482970` | 4/2 | `FUN_004A2520` → `FUN_0045B7C0` | `ptr0, ptr1, id, a, b, c` |
| 0x22 | `FUN_004829D0` | 2/1 | `FUN_004A2560` → `FUN_0045B9A0` | `ptr, id, a` |
| 0x23 | `FUN_00482A10` | 2/2 | `FUN_004A25A0` → `FUN_0045B9F0(…, 0)` | `ptr0, ptr1, id, a` |
| 0x28 | `FUN_00482A60` | 8/3 | `FUN_004A25E0` → obj `vtable+4` | `ptr0, ptr1, ptr2, id, 7 ints` (call appends trailing 1) |
| 0x2C | `FUN_00482B00` | 4/1 | `FUN_004A2640` → `FUN_0045BA40` | `id, a, b, c, d` |
| 0x2D | `FUN_00482B50` | 5/1 | `FUN_004A2680` → obj `vtable+0xC` | `ptr, id, a, b, c, d`: result dword written to `*ptr` |

### 3.1 Layer ground truth (2026-10-12 port pass)

Decompiling the `FUN_004A2xxx` layers directly corrected several contract readings that the
§3 table's letter labels alone suggested. Conventions that hold for every A-op: the layer's
`param_i` = the contract's i-th word counting from the stack bottom; pops run top-first;
`FUN_004A21E0` (registry lookup) always keys on one specific word; the layer tail-calls
`FUN_004A1FA0` on the impl result and the stub pushes that single dword (`FUN_0044C300`
pushes one word, never a pair).

Corrections against the table above:

- **0x05** pushes ONE translated dword, not a u64 pair: `FUN_0045B370`'s u64 return is
  truncated to its low dword (0 on success, `0x80000002` on no-grid) before translation.
  `ptr0` = the grid data (resolved first), `ptr1` = the new-snapshot-id out pointer.
- **0x20** (`FUN_004A24E0`): word `a` = the **node id** (`FUN_0045B6E0`'s `param_1`),
  `b` = the walk threshold, `c` = the limit, `d`/`e` = the target cell. The trailing
  constant 1 the layer appends is `FUN_0045C210`'s stamp argument (always on), not `e`.
- **0x21** (`FUN_004A2520`): as tabled — all six words consumed; resolves run `ptr1`
  (count out) then `ptr0` (entry out); `FUN_0045B7C0`'s result is remapped
  (`0x80000003→0x80000006`, `>0x80000003 & <0x80000006→0x80000007`, else non-`0xfffffffe`
  → `-1`) before translation; `0x80000006` itself is B7C0's own no-child early return and
  skips the remap.
- **0x22** (`FUN_004A2560`): `a` = the **node id** (`FUN_0045B9A0`'s `param_2`); nothing is
  discarded — "2/1" = two pops + one resolve, all consumed.
- **0x23** (`FUN_004A25A0`): `a` = the **node id**; the detail argument is the layer's
  trailing constant 0 (`FUN_0045B9F0(…, 0)`).
- **0x28** (`FUN_004A25E0`): pushes ONE translated dword, not three; the three ptr words go
  **raw** (unresolved) into the child `vtable+4` call.
- **0x2C** (`FUN_004A2640`): the manager key is the contract's **fourth word** (`c`), not
  `id`; the fifth word (`d`) is `FUN_0045BA40`'s node id.
- **0x2D** (`FUN_004A2680`): pushes `FUN_004A1FA0(0)` = 0 unconditionally after the
  `vtable+0xC` call; `*ptr` receives that call's result.
- **Stamp internals** (`FUN_0045C210` + vtable+0x1c `FUN_0045ce30`): each node marks its own
  cell dword 2 with bit 0 unconditionally, then the neighbourhood pass marks cell **dword 3**
  with the node's **desc1 low byte** where `|own base − neighbour base| ≤ node+0x24`. The
  earlier reading "+0x1c = the tolerance byte" was wrong: +0x1c is desc1's low byte (the
  mark mask), +0x24 is the tolerance (ctor 1).
- **Scrambled targets**: the child dispatch slot +4 (0x28), the manager `vtable+0x38`
  (0x2C) and the child `vtable+0xc` (0x2D) hold the binary's security-cookie rotation stub;
  their results are not reconstructable from the static image. The port keeps the pop
  surfaces and pushes the translator's unknown-status value (`-1`) for 0x28/0x2C and 0 for
  0x2D, matching the layer control flow.

Port files: `inc/bgi/gfx/gradfield.h`, `src/gfx/gradfield.c`, `src/vm/ops_eval0.c`; host
smoke `/tmp/eval0_smoke.c` → `EVAL0 SMOKE ALL PASS` (63 checks).

## 4. Sub-system B — `DCTELgclSpcMngr` (ops `0x40`/`0x41`, `0x60`-`0x7B`)

Create `0x40` (`FUN_00482BB0` → `FUN_004A2730`, 0 pops/1 resolve): resolve `ptr`; node `0x28`
bytes `{id, obj, refs=0, CRITICAL_SECTION, link}` under the global lock pair
`FUN_004A26C0`/`FUN_004A26E0`; id counter `DAT_00588C9C`, head `DAT_00588CC0`; object `0x154`
bytes: vtable `DCTELgclSpcMngr`, capacity field `0x40`, slot array `aligned_malloc(0x1c00, 0x10)`
= `0x40 × 0x70` bytes zeroed, +`0x144` = 0; `*ptr = id`; push 0.

Destroy `0x41` (`FUN_00482BD0` → `FUN_004A27E0`, 1 pop): not found → push 1; refs (`node[2]`)
non-zero → push `0x17` (busy); else unlink + scalar-dtor + free → push 0.

Method lookup `FUN_004A28A0(id)` walks the list under the global lock, atomically increments
`node+8` (refs) and enters `node+0xC`'s CS; `FUN_004A28E0` leaves the CS and decrements. Miss →
status `FUN_004A1FA0(0xA0000000)` = 1 pushed. Several stubs additionally pop discard words
(counted; the impl ignores them) and some convert fixed-point pops to floats via
`× 1.5258789e-05` (= 1/65536, i.e. 16.16 → float).

| Op | Handler | pops/res | Impl chain | Contract |
|---|---|---|---|---|
| 0x60 | `FUN_00482BF0` | 13/0 | `FUN_004A2900` → `FUN_0045D8A0` | `id, a, 9×fix, b, c` (9 pops scaled ×2^-16 = x,y,z,nx,ny,nz,radius,prmC,prmD; b = attr, c = priority) |
| 0x61 | `FUN_00482D20` | 2/0 | `FUN_004A29B0` → `FUN_0045DAA0` | `id, a` |
| 0x62 | `FUN_00482D50` | 4/0 | `FUN_004A29F0` → `FUN_0045DB40` | `id, a, b, c` |
| 0x63 | `FUN_00482DA0` | 3/1 | `FUN_004A2A30` → `FUN_0045DC50` | `ptr, id, a, b` |
| 0x64 | `FUN_00482DF0` | 5/0 | `FUN_004A2A70` → `FUN_0045DD40` | `id, a, fix` (3 scaled: x, y, z) |
| 0x65 | `FUN_00482E70` | 2/1 | `FUN_004A2AD0` → `FUN_0045DDF0` | `ptr, id, a`: on status 0 writes a 3-dword XMM triple to `*ptr` |
| 0x66 | `FUN_00482F20` | 5/0 | `FUN_004A2B10` → `FUN_0045DE20` | `id, a, fix` (3 scaled: x, y, z) |
| 0x67 | `FUN_00482FA0` | 2/1 | `FUN_004A2B70` → `FUN_0045DF60` | `ptr, id, a`: same 3-dword write on 0 |
| 0x68 | `FUN_00483050` | 4/0 | `FUN_004A2BB0` → `FUN_0045DF90` | `id, a, b, c` |
| 0x69 | `FUN_004830A0` | 3/1 | `FUN_004A2BF0` → `FUN_0045E160` | `ptr, id, a, b` |
| 0x6A | `FUN_004830F0` | 3/2 | `FUN_004A2C30` → `FUN_0045E1B0` | `ptr0, ptr1, id, a, b` |
| 0x70 | `FUN_00483150` | 7/0 | `FUN_004A2C80` → `FUN_0045EC70` | `id, a, fix, b, c` (3 scaled: x, y, z; b = mask, c = flag) |
| 0x71 | `FUN_004831F0` | 7/2 | `FUN_004A2CE0` → `FUN_0045ECD0` | `ptr0(ids), ptr1(count), id, a, fix3, b, c` (3 scaled: x, y, z; b = mask, c = flag). `FUN_0045ECD0` returns the raw bool; the layer pushes `Translate(bool)` = 0x1d clear / 0 blocked / 1 missing object; a bad idx returns true |
| 0x72 | `FUN_004832B0` | 9/2 | `FUN_004A2D50` → `FUN_0045ED40` | `ptr0(out), ptr1(count), id, a(start), b(goal), fix(budget), fix(cellSize), c(maskA), d(maskB), e(dirCount), f(runInline)` (2 scaled) |
| 0x74 | `FUN_00483370` | 3/2 | `FUN_004A2DC0` → `FUN_0045F430` | `ptr0, ptr1, id, a, b` |
| 0x75 | `FUN_004833D0` | 7/2 | `FUN_004A2E10` → `FUN_0045F480` | `ptr0, ptr1, id, a, fix(raw x word), fix, fix, fix, b` (3 scaled: y, z, radius; x = raw 16.16) |
| 0x78 | `FUN_004834A0` | 3/2 | `FUN_004A2E90` → `FUN_0045F4D0` | `ptr0, ptr1, id, a, byte` |
| 0x79 | `FUN_00483500` | 3/1 | `FUN_004A2EE0` → `FUN_0045F660` | `ptr, id, a, b` |
| 0x7A | `FUN_00483550` | 5/1 | `FUN_004A2F20` → `FUN_0045F700` | `ptr, id, a, fix(raw x word), fix, fix` (2 scaled: y, z) |
| 0x7B | `FUN_004835E0` | 12/1 | `FUN_004A2F80` → `FUN_0045E230` → `FUN_0045E2A0` | 12 scalar pops + the resolved 16-byte out ptr, top-first: dead, mask (byte), skipIdx, res (must be 0), refineN, dead, gridH, gridW, cellSize (raw int), dead, 2 scaled floats (E2A0 XMM lanes), id, ptr |

### 4.1 Method ground truth (2026-10-13 Ghidra pass)

- **`FUN_0045D680`/`D620` rsqrt quad**: lanes `(1/len, 1/|y|, 1/|z|, 1/|w|)` — **x is
  excluded** from the per-lane reciprocals (only the length uses x²+y²+z²). Zero-length
  leaves the register untouched (the compared value becomes delta.x itself, so the seed
  position always passes the route budget test).
- **`FUN_0045F7F0` path-clear zones**: block = element inside the END sphere
  (`combined² > dist(end)²`) AND (`combined² ≤ dist(start)²` OR `elem.priority ≥ start
  priority`). Inside the TRUE branch (element beyond the end sphere) only the flag-1
  capsule sweep can block: per-plane perpendicular test (`|v|² − t²/|dir|²` vs the radii),
  both planes (XY at atan+π/2, XZ at +π) must hit; the plane directions are duplicated
  samples, so one sample per plane is equivalent. The equal-endpoint shortcut marks
  everything clear (all-4-lanes numeric equality).
- **`FUN_0045ED40` route planner**: seed cell = `(2·cells, 2·cells)`, dir −1, f 0; the
  predicted goal cell = `round((goal−start)·2/cellSize) + 2·cells` (CVTPS2DQ rounding);
  the 16 goal cells ring it at `d = ceil((r1+r2)·2/cs)` cardinal / `diag = (int)((d+0.7)·
  0.7071067)` diagonal spacing (slots 8-15 repeat 0-7 with +1 on the varying components).
  Expansion `FUN_00460290`: the seed sweeps all 16 slots, every other node sweeps only
  `off < 9` — the forward arc `(off + dir − 4) & 15` — which excludes the back slot and
  is what keeps the seed's dir −1 claim intact. Push gate `FUN_0045FFE0`:
  `1/dist ≤ budget` and (`cell cost == 0` or `f + cellSize ≤ cost`); the claim
  `{dir, f, ...}` is written at expansion, and the walk `(dir − 8) & 15` back to the seed
  emits cell-coordinate quads `(x, y, 0, 0)`.
- **`FUN_0045ECD0` path-clear-ex (op 0x71)**: wraps `FUN_0045F7F0` with the start = the
  element's own position and r1/r2 = the element's stored dword casts at +4/+0x14; returns
  the **raw bool** (1 = clear), true on an out-of-range or inactive index. The 0x71 layer
  pushes `Translate(bool)`: 0x1d clear, 0 blocked, 1 missing object — a different push
  convention from op 0x70 (0/8 via the F7A0 `0xA0000004` remap).
- **`FUN_0045E230`→`FUN_0045E2A0` focus solver (op 0x7B)**: the wrapper gates `res != 0` →
  `0xA0000007`, falls the mask back to 0xff, and always calls the solver with the quantize
  flag set. Solver guards: cellSize 0 → `0xA0000008`, gridW/H 0 → `0xA0000009`, refineN 0 →
  `0xA000000A`; no-focus → `0xA000000B`. The wire's cellSize/gridW/gridH/refineN are raw
  ints (the solver rounds each via the ±0.5 table); the two 16.16-scaled floats ride the
  stub's XMM2/XMM3 into E2A0's packed `{B,0,A,0}` lane pair with **no consumer visible in
  the decompile** — dead on the wire as far as the decompile shows. Output = four 16.16
  quads with the fraction clamp (low 16 bits < 0x40 → truncate to the whole, > 0xffc0 →
  round up to the next whole). E230's p2/p6 and the layer's arg6 = garbage-forwarded dead
  slots; the stub pops three dead words total.
- **`FUN_0045F4D0` sort**: insertion-sorted linked list keyed on the node's **w lane**
  (`record[7]`, the 1/|w| rsqrt lane) — degenerate 0.0 for position quads, so the
  effective order is stable by element index. Filter = the attr low byte & mask only
  (0 → 0xFF); no radius, no 0x100/0x200 gate (that gate is `FUN_0045FEA0`'s, the
  QueryNear core: attr 0x100 needs mask 0x100 or the 0x200/0x200 pairing; an attr with
  0x200 but not 0x100 needs the mask 0x200; a plain attr passes).

## 5. Sub-system C — `DCTESLGEvaluator` worker threads (ops `0x80`-`0x8E`)

Create `0x80` (`FUN_004836A0` → `FUN_004A3100`, 0 pops/1 resolve): resolve `ptr`; node `0x78`
bytes (`memset` of the remaining `0x74`); id counter `DAT_00588C7C`, head `DAT_00588C78`.
Node layout: +4 manual-reset event (initially signaled), +8 CS, +`0x20` stop, +`0x24` task
flag, +`0x28` mode, +`0x2C` obj, +`0x30` size, +`0x34` payload, +`0x68` result, +`0x6C` thread
handle, +`0x70` evaluator, +`0x74` link. Thread = `_beginthreadex(FUN_004A2FF0)`. Evaluator =
`FUN_00461080(FUN_0041FDB0(DAT_0053E970))` — `DCTESLGEvaluator` (RTTI) built over the engine
renderer handle; it embeds a `DCDstrbtdPrcssng` (RTTI, ctor `FUN_0044D500`: `param_1` worker
slots × `0x7C` bytes, per-slot events + 4 CSes + thread `FUN_0044DD50`, slot 0 pre-created)
with callback `FUN_004648F0` → `FUN_004632E0`. `*ptr = id`; push 0; thread-create failure →
cleanup, push `0xD`.

Destroy `0x81` (`FUN_004836C0` → `FUN_004A3230`, 1 pop): not found → push 1; else set stop,
drain the queue (`FUN_0045A920` loop), `SetEvent`, join the thread, scalar-dtor the evaluator,
unlink → push 0.

Worker `FUN_004A2FF0`: waits on the node event; task flag `+0x24 == 1` → set 2, dispatch by
mode `+0x28`: 0 → `FUN_00461240(eval, +0x2C, +0x30, +0x34)` then free payload; 1 →
`FUN_004613F0(eval, +0x2C, +0x30, +0x34)` then free; 2 → `FUN_00461750(eval, +0x2C, +0x30,
+0x34, +0x38)`; other → result `0xF`; translated status stored to `+0x68`; flag reset to 0.

Worker lookup `FUN_004A3370(id)` walks `DAT_00588C78`; returns `EDX:EAX` = (GrdFld id, node) —
evaluator tasks carry a `DCTELgclGrdFldMngr` reference alongside the worker id.

| Op | Handler | pops/res | Contract |
|---|---|---|---|
| 0x84 | `FUN_004836E0` | 2/0 | `FUN_004A33F0` → `FUN_00461220`: `id, a`; idle node runs inline on the VM thread; busy (`+0x24 != 0`) → push `0xE` |
| 0x87 | `FUN_00483710` | 1/1 | `FUN_004A3390`: `ptr, id`: `*ptr = +0x68` then `+0x68 = 0xffff0000` sentinel; push 0 |
| 0x88 | `FUN_00483740` | 4/1 | `FUN_004A3450`: `id, discard, count, ptrSrc, async`: copies `count × 0x834` bytes (2100/row, `FUN_004D4020`), queues `{+0x24=1, +0x28=0, +0x2C=GrdFld id, +0x30=count, +0x34=payload}`, `SetEvent`; `async==0` → inline `FUN_00461240`; busy → `0xE` |
| 0x8A | `FUN_004837A0` | 3/2 | `FUN_004A3720`: `ptr0, ptr1, id, b, a`: always async — `{+0x24=1, +0x28=2, +0x2C=ptr0, +0x30=ptr1, +0x34=b, +0x38=a}`, `SetEvent`; busy → `0xE` |
| 0x8C | `FUN_00483800` | 2/0 | `FUN_004A3560` → `FUN_004613B0`: `discard, id`; idle only, else `0xE` |
| 0x8D | `FUN_00483830` | 4/1 | `FUN_004A35D0`: `id, a, ptrSrc, b, async`: async (`b != 0`) → alloc `0x834`, copy `0x20D` dwords (2100 bytes), `{+0x24=1, +0x28=1, +0x2C=a, +0x30=payload, +0x34=b}`, `SetEvent`; else inline `FUN_004613F0`; busy → `0xE` |
| 0x8E | `FUN_00483890` | 2/1 | `FUN_004A36B0` → `FUN_00461710`: `ptr, id, a`; idle only, else `0xE` |

### 5.1 Method ground truth (2026-10-13 Ghidra pass)

- **`FUN_00461220` (0x84)**: `if (a > 0) { eval->trackCount(+0x20) = a; return 0; } return
  0x90000002;` — nothing else. The "inline run" the stub table suggests is just a count set.
- **`FUN_00461240` (mode 0)**: bank (re)build. `a == NULL` → teardown: call the `+0x10`
  sub-object's vtable+0 (arg 1), free each slot's 6 resource pointers (per-slot dwords
  `+0x854/+0x858` and the 16 `+0x85c/+0x860` pairs — stride `0x237` dwords = `0x8dc` bytes),
  zero the count `+0x24`, free the bank `+0x28`. Non-NULL → reject `count > 0x40` with
  `0x90000002`; teardown; `FUN_004613B0(this, a)` (retarget); set count; calloc
  `count × 0x8dc`; for each slot i call `FUN_004613F0(this, i, rows + i·0x20d, 1)`.
- **`FUN_004613B0` (0x8C)**: release the old `+0x10` (vtable+0 with arg 1) and store
  `FUN_0045B0A0(a)` — the render-side object resolved from a `DCTELgclGrdFldMngr` id.
- **`FUN_004613F0` (mode 1)**: reject `slot >= count` with `0x90000003`; copy `0x20d`
  dwords into `bank + slot·0x8dc`; if `row[0] == 0` → `slot[0x20d] = slot[0x20e] =
  0xffffffff`; else resolve the track: `FUN_0045B560(sub, &slot[0x20d], row[0])`,
  `FUN_0045B5E0(sub, &wh, row[0])` → `slot[0x20f] = w·h − 2`; when `flag != 0`, build
  resources: 16 `FUN_00462640` keyframe probes into a 5-int stack array, `FUN_0045BA80(sub,
  row[0], row[0x8d], row[0x8e], n, keys, 0, 1)`, then `FUN_0045BFC0` builds a `w·h·0x1c`
  buffer into `slot[0x215]` (flag 0) and, on failure or not, retries into `slot[0x216]`
  (flag 1); finally 16 more pairs at `slot[0x217+2k]`/`slot[0x218+2k]` from per-index
  `FUN_00462640` probes (each pair freed first). Slot resource words = `+0x214..+0x246`.
- **`FUN_00461710` (0x8E)**: reject `slot >= count` with `0x90000003`; copy `0x20d` dwords
  `bank + slot·0x8dc` → `*ptr`. Pure bank readback.
- **`FUN_00461750` (mode 2, op 0x8A)**: the draw-list compiler. Sets `eval->cur(+0x2c) =
  slot`; runs `FUN_00462B40` over every slot; queries the target dims (`FUN_0045B340`)
  into `+0x18/+0x1c`; snapshots the whole bank (`count × 0x8dc` copy) so later writes don't
  alias; then for each track pair of the selected slot's row: `FUN_0045B6E0` (arm, with
  parent row `row[3]` armed first when ≥ 0), `FUN_0045B7C0`/`FUN_0045B840` (the secondary
  track list), `FUN_0045B510`, `FUN_0045B9F0` (fetch pairs), `FUN_0045B8E0`/`FUN_0045B940`
  (per-pair draw records, 0x4c bytes each: {keyX, keyY, kind 6/7, idx, ...}) with the
  owner filter `FUN_00463210` + `row[1] & ownerMask` and 16 nested `+0xae`-stride rows
  (`kind 7`, gate `row[0xc] < 0`); grows the record array by doubling; finishes with a
  greedy worker-assignment pass (each unfrozen slot → the worker with the least
  `slot[0x6c] + slot[0x4b]` cost, into `+0x30`), `FUN_0044D8F0(warn, 1)` on each slot's
  sub-object, then filters records whose six `+0xd..` words aren't all `0x80000000`,
  packs 7-dword entries `{...}` with a kind fixup (+0/1/2 when `rec[2] == 0`),
  `qsort` by dword 0 (`FUN_00464900`), and writes min(fetched, `*param_2`) entries to
  `param_1` / the count to `*param_2`.

**Dependency decode (2026-10-13, second pass).**

- **The `+0x10` sub-object = a detached `GrdFld_t` clone.** `FUN_0045B0A0(desc)` (null when
  `desc[4] == 0`) runs the vtable+0x20 factory then `FUN_0045B0D0(clone, desc[2], desc[3],
  desc[4], desc[7], desc[0x14])`: `FUN_0045B2C0` = `GrdFld_SetGrid(w, h, cells)`, then a deep
  copy of the source's snapshot list (`{id, w·h dwords, next}` = the port's `GrdFldSnap_t`)
  and node list (13-dword headers, 0x34-byte nodes, `node[0xb]` sub-lists whose 0x20-byte
  entries carry two `w·h·0x1c` record grids). Every `FUN_0045Bxxx` call the evaluator makes
  is this clone's manager API: `FUN_0045C0F0` = the node walk (`+0x50` head, link `+0xc`);
  `FUN_0045B340` = dims (`+8/+0xc`, `0x80000002` when cells == NULL); `FUN_0045B560/B5E0` =
  the node `+4/+8` pair and `+0xc` accessors (`0x80000003` on miss); `FUN_0045B840` =
  `FUN_0045B7C0` count query + `FUN_00460870`/`FUN_00460960` fetch; `FUN_0045B8E0/B940` =
  `FUN_004609E0`/`FUN_00460A50` wrappers (cell-object query at `records + 4 +
  (w·y + x)·0x18`, vtable+0x10(obj, 0); status remap `3/6 → 6`, `4/5 → 7`, else −1);
  `FUN_0045BA80` = the per-keyframe propagation runner (5-dword keyframe descriptors, seeds
  the child queue via vtable+4, accumulates `w·h` cells × 7 dwords per keyframe);
  `FUN_0045BFC0` = the keyframe-grid lookup copying one of the two `w·h·0x1c` buffers
  (`0x8000000d` unknown keyframe, `0x8000000e` grid not built).
- **Evaluator slot-row layout** (`0x8dc` bytes): dwords `[0..0x20c]` = the payload copy;
  `[0x20d]/[0x20e]` = the track pair; `[0x20f]` = `w·h − 2`; `[0x214]` = the keyframe-0
  block; `[0x217 + 2k]/[0x218 + 2k]` = the 16 per-keyframe grid pairs; byte offset `+0x854`
  onward = the 6 resource pointers `61240`'s teardown frees. The keyframes live **inside the
  payload rows**: kf 0 at byte `+0x254`, kf k at `+0x25c + k·0x58` (the probe
  `FUN_00462640(out, row, k)` reads `{used, +4, +0x28, +0x2c, +0x30}`, `0x90000004` when
  absent).
- **`FUN_00462B40`** = the per-slot parent rebalance: compute each other slot's reach (mode 1
  tracks: `B560` + `FUN_0045B760` + `B940` best-pair scan; else the `B340`/`B9F0`/`B940`
  region walk), then greedily pick the parent (`row[3]`, `row[0x210]/[0x211]`) under the
  ring-adjacency wind checks against `row[2]`/`trackCount`, and refresh `row[0x212]/[0x213]`.
- **`FUN_00461080` (the evaluator ctor)**: `{+8 = worker count, +0xc = FUN_0044D500(alloc
  0x44, n), +0x10/+0x14 = the order array, +0x18/+0x1c = dims, +0x20 = track count,
  +0x24 = slot count, +0x28 = bank, +0x2c = cur slot, +0x148/+0x14c/+0x150 = the compiled
  record list, +0x154 = 0x32, +0x158 = 0x43}`; config `{0x18000, 0x10000, 0xab85}` via
  `FUN_00462520`; completion callback `FUN_004648F0` (→ `FUN_004632E0`).
- **`DCDstrbtdPrcssng` (`FUN_0044D500`)**: `{+4/+8 = capacity/started, +0xc = 2, +0x1c = 1,
  +0x24 = slots, +0x28 = master CS (spin 4000)}`; each 0x7c-byte slot = `{0 = state,
  +4 = thread, +8 = id, +0xc = go event, +0x10 = done event, +0x14 = job, +0x18 = owner,
  +0x1c.. = 4 CSes}`. Slot 0 = the caller's own slot (state 1, no thread, its go event
  unsignaled); slots ≥ 1 spawn `_beginthreadex(FUN_0044DD50)` at normal priority; the ctor
  spin-waits (`Sleep(1)`) until every slot leaves state 0. The thread = a state machine:
  wait → work (`FUN_0044DC40`) → `1, sig, 3, sig, 2, sig, 0, sig`; the run flag =
  `FUN_00420970`. The repo's `OS_ThreadStart/Join/Atomic*` (`inc/bgi/os.h`) cover this.
- **`FUN_004632E0` (the completion handler, ~700 lines)**: pops the next compiled record
  (`+0x14c` cursor over `+0x148/‌+0x150`), clones the bank, re-arms the tracks
  (`GrdFld_SetPos` on the clone per slot), then evaluates the move through the clone:
  kinds 0/6/7 re-run `FUN_0045BA80`+`FUN_0045BFC0`, walk the 16 keyframe pairs, accumulate
  `row[0x9x]`-weighted costs, spend availability (`row[7]` and the `+0x4d/+0x6d`
  counters), reorder the worker assignment (`+0x30`) by `slot[0x6c] + slot[0x4b]`, and
  write the six `+0xd..` cost words plus `row[0x4b]`. `DCTESLGEvaluator` = the SRPG
  (simulation-RPG) battle AI cost engine: sub-system C is the tactics-battle grid
  evaluator, not a rendering helper.

**Port status.** Sub-system C is decoded at this level but NOT ported — the six methods
sit on top of the detached-`GrdFld_t` clone (`FUN_0045B0D0`'s deep copy is new code; the
struct shapes match the ported module), the evaluator helpers (`FUN_00462520/62540/625E0/
626C0/629E0/63260/63290/64900/64920`, `FUN_00460960/609E0/60A50`, `FUN_0045B760`,
`FUN_0045C0F0`), and the `DCDstrbtdPrcssng` worker farm (events + CSes + real threads;
`OS_ThreadStart` covers the primitive). Wiring the 11 stubs before those exist would be a
non-functional scaffold, so they stay `MSG_UNDEF_EVAL`. The port leg needs, in order: the
clone constructor, the child/manager accessor set, the cost helpers, then
`src/gfx/evaluator.c` with the farm and the 11 stubs, then a host smoke.

## 6. Findings

1. **Port gap (updated 2026-10-13)**: nothing is ported in THIS tree —
   `ops_base.c` fills `vm_optable_D0` with NULL, so all 50 populated
   sub-ops (A, B and C alike) fatal `MSG_UNDEF_EVAL`. The earlier
   "A and B ported (39 of 50)" claims describe the since-deleted
   `openbgi/` module tree.
2. Three RTTI-named subsystems ride one opcode family: `DCTELgclGrdFldMngr` (radial-LUT
   gradation-field objects), `DCTELgclSpcMngr` (`0x40 × 0x70` slot table, ref-counted + CS),
   `DCTESLGEvaluator` (the SRPG battle AI: a worker farm over `DCDstrbtdPrcssng` evaluating
   move costs on a detached clone of the field objects). Method-level semantics are
   reconstructed for A (§3), B (§4/§4.1), and C's methods + full dependency chain (§5.1);
   C's port is blocked on the clone/accessor/cost-helper set and the thread farm
   (see §5.1 port status).
3. `FUN_004A1FA0` (status translator) is shared by all three families and is the exact
   contract point a port implementation must reproduce, including the `-1` default.
4. The `0x88`/`0x8D` payload stride `0x834` bytes (2100) is the only payload-size constant in
   the family; both ops free the copy inside the worker after the mode-0/1 call.
