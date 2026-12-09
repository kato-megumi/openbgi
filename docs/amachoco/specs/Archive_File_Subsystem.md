# Archive / File Subsystem — lookup & extract core

Static Ghidra decompile of `amachoco.exe`. The container FORMAT specs (PackFile .arc
file table, BURIKO ARC20, ._bp, DSC codec, CompressedBG___, bw audio) are in
`bgi_reverse_engineering.md` §"container formats". This document maps the LOOKUP and
EXTRACT machinery the file opcodes ride on (Sys0.0x30/0x34/0x35 and every loader that
resolves `archive:name` pairs).

## 1. Chain

```
Sys0.0x30 ReadFile / 0x34 FindFile / 0x35 GetFileSize (FUN_004933d0/00493540/00493570)
  └ FUN_00470dd0(file/dir, name)                    # size probe; 64 MB shared scratch
      ├ FUN_00470530(scratch, root, name) → FUN_00470420
      │    FUN_00470420: absolute path? → FUN_004700b0 direct
      │                 else join root, retry per search-path dir (DAT_0053dd18 list)
      │    FUN_004700b0: exists → open → size → read → FUN_0046fe20
      │    FUN_0046fe20: format sniff + unpack + extract [offset,limit)
      └ (file != NULL) subdir/archive probe FUN_00470400(scratch, path, name)
           + fallback second root DAT_0053dd20 when 0x80000010 and DAT_0053d3f0 valid
```

`FUN_0046f450(path)` = absolute-path test: `p[0]=='\\' || p[1]==':'` — not a wildcard
matcher (the engine has no `xxx` rewriting anywhere; native wildcard enumeration =
Sys0.0x24/0x25, §6).

## 2. Size probe `FUN_00470dd0(file, name)`

- Allocates a **0x4000000 (64 MB) scratch** (`FUN_004c8e7b`), zeroes first 16 bytes,
  frees at exit (`thunk_FUN_004da1c4`) — every probe pays a 64 MB alloc.
- `FUN_00470530(scratch, &DAT_0053d0e0, name)` — primary root `DAT_0053d0e0`
  (game/install dir context).
- `file != NULL` → `FUN_004a06a0(pathbuf, &DAT_0053d0e0, file, -1)` (path join) →
  `FUN_00470400(scratch, pathbuf, name)` — probe inside `file` (a subdirectory or an
  archive image name).
- Not found (`0x80000010`) → if `FUN_0046f580(&DAT_0053d3f0)` (alt dir exists) →
  join against **second root `DAT_0053dd20`** and retry.
- Result ≥ 0x80000000 → return 0.

Search roots / paths:

| Global | Role |
|--------|------|
| `DAT_0053d0e0` | primary root (game dir) |
| `DAT_0053dd20` | fallback root (cwd/save area) |
| `DAT_0053d3f0` | alt dir gate (movie dir in Grp2 0xF2) |
| `DAT_0053dd18` | extra search-path linked list, entries `{+0x00 dir string, +0x04/8 next}`; only walked when `DAT_00525c3c != 0` |

## 3. Open core `FUN_004700b0(scratch, outSize, path, off, len)`

1. `FUN_0046f730(path)` exists check → miss = **1**.
2. `FUN_00431c30(fileObj)` ctor; `FUN_00431e20(fileObj, path)` open → fail = **1**.
3. `FUN_00432030(fileObj)` size; `> 0x4000000` (64 MB) = **6**.
4. alloc + `FUN_00431f90(fileObj, buf, size)` read; short read = **5**.
5. `FUN_0046fe20(scratch, outSize, buf, size, off, len)` (§4); free buf; close.

## 4. Format sniff + extract `FUN_0046fe20(scratch, outSize, buf, size, off, len)`

Branches on content:

