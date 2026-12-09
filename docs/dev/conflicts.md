# Opcode conflicts: the 2017 builds and the x64 era

The detector ([versions.md](versions.md), "Detecting the game") found
opcode gaps in the surveyed library ([library.md](library.md)) that no
profile could explain. Four vendor binaries were disassembled to settle
them: the two 2017 builds the gaps pointed at, and two x64 builds for
the era above 1.678. A second pass (2026-11-27) read the nine further
executables behind the new tiers — Sugar Style 1.651.9, jeweha 1.665,
arcana 1.667, koiniha 1.668.4, amachoco3 1.678, jewena 1.684, Aokana
1.685.3, HappyWE 1.686.2 and トリプルペアリング 1.687 (`tmp/re`,
eleven in all). This file keeps the verdicts and their evidence. The
generation tables were corrected (below); the library was then
re-measured twice more.

Method: every verdict names a table slot and the value read from it.
"Empty" means the slot is zero; executing it hits the build's own
"undefined instruction" fatal. x86 builds index dword slots, x64
builds qword slots.

## The four binaries

| Binary | Build | Arch | Version string | Master table (populated) | Main loop | Undefined-op fatal |
|---|---|---|---|---|---|---|
| Wonderful Everyday, `BGI.exe` | 1.643.1 | x86 | 0x4ed890 (copy 0x50daa8) | 0x50d320 (99/256) | FUN_00494da0, fetch FUN_0044b8b0 | 0x4f3360 |
| `MakingLovers.exe` | 1.644.1 | x86 | 0x4ee830 (dup 0x50eaa8, resource 0x5c56ec) | 0x50e320 (99/256; 0x72, 0x73, 0x76 empty) | FUN_00495060, dispatch 0x495161 | 0x4f4300 |
| `jewena.exe` (Jewelry Knights Arcadia) | 1.684 | x64 | none located; build from the library survey | 0x1401c2980 (138/256) | FUN_1400e96f0 | 0x140179968 |
| `トリプルペアリング.exe` | 1.687 | x64 | 0x1402cae14 (in `.rsrc`) | 0x1401cbb70 (161/256) | FUN_1400ecf20 | 0x140181fc0 |

Both x86 exes carry linker 10.00 (VS2010): Wonderful links 2017-07-04,
MakingLovers 2017-10-27. Master bytes absent in 1.643 include 03, 07,
0D–0F, 12–13, 18–1F, 36–37, 3B–3F, 41, 45–47, 5C, 72, 73, 76; 1.644
shares the `72`/`73`/`76` absences.

A family byte (`7F`, `80`..`E0`) holds a dispatcher: it fetches a sub-opcode
byte and jumps through a 256-slot subtable of its own; an empty slot
sprintf's the family's self-naming string (`$80%02X`..`$E0%02X`) and
fatals. Subtable bases, read from each dispatcher's own indexing
instruction:

- 1.643: Sys0 0x50b320 (181 slots), Sys1 0x50af20 (73), Grp0 0x50c320
  (187), Grp1 0x50bf20 (104), Grp2 0x50bb20 (41), Snd0 0x50b720 (30),
  Ext0 0x50c720 (50), Ext1 0x50cf20 (45), Eval0 0x50cb20 (48),
  Ext3 0x50e248 (5).
- 1.644: Sys0 0x50c320, Sys1 0x50bf20, Grp0 0x50d320, Grp1 0x50cf20,
  Grp2 0x50cb20, Snd0 0x50c720, Ext0 0x50d720, Ext1 0x50df20,
  Eval0 0x50db20, Ext3 0x50f248. The nine `0x50bf20..0x50df20` blocks
  are contiguous, and the master table follows at 0x50e320. 1.644 also
  lacks every slot the port dates to 1.653: `Sys0 9F`, `Sys1
  00/20/21/27/48/D8/DA`, `Ext0 C5`, `Eval0 71/7B`, `Ext3 90/92/94/96`
  — fifteen slots.
