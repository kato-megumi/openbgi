# Sys1 (`0x81`) — system control: environment, input, files, window, installer

amachoco.exe only. Dispatcher `FUN_004974D0` → subtable `0x004FD368` (80 populated slots —
every slot full). All 67 handler VAs in §3 were taken from a direct dump and machine-checked
(zero mismatches). The 13 previously documented ops (0x00, 0x07-0x09, 0x30, 0x31, 0x44, 0x60,
0x61-0x63, 0xB8, 0xB9 — `bgi_reverse_engineering.md` §3/§9.2, `Platform_Behaviors.md`,
`Font_Text_Engine.md`) are listed in §2 and not re-derived here. Port refs are
`src/vm/ops_sys81.c` — 88 registration rows over 87 opcodes after the 2026-11-28 waves (`0x29` twice across a 1.553 renumber).

**2026-10-11 batch:** 22 more slots ported (57 registered now), backlog
47 → 25 — the dated bullet in `Port_Backlog.md` lists them with
blockers. Contracts pinned against the vendor during this batch:
`0x04` accepts 50..0xEA60 (`FUN_004A50D0`; the old "0xEA80" gloss here
was wrong), `0x2C` pops `name, st3, st2, st1` (`FUN_00496430`), `0x38`
pops `kind, dir, title, patterns, descs, count, out` — count is the
second-lowest of the seven (`FUN_004966F0`; the row's old
"customs[], flags" guess is gone), `0x44`/`0x48` pop `ref, codeSz,
stackSz, ip` and run a copy of the boot thread's code image starting at
`ip` (the ctor `FUN_0045ad00` builds the child with code/memory sizes
of 0; the provider call fills them — the port copies
`min(codeSz, loaded)` bytes behind a synthetic `ProgramHeader_t`),
`0xB8`/`0xB9` pop `sizeMode` and `op` as two separate words (op low
word, bit 16 = skip zero elements; `FUN_004A16D0`: sizes 1/2/4 compare
as values, 8 = low dword with a full-width equality test, sizeMode > 3
signs the ordered comparisons, ops 0 equal / 1 unequal / 2,3 threshold
bit clear/set / 4..7 less, less-eq, greater, greater-eq), and `0x80`'s
image layout (see the §3.7 row).

**2026-11-28 wave:** 30 more slots ported — `0x07-0x09 0x1D 0x27 0x2C 0x2D 0x32 0x36
0x37 0x39 0x3D 0x3E 0x48 0x61 0xB0 0xB7-0xB9 0xD0-0xD5 0xE0 0xEA 0xEC 0xED 0xF2`
(`tests/sys1ops.c` drives every one through the real thread and file machinery).
Contracts the wave re-pinned: `0xD0-0xD5` are **memory pools**, not stream objects
(the rows below are rewritten); `0x32` is a local-file read, not a disk-free query;
`0x2D` pops the name LAST; `0x39` pushes 1 always; `0x3D`'s first pop is the
drive-letter pointer; `0xEA` is a plain MD5; `0x1D` pushes 0/1; `0x2C` answers in UTC.

**2026-11-28 wave, aokana_1685 decode:** the seven 1.678 slots `0x01 0x06 0x34 0x8C 0x8D 0x8E
0x8F` (§3.9) — the contracts pinned against the aokana_1685.exe (1.685.3) stubs, the first
slots in this doc taken from that binary rather than amachoco.exe.

## 1. Port cross-check summary

- All 74 slots below are port-registered after the 2026-11-28 waves; operand-count parity
  was verified exact on `0x0A-0x11`, `0x14`, `0x18-0x1F`, `0x20`, `0x21`, `0x35`, `0x3A`,
  `0x60`, `0x62-0x65`, `0x6D-0x6F`, `0xD8`, `0xDA`, `0xE9`, and the wave pinned its 30 by
  host test; the upstream-served rows whose cells say "unaudited" still await their check.