- **"DSC FORMAT 1.00"** (`FUN_0046e490` memcmp): `size = buf[+0x14]` (dword — the DSC
  out-size field); `> 0x4000000` → **6**; alloc; `FUN_0046e440(dst, buf)` decode;
  decoded != size → **5**.
- **Else if `FUN_004ac8f0(buf) == 0`** (raw bitmap header shape): pixel size math from
  header dword `buf[+0x10]` = `(hi16 height)×(lo16 width)` and word `buf[+0x14]`:
  `bpp==0x18 → 4 else bpp>>3`; `size = w*h*bpp + 0x10`. Then **BF_Movie decode on a
  worker pool** (resolved 2026-09-21): `FUN_004c8e3d(0x44)` temp object;
  `FUN_0041fdb0(DAT_0053e970)` is a plain getter returning the configured
  **decode-thread count** (`DAT_0053e970+4`) — NOT a key registry;
  `FUN_0044d500(tmp, nThreads)` = `DCDstrbtdPrcssng` ctor: nThreads worker slots of
  0x7C bytes (slot +0 state, +4 thread HANDLE, +8 index, +0xC/+0x10 events,
  +0x1C.. 4 critical sections), each spawned via `__beginthreadex(FUN_0044dd50)`
  (loop: `FUN_0044dc40` pop job → 0 = block on event; run flag
  `FUN_00420970(this)`); ctor waits for all workers to signal ready;
  `FUN_004acab0(dst, buf, pool)` submits the actual decode: seeds a 0x40-byte
  header with magic `"BF_Movie_______"`, copies the compressed payload
  (`buf[+0x28]` size at `buf[+0x30]`), runs `FUN_00474660` + `FUN_004744e0`
  (decrypt/decompress prep; fail → job error 5), decoder ctx `FUN_004a77e0` +
  `FUN_004a93b0(ctx, &dst, hdr, src, srcEnd)`, then repacks rows to tight stride
  when `(w+7)&~7` padding existed (job errors: 0 ok, 0xB→9, else 8). Pool released
  via `vt[0](1)` after the job.
  **Codec structure (resolved 2026-09-21, `FUN_004a7a70`/`FUN_004a93e0`)**:
  header check = magic `"BF_Movie_______"` (mismatch → 8) + version word at
  +0x10 ∈ {0x10000, 0x10001} (else 9); fields `+0x14` = width, `+0x18` = height,
  `+0x1C` = bpp (0x20 = 32bpp path). The frame data is a **two-Huffman-table,
  8-row-strip video codec**: 16 + 176 var-length entries read via `FUN_004ab490`
  (bit-length prefixed), trees built by `FUN_004abdc0` (16- and 176-symbol
  alphabets), canonical code tables by `FUN_004abc50`; strips = `(h+7)>>3`
  8-row bands with a 4-byte-offset table, each decoded by a 0x84-byte context
  (`+0x04` bitstream ptr, `+0x08` remaining, `+0x0C` pixel dst, `+0x20` 6-plane
  scratch, `+0x58/0x6C` the two trees, `+0x80` plane-mode flag). Version
  0x10001 adds a 2-plane variant (first strip dword = 1/2 selector; 2 → extra
  `stripW*2` plane alloc). Jobs run via `FUN_004aaa20`/`FUN_004aaa10` on the
  `DCDstrbtdPrcssng` pool, then `FUN_0044d8f0(pool, 1)` flush. **Per-strip
  decode driver RESOLVED** (2026-09-21): `FUN_004aaa10` → `FUN_004a9a80` —
  lock (ctx+0x10), pick strip `FUN_004aaa30` (−1 = none), ctx = base(+0x14) +
  idx·0x84, then by ctx[0] mode: **mode 0** = Huffman path —
  `FUN_004ab580(scratch=ctx[8], remaining=ctx[4], dst=ctx[1], tree1=ctx+0x68,
  …)` then `FUN_004ab7d0` (second alphabet, tree2=ctx+0x7C), then `FUN_004a9c0`
  plane finish; **mode 2** = raw: ctx[1]==NULL → zero-fill ctx[4] bytes at
  ctx[3]; ctx[0x20]==1 → `FUN_004ac4a0` direct copy;
  ctx[0x20]==2 → `FUN_004ac730` two-plane read + `FUN_004ac110` interleave
  (plane stride `(w·h+7)>>3`). The core bit decode `FUN_004ab580` = per-plane
  **Huffman delta decoder**: symbols ≤ 16 bits (`FUN_004ab8e0`), symbol→value
  with **sign recovery** (`v = (v | −1<<len)+1` when the code's high bit is
  clear — zigzag-style), running accumulator `acc = (acc + delta) & 0xFFFF`,
  u16 stores stepping 0x40 samples apart `[INFERENCE: one pass fills one phase
  of an interleaved/plane layout; multiple passes complete the strip]`.
  **Innermost helpers RESOLVED 2026-09-22** (correcting the earlier
  attribution — the sign recovery lives in `FUN_004ab580` itself, not in
  `FUN_004aba60`):
  - `FUN_004aba60(nBits, buf, &bytePos, &bitPos)` = **raw MSB-first bit
    reader**: returns the next `nBits` bits (big-endian, MSB first) at the
    cursor `{bytePos, bitPos}`; multi-byte loop assembles `8−bitPos`-wide
    pieces; cursor wraps bit 8 → next byte. No symbol semantics at all.
  - `FUN_004ab8e0(buf, &bytePos, &bitPos, treeBase, ?, minSym, lenTable,
    symTable)` = **canonical two-level Huffman symbol decoder**. Reads 8 bits
    via `FUN_004aba60` as a lookahead index: `lenTable[idx] = codeLen`,
    `symTable[idx] = symbol`. Fast path (`len != 0`, codes ≤ 8 bits): consume
    exactly `len` bits (cursor arithmetic subtracts the peek back out: net
    advance = len) and return the symbol. Slow path (`len == 0`, longer
    codes): `symTable[idx]` is the **tree node id reached after those 8 bits**;
    bit-by-bit (MSB first, node struct at `treeBase + node·0x18`: bit
    clear → child `+0x10`, bit set → child `+0x14`) until node id <
    `minSym` = terminal symbol; return it. **Decompile-confirmed
    2026-09-22**: the peek runs on cursor COPIES; the slow-path walk reads
    from the post-peek cursor (its first bit = peeked bit 8), so
    `symTable[idx]` is the tree node already reached by the 8 peeked bits;
    the fast path recomputes its net advance `len` from the original
    cursor.