- 1.687: one 0x800-stride block at 0x14015fd80; Ext3, sys7f
  (0x140160580), Ext1, Eval0, Ext0, Grp0, Grp1 (0x140162d80), Grp2
  (0x140163580), Snd0, Sys0, Sys1. 1.684 is the same layout shifted
  (Grp1 0x14015aef0, Grp2 0x14015b6f0, sys7f 0x1401586f0).

The x86 helper maps, for future passes — 1.643: pop FUN_0044b950,
push FUN_0044b970, pointer resolver FUN_00495e80 (tag = value >> 26;
failure fatals with `無効なポインタ` @ 0x4f350c), pop-then-resolve
FUN_00496000, Grp1 dispatcher FUN_0048cf10 (family fatal 0x4f279c);
1.644: pop FUN_0044bbe0, push FUN_0044bc00, opcode fetch FUN_0044bb40,
sub-op fetch FUN_0044bb60, pop-then-resolve FUN_004962d0.

## The eight slots that were wrong

| Slot | Port claimed | Vendor truth | Fix |
|---|---|---|---|
| main `55` | born 1.653 | populated in 1.643 and 1.644 | born 1.643 |
| Grp1 `00` | born 1.653 | populated in 1.643 and 1.644 | born 1.643 |
| Grp1 `09` | born 1.653 | populated in 1.643 and 1.644 | born 1.643 |
| Grp1 `9A` function id `0x80000004` | dated 1.653 | accepted from 1.643 | born 1.643 |
| Grp1 `9A` function id `0x80000005` | dated 1.653 | accepted from 1.644 | born 1.644 |
| Grp2 `99` | born 1.653 | absent in 1.643, populated in 1.644 | born 1.644 |
| Grp1 `F4`, `F5`, `F6` | 1.69/472 .. 1.640 | populated in 1.643, 1.644 and 1.651.9; empty by 1.655 | mask through 1.651 |

The `9A` rows share one slot: the installer's accepted id set grows
per build (below).

### main `55` — fixed-point pow

- 1.643: master slot 0x50d320 + 0x55*4 = FUN_0047ba20. Pops two dwords.
  Both are Q16.16: each is multiplied by the double at 0x4f3d48, value
  2^-16 (bytes `000000000000f03e` verified). Calls the CRT pow
  FUN_004b55c0 (MXCSR / FP-control-word fast-path dispatch to
  FUN_004b561d / FUN_004bb5d0). The result float becomes an int32 via
  FUN_0045c240 (SSE `CVTPS2DQ` path) and is pushed. Base-vs-exponent
  polarity is the MSVC `_CIpow` convention read of the register
  choreography (stack-top dword = base), not proven.
- 1.644: master slot = FUN_0047bc70. Same two pops and the same 2^-16
  scale (double 0x4f4cf0). CRT call FUN_004b5a00 -> FUN_004bba10
  [inference: pow; same slot and shape as the amachoco 1.655 pow]. The
  result tail (FUN_0045c4e0) did not decode.
- Port: a name row only (`"pow"`, `src/asm/opnames.c`), no handler —
  like the handler-less `56..5F` block. No library game executes `55`.
  The result tail also disagrees with the amachoco 1.655 census
  reading, so a handler needs its own RE pass (open note below).

### Grp1 `00` — set_present_always

- 1.643: subtable slot 0x50bf20 = FUN_004880d0. Pops one dword, pushes
  none. Calls FUN_004690a0, which writes the value to the global
  0x56f2fc. Getter FUN_004690b0; the stored value forces "mode 1" of
  FUN_00469020 in two readers.
- 1.644: slot 0 = FUN_00488320 -> FUN_00469350, global 0x570300. Same
  shape.
- x64: 1.684 slot 0x14015aef0 = 0x1400df9d0; 1.687 slot 0x140162d80 =
  0x1400e3200 -> impl 0x1400b6190 writes DAT_1401e8c28 (getter
  0x1400b6180). Still "store only".
