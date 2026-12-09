# Ext3 (`0xE0`) — gdb slot debug and diagnostics dialogs

amachoco.exe for its rows; the four 1.678 additions and the 1.678 slot move
below are aokana_1685.exe (x64). 1.588-on family (own table from 1.653).
Ghidra VAs; the amachoco handler VAs were taken from a direct dump of subtable
`0x004FAF68` and machine-checked against this file (zero mismatches). Port:
`src/vm/ops_ext3.c` (`Vm_OptableE0Init`).

## 1. Dispatch and state

Master-table slot `0xE0` → `FUN_004664C0` → subtable `0x004FAF68` (amachoco) /
`0x14015edd0` (aokana). Populated slots: amachoco 1.653 `0x00`, `0x40`, `0x80`,
`0x90`, `0x92`, `0x94`, `0x96`, `0xC0`, `0xC2`; aokana 1.678 adds `0x20`, `0x3F`,
`0x91`, `0x93` beside them, and 1.678 turns `0x94`/`0x96` off and moves the
watch duties: collect → `0x91`, flag store → `0x93`, file dump → `0x92` (new line
format), clear → `0x90`; the census dialogs stay to the end (`kOpSet`
rows E0: 00/40/80 `0x7fffe000` = 1.588 on — bit 30 set, alive through
GEN_LAST, and the aokana subtable carries them populated; 20 `0x60000000` = 1.678 on,
3F `0x7c000000` = 1.667 on, 90/92 `0x7fe00000` = 1.653 on and continuous
through the duty change, 91/93 `0x60000000`, 94/96 `0x1fe00000` = 1.653–1.669,
C0/C2 `0x7fff0000` = 1.636 on). The family mixes two concerns: gdb save-slot
state (0x90–0x96, 0xC2) and object/thread census dialogs (0x00, 0x40, 0x80,
0x20, 0x3F) plus a debug-flag store (0xC0).

State: the gdb slot registry `DAT_005379D0` is a linked list of groups
`{ +0x0 group id, +0x4 slot count, +0x8 values[] , +0xC flags[] , +0x10 next }`;
`DAT_005379D4` is its companion global (touched by the store path `0xC2`). A slot is addressed
as `(group id << 8) | slot index`.

## 2. Ops