- **Else** (`FUN_004024b0(buf)` header check, resolved 2026-09-21): magic
  `"CompressedBG___"` (`_strcoll`, mismatch → `0x80000003`); same size math; decode
  `FUN_004749c0(dst, buf)`: copy payload → `FUN_00474660`/`FUN_004744e0` decrypt
  prep (fail `0x80000004`) → Huffman table parse `FUN_00474350` (1028B) → tree
  build `FUN_00474020` (3066-int) → LZ77+Huffman decode `FUN_00474800` →
  delta-unfilter `FUN_00473f50` → attach via `FUN_00473c50`; **bpp 0x18 promoted to
  0x20 with format code 7**. Same Huffman/LZ77 code family as DSC `FUN_0046e440`.

Extract stage: `off == 0 && len == 0` → `len = size` (whole blob); guards
`len == 0 || size < len` → **3**; `size < off + len` → **2**; else
`memcpy(scratch, unpacked + off, len)` (skip when unpacked into scratch directly),
`*outSize = len`, return **0**.

Error codes: 0 ok · 1 not found / open fail · 2 offset+len exceed · 3 size short ·
5 decode/read mismatch · 6 > 64 MB.

## 5. Loose-file locate `FUN_00470f50(out, dir, file)`

`FUN_0046f580(dir)` dir-exists gate → `L"%s%s"` join → `GetFileAttributesW`; on miss
walks the `DAT_0053dd18` list (`L"%s\\%s"` per entry, gated by `DAT_00525c3c`); found →
`FUN_0049fbe0(out, wpath, 1)` copies the path out. (Used by the movie opcodes,
Grp2 0xF0/0xF2.)