- Port: `Opcode_Gfx1_SetPresentAlways` (`src/vm/ops_gfx1.c`); gate
  moved from GEN_1_653 to GEN_1_643.

### Grp1 `09` — set_size_limit_select

- 1.643: slot 0x50bf20 + 0x24 = FUN_00488170. Pops one dword. Calls
  FUN_00462f40: value < 2 -> global 0x56f0f0 = value, result 1; else
  result 0. The result is pushed.
- 1.644: slot 9 = FUN_004883c0 -> FUN_00463220, same contract.
- x64: 1.687 slot 0x140162dc8 = 0x1400e2fe0 -> FUN_1400a9520 (value
  < 2 -> DAT_1401d49ac = value, push 1/0).
- Port: `Opcode_Gfx1_SetSizeLimitSelect`; gate moved to GEN_1_643.

### Grp1 `9A` — the text-function installer

Stub shape, identical in the 1.643, 1.644 and 1.687 walks: pop the
value, pop the function id (id is the deeper word),
`__fastcall(ECX=value, EDX=id)`, no push on success. Two fatals,
`無効なファンクション番号` / `無効なファンクションパラメータ`, on
statuses 0x80000007 / 0x80000008.

- 1.643: slot 0x50c188 = FUN_0048c3e0, installer FUN_0043a6f0. Exactly
  six ids accepted — `0`, `0x80000000`..`0x80000004`; everything else
  fatals (id 0x80000005..0x8000000A are rejected). Id table: `0` ->
  0x50e670; `0x80000000` -> 0x56f034; `0x80000001` -> 0x50e678
  (param < 0 -> 0x80000008); `0x80000002` -> 0x56f070; `0x80000003` ->
  0x56f080 (an SJIS codepoint gate); `0x80000004` -> 0x56f084 — the
  full-width-space (string 0x4ec3f4) vs ASCII-space (0x4ec460)
  selector. Fatal strings 0x4f26fc / 0x4f2730, fatal fn FUN_0046bf50.
- 1.644: slot = FUN_0048c630, installer FUN_0043a8f0. Seven ids:
  `0`..`0x80000005`. Id `0x80000005` stores only when the value is
  0 or 1, and silently succeeds otherwise.
- 1.651.9 (Sugar Style): handler FUN_0048ef90 (slot 0x518270),
  installer FUN_0043aac0. Nine ids, `0`..`0x80000007`: `0x80000006` ->
  [0x0058008c], `0x80000007` -> [0x0051a63c]; id `0x80000008` falls
  past the jump-table bound (`ADD EDX,0x7ffffffc; CMP EDX,3; JA` ->
  fatal 0x80000007, jump table 0x43ab60). Gates as 1.644.
- 1.687: slot 0x140163250 = 0x1400df3c0, impl FUN_140078750. Twelve
  ids, `0`..`0x8000000A`, each a global: `0` -> 0x1401cb0f0,
  `0x80000000` -> 0x1401d3e34, `0x80000001` -> 0x1401cb0fc,
  `0x80000002` -> 0x1401d4780, `0x80000003` -> 0x1401d3e24,
  `0x80000004` -> 0x1401d4790, `0x80000005` -> 0x1401d3d94 (value
  < 2 gate, as 1.644), `0x80000006` -> 0x1401d4784,
  `0x80000007` -> 0x1401cb0e4, `0x80000008` -> 0x1401d3d8c,
  `0x80000009` -> 0x1401d3d90, `0x8000000A` -> 0x1401d3d74. Fatals
  0x140187280 / 0x1401872b8.
- 1.665 / 1.667 (jeweha / arcana): eleven ids, `0`..`0x80000009`
  (installer dispatchers 0x43a350 / 0x43a500; id `0x80000008` ->
  [0x5361f8] / [0x5381f8], id `0x80000009` -> [0x536208] /
  [0x538208]; gates as before).
