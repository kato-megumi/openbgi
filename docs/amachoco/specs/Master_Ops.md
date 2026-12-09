# Master opcode table (0x00526610) — per-op contracts

Scope: amachoco.exe binary only (Ghidra VAs, raw reads). Port column cross-references
`src/vm/ops_base.c` (file:line) and `src/asm/opnames.c`.

## The table and its consumers

The main opcode dispatch table is `0x00526610`, 256 dword slots indexed by the **full
opcode byte** (slot `i` = opcode `0x+i`):

- `FUN_00497a70` (VM scheduler loop): fetches the op (`FUN_0044c210`), throws
  "undefined instruction" (`DAT_0050edd0`) on a NULL slot, calls the handler, and runs
  up to `0x100000` handlers per scheduling slice (return 0 = continue). Return-value
  switch: 2 wait, 3 reschedule via `FUN_0044bd70`, 4 thread end (`FUN_0044c1c0`),
  6 kill-all flag, other/5 next thread.
- `FUN_0046d6c0`: a secondary runner with the same table; error strings
  `DAT_0050ed70` (NULL slot path), `DAT_0050ece0`, `DAT_0050edd0`; treats "ran
  `0x10000000` handlers with no stop" as code 7.

**Census correction** (Function_Coverage.md): the earlier census framed this table as
"MASTER 0x20-0x7F, 60 slots". Both the range and the count were wrong. The table is
indexed from opcode 0x00; populated slots: 60 core ops (0x00-0x5F region), 30
mem/string/debug ops (0x60-0x7F), and 10 family dispatchers (0x80-0xFF) = **100
populated slots**. The "0x20-0x7F / 60" numbers came from reading the first dump's
offsets as opcodes; the family-dispatcher row for `0xC0` is `FUN_004825C0` (the Ext1
family dispatcher whose subtable sits at `0x004FB368` — not a second main table).

Empty slots (the 1.667 binary; the 1.66x port agrees): 0x03, 0x07, 0x0d, 0x0e,
0x0f, 0x12, 0x13, 0x18-0x1f, 0x2c-0x2f, 0x36, 0x37, 0x3b-0x3f, 0x41, 0x46,
0x47, 0x4a-0x4f, 0x5c — 36 empty core slots, 60 populated. Aokana 1.678/1.685
fills 26 of them (all but 0x07, 0x3d, 0x41, 0x4a-0x4f, 0x5c) through the
compact block of the last section, which also turns the empty tail 0x73 into
`pop`. (0x3b/0x3c = the port's `jcmp`/`shift_imm` opnames and 0x0f =
`store_local`: absent in this binary, but those opnames were right all along —
the slots go live in the 1.678 engines, and the port registers them there.)

## Thread primitives used by the handlers

| VA | Role (thread struct offsets) |
|---|---|
| `FUN_0044c1a0` | fetch op byte at the cursor (`+0x80`) without consuming |
| `FUN_0044c210` | fetch + consume op byte (advances `+0x80`) |
| `FUN_0044c230` / `FUN_0044c250` / `FUN_0044c270` | fetch u8 / u16 / u32 operand (`[+0x80 + +0x2c]`, advance 1/2/4); `+0x2c` = code base |
| `FUN_0044c1d0` | get IP (`+0x7c`, current op start) |
| `FUN_0044c1e0` | set IP (writes both `+0x7c` and the cursor `+0x80`) |
| `FUN_0044c200` | get FP (`+0x84`) |
| `FUN_00420fb0` | set FP (`+0x84`) |
| `FUN_0044be40` | stack used: `[+0x40] + [+0x44]` |
| `FUN_0044be50` | `[+0x40]` (outermost-frame base; 0 at rest) |
| `FUN_0044c330` / `FUN_0044c350` | pop4 / push4 (`+0x4c` = stack base, `+0x84` = FP) |
| `FUN_0044c370` / `FUN_0044c390` | frame push (allocates 8 bytes `{saved IP, prev}`, list head `+0x58`) / frame pop |
| `FUN_0044c2e0` / `FUN_0044c300` | PopStack / PushStack |
| `FUN_00498dc0` | resolve script pointer (strips tag, checks bounds) |
| `FUN_0047efe0` | sized store: size 0 = byte, 1 = 16-bit, 2 = dword; other sizes store nothing |
| `FUN_004d4020` | memcpy used by 0x0b/0x60/0x64 |

Pointer tags observed raw in this binary: data tag `0x8000000` (0x04 push_local_addr),
code tag `0x4000000` (0x05), heap tag `0xc000000` (0x70 lalloc / 0x71 lfree). The port
parameterises these per engine profile (`inc/bgi/version.h:181-186`).

## Core ops 0x00-0x0C (stack/pointer ops)

| Op | Handler | Contract | Port |
|---|---|---|---|
| 0x00 | `FUN_0047EE80` | → v: push sign-extended i8 operand | `Opcode_PushI8` ops_base.c:37 |
| 0x01 | `FUN_0047EEA0` | → v: push sign-extended i16 operand | `Opcode_PushI16` ops_base.c:44 |
| 0x02 | `FUN_0047EEC0` | → v: push u32 operand | `Opcode_PushI32` ops_base.c:50 |
| 0x04 | `FUN_0047EEE0` | → ptr: push `(FP - u16) \| 0x8000000` | `Opcode_PushLocalAddr` ops_base.c:58 |
| 0x05 | `FUN_0047EF10` | → ptr: push `(IP + s16) \| 0x4000000` | `Opcode_PushCodeAddr` ops_base.c:68 |
| 0x06 | `FUN_0047EF40` | → addr: push `IP + s16` untagged | `Opcode_PushCodeOff` ops_base.c:77 |
| 0x08 | `FUN_0047EF60` | ptr → v: resolve; u8 size 0 = (i8)\*p, 1 = (i16)\*p, 2 = (i32)\*p; any other size pushes the popped pointer value itself (undefined behaviour in the binary) | `Opcode_Load` ops_base.c:90 (port pushes 0 instead) |
| 0x09 | `FUN_0047F010` | ptr, v → v: sized store, keep value | `Opcode_StoreKeep` ops_base.c:131 |
| 0x0a | `FUN_0047F050` | v, ptr → : sized store (size byte after opcode) | `Opcode_Store` ops_base.c:142 |
| 0x0b | `FUN_0047F090` | ptr → : resolve; u8 n; memcpy n bytes from the instruction stream to p; advances the cursor by n | `Opcode_StoreInline` ops_base.c:153 |
| 0x0c | `FUN_0047F0C0` | ptr, v[n] → : u8 size, u8 count (0-255), pop count values into a 256-entry scratch, store last-popped at lowest address; stride = {1,2,4}[size] | `Opcode_StoreMulti` ops_base.c:164 |