## 6. Mounted-archive registry (resolved 2026-09-21)

`DAT_0053ec8c` = head of a lazily-built chain of archive-registry nodes
(`FUN_004079f0`: lock `FUN_00407a80/90`, next ptr at `+0x320`; new node =
0x33C bytes, ctor `FUN_00407470`, vtable `0x004faedc`).

Node layout:

| Offset | Meaning |
|--------|---------|
| +0x04 | mounted flag (1 = index built) |
| +0x08 | archive file name (normalized, copied at mount) |
| +0x314 | entry count |
| +0x318 | data-section offset (per-format, below) |
| +0x31C | index array (0x80 bytes/entry) |
| +0x320 | next node |

Lookup `FUN_00407840(node, dirEntry, name)` (recursive over the chain):
`(**vt+0x20)(dirEntry)` = "is/mount this archive" (`FUN_00407aa0`: exact normalized
name compare vs +0x08; not mounted → mount `FUN_00407b90`; mounted → must match);
then `(**vt+0x1c)(name)` = `FUN_004082b0`: lower+normalize name
(`FUN_0049fc60` flag 1 + `FUN_004a05c0`), **linear scan** of the 0x80-byte index
entries (name at +0x00), hit → return `entry+0x64` (size); miss → next node; end of
chain → `0x80000010`.

Mount `FUN_00407b90(node, path)` — reads first 0x10 bytes, magic-dispatches:

- **`"PackFile   "`** (count at +0x0C): data offset = `count*0x20 + 0x10`; raw
  0x20-byte entry table read to temp; per entry → 0x80-byte index entry:
  normalized name from raw `+0x00` (16-B field), `index+0x60 ← raw+0x10` (offset),
  `index+0x64 ← raw+0x14` (size) — exactly the PackFile layout
  `{name[16], offset, size, reserved[8]}` from the format spec.
- **`"BURIKO ARC20"`**: data offset = `count*0x80 + 0x10`; 0x80-byte entries read
  directly; per entry `FUN_0049fa40` decides raw-vs-converted name (copy to scratch
  + `FUN_0049fc60` lower) then `FUN_004a05c0` normalize. Raw entry fields
  (empirical 2026-09-22, `data04400.arc`): `name[32]` at +0x00, **u32 offset at
  +0x60** (cumulative from data start), **u32 size at +0x64** — same index slots
  as PackFile; members are contiguous `header+data` blocks (a `bw` member's size
  includes its own 0x40-byte header).
- Anything else → `0x80000002` (not an archive).

Archive-entry read `FUN_00470210(scratch, node, name, off, len)` (via
`FUN_00470400`): strlen(name) > 0x5F → fatal `DAT_0050efc8` + `FUN_0046edd0`;
`FUN_00407840` size lookup (miss → `0x80000020`); alloc + `FUN_004077a0(buf, node,
name)` read entry payload (short → `0x80000050`); then the SAME sniff/extract core
`FUN_0046fe20` (§4) with error remap `2→0x80000030, 3→0x80000040, 6→0x80000060`.

No wildcard matching in this layer — mount and file-name compares are exact
(post-normalization).

**Root-fallback resolvers (resolved 2026-09-21):**
- `FUN_004711f0(outPath, name)` — loose-file probe: `GetFileAttributesW(name)`;
  miss → ensure search root `DAT_0053d3f0` (`FUN_0046f580`) → retry; hit → copy
  canonical path via `FUN_0049fbe0` and return 1.