- Port: `Text_SetFunction` (`src/gfx/text/text.c`) counts the valid
  ids per tier — 1 from 1.573, 3 from 1.616, 4 from 1.636, 5 from
  1.640, 6 from 1.643, 7 from 1.644, 9 from 1.651, 10 from 1.653,
  11 from 1.659, 12 from 1.668 — matching `kArgRules`
  (`src/core/detect.c`), which dates the ids: `0` 1.573,
  `0x80000000..01` 1.616, `0x80000002` 1.636, `0x80000003` 1.640,
  `0x80000004` 1.643, `0x80000005` 1.644, `0x80000006..7` 1.651,
  `0x80000008` 1.653, `0x80000009` 1.659, `0x8000000A` 1.668.

### Grp2 `99` — text_abc_widths

- 1.643: the Grp2 subtable (0x50bb20) has 41 slots and no `99`; slot
  0x99 is empty.
- 1.644: slot 0x50cb20 + 0x99*4 -> FUN_0048e630. The 1.644 Grp2
  subtable has 42 slots — `99` is the one addition.
- x64: 1.684 slot 0x14015bbb8 = 0x1400e0300; 1.687 slot 0x140163a48 =
  0x1400e3b30. Seven pops (three pointer-resolved: metrics out, count
  out, text; four raw), one push. The impl (1.687: FUN_140034a20)
  writes three floats per glyph, stride 12, each truncated to int with
  a bias global (DAT_14018bc50), and stores the glyph count. The
  port's name predates this decode: "text_abc_widths".
- Port: `Opcode_Gfx2_TextAbcWidths`; gate moved from GEN_1_653 to
  GEN_1_644.

### Grp1 `F4`/`F5`/`F6` — the video-texture controls

- 1.643: Grp1 subtable slots F4/F5/F6 = 0x488cd20 / 0x488cde0 /
  0x488ce60 — populated.
- 1.644: the Grp1 slot list includes F4, F5, F6 — populated.
- 1.651.9 (Sugar Style): slots F4/F5/F6 = 0x0048f8e0 / 0x0048f9a0 /
  0x0048fa20, F7 = 0x0048fa90 (subtable 0x518008) — still alive.
- 1.655 (amachoco census): the Grp1 subtable has 101 slots and no
  F4/F5/F6 — dead by 1.655.
- x64: 1.684 slot 0x14015b6a0 = 0; 1.687 slot 0x140163530 = 0 —
  empty in both.
- Port: the mask reads 1.69/472 .. 1.651 — Sugar Style carries all
  three (plus `F7`); the death falls in (1.651.9, 1.655], 1.653 the
  first empty lattice tier. Several 1.65x-1.659 games still carry
  `91 F6` bytes in script fragments; that is what their "(lacks 1)"
  below is.

## Slots the port had right

- main `72` (port: never born), `73` (port: 1.665), `76` (port:
  1.573 only): all three absent in 1.643 and empty in 1.644. `76` is
  also empty in both x64 builds (1.684 slot 0x1401c2d30, 1.687
  0x1401cbf20) — still dead.
- Sys0 `EF`: slot empty in 1.684 (0x14015ce68) and 1.687
  (0x140164cf8). The port dates its death to 1.616.
- Eval0 `1D`: slot empty in 1.684 (0x1401597d8) and 1.687
  (0x140161668). The port dates its death to 1.588.
- main `7F`: no 0x7F subtable exists in 1.643; the slot is a leaf
  (FUN_0047cc70 -> FUN_0047f400: five stack words consumed, three raw
  and two resolved, one push — a debugging hook, modelled
  `Opcode_Nop`). 1.644 confirms that leaf; 1.651.9 is a different
  leaf (FUN_0047f580: sprintf of format and arg into the DAT_00580a54
  message sink — the MessageBox-shaped op the amachoco census read).
  The dispatcher is born by 1.665: jeweha 0x484120 -> subtable
  0x501418, arcana 0x484aa0 -> 0x502418, one populated sub-op each
  (`00`). 1.684 and 1.687 grow it to twelve slots (below). The
  port's switch is `GEN_1_665`.
