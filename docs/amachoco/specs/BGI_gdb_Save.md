# BGI.gdb — vendor save format (amachoco.exe, build "BURIKO GDB 3.00")

RE'd 2026-09-10 from amachoco.exe decompiles. Port implementation (this
tree): `src/sysobj/database.c` (`GlobalDB_Load`/`GlobalDB_Save`), wired to
Sys0.0x80/0x81 in `src/vm/ops_sys.c` — re-ported 2026-10-13 (the earlier
`src/gdb.c/h` lived on the pre-rebase flat tree).

## Vendor call chain

- Sys0.0x80 LoadGlobalDatabase = FUN_004943b0 → FUN_00476200 (load+parse)
- Sys0.0x81 SaveGlobalDatabase = FUN_00494410 → FUN_00476050 (serialize+write)

Load pushes `savedLeft, savedTop, status` (status 0=loaded, 1=file missing,
2=corrupt). Save pushes the success bool. The saved window position is only
passed through if a connected monitor can still hold the window there
(FUN_0047a950, 1/8-size margins).

## SDC container ("SDC FORMAT 1.00")

| off | type | meaning |
|-----|------|---------|
| 0x00 | char[16] | `"SDC FORMAT 1.00\0"` |
| 0x10 | u32 | PRNG key (vendor stores `SYSTEMTIME.wMilliseconds`, 0..999) |
| 0x14 | u32 | `streamSize` — encrypted LZSS stream bytes at 0x20 |
| 0x18 | u32 | `rawSize` — uncompressed inner blob size (also load-side alloc) |
| 0x1C | u16 | additive checksum (mod 0x10000) of the **encrypted** bytes |
| 0x1E | u16 | XOR checksum of the **encrypted** bytes |
| 0x20 | u8[] | stream, `plain[i] + keystream[i]` |

**SDC is not the DSC audio codec.** Same PRNG, different everything else:
no Huffman table — the whole region after the 32-byte header is one LZSS
stream. Classic "DSC FORMAT 1.00" (audio/images in arcs) puts the *unpacked
size* at 0x14 and the Huffman symbol count at 0x18 (see GARbro
`ArcFormats/Ethornell/ArcBGI.cs`); SDC swaps the roles (compressed size at
0x14, raw size at 0x18).

PRNG (FUN_0049d290 seed / FUN_0049d2a0 next; DAT_00526b58):

```
u1  = (state & 0xFFFF) * 0x4E35
acc = (state >> 16) * 0x4E35 + state * 0x15A + (u1 >> 16)
state = (u1 & 0xFFFF) + 1 + (acc << 16)
keystream byte = acc & 0xFF
```

Identical generator to the DSC table cipher in `src/dsc.c` (and GARbro's
`UpdateKey`; GARbro's `m_magic` term contributes 0 mod 2^16, so all three
agree).

The same SDC container also embeds **DCFS** payloads (Sys0.0xC5, vendor
FUN_00494fe0): after SDC decode the blob is a "DCFS FORMAT 1.00" delta map —
rowSize u32 @0x10, rowCount u32 @0x14, row 0 raw @0x18, following rows are
alternating 7-bit-VLQ run lengths (even = copy from the same offset of the
rows above, odd = literal from the stream), each row summing exactly to
rowSize (FUN_0044ed60; VLQ reader FUN_0044eb60). Port: `GDB_DecodeBuffer` +
`DCFS_Install` — old flat tree only (branch `local`, src/gdb.c); this tree
has no DCFS consumer yet (SDC decode itself is `src/core/sdc.c`).

LZSS (FUN_0049d9c0 decode / FUN_0049d570 encode):

- ctrl 0x00-0x7F: literal run, `ctrl+1` raw bytes follow (1..128)
- ctrl 0x80-0xFF: match, `len = ((ctrl>>3)&0xF)+2` (2..17),
  `dist = next + (ctrl&7)*0x100 + 2` (2..2049); copy from `dst - dist`
- distance 1 is unencodable (the encoder skips candidates at distance 1)

FUN_0049dc10 (the SDC writer) verifies itself by decoding its own output and
byte-comparing before accepting it.

## Inner blob ("BURIKO GDB 3.00")

| off | type | meaning |
|-----|------|---------|
| 0x00000 | char[16] | `"BURIKO GDB 3.00"` + NUL |
| 0x00010 | u32 | innerTotal — must equal the whole decoded blob size |
| 0x00014 | s32 | saved window left |
| 0x00018 | s32 | saved window top |
| 0x0001C | u32 | bankA size (vendor: 0x400) |
| 0x00020 | u8[] | bankA → engine globalMem head (vendor DAT_0053ec94) |
| ... | u32 | bankB size (vendor: 0x100000) |
| ... | u8[] | bankB → engine globalDatabase (vendor DAT_0053e954); loader zero-fills any tail below 0x100000 |
| ... | u32 | saved thread-name count |
| ... | - | that many NUL-terminated name strings (FUN_004a1050 re-registers them; FUN_004a1160's return is the string bytes total, no headers) |
| ... | - | flag block: u32 groupCount, then per group `name\0`, `u32 bitCount`, `(bitCount+7)/8` data bytes (FUN_0044e730/FUN_0044e7e0, engine DAT_0053e958) |

Vendor save on disk (2026-09-10): 1,411,882 bytes inner, 7 flag groups
(makerlogo 2273 bits, ac_06general 557774, main 391, ac_02chieri 1139523,
_bustshotmotion 17518, ac_00common 1089577, _start 234), 816 saved thread
names ("brandlogo", "bgm003", ...).

The pre-3.00 legacy gdb layout (raw, banks at fixed offsets 0x8/0x408, thread
descriptor table at 0x60408, stride 0x20) is handled by the same FUN_00476200
but is not implemented in the port — this game only writes 3.00.

## Port notes

- Port writes `threadNameCount = 0` — the saved-thread/deferred-proc respawn
  system is not implemented (see docs/gaps.md, object/deferred-proc gap).
  Vendor files with saved threads load fine; their names are skipped.
- Flag groups map 1:1 onto the port's Sys0.0x88-0x8B flag store.
- Bank A = first 0x400 bytes of `engine->globalMem`; Bank B =
  `engine->globalDatabase` (0x100000).
- Port LZSS is a greedy 64-probe hash-chain encoder; on the real save data it
  produces ~165KB vs vendor's ~168KB. Self round-trip is byte-verified at
  save time in spirit of FUN_0049dc10 (standalone test: R:/openbgi_tmp/test_gdb.c).