- `FUN_00472330(outOpt, archiveObj, name, param_4)` — archive-entry probe with
  fallback: try `DAT_0053d0e0 + name` (primary root join) via
  `FUN_00407670(registry, archiveObj, path, param_4)`; miss + root-flag
  `FUN_0046f580(DAT_0053d3f0)` → retry with `DAT_0053dd20 + name`; hit →
  `FUN_00407730` resolve + `FUN_00407610` get pointer, and **`archiveObj+0x60 +=
  entryOffset`** (advance the archive's data cursor to the entry).

**Wildcard file enumeration (resolved 2026-09-21):**
- `FUN_004716b0(outBuf, outBytes, cap, pattern, recurse, prefix, maxCount)` —
  the file enumerator: `FindFirstFileW(pattern)` → skip directories →
  W→SJIS convert each `cFileName` (`FUN_0049fbe0`, flag 1) → append to outBuf
  (prefix-joined via `FUN_004a0700` when given); `recurse != 0` re-enumerates
  `dir\*` and recurses into subdirectories (skipping `.`/`..`); returns file
  count (−1 on buffer overflow), `*outBytes` = total bytes written.
- `FUN_004719f0(outBuf, cap, pattern, maxCount)` — directory-only variant
  (attribute 0x10, skips `.`/`..`), same buffer protocol, returns dir count.
- **Script-facing: Sys0.0x24** (`FUN_00493020`, slot VA 0x004FCFF8) pops
  **2** (2026-09-22 wrapper decompile, see Sys0_Grp0.md §0x24): pop1 = int
  scalar → FUN_004716b0 arg5 (recurse), pop2 = pattern (resolved, arg4);
  NULL-outBuf call → pushes the **matching file count**. **Sys0.0x25**
  (`FUN_00493060`, slot 0x004FCFFC) pops **5**: out buffer (arg1), cap
  (arg3), pattern (arg4), int (arg5), int (arg7 = count slot init); fills
  the buffer with the NUL-separated names and pushes count when the out
  buffer is non-NULL. Patterns go to `FindFirstFileW` **verbatim** — only
  native `*`/`?` wildcards; no engine-side `xxx` rewriting exists (no
  "xxx" string in the binary).
- Both handlers resolve popped args through `FUN_00498dc0` → `FUN_00498c70` =
  the **universal tagged-pointer arg resolver**: top 6 bits of the script value
  select the space — 0 = global memory (`DAT_0053ec94 + off`), 1 = thread-local
  (`FUN_0044bea0`), 2 = dynamic heap (`FUN_0041fe30`), 3 = object
  (`obj.vt+0x14(off)`), ≥4 = external module table (`DAT_004fd7b0` pointer
  pairs, fatal `DAT_00514450` on miss).

## 7. Previously-open items (all RESOLVED)


- `FUN_004a93b0` BF_Movie frame codec — **RESOLVED** (2026-09-21): container/
  strip/table structure §4 (two Huffman tables, 8-row strips, 0x84 contexts) +
  per-strip decode driver `FUN_004a9a80` (mode 0 Huffman / mode 2 raw + plane
  variants) and the Huffman delta reader `FUN_004ab580` §4. Innermost bit
  helpers `FUN_004ab8e0`/`FUN_004aba60` **RESOLVED 2026-09-22** (§4:
  two-level Huffman symbol decoder + raw MSB-first bit reader).
  (`FUN_0046e440` DSC decoder documented in `bgi_reverse_engineering.md`;
  CompressedBG `FUN_004749c0` resolved §4.)

- Resolved 2026-09-21: `FUN_0041fdb0` (getter → thread count), `FUN_0044d500`
  (`DCDstrbtdPrcssng` worker pool), `FUN_004acab0` (BF_Movie job submit + decode
  driver) — see §4.
- Resolved 2026-09-21: the engine exposes only native-wildcard enumeration
  (Sys0.0x24/0x25 → `FUN_004716b0`, §6); no `xxx` rewriting exists anywhere
  in the binary.