- main `FF`: the user-instruction op, present in 1.643 (FUN_004a14e0,
  runtime table 0x56a2f0, "Mediation program" string 0x4f3b50, sub-ops
  `F0`/`F1`/`F8` special-cased first) and 1.644 (FUN_004a18b0, table
  0x56b2f0, fatal 0x4f4a8c). The x64 builds add the macro-call: the
  name table is static in 1.687 (`0x1402797e0`, 240 slots, all zero on
  disk) and built at runtime in 1.684 (`0x140270140`); sub-ops `F0`
  register, `F1` unregister, `F8` return; a call appends a 16-byte
  mediation trampoline (`06 10 00 16 FF F8 00 …` — push the entry,
  call, `FF F8` return) plus the user program's bytes to the code
  area, emits the return PC, and jumps. The port models the op
  (`Opcode_User`).
- main `EF`: the port's own private family through 1.678
  (`{0xef, Opcode_Obgi}`, ops_base.c; the 1.643 master slot is zero);
  the detector forces it off during scoring.  From 1.685 the byte is
  the vendor's - see the open notes.

## The `7F` family (sys7f)

Master 0x7F stops being a leaf by 1.665: jeweha's slot 0x484120
fetches a sub-opcode and jumps through subtable 0x501418; arcana
(1.667) 0x484aa0 -> 0x502418 — one populated sub-op each (`00`, the
sort). The x64 builds grow it into the memory subsystem: the
dispatcher (1.684: 0x1400c8c60; 1.687: 0x1400cb5e0) fetches a
sub-opcode and jumps through its own subtable (1.684: 0x1401586f0;
1.687: 0x140160580). Twelve populated slots in both: `00`, `80..86`,
`88..8B`. Every operand is a stack pop; no inline immediates. It is the
VM-visible memory subsystem: two 256-slot handle registries, blocks
(`0x0FFF0xx`; 1.687 `0x00FFF0xx`) and strings (`0x0FFF1xx`;
1.687 `0x00FFF1xx`), entry layout `{+0 state, +8 data pointer, +0x10
size}`, free-slot probe `(cursor + 31) & 0xff`, lock id 4.

| Sub-op | Contract |
|---|---|
| `00` | Sort(array, count, elemSize, keyOffset, order): a quicksort; order 0..5 = signed asc/desc int8/int16/int32; the comparators read the key at `[keyOffset-global + elem]`; guards: count < 2 -> 1, order > 5 -> 3, keySize + keyOffset > elemSize -> 2. Not a buffer op. |
| `80` | BlockAlloc(out, size): `*out = handle`; size > 0x40000000 -> 3 |
| `81` | BlockFree(handle) |
| `82` | BlockResize(handle, newSize) |
| `83` | BlockSize(handle): pushes the size raw (no translation), or -1 |
| `84` | BlockWrite(handle, offset, src, len) |
| `85` | BlockRead(dst, handle, offset, len) |
| `86` | BlockInsert(handle, position, src, len): position < 0 appends at the end |
| `88` | StringCreate(out, source) |
| `89` | StringFree(handle) |
| `8A` | StringInsert(handle, position, format): printf-style; each `%d/%x/%X/%f/%c` pops one more raw dword, each `%s` pops one more and resolves it; multi-byte -> UTF-16 with codepage auto-detect (65001 if valid UTF-8, else 932) |
| `8B` | StringSet(handle, value): reset to an empty string, then insert formatted at 0 |

Status translation (most stubs): 0 -> 0, 0x80000005 -> 4,
0x80000008 -> 3, 0x80000009 -> 1, 0x80000010 (1.687: 0x80000011) -> 2,
else -1.

The port implements the family (`src/vm/ops_sys7f.c`): both handle
registries with the free-slot probe, the formatter, the sort, and the
1.684/1.687 status-translation arms; slot `87` stays empty, as in
1.684 and 1.687. Host-smoked: probe, block and string round-trips,
the formatter grammar, the sort, every error arm. The generation
gating is settled by the lattice: slot `00` from
1.665, the block and string sub-ops `80..86`, `88..8B` from 1.678.
What remains of the "(lacks N)" counts are the decode artifacts
below.