## Control flow 0x10-0x17

| Op | Handler | Contract | Port |
|---|---|---|---|
| 0x10 | `FUN_0047F170` | → fp: push FP | `Opcode_PushFp` ops_base.c:183 |
| 0x11 | `FUN_0047F190` | v → : pop new FP; if `FP <= [+0x40] + [+0x44]` (stack used) set FP, else throw `DAT_0050f8cc` | `Opcode_SetFp` ops_base.c:190 (port: error when `v >= dataSize`) |
| 0x14 | `FUN_0047F200` | addr → : pop target; 0 throws `DAT_0050f980`; the target passes a tag check (vtable+4 call, 0 throws `DAT_0050f948`); set IP | `Opcode_Jmp` ops_base.c:204 |
| 0x15 | `FUN_0047F280` | v, addr → : pop addr, pop v, u8 cond; take addr when: 0 `v != 0`, 1 `v == 0`, 2 `v > 0`, 3 `v >= 0`, 4 `v <= 0`, 5 `v < 0`; same tag check/throw as 0x14. **From 1.665** (jeweha `FUN_00481cb0`, amachoco3 `FUN_004d0230`, aokana `FUN_1400cf980`; omoide 1.662 `FUN_00481970` still has this form): the cond byte comes first; `cond & 8` reads an s16 and targets opIP + s16 (no addr pop), else pops addr; then pops v and tests `cond & 7` (6, 7 never) | `Opcode_Jcc` (to 1.662), `Opcode_Jcc_665` |
| 0x16 | `FUN_0047F360` | addr → : frame-limit check `FP+4 <= used` else throw `DAT_0050f928`; push u16-relative target (`0x06` inline), frame-push, then tail-calls the 0x14 handler for the tagged jump | `Opcode_Call` ops_base.c:256 |
| 0x17 | `FUN_0047F3B0` | → : if `FP > [+0x40]` pop return addr, set IP, frame-pop; else **return 4** (thread ends) | `Opcode_Ret` ops_base.c:265 (port: `FP == 0` ends) |

## Integer arithmetic 0x20-0x2B (all: a, b → result, b = top)

| Op | Handler | Result | Port |
|---|---|---|---|
| 0x20 | `FUN_0047F3F0` | `a + b` | ops_base.c:287 |
| 0x21 | `FUN_0047F410` | `a - b` | ops_base.c:288 |
| 0x22 | `FUN_0047F430` | `a * b` (low 32) | ops_base.c:289 |
| 0x23 | `FUN_0047F460` | `a / b` signed; b = 0 pushes `-1` (no fault). **From 1.678** (amachoco3 `FUN_004cfd10`, aokana `FUN_1400cf3d0`, `CDQ; IDIV` 32-bit): b = 0 pushes `0x80000000`; koiniha 1.668 `FUN_004865f0` still pushes `-1`. No `b == -1` case: INT_MIN / −1 faults | `Opcode_Div`, `Opcode_Div_678` |
| 0x24 | `FUN_0047F4A0` | `a % b` signed; b = 0 pushes `-1`. **From 1.678** (amachoco3 `FUN_004cfcd0`, aokana `FUN_1400cf380`): b = 0 pushes `0x80000000` | `Opcode_Mod`, `Opcode_Mod_678` |
| 0x25 | `FUN_0047F4E0` | `a & b` | ops_base.c:290 |
| 0x26 | `FUN_0047F500` | `a \| b` | ops_base.c:291 |
| 0x27 | `FUN_0047F520` | `a ^ b` | ops_base.c:292 |
| 0x28 | `FUN_0047F540` | `~a` (single pop) | ops_base.c:323 |
| 0x29 | `FUN_0047F560` | `a << (b & 31)` | ops_base.c:293 |
| 0x2a | `FUN_0047F590` | `a >> (b & 31)` logical | ops_base.c:294 |
| 0x2b | `FUN_0047F5C0` | `a >> (b & 31)` arithmetic | ops_base.c:295 |

## Comparison / logical 0x30-0x3A (a, b → 0/1; b = top)

| Op | Handler | Pushes | Port |
|---|---|---|---|
| 0x30 | `FUN_0047F5F0` | `a == b` | ops_base.c:296 |
| 0x31 | `FUN_0047F620` | `a != b` | ops_base.c:297 |
| 0x32 | `FUN_0047F650` | `a <= b` signed | ops_base.c:298 |
| 0x33 | `FUN_0047F680` | `a >= b` signed | ops_base.c:299 |
| 0x34 | `FUN_0047F6B0` | `a < b` signed | ops_base.c:300 |
| 0x35 | `FUN_0047F6E0` | `a > b` signed | ops_base.c:301 |
| 0x38 | `FUN_0047F710` | `a && b` | ops_base.c:302 |
| 0x39 | `FUN_0047F750` | `a \|\| b` | ops_base.c:303 |
| 0x3a | `FUN_0047F790` | `!a` | ops_base.c:329 |

## Math / vector 0x40-0x5F