- **Deltas**: `0x00` — vendor accepts code pages `0x32 .. 0xEA80` (stores `DAT_00526B88`);
  the port only accepts 0/1 (script-visible). `0xF7` — operand order reversed: vendor stack is
  `folder, name, target, args` (bottom→top; `FUN_0047C9B0` joins CSIDL_PROGRAMS + folder);
  the port pops `args, target, name, folder`. `0x18`/`0x19` — vendor returns the real touch
  API result/list; the port always answers 0/none (documented approximation). `0x66`/`0x67`
  are port-only (1.669 ops with no slot in this binary's table).

## 2. Previously documented slots (pointer)

| Ops | Contract source |
|---|---|
| `0x00` SetTextEncoding | Font_Text_Engine.md; delta vs port noted §1 |
| `0x07`-`0x09` identity/system-string ops | Platform_Behaviors.md §1.6 table |
| `0x30` raw file-range read | bgi_reverse_engineering.md §3 (status 0/1/2/3) |
| `0x31` HTTP GET w/ byte-range | Platform_Behaviors.md (WinInet) |
| `0x44` CreateThreadSized | bgi_reverse_engineering.md §9.2 |
| `0x60`, `0x61-0x63` display size table / mode count+index | bgi_reverse_engineering.md §3 |
| `0xB8`/`0xB9` memory search first/all | bgi_reverse_engineering.md §9.2 |

## 3. The 74 decoded slots

### 3.1 Environment queries (0x04, 0x0A-0x11, 0x14)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x04 | `FUN_00495D80` | `FUN_004A50D0` | `value` → ok: accepted when `value - 0x32 < 0xEA2F` (50..0xEA60, pinned against `FUN_004A50D0` 2026-10-11) → `DAT_00526B88 = value`, push 1; else 0 (a raw code-page store, same shape as `0x00`) | `SetCodePage` ✓ |
| 0x0A | `FUN_00495E30` | `FUN_0047A7A0` (registry query `FUN_00479990`) | `out` → ok: CPU brand string (0x40 bytes) | `CpuBrand` ✓ |
| 0x0B | `FUN_00495E50` | `FUN_00468420` (`FUN_004A08A0` + `DAT_0053C718` dwords) | `desc, ver, x`: adapter description (space-collapsed) + driver version as 4 words; `x` popped, ignored | `DisplayAdapter` ✓ |
| 0x0C | `FUN_00495E80` | `FUN_0047A840` (GetVersionExA, cached 0x25 dwords) | `ver, csd`: major/minor/build/platform + service-pack string | `OsVersion` ✓ |
| 0x0D | `FUN_00495F00` | inline `GlobalMemoryStatusEx` | `total, avail`: physical memory in MB (`>>20`) | `MemoryMB` ✓ |
| 0x0E | `FUN_00495F80` | `FUN_004684D0` + `FUN_00468500` | `out`: desktop size, aspect-halved for odd multi-monitor layouts | `DesktopSize` ✓ |
| 0x0F | `FUN_00495FB0` | inline `IsIconic(hWnd_0053EC84)` | → f | `IsIconic` ✓ |
| 0x10 | `FUN_00495FD0` | `FUN_00478AC0` (validate `FUN_004A3A30`, slot table `DAT_0053ED74`, stride 0x18) | `vk, on` → old | `KeyRepeatNew` ✓ |
| 0x11 | `FUN_00496000` | inline `GetKeyboardState` | `buf` | `KeyboardState` ✓ |
| 0x14 | `FUN_00496020` | `FUN_004784A0` (`DAT_0053ED40 = on`) | `on`: read keys while inactive | `KeysWhenInactive` ✓ |

### 3.2 Point tracks, touch, misc input (0x16-0x1F)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x16 | `FUN_00496040` | `FUN_00475D10` (frees list `DAT_0053DD1C`, sets `DAT_0053E744/-4C/-58`, doubles `DAT_0053E738`) | `id, fps` → ok (id < 0x201): define a point track | `TouchTracking` ✓ (upstream, unaudited; ops_sys81.c:1635) |
| 0x17 | `FUN_00496070` | `FUN_00475E40` (walks the track list, `FUN_00401150` = angle between points) | `outPairs, outAngles, start, count` → n: sample `count` track points (x, y) + inter-point angles | `TouchHistory` ✓ (upstream, unaudited; ops_sys81.c:1636) |
| 0x18 | `FUN_004960C0` | `FUN_00475C50` (`RegisterTouchWindow`/`UnregisterTouchWindow` via `DAT_0053E760/-64`) | `on` → api result | `TouchEnable` (port answers 0) |
| 0x19 | `FUN_004960E0` | `FUN_00475CA0` (touch list `DAT_0053E02C`, 6 dwords/point) | `buf` → n | `TouchPoints` (port answers 0) |
| 0x1B | `FUN_00496100` | `FUN_0046ADB0` (table `DAT_0053C850`, 0x24 entries) | `value, idx` → ok: store into a 36-entry table (idx < 0x24; overflow result `0x80000002` → push 0) | `PadKey` ✓ (upstream; ops_sys81.c:1643) |
| 0x1D | `FUN_00496140` | `FUN_0046ADD0` (queries the `DAT_0053C904` entry set, rect fields) | `ptr, kind` → 0/1 (an out-of-range kind answers 0 and leaves the buffer untouched — wave-pinned 2026-11-28) | `PadEntrySet` ✓ (ops_sys81.c:1651) |
| 0x1E | `FUN_00496180` | `FUN_004796E0` (`GetAsyncKeyState` modifier probe: VK_CONTROL/SHIFT/MENU + mouse bits `0x20`/`0x40`) | `kind` → ok: inject a click of that button at the cursor with the current modifier mask | `SimulateClick` ✓ shape |
| 0x1F | `FUN_004961A0` | `FUN_00436B20` (`DAT_00525B98 = mask`) | `mask` | `SetTweenKeyMask` ✓ |

### 3.3 Text conversion (0x20-0x21, 0x27)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x20 | `FUN_004961C0` | `FUN_0049FC60` (code pages `0x3A4`/`0xFDE9`, sniff `FUN_0049FA40`) | `dst, src, mode` → 1 when mode < 2 (or `0xFFFFFFFF`), else 0 | `ConvertText` ✓ |
| 0x21 | `FUN_00496210` | `FUN_004A0070` (MultiByteToWideChar 932 → WideCharToMultiByte 65001) | `dst, src` | `SjisToUtf8` ✓ |
| 0x27 | `FUN_00496240` | `FUN_0049FA40` | `str` → encoding id | `TextEncodingOf` ✓ (ops_sys81.c:1652) |

### 3.4 Name registry (0x28-0x2B) — normalized-name registry `DAT_0052B3D4`

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x28 | `FUN_00496270` | `FUN_00401320` (normalize `FUN_004A05C0`, `_strcoll` lookup) | `out, name, kind` → status (`0` ok, `1` bad kind `0x80000001`, `2` duplicate, `3` other `0x80000003`) | `FileOpen` (upstream at the slot; this name-registry contract unaudited — ops_sys81.c:1607) |
| 0x29 | `FUN_00496310` | `FUN_004015F0` → `FUN_00401560(…, 0, 0, 1)` | `out, kind` → status (result `0xFFFFFFFC` → push 4) | `FileClose` (upstream at the slot; this contract unaudited — ops_sys81.c:1608-1609) |
| 0x2A | `FUN_00496360` | `FUN_00401600` → `FUN_00401560(…, p3, p4, 0)` | `out, kind, p3, p4` → status | `FileTransfer` (upstream at the slot; this contract unaudited — ops_sys81.c:1610) |
| 0x2B | `FUN_004963D0` | `FUN_00401620` → `FUN_00401560(…, 0, p3, 0)` | `out, kind, p3` → status | `FileSeek` (upstream at the slot; this contract unaudited — ops_sys81.c:1611) |

### 3.5 File system (0x2C-0x3E)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x2C | `FUN_00496430` | `FUN_00472F60` (`FUN_00431E20` open, `FUN_00432040` 3×FILETIME) | `st1, st2, st3, name` → ok: the file's three times as SYSTEMTIMEs, in UTC (pop order `name, st3, st2, st1` — pinned against `FUN_00496430` 2026-10-11; the UTC answer wave-pinned 2026-11-28) | `FileGetTimes` ✓ (ops_sys81.c:1653; all three = last-write) |
| 0x2D | `FUN_00496480` | `FUN_00473010` (`FUN_00431ED0` open, `FUN_00432060`) | `name, st3, st2, st1` → status: set the three times — the name pops LAST (wave-pinned 2026-11-28; this row's old order had it first; the port sets the last-write time, creating a missing file) | `FileSetTimes` ✓ (ops_sys81.c:1654) |
| 0x2F | `FUN_004964D0` | `FUN_00471F70` (GetTempFileName + engine open + DeleteFileW; the resolved arg is discarded) | `x` → ok: temp-directory probe, 1 when a file could be made, opened and deleted | `DirWritable` ✓ (ops_sys81.c:1606; the vendor's temp-file probe — `TempProbe` on the flat line) |
| 0x32 | `FUN_00496620` | `FUN_004728D0` (drive-letter parse → open → read; the old `GetDiskFreeSpaceA` gloss was wrong) | `dst, sizeOut, path, size` → status: local-file read (wave-pinned 2026-11-28): a path without a drive letter answers 8; a drive path that fails to open answers 1; a hit copies `size` bytes to dst and writes the byte count to sizeOut | `ReadLocalFile` ✓ (ops_sys81.c:1655) |
| 0x35 | `FUN_00496670` | `FUN_00472AF0` (both roots; `0x80000010` retry via drive probe `FUN_0046F580`) | `arc, name` → size | `FileSizeFast` ✓ |
| 0x36 | `FUN_004966A0` | `FUN_0046F500` (remaps GetDriveType codes {2→2, 3→1, 4→3, 5→4, 6→5}) | `out` → n: normalize 26 drive-type dwords in place | `DriveTypes` ✓ |
| 0x37 | `FUN_004966C0` | `FUN_00472EA0` (`GetDiskFreeSpaceExW`, `>>20` to MB) | `out, path` → status | `DiskFreeMB` ✓ (ops_sys81.c:1657) |
| 0x38 | `FUN_004966F0` | `FUN_00471410` (tagOFNA `GetOpenFileNameA`, input suspended `FUN_00469F30(1)`) | `out, count, descs[], patterns[], title, dir, kind` (pop order `kind, dir, title, patterns, descs, count, out` — pinned against `FUN_004966F0` 2026-10-11; the two `count`-entry pointer arrays resolve in place, `FUN_00498DE0`); kind 0 open / 1 save / else push 4; push 0 chosen, `0xFFFFFFFF` cancelled | `FileDialogMulti` ✓ (ops_sys81.c:1615; first pair only — OS layer takes one filter line) |
| 0x39 | `FUN_004967D0` | `FUN_00472200` (`FUN_004730C0` open, listing `FUN_00407580`) | `out, countOut, name` → **1 always** (wave-pinned 2026-11-28): a NULL out only sizes (the byte count to countOut); a buffer receives the entry names NUL-separated and the entry count; a miss leaves both untouched | `ListArchive` ✓ (ops_sys81.c:1658) |
| 0x3A | `FUN_00496810` | `FUN_0047AA20` (`SHBrowseForFolderW`, lParam = initial) | `out, title, initial` → ok | `BrowseFolder` ✓ exact |
| 0x3B | `FUN_00496860` | `FUN_004720D0` (list + a 0x60-byte-per-entry dialog) | `p1, p2, p3, p4` → r: the archive-entry chooser dialog | `ArcEntryDialog` (port: not provided, -1) |
| 0x3C | `FUN_004968B0` | `FUN_00472DA0` (vtable+4 open test, second-root retry) | `name` → exists | `FileExistsFast` ✓ (loose file, search list) |
| 0x3D | `FUN_004968D0` | `FUN_00472E40` (`"%c:\\"` + `GetVolumeInformationA`, error mode masked) | `buf, drive` → ok: volume label — the FIRST pop is the drive-letter pointer, not an ignored scalar (wave-pinned 2026-11-28) | `VolumeLabel` ✓ (ops_sys81.c:1659) |
| 0x3E | `FUN_00496900` | `FUN_0046F3B0` (NT-only: `CreateFileW` + `GetDevicePowerState`) | `out, path` → ok | `DevicePowerState` ✓ (ops_sys81.c:1660) |

### 3.6 Threads, window, shaders (0x48, 0x64-0x6F)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x48 | `FUN_00496A60` | `FUN_0046D790` (same error strings as `0x44`: `DAT_00514130`/`005140E0`/`00514090`) | 4 pops, no push: fire-and-forget thread create (the `0x44` variant without pushing the thread id) | `SpawnBorrowerQuiet` ✓ (ops_sys81.c:1661) |
| 0x64 | `FUN_00496BB0` | `FUN_004686D0` (0/0 → picture size reset `FUN_004686B0`; windowed apply `FUN_0046B0F0`) | `w, h` | `SetWindowSize` ✓ |
| 0x65 | `FUN_00496BE0` | `FUN_004A6A50` (`DAT_00589188 = on`) | `on` | `LockWindowPos` ✓ |
| 0x68 | `FUN_00496C00` | `FUN_004A50B0` (swap `DAT_00588D64`) | `on` → old | `StopWhenInactive` ✓ (ops_sys81.c:1642; stored only — the tree always pumps) |
| 0x69 | `FUN_00496C20` | `FUN_004A6AD0` (16× `RegisterHotKey(hWnd, i, i&0xF, 0x2C)` — PrintScreen under every modifier) | `on`: register/unregister the screenshot hotkeys | `ScreenshotHotkeys` (consumed — no host hot-key layer) |
| 0x6A | `FUN_00496C40` | `FUN_0046ECD0` (`DAT_0053CDB0 = v`) | `value` | `KeepErrors` ✓ (upstream; ops_sys81.c:1644) |
| 0x6B | `FUN_00496C60` | `FUN_0046ED10` (copy `DAT_0053CDAC`) | `out` → len (0 when unset) | `KeptError` ✓ (upstream; ops_sys81.c:1645) |
| 0x6D | `FUN_00496C80` | `FUN_0046A4A0` | → f (`DAT_0053C2E0 & 0xFFFF`) | `ShaderSupport` ✓ |
| 0x6E | `FUN_00496CA0` | `FUN_0046A4B0` | → f (`DAT_0053C764 != 0`) | `ShaderLibrary` ✓ |
| 0x6F | `FUN_00496CC0` | `FUN_0046A460` (`FUN_0046A310`/`FUN_0046A330`, flag `DAT_0053C748`) | `on` → ok | `ShaderEnable` ✓ |

### 3.7 gdb 3.00, string similarity, memory pools (0x80, 0xB0, 0xB7, 0xD0-0xD5, 0xD8, 0xDA)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x80 | `FUN_00496CE0` | `FUN_004765A0` (magic `"BURIKO GDB 3.00"`, hash `FUN_0049DBA0`/`FUN_0049DBF0`, `FUN_004D4020` copies) | `p5, p4, p3, p2, p1` → ok (5 resolved buffers: parse/validate a gdb 3.00 save image). Image layout pinned 2026-10-11: sniff/decompress into a buffer of `*(p5+0x18)` bytes; decoded+0x10 must equal the decoded length; then db block (size at +0x1c, ≤ 0x400, zero-padded) → p1 with `*p2 = 0x400`; bank block (next dword, ≤ 0x100000, zero-padded) → p3 with `*p4 = 0x100000`; then a string table (count + NUL strings, loaded engine-side) and the flag groups (`FUN_0044E920`); any failure → `0x80000002` | `GdbMerge` (upstream at the slot, ops_sys81.c:1641; this five-buffer contract unaudited) |
| 0xB0 | `FUN_00496D40` | `FUN_004A0A60` (len×len×4 matrix alloc; body truncated) | `a, b` → r: build a per-character-pair table over two strings (internals out of scope) | `StringSimilarity` ✓ (ops_sys81.c:1663) |
| 0xB7 | `FUN_00496D70` | `FUN_004A09F0` (per-char `FUN_004A01F0`, word output + NUL) | `out, str` → n: split into UTF-16 code units (codes beyond U+FFFF keep their low 16 bits; NULL string → −1) | `ToUtf16` ✓ (ops_sys81.c:1664) |
| 0xD0 | `FUN_00496EB0` | `FUN_00475470` (node {id, …}, list `DAT_0053E730` — the old obj-gloss was the misread) | `out, capacity` → status: pool create — capacity < 2 → `0x80000001`; else the pool id to out, push 0 (wave-decoded 2026-11-28: the "stream object" gloss was wrong) | `PoolCreate` ✓ (ops_sys81.c:1667) |
| 0xD1 | `FUN_00496EE0` | `FUN_00475520` | `id` → status: pool destroy (`0x80000002` unknown) | `PoolDestroy` ✓ (ops_sys81.c:1668) |
| 0xD2 | `FUN_00496F00` | `FUN_004755A0` | `outIndex, id, index, data, size` → status: pool store — outIndex 0 picks the first free slot (the pool grows; an explicit index replaces), `*outIndex` = the slot; size 0 → `0x80000003`; unknown id → `0x80000002` | `PoolStore` ✓ (ops_sys81.c:1669) |
| 0xD3 | `FUN_00496F60` | `FUN_004755F0` | `id, index` → status: pool free — double free / out of range → `0x80000004`; unknown id → `0x80000002` | `PoolFree` ✓ (ops_sys81.c:1670) |
| 0xD4 | `FUN_00496F90` | `FUN_00475620` | `outBuf, outSize, id, index` → status: pool get — copies the blob, `*outSize` = the byte count; empty / out of range → `0x80000004`; unknown id → `0x80000002` | `PoolGet` ✓ (ops_sys81.c:1671) |
| 0xD5 | `FUN_00496FE0` | `FUN_00475660` | `outArr, outCount, id` → status: pool list — the occupied slots as {index, size} pairs, `*outCount` = the pair count; unknown id → `0x80000002` | `PoolList` ✓ (ops_sys81.c:1672) |
| 0xD8 | `FUN_00497020` | `FUN_004A42B0` (registry `DAT_00588CD0`, nodes via `FUN_0045A9A0`/`FUN_0045AA10`; NULL data clears via `FUN_004A4410`) | `data, size` → ok | `StrGroupsLoad` ✓ |
| 0xDA | `FUN_00497050` | `FUN_004A44C0` (lookup + UTF-8 convert `FUN_0049FC60`) | `out, group, key` → len (0 when missing) | `StrGroupsLookup` ✓ |

### 3.8 Security, hashing, installer, shortcuts (0xE0, 0xE9, 0xEA, 0xEC, 0xED, 0xF2, 0xF7)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0xE0 | `FUN_004970D0` | `FUN_0047DB60` (the IsUserAnAdmin → `CreateProcessWithTokenW` launcher) | `p1..p5, flag, kind` (7 operands) → status: (re)launch elevated | `RunElevated` ✓ (ops_sys81.c:1673; the port answers 0 — no elevation layer) |
| 0xE9 | `FUN_00497150` | `FUN_00401A80` (the BGI.hvl hash step) | `state, data, size` | `HashBuffer` ✓ |
| 0xEA | `FUN_00497190` | `FUN_004ACEC0` (`FUN_004AD880`/`FUN_004AD8A0`/`FUN_004ACFA0` — the digest core; the "scramble" gloss was wrong) | `dst, src, size`: plain **MD5** (wave-pinned 2026-11-28 — the RFC vectors pass byte-exact); the 16 digest bytes land at dst, no push, NULL dst a quiet no-op | `Md5` ✓ (ops_sys81.c:1674) |
| 0xEC | `FUN_004971D0` | `FUN_0049A4E0` (`CreateMutexA` owned; `ERROR_ALREADY_EXISTS` → 0; node list `DAT_00585994`) | `name` → id: create a named mutex (single-instance guard) | `MutexCreate` ✓ |
| 0xED | `FUN_004971F0` | `FUN_0049A570` (`ReleaseMutex` + `CloseHandle`) | `id` → ok | `MutexRelease` ✓ |
| 0xF2 | `FUN_00497210` | `DCProcInstallation` ctor `FUN_00459360` (0x10A0 bytes) + setup `FUN_00459560`; wait install `FUN_0044C3F0` | 13 operands (2 string lists resolved element-wise via `FUN_00498DE0`, 2 count-prefixed ptr arrays) → status (`0x80000000`→1, `0x80000001`→2, `0x80000002`→3, else `0xFFFFFFFF`; success arms the wait and returns 2) | `RunProcess` ✓ (ops_sys81.c:1677; the port answers `0xFFFFFFFF` — no process layer) |
| 0xF7 | `FUN_00497480` | `FUN_0047C9B0` (CSIDL_PROGRAMS `FUN_00471C60(…, 2)` + path joins, `FUN_0047C870` = make shortcut) | `folder, name, target, args` → ok — **stack order reversed vs port** (§1) | `CreateShortcutArgs` (order delta) |

Impl internals beyond one call level (the installation object `FUN_00459xxx`, the stream
object methods `FUN_0044Exxx`, the launcher `FUN_0047DB60` body) are out of scope.

### 3.9 The 1.678 wave (0x01, 0x06, 0x34, 0x8C-0x8F) — decoded against aokana_1685.exe

These seven slots are (re-)filled at fill version 1.678: 0x06 is new there, while 0x01, 0x34
and 0x8C-0x8F carried other instructions before (the survey has the slots from 1.659, 1.662
and 1.665); the contracts below are the 1.678 fill's, decoded against the aokana_1685.exe
(1.685.3) stubs (Sys1 subtable `0x140163dd0`), whose VM helpers are
`FUN_140088d50` (push dword), `FUN_140087fc0` (pop dword) and `FUN_1400ef5e0` (pop + resolve:
the word's top-nibble tag picks the space, the word 0 resolving to NULL).  Port:
`Opcode_Sys81_*` in ops_sys81.c, all `GEN_1_678 → GEN_LAST`, host-tested in
`tests/sys1ops.c` under the 1.685 profile.

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x01 | `0x1400ec870` | `FUN_1400c6c90` (reads the UI LANGID global `DAT_1402776e8`, the value "81 02" stores) | → f: 1 when the stored UI language's primary language (LANGID & 0x3ff) is Japanese (0x11) | `IsUiLanguageJapanese` ✓ (reads `o->ops.uiLanguage`) |
| 0x06 | `0x1400ec790` | `rand_s` + unsigned `DIV`, `NEG EDX` for a negative max | `max` → v: 0 for a max of 0, draw % max for a positive max, `-(draw % -max)` for a negative one (the sign of max carried into the answer) | `RandModulo` ✓ (two `BGI_Rand` draws make the 30-bit value where the vendor draws a full 32-bit rand_s) |
| 0x34 | `0x1400ebad0` | probe `FUN_1400bd950`, examiner `DCProcExamineHealthOfFile` (ctor `FUN_14009b4b0`, 0x680 bytes, queued on the thread) | `dir, name` → code: a NULL `dir` (the word under the name) answers 9; otherwise the probe (`name` under the game's folders, else registered under the formatted `dir` key) queues the examiner and lets the thread wait for its answer (stub return 2, no push); not found answers 1 | `FileExamine` ✓ shape (no examiner here: the nothing-found answer 1 is pushed) |
| 0x8C | `0x1400eb080` | service stub `FUN_1400f6710` | `ptr, value` → status: the resolved `ptr` and -1 go to the service; 0→0, `0x80000004`→1, `0x80000014`→2, any other through | `ServiceProbe1` ✓ shape |
| 0x8D | `0x1400eb000` | service stub `FUN_1400f6700` | `ptr, ptr` → status (the deeper pointer is the service's argument, the top one dropped after resolving) | `ServiceProbe2` ✓ shape |
| 0x8E | `0x1400eaf80` | service stub `FUN_1400f66f0` | `ptr, value` → status | `ServiceProbe3` ✓ shape |
| 0x8F | `0x1400eaf00` | service stub `FUN_1400f66e0` | `ptr, ptr` → status | `ServiceProbe4` ✓ shape |

The four services behind "81 8C" .. "81 8F" are six-byte stubs (`b8 04 00 00 80 c3`, return
`0x80000004`) in aokana_1685 — the whole block `FUN_1400f66c0`..`FUN_1400f6710` is stubbed
(the fifth, `FUN_1400f66c0`, guards the boot version banner in `FUN_1400ed5f0`), so what the
ops do in an engine that implements their layers is not decodable from that binary; the
status translation is what their stubs pin.  The "81 34" probe (`FUN_1400bd950`) reads two
runtime-filled directory strings (`DAT_1401e81b0`, `DAT_1401e7480` — zero in the file) and
keeps a formatted-`dir` → path map (`DAT_1401e8d68`); the examiner itself is out of scope.