## The lattice (2026-11-27)

The second pass read nine more executables (`tmp/re`, eleven in
all); the borders were regenerated from their subtable censuses.
Born per tier — main opcodes first, then family sub-ops:

| Tier | Births |
|---|---|
| 1.651 | nothing in the masks; `91 9A` ids `0x80000006`/`07` only |
| 1.653 | `80 9F`; `81 00/20/21/27/48/D8/DA`; `B0 C5`; `D0 71`, `D0 7B`; `E0 90/92/94/96` |
| 1.654 | main `45` |
| 1.659 | `81 01`; `91 04`; `91 F8..FB`; `92 94`, `92 95`; `B0 C8` |
| 1.662 | main `46`, `47` (reborn); `81 02`, `81 03`, `81 34` |
| 1.665 | main `0F 12 18..1F 2C..2F 3B 3C 73` (seventeen); `81 8C..8F`; `7F 00`; the conditional jump `15` goes inline |
| 1.667 | `92 0E`; `E0 3F` |
| 1.668 | `81 66`, `81 67`; `B0 B0/B1/B4/B8` |
| 1.669 | `81 6C`; `91 05` |
| 1.678 | main `03 0D 0E 13 36 37 E3..E7`; `7F 80..86`, `7F 88..8B`; `81 06`; `B0 12/1B/1E/1F/60..63/66..68/6A/6C/6D/6F/CF`; `E0 20/91/93` |
| 1.685 | main `3E 3F E2 E8..EA EC..EE F0..F2 F4 F5 F7..FB`; `91 BC/BD`; `92 0F`; `D0 C0..C2/C4..C8` |

 Dead: `76` and `D0 1C..1F` (after 1.573), `80 EF` (after 1.599),
 `91 F4..F6` (after 1.651), `B0 B0/B1/B4/B8` (after 1.669; born
 1.668) and `E0 94/96` (after 1.669; born 1.653).  `C0 B0..B3` are
 phantom slots, not dead ops: empty in every census, with the spline
 `C0..C3` beside them populated everywhere from 1.616 (the old
 "renamed at 1.668" reading was a survey error; see
 docs/amachoco/specs/Ext1_Ops.md, "§5").

Evidence, slot by slot:

- The `7F` dispatcher: jeweha (1.665) master slot 0x484120 ->
  subtable 0x501418 with one populated sub-op (`00` = 0x4840d0,
  the sort); arcana (1.667) 0x484aa0 -> 0x502418, the same single
  sub-op. The x64 binaries (jewena 1.684, Aokana 1.685.3, HappyWE
  1.686.2, トリプルペアリング 1.687) all carry the twelve slots
  above.
- arcana's own gaps date `81 03`: missing at every tier through
  1.659, resolved exactly at 1.662.
- madokino (1.659.2) still carries `91 F6` bytes in fragments — one
  gap at every tier, so even its pin lacks one.
- jeweha over-ages: its undecodable flows walk into main
  `03/0D/0E/13/36/37` (born 1.678) and `3E` (born 1.685); its
  decodable flows use nothing born after 1.662. amachoco3 (1.678)
  over-ages the same way, through `3E`.

How the detector picks (`src/core/detect.c`):

1. Product name: one games-table profile carries it — decided;
   several — they become the only candidates; none — next stage.
2. Program hash: a known hash decides.
3. Opcode fit: missing = used opcodes the tier does not define,
   plus rejected `kArgRules` arguments and the inline-jump form
   below 1.665; extra = defined opcodes the programs never use.
   Closer = fewer missing, then fewer extra; the pick is the newest
   tier with the best pair. Main `7F` and `80..FF` are scored as
   absent.

arcana (1.667) and madokino (1.659) are stage-1 pins — their
product names sit in the games table; a pure fit would pick 1.662
for arcana (its fewest-unused tier). koiniha's name is not in the
table, so it fits and lands on 1.685.

## What changed in the port