| Op | Handler | impl | Contract (push order) |
|---|---|---|---|
| 0x00 | `FUN_00465810` | `FUN_0044A3B0` (count-all / handles array), type name `FUN_00420100`, dialog `FUN_00467CC0` | no operands: object census dialog — one row per live object, `"%s - $%08X( %d )"`, shown through the selection-list dialog (title `DAT_0050E740`) |
| 0x40 | `FUN_00465950` | merge-walk of display lists `DAT_0053ED20`/`DAT_0053ED3C`, rect via vtable+0x24 | no operands: display-list dump dialog — per entry `"$%08X"` or `"$%08X - %s [ %d , %d - %d , %d ]"` (handle, type name, rect); type names {Sprite, Window, PrtclScrn, RainScrn, Effector, Filter, Virtual, Group}; dialog title `DAT_0050E72C` |
| 0x80 | `FUN_00465B50` | vtable+0x1C enumeration, `FUN_00431EC0` | no operands: thread census dialog — `"$%06X"` rows under title `"Thread [ %d ]"` |
| 0x90 | `FUN_00465FB0` | `FUN_00465D50` | `outP` → count: collect `(id<<8\|slot, value)` pairs of every group slot whose value is non-zero and whose flag bit 0 is clear, written as 2-dword rows to `outP` — the stub writes the pair to values/flags layout node+0x8/+0xC, and flags bit 0 gates the row; **1.678: this slot becomes the clear** (aokana `0x1400aae90` → `FUN_1400ab160`, the old `0x96` body) |
| 0x91 | aokana `0x1400aae60` | `FUN_1400ab0d0` | `outP` → count: the 1.678-born collect that takes over from `0x90`; same rows/order, and a null `outP` measures the count without writing |
| 0x92 | `FUN_00465FE0` | `FUN_00465F70` | `value, code` → status: `code>>8` = group id (miss → 3), `code&0xFF` = slot (≥ count → 4), else `flags[slot] = value` (aokana `0x1400aadd0` → `FUN_1400aaeb0` confirms node+0xC), push 0; **1.678: this slot becomes the file dump** (aokana `0x1400aae10` → `FUN_1400aaf00`, the `0x94` contract with line format `"0x%02X%02X : %d\n"`, full group id) |
| 0x93 | aokana `0x1400aadd0` | `FUN_1400aaeb0` | `value, code` → status: the 1.678-born flag store that takes over from `0x92`, same selector and statuses |
| 0x94 | `FUN_00466020` | `FUN_00465DC0` | `name, kind` → status: root path — kind 0 → `FUN_0046F470`, kind 1 → shell folder `FUN_00471C60(buf, 1)`, any other kind returns 1; append `\`, open `name` (`FUN_004730C0`), load through `FUN_00431ED0`; line format `"%02X%02X = %d (0x%X)\n"`, id & 0xFF. Retired with 1.678 (alive 1.653–1.669) |
| 0x96 | `FUN_00466060` | bare `CALL FUN_00465D20` | no operands, no result: memset every group's `values[]` to 0 (in-memory slot clear). Retired with 1.678 (alive 1.653–1.669) |
| 0x20 | aokana `0x1400ab6e0` | `FUN_1400abb40` | `out, dialogId, handle, title` → status: object inspector dialog. Resolve handle through the object manager (miss `0x80000014` → 7), class check sprite/window (else `0x80000010` → 8), hand to the GUI dialog `dialogId` via `FUN_1400ae060` (unknown `0x80000000` → −1); success writes `*out` and returns 0 |
| 0x3F | aokana `0x1400ab680` | `FUN_1400c38a0` → `FUN_1400c3100` (build) / `FUN_140092f40` (format) | `out, desc` → byte length: format the debugger's unit table. desc dwords: [0] group count 1..0x100, [1] groups ptr; group stride 0x40: [0] low word unit count 1..0x400, [2] units ptr; unit stride 0xC4, 13 dwords (valid, visibility, pos x/y, origin x/y, bitmaps, interval, 4 base, VPD). Text: `"- Group [ %d ] -\n\n"`, `"\tUnit [ % 3d ] / Validity : %s / Visibility : %s / "`, `"Position( % 4d, % 4d ) / Origin( % 4d, % 4d ) / "`, `"Bitmaps : %d / ChangeInterval : %d / BaseBitmaps( %d, %d, %d, %d ) / BitmapForVPD : %d\n"` (`TRUE `/`FALSE`), blank line per group; copy to `out` only when non-null (strcpy); a bad count or null pointer answers 0xFFFFFFFF (`0x80000007`-family collapse at the stub) and writes nothing |
| 0xC0 | `FUN_00466360` | `FUN_004660A0` (`MOV DAT_0053A5F0, ECX`) | `value`: store the debug flag `DAT_0053A5F0` (adjacent to the `B0 0x86` product-key dialog param `DAT_0053A5F4`) |
| 0xC2 | `FUN_00466380` | `FUN_00466210` | `name, kind` → status: same root selection as `0x94`; the store counterpart — its post-open step reads/writes the registry global `DAT_005379D4` |

Impl internals beyond one call level (`FUN_00431ED0` load/store core, the census enumerators)
are out of scope.

## 3. Port notes

Implemented in `src/vm/ops_ext3.c` (tests/ext3.c pins every contract above on the
1.669, 1.678 and 1.685 profiles). Ported divergences: the three census dialogs and
the object inspector have no host GUI, so `0x00`/`0x40` log a note on stderr, `0x80`
logs the real thread census, and `0x20` answers the stub statuses without a dialog
manager (a resolved sprite/window also ends at −1, the unknown-dialog default; with
gfx down every handle answers 7). `0x3F` guards a null descriptor (the vendor would
crash). The watch registry is process-lived like the vendor's (registrant-owned
nodes, no FreeAll).