| Op | Handler | Contract | Port |
|---|---|---|---|
| 0x40 | `FUN_0047F7B0` | c, tv, f → `c ? tv : f` (c = deepest) | `Opcode_Select` ops_base.c:335 |
| 0x42 | `FUN_0047F7E0` | a, b, c → `a*b/c` via `__allmul`/`__alldiv`; c = 0 raises the CRT divide exception (no guard) | ops_base.c:344 (port substitutes 0, documented) |
| 0x43 | `FUN_0047F830` | y, x → angle: `FUN_00401150` quadrant-corrected atan2, result in 65536ths of a degree; (0,0) → 0; x = 0: y > 0 → 0x5a0000, y < 0 → 0x10e0000; y < 0 → 0xb40000 − … | ops_base.c:378 — **present here**, port gates it `GEN_1_69_472` (tag too late; see Findings) |
| 0x44 | `FUN_0047F860` | z, y, x → `(int)sqrt((y² + z²) + x²)`: the three signed dwords square as doubles, the two deeper squares sum first, CRT `sqrt`, then a truncating convert — a result at or past 2³¹ pushes `0x80000000`, the CVTTSD2SI indefinite | ops_base.c:477 (`Opcode_VecLen`, registered from the opset's 1.573 birth; mnemonic `vec_len`) |
| 0x45 | `FUN_0047F8D0` | az, ay, ax, srcPtr, dstPtr → : rotate the 3-int vector at src by three angles (Euler, order z then y then x) and store 3 ints at dst; angles in 65536ths of a degree (`π/11796480` per unit), results rounded `+0.5`; sin/cos via `FUN_004e9680`/`FUN_004e8f50`, float→int via `FUN_004e9950`/`FUN_004e7ef0` | `Opcode_Rotate3` ops_base.c:1778 (2026-11-28 wave, GEN_1_654); the opname is `rotate3` now — the old `rotate2d` row was wrong about the name as well |
| 0x48 | `FUN_0047FAE0` | angle → `(int)(sin(angle·π/11796480)·65536)` truncated | ops_base.c:357 |
| 0x49 | `FUN_0047FB30` | angle → `(int)(cos(angle·π/11796480)·65536)` truncated | ops_base.c:365 |
| 0x50 | `FUN_0047FB80` | bPtr, aPtr, dstPtr (all resolved) → `*(i64*)dst = a + b` with carry | ops_base.c:425 (same pointer shape) |
| 0x51 | `FUN_0047FBC0` | same, subtract with borrow | ops_base.c:430 |
| 0x52 | `FUN_0047FC00` | same, `__allmul` | ops_base.c:435 |
| 0x53 | `FUN_0047FC40` | same, `__alldiv`; no zero-divisor guard | ops_base.c:440 |
| 0x54 | `FUN_0047FC80` | same, `__allrem`; no guard | ops_base.c:445 |
| 0x55 | `FUN_0047FCC0` | a, b → `pow` in 16.16: both operands scaled `·2^-16`, `FUN_004da4e0` (libm pow), repack `·65536` with round and ±0x40/0xffc0 clamp to the 16.16 range; the decompile does not reconstruct which popped operand is the base | `Opcode_FixPow` ops_base.c:1787 (2026-11-28 wave, GEN_1_643) |
| 0x56 | `FUN_0047FD80` | a, b → `(i64)a*b >> 16` composed (16.16 fixmul) | `Opcode_FixMul` ops_base.c:1788 (GEN_1_636; opnames `fixmul`) |
| 0x57 | `FUN_0047FDB0` | a, b → b/a via `rcpss` + `FUN_0045d710` (no-op); a = 0 pushes 0.0f bits | `Opcode_FixDiv` ops_base.c:1789 (GEN_1_636; opnames `fixdiv`) |
| 0x58 | `FUN_0047FE50` | bPtr, aPtr, dstPtr → 4-int lane-wise add | `Opcode_VecAdd` ops_base.c:1790 (GEN_1_636; opnames `vadd`) |
| 0x59 | `FUN_0047FEA0` | same, subtract | `Opcode_VecSub` ops_base.c:1791 (opnames `vsub`) |
| 0x5a | `FUN_0047FEF0` | same, lane-wise `(i64)a*b >> 16` | `Opcode_VecFixMul` ops_base.c:1792 (opnames `vfixmul`) |
| 0x5b | `FUN_0047FF50` | same, lane-wise divide: `rcpps` + Newton refine, ×65536, ±0x40 clamp; zero lane → 0 | `Opcode_VecFixDiv` ops_base.c:1793 (opnames `vfixdiv`) |
| 0x5d | `FUN_00480050` | vPtr → dstPtr (resolved, returned via EDX): convert 4 lanes to float (`/65536`), `FUN_0045d680` = `rsqrtss` over `{x², y², z², w²}` (i.e. `{1/\|v.xyz\|, 1/\|y\|, 1/\|z\|, 1/\|w\|}`), repack ×65536 with ±0x40 clamp | `Opcode_VecNorm` ops_base.c:1794 (GEN_1_636; opnames `vnorm`) |
| 0x5e | `FUN_00480110` | s, vPtr, dstPtr → lane-wise `(i64)s*v >> 16` | `Opcode_VecScale` ops_base.c:1795 (opnames `vscale`) |
| 0x5f | `FUN_00480170` | s, vPtr, dstPtr → lane-wise divide by s (`rcpps`, refine); s = 0 → zero vector | `Opcode_VecDivScalar` ops_base.c:1796 (opnames `vdivs`) |

Empty math-region slots: 0x3b, 0x3c (port `jcmp`/`shift_imm` opnames), 0x3d-0x3f,
0x41, 0x46, 0x47 (port `lerp_ratio`/`lerp_fix` opnames), 0x4a-0x4f, and 0x5c.

## Memory / string / debug 0x60-0x7F

| Op | Handler | Contract | Port |
|---|---|---|---|
| 0x60 | `FUN_00480220` | dstPtr, srcPtr, n → memcpy | ops_base.c:461 |
| 0x61 | `FUN_00480260` | dstPtr, n → memset 0 | ops_base.c:470 |
| 0x62 | `FUN_00480280` | dstPtr, n, val → memset (low byte) | ops_base.c:479 |
| 0x63 | `FUN_004802B0` | aPtr, bPtr, n → memcmp (dword loop + byte tail), pushes `== 0` | ops_base.c:487 |
| 0x64 | `FUN_00480340` | dstPtr, size, count, srcPtr → copy `size` bytes from src `count` times, advancing dst (pattern fill) | `Opcode_Memrepeat` ops_base.c:1801 (2026-11-28 wave, GEN_1_588; opnames `memrepeat`) |
| 0x65 | `FUN_00480390` | hayPtr, len, maxCount, needlePtr → non-overlapping binary search of `len` bytes, at most maxCount probes, pushes match index or `-1` | `Opcode_Memfind` ops_base.c:1802 (GEN_1_588; opnames `memfind`) |
| 0x66 | `FUN_00480460` | sPtr, patPtr → offset of first match or `-1`; `FUN_004a0340` is a character-based search (mode `0xffffffff` autodetects the charset via `FUN_0049fa40`, mode `0x80000000` = wide path `FUN_004d3970`) | ops_base.c:499 |
| 0x67 | `FUN_004804B0` | dstPtr, srcPtr, oldPtr, newPtr → `FUN_004a07d0` replace-all, pushes replacement count (same push order as port) | ops_base.c:510 |
| 0x68 | `FUN_00480500` | sPtr → strlen | ops_base.c:520 |
| 0x69 | `FUN_00480530` | aPtr, bPtr → equality: **both strings converted to UTF-16** (`FUN_0049fb60`: charset autodetect — CP_UTF8 = 65001 when `FUN_0049fa40` validates the whole string as UTF-8, else CP932) and compared wide | ops_base.c:526 (port: byte `strcmp`; **behavioural delta** on strings where the two encodings compare differently) |
| 0x6a | `FUN_004805C0` | dstPtr, srcPtr → strcpy (`FUN_004a04a0`) | ops_base.c:561 |
| 0x6b | `FUN_004805F0` | dstPtr, aPtr, bPtr → strcpy then append at the end of a | ops_base.c:571 |
| 0x6c | `FUN_00480640` | sPtr → 4 pushes: `FUN_004a01f0` (charset-aware char decoder: mode 0 = SJIS lead-byte pairs via `FUN_004a01a0`, mode 1 = UTF-16 with surrogate-pair merge, mode `0x80000000` = single byte), then `FUN_00433980`/`FUN_004339a0` classify the char | ops_base.c:583/598 |
| 0x6d | `FUN_004806C0` | sPtr → lower-case in place (`FUN_004a05c0`) | ops_base.c:613 |
| 0x6e | `FUN_004806E0` | dstPtr, srcPtr, ch → quote with ch (`FUN_004a0940`) | ops_base.c:620 |
| 0x6f | `FUN_00480720` | dstPtr, fmtPtr → sprintf; varargs come off the thread stack (`FUN_004a0c90`) | ops_base.c:737 |
| 0x70 | `FUN_00480750` | size → ptr: vtable+0xc alloc; pushes `size \| 0xc000000`; `size + tag >= 0x4000001` throws `DAT_0050f904` | ops_base.c:762 |
| 0x71 | `FUN_004807A0` | ptr → : tag must be `0xc000000` else throw `DAT_0050fa00`; vtable+0x10 free; failure throws `DAT_0050f9cc`; success pushes the vtable's int | ops_base.c:776 |
| 0x74 | `FUN_00480830` | on → `FUN_00499350` (watch mode switch) | ops_base.c:985 |
| 0x75 | `FUN_00480850` | addr, size, namePtr → `FUN_00498e70` register watched region, pushes bool | ops_base.c:992 |
| 0x77 | `FUN_00480890` | id → `FUN_0044a200`: the live count of a display-object family — 0 sprites `+0x85c`, 1 filters `+0x884`, 2 effectors `+0x8ac`, 3 maps `+0x8d4`, 4 landscapes `+0x8ec`, 5 message windows `+0x934`, 6 screens `+0x95c`, 7 rain screens `+0x984`, 0x10 groups `+0xa0c`, 0x11 groups B `+0xa34` (the scene controller's per-family counters in `DAT_0053e968`); unknown id → `-1`. The same body in koiniha 1.668 (`FUN_00487eb0` → `FUN_00472650`), amachoco3 1.678 (`FUN_004ce3d0` → `FUN_0048e950`) and aokana 1.685 (`FUN_1400cd3a0` → `FUN_14007fc80`) | ops_base.c:1146, gfxmgr.c:344 (`Gfx_SceneCount`; id 4 answers 0 — no port instruction creates a landscape) |
| 0x78 | `FUN_004808B0` | textPtr, flag → MessageBox YESNO (`0x24`), default button YES when flag != 0 (`0x1024`) else NO (`0x1124`); pushes `result == 6` (IDYES) | ops_base.c:1005 |
| 0x79 | `FUN_00480910` | textPtr → MessageBox with thread context (`FUN_0046ee20` formatter, `FUN_00466530` box, style `0x1041`) | ops_base.c:1015 |
| 0x7a | `FUN_00480970` | v → MessageBox `"Number : %d ( $%.8x )"` with context | ops_base.c:1026 |
| 0x7b | `FUN_00480A00` | titlePtr, memPtr, size → hex dump box; `size-1 > 0x3ff` (i.e. size 0 or > 0x400) throws | ops_base.c:1039 |
| 0x7c | `FUN_00480C20` | aPtr, bPtr → `FUN_00473670`: gathers up to 128 entries (`FUN_00432410`) into a 1 MiB scratch, joins them newline-separated, and calls dialog `FUN_00467CC0(a, b, tpl, list)`, pushing its INT_PTR result | `Opcode_FontChoose` ops_base.c:1819 (2026-11-28 wave, GEN_1_492; opnames `fontchoose`): the port pops the two pointers and answers 0 — no host dialog (`tests/base_ops.c`) |
| 0x7d | `FUN_00480C50` | bmp, x, y, dataPtr, len, fontSize, colour → `FUN_004a3a50` + `FUN_00401F40` draw debug text; font-class failures throw (`DAT_0050faa8`/`DAT_0050fb24`/`DAT_0050fad4`) | ops_base.c:1079 |
| 0x7e | `FUN_00480D50` | textPtr → clipboard: UTF-16 conversion (`FUN_0049fb60`), `GlobalAlloc(0x2042)`, `CF_UNICODETEXT` (0xd) via `FUN_00435100`; pushes 1 on success — **present here**, port gates it `GEN_1_69_472` (see Findings) | ops_base.c:452 |
| 0x7f | `FUN_00480D70` | fmtPtr → sprintf with thread context, then MessageBox style 0; **the port treats pre-1.667 0x7f as `Opcode_Nop`** (ops_base.c:1091) — a behavioural delta, debug-only op |

Correction 2026-10-11 (row 0x77): "config fields" is wrong — the
offsets are **scene-controller internal counters** in the
display-object manager `DAT_0053e968` (ctor `FUN_00449940`,
`bgi_reverse_engineering.md`): the live count of each family's slot
table (id 3 `+0x8d4` is the **map** count, the "8 maps max" gate of
Grp0 0x70; the landscape count is id 4 `+0x8ec`). They are not game
config, and Sys0 `0x26/0x27` (ListDirs / MoveFile) never wrote them.
Verified 2026-11-28 against the ten resolvers of `FUN_0044a330` and
the create gates of Grp0 0x70 / Grp1 0x70; ported the same day
(`Gfx_SceneCount`).

Empty tail slots: 0x72, 0x73, 0x76 (the 1.667 binary and the 1.66x port
register nothing there; from 1.678 the compact block fills 0x73 with `pop` —
last section).

## Family dispatchers 0x80-0xFF

| Op | Handler | Family (subtable, census ref) |
|---|---|---|
| 0x80 | `FUN_00495CF0` | Sys0 (`0x004FCF68`) |
| 0x81 | `FUN_004974D0` | Sys1 (`0x004FD368`) |
| 0x90 | `FUN_0048B870` | Grp0 (`0x004FBF68`) |
| 0x91 | `FUN_00490040` | Grp1 (`0x004FC368`) |
| 0x92 | `FUN_00491BC0` | Grp2 (`0x004FC768`) |
| 0xA0 | `FUN_00492840` | Snd0 (`0x004FCB68`) |
| 0xB0 | `FUN_00484B40` | Ext0 (`0x004FBB68`) |
| 0xC0 | `FUN_004825C0` | Ext1 (subtable `0x004FB368`) |
| 0xD0 | `FUN_004838D0` | Eval0 (`0x004FB768`) |
| 0xE0 | `FUN_004664C0` | Ext2 (`0x004FAF68`) |
| 0xFF | `FUN_004A5430` | user ops |

## Findings and corrections

1. **Census correction**: master table indexed from opcode 0x00, not 0x20; 100
   populated slots, not 60. The old "0x20-0x7F" framing was a dump-offset error.
2. **Port GEN tags too late**: 0x43 atan2 (`ops_base.c:1334`) and 0x7e clipboard set
   (`ops_base.c:452`) are registered `GEN_1_69_472`..`GEN_LAST`, but amachoco carries
   both. Either amachoco is ≥ 1.69/472 or the tags are conservative; documented, code
   left unchanged (docs-only leg).
3. **Ops in the binary the port lacks**: 0x45 rotate (3-component, 3
   angles), 0x55 pow, 0x56-0x5f fixed-point/vector block, 0x64 pattern fill, 0x65
   bounded binary search, 0x7c selection dialog. The port registers
   handlers for none of these (ops_base.c), so a script reaching them gets
   `Opcode_NotImplemented`. (`0x77` sat on this list until 2026-11-28: it is
   `Gfx_SceneCount` in this tree and reads scene counters, not config.
   `0x44` left the same day: `Opcode_VecLen`, gated from the opset's
   1.573 birth.)
4. **Behavioural deltas**: 0x69 compares wide (codepage-autodetected) vs port byte
   `strcmp`; 0x7f is a real MessageBox op here, port pre-1.667 Nop; 0x08 load with an
   unknown size byte pushes garbage here, port pushes 0.
5. **Identical semantics confirmed** for: push/jump/call/ret block (ret ends the thread
   at the outermost frame), all integer ops including the −1-on-zero-divisor div/mod,
   select, jcc condition codes 0-5, store_multi's 256-value scratch and {1,2,4}
   strides, and the pointer-tag layout shape (code/data/heap raw tags `0x4000000` /
   `0x8000000` / `0xc000000`).
6. **Slot 12 was never renumbered** (2026-11-29): the note "jmp_rel at 12
   until the 1.678 renumber moves it to 13" was wrong. Jeweha 1.665's
   slot-12 handler is AddFp — fetch `0x0044CF20`, get-FP `0x0044CE90`,
   add, set-FP `0x00421A30` — and slot 13 reads 0 there; arcana 1.667
   (table `0x52F660`) and koiniha 1.668 (`0x534660`) carry the same
   slot-12 thunk with slot 13 empty, while amachoco 1.655 and omoide
   1.662 leave slot 12 empty. Slot 13 is born at 1.678 as jmp_rel; slot
   12 is AddFp from its 1.665 birth. The port's row, the assembler
   names and the operand formats follow (the phantom pre-1.678
   `jmp_rel`, its SLEBREL encoder arm included, is gone).
7. **Headless-boot halt slots read empty in the originals**
   (2026-11-29): the 1.685-zone boot runs halt on `94 3E B1 B5 DC
   F2` after the main-12 fix (see [library.md](../../dev/library.md));
   qword reads give 0 for `94 B1 B5 DC` in aokana 1.685 (master
   `0x1401C9B70`, two editions) and for `3E 94 B1 B5 DC F2` in
   koiniha 1.668 (master `0x534660`) - the originals never execute
   those opcodes at boot; a run reaching one is off the original's
   path, not short a registration.

## 1.68x main-table tail, 0xE2-0xFB (Aokana 1.685.3 x64, master 0x1401c9b70)

Scope extension: every other section of this file documents amachoco.exe
(1.667, 32-bit, master table `0x00526610`). This section documents the
Aokana **aokana_1685.exe** x64 engine and its master table `0x1401c9b70`
(256 qword slots, indexed by the full opcode byte), whose populated
0xE2-0xFB region does not exist in 1.667. Every stub below was read back
from its table slot and re-verified from raw disassembly on
2026-11-28/29. Port-ready artifact: `tmp/re/wave_mainext.c` (handlers,
registration/name/stack rows, tests); not yet integrated into
`src/vm/ops_base.c`. Empty region slots: 0xE1, 0xEB, 0xF3, 0xF6,
0xFC-0xFE.

Shared grammar of the region:

- A **reference word** is a u16 naming a frame local: bits 0-13 (mask
  `0x3fff`) the offset below FP, bits 14-15 the element width (0 a
  sign-extended byte, 1 a sign-extended word, 2 a dword; every other
  code acts as a byte in the vendor's if/else chains). A reference word
  used **without** a width spends all 16 bits on the offset, and the
  local is then read as a **raw dword** (`MOV EAX,[RAX]`, no width
  switch): the width next to it sizes only the store.
- E4-E7 take a two-value varint (`FUN_140088080`): a signed LEB128 whose
  bottom two bits carry the second element width and whose arithmetic
  `>>2` rest is the displacement/scale.
- Pointers resolve in the 1.68x layout (resolver `FUN_1400ef3d0`): kind
  `v >> 28` (0 global, 1 code, 2 data, 3 the local heap, 4-15 the
  size-class pools of Sys0 0x20), a 28-bit offset - two bits above the
  1.667 raw-tag layout, the same shape the port carries for `EF`. A
  local reference resolves `(FP - off) | 0x20000000`.

| Op | Handler | Contract | Port |
|---|---|---|---|
| 0xE2 | `FUN_1400cc690` | count u8 N; N+1 rounds of (ref16, pop v): store v sized `ref>>14` into local `ref&0x3fff`; the first ref stores the value popped first (pushed last) | `Opcode_StoreMultiLocal` |
| 0xE3 | `FUN_1400cc5f0` | count u8 N; N+1 rounds of ref16: push the sized element (`ref>>14`) of local `ref&0x3fff`, in code order | `Opcode_LoadMultiLocal` |
| 0xE4 | `FUN_1400cc540` | ref16, split varint: push the element (width `var&3`) at resolve(sized local + `var>>2`) | `Opcode_LoadLocalAdd` |
| 0xE5 | `FUN_1400cc480` | ref16, split varint, pop addend (before the local read): push the element (width `var&3`) at resolve(sized local * `var>>2` + addend) | `Opcode_LoadLocalIndex` |
| 0xE6 | `FUN_1400cc3d0` | ref16, split varint, pop ptr: store (sized local + `var>>2`) sized `var&3` through ptr | `Opcode_StoreLocalAdd` |
| 0xE7 | `FUN_1400cc310` | ref16, split varint, pop addend, pop ptr: store (sized local * `var>>2` + addend) sized `var&3` through ptr | `Opcode_StoreLocalIndex` |
| 0xE8 | `FUN_1400cc260` | ref16, pop f (top, the cond==0 value), tv, c (deepest): store `c ? tv : f` sized `ref>>14` into the local | `Opcode_SelectLocal` |
| 0xE9 | `FUN_1400cc1d0` | ref16, off16, pop v: store v sized `ref>>14` at resolve(raw local + off) | `Opcode_StoreLocalOff` |
| 0xEA | `FUN_1400cc140` | ref16, off16, sleb imm: store imm sized `ref>>14` at resolve(raw local + off) | `Opcode_StoreLocalOffImm` |
| 0xEC | `FUN_1400cc0e0` | sleb n, pop src (top), pop dst: memcpy(dst, src, n) | `Opcode_MemcpyImm` |
| 0xED | `FUN_1400cc060` | srcoff16 (full word), sleb n, pop dst: memcpy(dst, (FP-srcoff) \| 0x20000000, n) | `Opcode_MemcpyLocal` |
| 0xEE | `FUN_1400cbf90` | rel16: callee = opIP + s16; zero callee / past the code area / frame overflow are fatals (vendor order); frame-push opIP+3, jump | `Opcode_CallRel16` |
| 0xF0 | `FUN_1400cbe00` | ptr32, ref16, sleb disp: store (raw local + disp) sized `ref>>14` at resolve(ptr) | `Opcode_StoreAbsLocalAdd` |
| 0xF1 | `FUN_1400cbd50` | dstoff16 (full), ref16, sleb disp: store (raw local + disp) sized `ref>>14` into local(dstoff) | `Opcode_StoreLocalLocalAdd` |
| 0xF2 | `FUN_1400cbc80` | ptroff16 (full), off16, ref16, sleb disp: store (raw local + disp) sized `ref>>14` at resolve(raw local(ptroff) + off) | `Opcode_StoreLocalOffAdd` |
| 0xF4 | `FUN_1400cbbc0` | dstoff16 (full), imm32, ref16, s16 k: store (raw local * k + imm) sized `ref>>14` into local(dstoff) | `Opcode_StoreLocalMuladd` |
| 0xF5 | `FUN_1400cbad0` | dstoff16, aoff16, s16 k, ref16, s16 d (offsets full words): store (raw local(ref) * d + k + raw local(aoff)) sized `ref>>14` into local(dstoff) | `Opcode_StoreLocalMadd` |
| 0xF7 | `FUN_1400cba10` | ref16, off16, s16 k, pop v: push (sized element of resolve(raw local + off)) * k + v | `Opcode_PushLocalOffMuladd` |
| 0xF8 | `FUN_1400cb9a0` | imm32, off16 (full), s16 k: push raw local * k + imm | `Opcode_PushLocalMuladdImm` |
| 0xF9 | `FUN_1400cb8f0` | aoff16, s16 k1, boff16, s16 k2 (offsets full words): push raw local(b) * k2 + k1 + raw local(a) | `Opcode_PushLocalMadd` |
| 0xFA | `FUN_1400cb850` | imm32, ref16, s16 k: push the sized element (`ref>>14`) at resolve(raw local * k + imm) | `Opcode_PushLocalIndexAbs` |
| 0xFB | `FUN_1400cb7a0` | boff16 (full), ref16, s16 k: push the sized element (`ref>>14`) at resolve(((FP-boff) \| 0x20000000) + raw local * k) | `Opcode_PushLocalIndexLocal` |

Findings:

- **EE correction**: the callee is opIP + one s16 operand (return address
  opIP + 3). This supersedes docs/dev/conflicts.md ~445 ("sum of two
  inline operands"); that note belongs to its owner to update.
- **Raw-dword locals**: the pointer/index locals of E9/EA and the whole
  F region are read with a bare `MOV EAX,[RAX]`; the reference word's
  width bits size only the adjacent store/element load. A first-draft
  transcription had the width sizing those loads too.
- **E8 pop order**: pop1 is f (the cond==0 value, TOP of stack), pop2
  tv, pop3 c (deepest); the store is `c ? tv : f`.
- **Divergences** (shared with the ported `EF`): the vendor resolver keys
  on the FULL `v >> 28` and walks pointer-table registries for kinds >= 4
  - the port masks to `(v >> 28) & 3` and maps those onto the heap arm;
  the global-kind window `(v & 0xfff0000) == 0xfff0000` (library call
  targets) raises a ScriptError in the port. FA/FB index arithmetic can
  carry into the kind bits and re-kind a pointer - both sides compute
  the same 32-bit sum and resolve it identically, so that is parity, not
  divergence. No watch/Follow variants exist for the region (EF
  precedent), an open integration choice.
- **Split-varint edge**: decoding one plain SLEB and splitting (`>>2` /
  `&3`) matches FUN_140088080 bit for bit for every canonical encoding;
  only an over-long five-byte split varint with bits 4-5 set in its last
  byte truncates differently (vendor keeps them, port drops them) -
  malformed input only.
- **1.678 caveat**: E3-E7 are tagged GEN_1_678 per the fill lattice, but
  the 1.678 x86 twins (amachoco3) were not opened - if their reference
  words pack differently, E3-E7 need a second decode before that span
  goes live.

## 1.678/1.685 compact core block, 0x03-0x73 (Aokana 1.685.3 x64, master 0x1401c9b70)

Aokana 1.685.3 fills 27 of the slots the 1.667 binary leaves empty — 26 in
the core region plus 0x73 in the 0x60-0x7F tail — with a compact re-encoding
of the core instruction set: fewer operand bytes, the same computations.
25 slots go live from 1.678, "3E"/"3F" from 1.685. Port: the
GEN_1_678/GEN_1_685 block of src/vm/ops_base.c (tests/base_ops.c).

**Shared grammar** (fixed by the stubs themselves):
- operands inline in the code area: plain signed LEB128 varints (reader
  `FUN_140088160`, sign in bit 6 of the last byte); the same varint with
  the bottom two bits split off as an element width (`FUN_140088080` —
  one SLEB read then `>>2` / `&3` decodes it bit for bit, the
  split-varint note in the E2-0xFB section above); 16-bit local
  reference words (bits 0-13 the byte offset below FP, bits 14-15 the
  element width); raw u16/u32 fields.
- every pointer in the 1.68x layout of "EF", resolved by
  `FUN_1400ef3d0`: kind = `v >> 28` (0 the global area, 1 code, 2 data,
  3 the local heap, 4-15 the size-class pools), the offset
  `v & 0xfffffff` in every arm — the mask the resolver itself applies.
  Kind 0 honors the `(v & 0xfff0000) == 0xfff0000` library-call
  registry window (tables `DAT_14027cbc8`/`DAT_14027cbe0`). Only
  `v == 0` resolves to NULL; the vendor code then dereferences it (the
  port raises the "EF" bad-pointer ScriptError).
- the pools (alloc `FUN_1400ee5d0` = Sys0 0x20, free `FUN_1400ee750` =
  Sys0 0x21; amachoco3 1.678 `FUN_004e90b0`/`FUN_004e91b0`, the same
  table): six pools of (slots, offset bits, largest block, first kind)
  `{0x10000,12,0x1000,4}`, `{0x1000,16,0x10000,5}`,
  `{0x100,20,0x100000,6}`, `{0x10,24,0x1000000,7}`,
  `{0x10,26,0x4000000,8}`, `{4,28,0x10000000,0xc}`. Slot s of a pool
  is `((s >> (28-bits)) + first) << 28 | (s & ((1 << (28-bits)) - 1)) << bits`.
  Alloc takes the first pool whose largest block fits and that has a
  free slot; free and resolve match `first <= kind < next first`, free
  also needs the in-slot offset `ptr & ((1 << bits) - 1)` to be 0
  (kinds below 4 free nothing). Port: dynmem.c `kDynPools28`, chosen by
  the 28-bit tag shift of LAYOUT_E (dynFirst 4).
- element accesses: width 0 a byte, 1 a sign-extended word, 2 a dword,
  any other code a byte — load and store alike.

| Op | Stub | Contract (pop order: top first) | Port |
|---|---|---|---|
| 0x03 | `FUN_1400d0040` | flag u8 → v[flag+1]: below 0x80 a run of flag+1 varint immediates; 0x80-0x83 one immediate of the width the low bits name (0 a sign-extended byte, 1 a sign-extended word, 2 a dword, 3 the low dword of a u64 whose high dword the cursor still walks past); other bit-7 values a no-op | `Opcode_PushImms` (GEN_1_678) |
| 0x0d | `FUN_1400cfd00` | ptr ← packed{sz,imm}: the immediate stored through the popped pointer sized | `Opcode_StoreImm` |
| 0x0e | `FUN_1400cfc70` | u16 off, packed{sz,imm} → : stored to the local FP−off sized | `Opcode_StoreLocalImm` |
| 0x0f | `FUN_1400cfbf0` | v ← ref16: stored to the local the word names sized | `Opcode_StoreLocal` |
| 0x12 | `FUN_1400cfb40` | FP += SLEB — the original adds unchecked; the port keeps the "11" range guard. The slot is AddFp from its birth, not a 1.678 fill: jeweha 1.665's slot 12 is the same handler (thunk `0x00481C00`: fetch `0x0044CF20`, get-FP `0x0044CE90`, set-FP `0x00421A30`), arcana 1.667 / koiniha 1.668 carry it (`0x482580` / `0x485F50`), and amachoco 1.655 / omoide 1.662 leave the slot empty | `Opcode_AddFp` |
| 0x13 | `FUN_1400cfb10` | IP = opIP + s16 — the original sets it unchecked; the port keeps the "14" bounds guard (a target of 0 stays allowed). The slot reads 0 in every staged 1.66x build (jeweha, arcana, koiniha) | `Opcode_JmpRel` |
| 0x18 | `FUN_1400cf880` | → v: u32{width 30-31, pointer 0-29} — the element at `v & 0x3fffffff` (the kind intact in bits 28-29) loaded sized, pushed sign-extended | `Opcode_LoadAbs` |
| 0x19 | `FUN_1400cf810` | → v: ref16 — the local element loaded sized, pushed sign-extended | `Opcode_PushLocal` |
| 0x1a | `FUN_1400cf790` | → v: ref16 + SLEB — the local element plus the varint | `Opcode_PushLocalAdd` |
| 0x1b | `FUN_1400cf6f0` | v → r: ref16 + SLEB scale — the local element times the scale plus the popped index | `Opcode_PushLocalIndex` |
| 0x1c | `FUN_1400cf660` | → v: ref16 + i8 — the local element shifted (a negative count right arithmetically; count &31) | `Opcode_PushLocalShl` |
| 0x1d | `FUN_1400cf5e0` | v → r: ref16 — the local element times the value (the low 32 bits) | `Opcode_MulLocal` |
| 0x1e | `FUN_1400cf550` | v → r: ref16 — the value divided by the local element (32-bit, as "23"; a zero divisor gives the division's indefinite value 0x80000000) | `Opcode_DivLocal` |
| 0x1f | `FUN_1400cf4d0` | ptr → v: packed{sz,disp} — the element at ptr + disp (a full 32-bit sum, so a displacement can re-kind a wrapped pointer, as "FB") loaded sized | `Opcode_LoadRel` |
| 0x2c | `FUN_1400cf190` | v → r: v + SLEB | `Opcode_AddImm` |
| 0x2d | `FUN_1400cf150` | v → r: v * SLEB (the low 32 bits) | `Opcode_MulImm` |
| 0x2e | `FUN_1400cf100` | a, b → r: a + b * SLEB | `Opcode_MuladdImm` |
| 0x2f | `FUN_1400cf0a0` | v → r: v / SLEB through 64 bits (a zero divisor gives 0x80000000) | `Opcode_DivImm` |
| 0x36 | `FUN_1400ceed0` | v → r: full u8 sel + SLEB — the selector table `FUN_1400d0180` on (v, imm) | `Opcode_CmpImm` |
| 0x37 | `FUN_1400cee10` | v → : flags{sel 0-3, inv 7}, s16 rel, SLEB — `d0180` on (v, imm); a branch to opIP + rel when the condition holds (bit 7 clear inverts) | `Opcode_JccRel` |
| 0x3b | `FUN_1400cec80` | a, b → : flags + s16 rel — `d0180` on (a, b), the same polarity and check | `Opcode_Jcmp` |
| 0x3c | `FUN_1400cec30` | v → r: v shifted by i8 (a negative count right arithmetically; count &31) | `Opcode_ShiftImm` |
| 0x3e | `FUN_1400ceb80` | dst, a, b → : mode{sel 0-4, cmp 5, width 6-7} — `d0180`(a, b) when bit 5 set, else `d0230`(a, b); stored through dst sized (GEN_1_685) | `Opcode_StoreOp` |
| 0x3f | `FUN_1400ceaf0` | dst, v → : mode + SLEB — the same selectors on (v, imm); stored through dst sized (GEN_1_685) | `Opcode_StoreOpImm` |
| 0x46 | `FUN_1400ce660` | start, end, num, den → r: `SnapFix(((end - start) * clamp(num/den, 0, 1) + start) * 65536)`; a zero denominator is the 0 ratio | `Opcode_LerpRatio` |
| 0x47 | `FUN_1400ce580` | start, end, ratio → r: the same with all operands in 16.16 (empty in the 1.667 binary; the port's `muldiv_store`, at exactly 1.492, is another instruction under the number) | `Opcode_LerpFix` |
| 0x73 | `FUN_1400cd440` | v → : discarded | `Opcode_Pop` |

**The selector tables** (`FUN_1400d0180` compare, `FUN_1400d0230`
arith, both x64): `d0180` — 0 a==b, 1 a!=b, 2 a<b, 3 a<=b, 4 b<=a, 5 b<a
(signed), 6 a&b, 7 a|b, 8 a&&b, 9 a||b, default 0; the equalities carry
the "30"/"31" follow spoof (a program-file value equals an unmarked one
unless it is 0 or −1), the bitwise codes carry the operands' marks, the
rest make a fresh 0/1. `d0230` — 0 a+b, 1 a−b, 2 the low dword of a*b,
3/4 a signed 64-bit division/remainder, 5/6/7 and/or/xor, 8/9/10 the
shifts by the low 5 bits of b (left, right logical, right arithmetic);
a zero divisor in 3/4, and every code from 11, give the division's
indefinite value 0x80000000.

**Findings**
- **37/3B validation**: the taken branch calls the thread-vtable method
  at +8 whose failure message is the code-area bounds one —
  `0x140181810` 「IPにコード領域のサイズを超える値 [ $%X ] が設定されました」.
  That is the port's `MSG_IP_OUT_OF_RANGE` guard: only the taken branch
  is checked, and a target of 0 is within the area (no jump-to-null
  check).
- **"18" double mask**: the stub masks `v & 0x3fffffff` (the width bits
  30-31 off) before the resolver, which re-derives the kind from bits
  28-29 — the kind survives, only the width goes.
- **Snap**: 46/47 blend in floats and pack through the same snap as the
  1.66x vector ops — the lane eps 0x40 (`0x140189ed0`), the 0xffc0 wrap
  (`0x140189fa0`), 0x10000 (`0x140189ff0`) and 0xffff0000
  (`0x14018a1d0`) — the port's `SnapFix` matches them all.
- **Division widths**: "2F" and `d0230` 3/4 divide through 64 bits
  (INT_MIN / −1 does not fault); "1E" divides 32-bit, as "23" does.
- **Port divergences** (documented in ops_base.c): the "12"/"13" range
  guards where the vendor adds/sets unchecked; the zero pointer raises
  the "EF" ScriptError where the vendor dereferences NULL; the kind-0
  registry window raises a ScriptError (the "EF" divergence, unchanged).
- **Layout**: version.c's 1.678/1.685 entries are LAYOUT_E (28-bit
  offsets, tags 1 / 2 / 3, pools from 4), so `VM_TAG_DATA` is the
  0x20000000 the compact block uses and ResolvePtr walks the same pools
  as the block's resolver.
- **Fill vs survey**: the opset births predate the fill — the rows say
  0x03/0x0d/0x0e/0x13/0x36/0x37 born 1.678, 0x0f/0x12/0x18-0x1f/
  0x2c-0x2f/0x3b/0x3c/0x73 born 1.665, 0x46 born 1.662, 0x47 born
  1.492, 0x3e/0x3f born 1.685; the registration rows fill from 1.678
  ("3E"/"3F" from 1.685, "12" from its 1.665 birth) per the fill
  lattice. On the 1.669 profile the port keeps 0x0f/0x18-0x1f/
  0x2c-0x2f/0x3b/0x3c/0x73 at `Opcode_NotImplemented` and
  0x03/0x0d/0x0e/0x13/0x36/0x37 NULL (3E/3F NULL below 1.685).