Nine files, no new behaviour: `src/include/bgi/version.h` and
`src/core/version.c` add the `GEN_1_643` / `GEN_1_644` tiers (1.72
compatibility, layout D, boot C); `src/vm/opset.c` is regenerated from
the corrected borders; `src/vm/ops_gfx1.c` gates `00`/`09` at 1.643;
`src/vm/ops_gfx2.c` gates `99` at 1.644; `src/gfx/text/text.c` grows
the id-count ladder; `src/core/detect.c` dates kArgRules ids
`0x80000004` (1.643) and `0x80000005` (1.644); `src/asm/opnames.c`
and `src/asm/opstack.c` re-date the moved slots, and opnames adds the
`55` "pow" name row (name only, no handler — the `56..5F` block is the
precedent).

The lattice pass (2026-11-27) is larger: `version.h` / `version.c`
add the `GEN_1_651`, `GEN_1_665`, `GEN_1_668`, `GEN_1_678` and
`GEN_1_685` tiers; `opset.c` is regenerated again;
`src/vm/ops_sys7f.c` is new (both handle registries, the formatter,
the sort, the status translation), wired in by `src/sys/engine.c`,
`src/vm/sched.c` and the `core.h` / `vm.h` headers;
`src/core/detect.c` dates the `9A` id `0x8000000A` to 1.668 and the
inline jump to 1.665, and scores main `7F` as absent;
`src/gfx/text/text.c` counts twelve ids from 1.668; `src/asm/as.c`,
`src/asm/decode.c`, `src/asm/opnames.c` and `src/asm/opstack.c`
decode and re-date the new slots; `src/vm/ops_gfx1.c`,
`src/vm/ops_sys81.c` and `src/vm/ops_base.c` re-gate the moved
slots, with leak and undefined-behaviour fixes along the way.

## The library re-measured

`BGI_DETECT_GAPS=1 openbgi --detect`, all 34 games, after the fix:

| Dir | Game | Engine | Before | After |
|---|---|---|---|---|
| 10 | Wonderful Everyday | 1.643.1 | 1.653 (lacks 1) | **1.643** — 1.643..1.644 both fit |
| 04 | MakingLovers | 1.644.1 | 1.636 (lacks 1) | **1.643** — 1.643..1.644 both fit |
| 03, 06, 07 | MakingLovers fan discs | 1.647 | 1.636 (lacks 1) | **1.643** — 1.643..1.644 both fit |
| 30 | Subarashikihibi 10th | 1.659.2 | 1.653 (lacks 1) | **1.644** — the only build that fits: needs `91 9A` id 5 (1.644) and still carries `91 F6` (dead from 1.653), inherited from the 1.643 original |
| 31 | Yorikure | 1.645 | 1.653 (lacks 1) | **1.644** — the only build that fits: `92 99` (1.644) plus `91 F6` (alive through 1.644) |
| 08, 09 | Sugar Style (both editions) | 1.651.9 | 1.653 (lacks 1) | 1.643 (lacks 1) |
| 19 | Isuki | 1.654.3 | 1.653 (lacks 1) | 1.643 (lacks 1) |
| 27 | SenNoHatou -Hanakagari- | 1.654.1 | 1.636 | 1.636 — unchanged; the fitting range now extends to 1.644 |

The other 24 games did not move in that second pass. The third
measurement (2026-11-27 — the five new profiles, the corrected
borders, the `0x7F` scoring fix) moved every x64-era pick to 1.685
and re-settled the 2018-2019 flags; the table in
[library.md](library.md) is current. The gaps that remain at the
new picks are bytes no profile can serve, all decode artifacts:

- `gfx1 0xF6` (dead from 1.653): HaremKingdom, amachoco, amachoco2,
  madokino — one each.
- `op 0x76` (dead from 1.588), `sys 0xEF` and `eval 0x1D`: HappyWE
  and yattemo carry all three, amachoco3 the first and third,
  jewena the last two.
- `sys 0xEF` alone: Triple and the three Aokana editions — one
  each.
- `gfx1 0x9A` argument id `0x80000008` (born 1.653): Isuki, whose
  pick 1.651 predates the id.

Why the last "(lacks 1)" flags existed: the `91 9A` ids
`0x80000006`/`0x80000007` were dated 1.653, but the 1.651.9
installer accepts both (FUN_0043aac0, above) and `91 F6` is alive
through 1.651.9 — Sugar Style's engine carries them together, and
Isuki (1.654.3, before the 1.655 death) fits the same shape. The
dating, not the fragment, misfit the games; ids 6/7 move to the
1.651 generation and the flags go. amachoco and amachoco2 still
carry `91 F6` as dead fragments next to slots born 1.653;
HaremKingdom's `92 94`/`92 95` and `91 9A` id `0x80000009` date to
1.659 now and no longer count; only its `91 F6` fragment stays.

The 1.684-1.687 games also report `76`, `80 EF` and `D0 1D` gaps.
Those are decode artifacts, not script usage: all three slots read
empty in both x64 binaries (evidence above), and the programs contain
master opcodes `0xD4..0xFF` that the port's disassembler cannot
decode, which desynchronises the flows (Aokana: 456 flows do not
decode).

## Open notes

- main `EF`: from 1.685 the byte is the vendor's - a five-byte
  instruction that calls the entry point stored through a tagged
  pointer, implemented as `Opcode_CallIndirect` (`ops_base.c`; the
  handler's comment gives the operand layout).  The slots are
  populated in the x64 master tables: jewena 1.684 `0x1401c30f8` ->
  `0x1400c8cc0`, Triple 1.687 `0x1401cc2e8` -> `0x1400cbd40`, Aokana
  1.685.3 `0x1401ca2e8` -> `0x1400cbea0` (master `0x1401c9b70`);
  `EE` beside them (Aokana `0x1401ca2e0` -> `0x1400cbf90`) is the
  short call form, ported in the 1.685 wave as `call_rel16`
  (`ops_base.c`; the callee an inline s16 off the op's own address).
  The vendor resolver
  (`FUN_1400ef3d0`) holds the pointer kind in the full top four bits
  (`v >> 28`: 0 the global area, 1 the code area, 2 the data area, 3
  the heap, 4 and up the vendor's pointer-table registry, which the
  port's `Resolve68x` folds into its heap arm - the divergence `EF`
  already carries) with 28-bit offsets (`0xfffffff` in every arm; the
  1.678/1.685 profiles read the same 28, `LAYOUT_E` in `version.c`),
  and a window under the `0xfff0000` mask into the vendor's registry
  of library call targets, which the handler answers with a script
  error.  The old `0x3fffffff` mask was no generator off-by-one: the
  byte is the port's own through 1.678 and the vendor's after, so the
  `EF` row of `src/vm/opset.c` now reads `0x7fffffff`; the family rows
  read `0x3fffffff`, so the port's own subops end with 1.678 and
  `bpasm` warns on an `obgi` instruction in a 1.685 source.  Detection is
  unchanged: no game's decoded flows use the byte (the re-run of
  tmp/ydetect/13 still reports two lacks).
- main `55`: the 1.643 tail (`CVTPS2DQ`, float -> int32, no rescale)
  and the amachoco 1.655 census reading (×65536, round, clamp)
  disagree on the result conversion; the slot has no handler, so
  nothing executes either way until one is written.
- Remaining 1.68x work: the master `FF` macro-call mechanics and
  the 1.687-only master region (1.687 populates `D4..D8, DA..DF, E0,
  FF`; empty: `D9, E1, EB, F3, F6, FC..FE`) - the `E2..FB` stretch
  is decoded and ported by the 1.685 wave (`E3..E7` even at 1.678:
  the amachoco3 master has them), and `EE` is the short call form of
  `EF`: the callee is the instruction's own address plus one inline
  s16 (Aokana `FUN_1400cbf90`; the return address is opIP+3 - not
  the sum of two inline operands).
