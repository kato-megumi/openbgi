# Sys0 (0x80) — VM master 0x80 closure (2026-10-11)

Family dispatcher `FUN_00495CF0`; subtable `0x004FCF68`, **182 populated slots of 256**.
This file contracts the **119 slots that had no stated contract** when the leg opened
(census cited 63/182 at contract level: 28 headers in `Sys0_Grp0.md` + the `0x47`-`0x4B`
thread-messaging and `0x88`-`0x8B` flag-group contracts of `bgi_reverse_engineering.md`
§3b (bare-number headers, prefix scans miss them) + `0x44` §4 + the IEM / Archive_File /
BGI_gdb_Save / Platform_Behaviors / Sys0_Grp0-comment / Eval0-adjacent contracts
`04 08 0C 12 17 18 19 1D 30 34 58 5F 69 6A 80 81 A0 A1 A8 A9 AC C5 E2 E3 FB`). The
mention-only ops `10 14 16 1A 45 46 94` (gate/global stores, name-drops, a registry-flush
note) were not contracts and are contracted here.

All 119 handlers + their direct callees were decompiled this leg; every value below is
dump/decompile-sourced. Conventions: operands are listed in **pop order** (the last script
push is popped first); `resolve` = `FUN_00498DC0`; `widen` = `FUN_0049FB60` (Shift-JIS →
UTF-16); **ret N** = the handler's return to the dispatcher (`FUN_00495CF0`). Handler
returns observed across this table: `0` continue (default), `1` blocking wait armed
(`0x50`), `2` async wait armed (`0x54`, `0xC0`, `0xC4`), `3` switch thread (`0x5E`),
`4` terminate thread (`0x45`), `5` reboot (`0x6B`), `6` quit-after-exec (`0xE1`); the
port ops registered with the same codes carry the matching names (ExitThread,
WaitSetBlocking, WaitWinmsg, SwitchThread, Reboot, ExecOnExit).

Throw strings quoted by their `DAT_` VA; meanings in English (strings decoded this leg,
see `/tmp` scratch `sys0_errstrings.json`).

## RNG, time, memory, input (0x00-0x1F)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0x00 | `FUN_004928B0` | `FUN_004D63EF` | pop seed → reseed the PRNG; no push (port Srand) |
| 0x01 | `FUN_004928E0` | `FUN_004D63CE` | push `FUN_004D63CE()` (rand) |
| 0x02 | `FUN_00492910` | `FUN_004D63CE` | pop n; three draws d1,d2,d3 (each `FUN_004D63CE`); push `(d3 ^ d2<<8 ^ d1<<16) % n`, 0 when n ≤ 0 (rand24 % n) |
| 0x0A | `FUN_00492A80` | inline | resolve dest → copy 0x40 bytes (16 dwords) from the `DAT_0053E800` block to dest; no push (port GetSysinfo) |
| 0x0B | `FUN_00492AC0` | `FUN_0044A1F0` | push `FUN_0044A1F0()` (gfx property; port GetGfxProp) |
| 0x0D | `FUN_00492B00` | `GlobalMemoryStatus` | `GlobalMemoryStatus`; push `min(dwTotalPhys, 0x7FFFFFFF)`, push `min(dwAvailPhys, 0x7FFFFFFF)` (2 pushes; port GetMemstatus) |
| 0x0E | `FUN_00492B80` | `FUN_004A6A40` | push `FUN_004A6A40()` (minimized state) |
| 0x0F | `FUN_00492BA0` | `FUN_004A6A30` | push `FUN_004A6A30()` (window-active state) |
| 0x10 | `FUN_00492BC0` | `FUN_004789B0` | pop v → `FUN_004789B0(v)` + `FUN_00478A80()` input rescan (probe enable, IEM `DAT_00526558`) |
| 0x11 | `FUN_00492BE0` | `FUN_004784C0` | pop key → push `(FUN_004784C0(key) >> 15) & 1` (bit 0x8000 = down) |
| 0x13 | `FUN_00492C50` | `FUN_004796D0` | push `FUN_004796D0()` (input serial) |
| 0x14 | `FUN_00492C70` | `FUN_004789C0` | pop v → `FUN_004789C0(v)` (skip-enable gate, IEM `DAT_0052655C`) |
| 0x15 | `FUN_00492C90` | `FUN_004789D0` | pop v → `FUN_004789D0(v)` (skip latch) |
| 0x16 | `FUN_00492CB0` | `FUN_004789E0` | no pops/pushes: `FUN_004789E0()` clears the key prime (IEM), ret 0 |
| 0x1A | `FUN_00492D60` | `FUN_00478FA0` | pop id → push `FUN_00478FA0(id << 16 \| 0xFFFF)` (whole key-group bit read) |
| 0x1B | `FUN_00492D90` | `FUN_00479030` | resolve dest, pop handle → `FUN_00479030(handle, dest)`; `0x80000001` → throw `DAT_00513B14` (invalid standard key `$%.8X`), `0x80000002` → `DAT_00513AB8` (key array too long, ≤ %d) |
| 0x1C | `FUN_00492E20` | `FUN_00479110` | pop v → push `FUN_00479110(v)` (count keys) |
| 0x1E | `FUN_00492EA0` | `FUN_00499C10` | pop v → push `FUN_00499C10(v)` (swap mouse buttons) |
| 0x1F | `FUN_00492EC0` | `FUN_00499540` | pop ×6 → `FUN_00499540(a1..a6)`; no push (mouse move) |

## Global memory, files, paths (0x20-0x3F)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0x20 | `FUN_00492F20` | `FUN_00498B10` | pop handle → `FUN_004A37B0(handle, th)` validate; `FUN_00498B10(handle)` null → throw `DAT_00513C18` (no free global area); else `FUN_004660B0(obj, th)`, push obj (port Galloc) |
| 0x21 | `FUN_00492F90` | `FUN_00498BC0` | pop handle → `FUN_00498BC0(handle)` 0 → throw `DAT_00513BD0` (invalid global-mem address `$%08X`); `FUN_004661C0(handle)`; push 1 (port Gfree) |
| 0x28 | `FUN_00493180` | `CreateDirectoryW` | resolve path → widen → `CreateDirectoryW` → push BOOL |
| 0x29 | `FUN_004931C0` | `RemoveDirectoryW` | resolve path → widen → `RemoveDirectoryW` → push BOOL |
| 0x2A | `FUN_00493200` | `GetFileAttributesW` | resolve path → `GetFileAttributesW`; `0xFFFFFFFF` → push 0, else push `(attr >> 4) & 1` (FILE_ATTRIBUTE_DIRECTORY) |
| 0x2C | `FUN_004932C0` | `GetFileAttributesW` | resolve path → push raw attrs (`0xFFFFFFFF` on miss) |
| 0x2D | `FUN_00493300` | `SetFileAttributesW` | pop attrs, resolve path → `SetFileAttributesW` → push BOOL |
| 0x2F | `FUN_00493350` | `CopyFileW` | resolve existing, resolve new; when new exists clear its read-only bit (`attr & ~1`); `CopyFileW(existing, new, FALSE)` → push BOOL |
| 0x31 | `FUN_00493410` | `FUN_00470770` | pop v2, pop v1, resolve ×3 → `FUN_00470770(s3, s2, s1, v2, v1)` → push (port LoadFileRange ≤ 1.69.451 / LoadFileRangeDecoded after) |
| 0x32 | `FUN_00493470` | `FUN_00470970` | pop n, resolve ×2 → `FUN_00470970(s2, s1, n)` → push `result == n` (port WriteFile) |
| 0x33 | `FUN_004934C0` | `DeleteFileW` | resolve dir (may be NULL → `FUN_004A0660(buf, s)` builds from one string; else `FUN_004A0760(buf, s2, _, s1)`) → `DeleteFileW(buf)` → push BOOL (port DeleteFile) |
| 0x36 | `FUN_004935A0` | `FUN_0046FD80` | pop v → `FUN_0046FD80(v)`; no push (port SetFileSearch) |
| 0x37 | `FUN_004935C0` | `FUN_0046FDD0` | resolve s → `FUN_0046FDD0(s)`; no push (port PushSearchName) |
| 0x38 | `FUN_004935E0` | `FUN_00471370` | resolve list, resolve arc → count the 0-terminated dword array, tagged-copy it → `FUN_00471370(arc, copy)` → push (pseudo-archive registration; port RegisterFilelist) |
| 0x3A | `FUN_00493680` | `FUN_00471C60` | pop id, resolve s → push `FUN_00471C60(s, id)` (special folder; PB names the callee) |
| 0x3B | `FUN_004936B0` | `FUN_00471600` | pop v, resolve ×4 → `FUN_00471600(s4, s3, s2, s1, v)` → push (port FileDialog) |
| 0x3C | `FUN_00493720` | `FUN_004712A0` | resolve ×3 → `FUN_004712A0(s3, s2, s1)` → push (port PromptDisk) |
| 0x3D | `FUN_00493760` | `FUN_0046F470` | pop v, resolve s → push `FUN_0046F470(s, v)` (port GetBasePath) |
| 0x3E | `FUN_00493790` | `GetFileAttributesW` | resolve path → `GetFileAttributesW`; directory (`attr & 0x10`) → sprintf `"%s\\"` into `DAT_0053D0E0`, widen-store to `lpPathName_0053E098`, push 1; else push 0 (port SetBasePath) |
| 0x3F | `FUN_00493820` | `FUN_0046FA80` | pop v, resolve ×3 → `FUN_0046FA80(s3, s2, s1, v)` → push (port SetInstallPaths) |

## Programs and threads (0x40-0x54)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0x40 | `FUN_00493870` | `FUN_00470620` | resolve ×2 (arc, program) → alloc 0x20000; `FUN_00470620(buf, s2, s1)` 0 → throw `DAT_00513B48` (program `[%s : %s]` does not exist); `FUN_0044BEF0(th, buf, s)` = `0x80000000` → throw `DAT_00513B78` (code area too small for `[%s : %s]`); else push result (port LoadProgram) |
| 0x41 | `FUN_00493930` | `FUN_0044BF90` | r = `FUN_0044BF90(th)`; when 0 → vtable+0x20 call; self-return → throw `DAT_00513CC0` (main program deleted); push r (port UnloadProgram) |
| 0x45 | `FUN_0045CC80` | inline | no stack ops; `return 4` — reschedule code 4 = terminate the calling thread (port ExitThread) |
| 0x46 | `FUN_004939D0` | `FUN_00431EC0` | push `FUN_00431EC0(th)` (thread id; port GetThreadId) |
| 0x4C | `FUN_00493C10` | `FUN_0044C470` | pop ×4 → `FUN_0044BC60(th)` → `FUN_0044BD70(m, v4)`; non-null → push `FUN_0044C470(m, v3, v2, v1)` else push 0 (port ThreadNotify_Old ≤ 1.66 / ThreadNotify 1.69.444+) |
| 0x50 | `FUN_00493C70` | `FUN_00436AE0` | pop v → `FUN_00436AE0(v)`; **ret 1** (blocking wait armed; port WaitSetBlocking) |
| 0x52 | `FUN_00493C90` | `FUN_00497EB0` | pop v → `FUN_00497EB0(v)` (idle sleep ms; 1.535+) |
| 0x54 | `FUN_00493CC0` | `FUN_00444780` | alloc 0x24 → pop v → `FUN_00444780(obj, th, v)` → `FUN_0044C3F0(th, obj)` register; **ret 2** (async wait armed; port WaitWinmsg) |

## Timers, yield, window (0x59-0x74)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0x59 | `FUN_00493D60` | `FUN_0044C4E0` | pop v → `FUN_0044C4E0(v)`; push `FUN_0044C4A0() != 0` (deadline add + remaining != 0; port TimerAdd) |
| 0x5D | `FUN_00493EB0` | `FUN_00497E70` | pop v → `FUN_00497E70(v ? th : 0)` (exclusive owner set/clear; port SetExclusive) |
| 0x5E | `FUN_00493ED0` | inline | `DAT_00540A8C = pop`; **ret 3** (switch thread; port SwitchThread) |
| 0x60 | `FUN_00493EF0` | `FUN_0046B0F0` | pop v1, pop v2, pop v3; v2 > 1 → throw `DAT_00513C3C` (invalid pixel mode); v3 < 8 → `FUN_0046B0F0(v3, v2, v1)`; else throw `DAT_00513D9C` (invalid screen size) (port SetDisplayMode) |
| 0x61 | `FUN_00493F50` | `FUN_00469590` | push `FUN_00469590()` (port IsFullscreen) |
| 0x62 | `FUN_00493F70` | `FUN_0046B750` | resolve dest, pop v → `FUN_0046B750(v, dest)`; 0 → throw `DAT_00513D50` (display-style key array too long) (port SetStyleKeys) |
| 0x63 | `FUN_00493FB0` | `FUN_004687B0` | pop v → `FUN_004687B0(v == 0)` (port: 1.58 Minimize; 1.64+ SetWindowPosMode) |
| 0x64 | `FUN_00493FD0` | `FUN_004A6970` | pop (ignored) → `FUN_004A6970()` + `FUN_00478A80()` (port: 1.58 SetTitle; 1.64+ ShowWindow) |
| 0x65 | `FUN_00493FF0` | `CloseWindow` | inline (no GF): push `hwnd_0053EC84` → `CALL [0x4F03B0]` = USER32 `CloseWindow`; `FUN_00478A80()`; `DAT_0053E7F0 = 1` (port Minimize_472; IAT name PE-verified) |
| 0x66 | `FUN_00494010` | `SetWindowTextW` | resolve s → widen → `SetWindowTextW(hwnd, s)`; ok → `FUN_00476880(s)` title store (port: 1.58 SetCursorShape; 1.64+ SetTitle) |
| 0x67 | `FUN_00494060` | inline | pop v; v < 5 → `DAT_0053E7D0 = v`; else throw `DAT_00513D18` (invalid mouse cursor shape no. [%d]) (port SetCursorShape 1.64+) |
| 0x68 | `FUN_004940C0` | `FUN_004A68D0` | pop v → `FUN_004A68D0(v)` (close mode) |
| 0x6B | `FUN_00494110` | `FUN_0046FC20` | resolve ×2 → `FUN_0046FC20(s2, s1)`; **ret 5** (reboot; port Reboot) |
| 0x6C | `FUN_00494140` | `FUN_0046DF70` | pop v → `FUN_0046DF70(v)` (drag-drop enable) |
| 0x6D | `FUN_00494160` | `FUN_0046E010` | resolve dest → push `FUN_0046E010(dest)` (fetch dropped file) |
| 0x6F | `FUN_004941B0` | `FUN_0046B530` | push `FUN_0046B530()` (can fullscreen) |
| 0x70 | `FUN_004941D0` | `FUN_00476830` | pop v → `FUN_00476830(v)`; nonzero → push; 0 → throw `DAT_00513CEC` (invalid size no. [%d]) (port SetGmemSize) |
| 0x71 | `FUN_00494240` | `FUN_004D3EC0` | inline (no GF): push `[0x53EC90]`, 0, `[0x53EC94]` → `FUN_004D3EC0`; ret 0 (port ClearGmem) |
| 0x74 | `FUN_00494260` | `FUN_00475FB0` | pop v → `FUN_00475FB0(v)` (save scramble) |

## Save, system area, gnames (0x78-0x85)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0x78 | `FUN_00494280` | `FUN_00470AD0` | resolve s, pop v; `strlen(s) < 0x28` → `FUN_00470AD0(v, s)`; else throw `DAT_00513E68` (extra-info string too long, ≤ %d chars) (port Save) |
| 0x79 | `FUN_00494300` | `FUN_00470CB0` | back up 0x400 dwords at `DAT_0053EC94`; pop (ignored); `FUN_00470CB0()` → push result; restore the block (port Load) |
| 0x7A | `FUN_00494360` | `FUN_00470D30` | pop; resolve s → push `FUN_00470D30(s)` (port SaveHeader) |
| 0x7B | `FUN_00494390` | `FUN_00470D00` | pop; push `FUN_00470D00()` (port SaveCheck) |
| 0x82 | `FUN_00494430` | `FUN_004D4020` | pop len, resolve src, pop off; off > 0xFFFFF → throw `DAT_00513E3C` (invalid offset `$%.8X`); `len == 0 ‖ len > 0x100000 ‖ off + len > 0x100001` → throw `DAT_00513DF8` (invalid size [%d] from offset); `FUN_004D4020(DAT_0053E954 + off, src, len)` (port SysareaWrite) |
| 0x83 | `FUN_004944F0` | `FUN_004D4020` | pop len, pop off, resolve dest; same bounds/errors; `FUN_004D4020(dest, DAT_0053E954 + off, len)` (port SysareaRead) |
| 0x84 | `FUN_004945B0` | `FUN_00475FC0` | resolve s → push `FUN_00475FC0(s)` (gname add) |
| 0x85 | `FUN_004945D0` | `FUN_00475FE0` | resolve s → push `FUN_00475FE0(s)` (gname exists) |

## History (backlog) and rings (0x90-0x9D)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0x90 | `FUN_004947C0` | `FUN_004769B0` | pop v → `FUN_004769B0(v)` (history reset; RPC: flushes the `DAT_0053ECF4` record registry, cap/count reset) |
| 0x91 | `FUN_004947E0` | `FUN_00476C70` | push `FUN_00476C70()` (history count) |
| 0x94 | `FUN_00494800` | `FUN_00476A00` | resolve ×4 (arc, file, name, msg), pop ×9 → `FUN_00476A00(...13 args)`; `0x80000001`→`DAT_00513DC4` (archive name > %d), `0x80000002`→`DAT_00513F34` (file name), `0x80000003`→`DAT_00513F0C` (name), `0x80000004`→`DAT_00513EE0` (message) — record add (port HistAdd) |
| 0x95 | `FUN_00494970` | `FUN_00476C80` | pop idx, resolve dest → `FUN_00476C80(dest, idx, 0)`; 0 → throw `DAT_00513EAC` (invalid history index [%d]); else push bool (read) |
| 0x96 | `FUN_004949F0` | `FUN_00476C00` | resolve dest → `FUN_00476C00(dest)`; `0x80000001..5` → `DAT_00513FC4`/`DAT_00513FA0`/`DAT_00513F84`/`DAT_00513F60`/`DAT_00514064` (arc/file/name/msg/kana-list > %d chars) — struct record add (port HistAddStruct) |
| 0x97 | `FUN_00494AA0` | `FUN_00476C80` | same as 0x95 with write = 1 (port HistGetEx) |
| 0x98 | `FUN_00494B20` | `FUN_00476F70` | pop ×2, resolve s → push `FUN_00476F70(s, v2, v1)` (port RingCreate) |
| 0x99 | `FUN_00494B60` | `FUN_00476FE0` | pop v → push `FUN_00476FE0(v)` (port RingDelete) |
| 0x9A | `FUN_00494B80` | `FUN_00477070` | pop v, resolve s → push `FUN_00477070(s, v)` (port RingCount) |
| 0x9C | `FUN_00494BB0` | `FUN_004770A0` | resolve s, pop v → push `FUN_004770A0(v, s)` (port RingPush) |
| 0x9D | `FUN_00494BE0` | `FUN_00477190` | pop ×2, resolve s → push `FUN_00477190(s, v2, v1)` (port RingGet) |

## Sub-objects, semaphores (0xAF-0xB6)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0xAF | `FUN_00494DC0` | `FUN_004772D0` | pop v → push `FUN_004772D0(v)` (panel poll mode; 1.573+) |
| 0xB0 | `FUN_00494DE0` | `FUN_0044E060` | push `FUN_0044E060()` (semaphore create) |
| 0xB1 | `FUN_00494E00` | `FUN_0046F250` | pop v → push `FUN_0046F250(v)` (semaphore delete) |
| 0xB4 | `FUN_00494E20` | `FUN_0046F290` | pop v → push `FUN_0046F290(v)` (semaphore wait) |
| 0xB5 | `FUN_00494E40` | `FUN_0046F2C0` | pop v → push `FUN_0046F2C0(v)` (semaphore release) |
| 0xB6 | `FUN_00494E60` | `FUN_0046F2F0` | pop v → push `FUN_0046F2F0(v)` (semaphore query) |

## Codec async, dicts, string tables (0xC0-0xDE)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0xC0 | `FUN_00494E80` | `FUN_004407B0` | pop v, resolve ×2 → alloc 0x24 → `FUN_004407B0(obj, th, s2, s1, v)` → `FUN_0044C3F0` register; **ret 2** (async SDC encode; port SdcEncodeAsync) |
| 0xC4 | `FUN_00494F40` | `FUN_00440910` | pop ×2, resolve ×2 → alloc 0x24 → `FUN_00440910(obj, th, s2, s1, v2, v1)` → register; **ret 2** (async DCFS encode; port DcfsEncodeAsync) |
| 0xD1 | `FUN_00495120` | `FUN_004A1AF0` | pop v → push `FUN_004A1AF0(v)` (dict delete) |
| 0xD3 | `FUN_00495180` | `FUN_004A1BA0` | resolve s, pop v → push `FUN_004A1BA0(v)` (dict remove) |
| 0xD8 | `FUN_00495200` | `FUN_004A0F80` | inline (no GF): `ecx = 1` → `FUN_004A0F80` (strtab clear); ret 0 |
| 0xD9 | `FUN_00495210` | `FUN_004A11E0` | pop v → push `FUN_004A11E0(v)` (strtab count) |
| 0xDC | `FUN_004952A0` | `FUN_004A1300` | resolve s, pop v → push `FUN_004A1300(v, s)` (strtab add; 1.599+ adds index form) |
| 0xDE | `FUN_00495310` | `FUN_004A13D0` | pop ×2, resolve s → push `FUN_004A13D0(0, s, v2, v1)` (strtab length; 1.599+) |

## External programs, registration, machine key (0xE0-0xEE)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0xE0 | `FUN_00495350` | `FUN_0047DB60` | pop v, resolve ×3 → `FUN_0047DB60(0, s3, s2, 0, 1, s1, v, 1, 1, NULL)` → push (impersonated CreateProcess launcher — BGI §5 names the callee; waits exit + mutex; port RunProgram) |
| 0xE1 | `FUN_004953B0` | `FUN_004A04A0` | resolve ×3; copy s3 → `DAT_0053E84C` (NULL → 0), s2 → `DAT_0053E7D4`; s2 NULL → throw `DAT_00514028` (NULL filename for external program); copy s1 → `DAT_0053E950`; `DestroyWindow(hwnd)`; **ret 6** (exec-on-exit; port ExecOnExit) |
| 0xE8 | `FUN_00495510` | `FUN_004A04A0` | resolve dest → copy `"AmairoChocolate"` into it (product name) |
| 0xEC | `FUN_004955E0` | `FUN_0046D9C0` | resolve ×2 → push `FUN_0046D9C0(s)` (registration check) |
| 0xED | `FUN_00495610` | `FUN_0046DAD0` | pop v → push `FUN_0046DAD0(v)` (read COMAP) |
| 0xEE | `FUN_00495630` | `FUN_0046DB20` | pop tag; hi16 == 0 → pop v else resolve s; lo16 == 0 → pop v2 else resolve s2; pop v3; pop v4; resolve out → r = `FUN_0046DB20(&rec, v4, v3, v2, v1)`; r 0 or 4 → write rec to out; push r (machine key; port MachineKey) |

## Installer, uninstaller, registry shell (0xF0-0xFE)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0xF0 | `FUN_004956C0` | `FUN_0047D5F0` | resolve ×4, pop ×2, resolve ×4 → `FUN_0047D5F0(...8 args)` → push (install dialog A; port InstallDialogA) |
| 0xF1 | `FUN_00495740` | `FUN_0047D6A0` | pop ×2, resolve ×3+1 → `FUN_0047D6A0(s4, s3, s2, s1, v2, v1)` → push (install dialog B; port InstallDialogB) |
| 0xF2 | `FUN_004957B0` | `FUN_0047D800` | pop, resolve ×4, pop, resolve ×2, pop n, resolve ×2 → two counted int-array copies + two n-dword copies → `FUN_0047D800(...)` → push; free ×4 (port InstallRun) |
| 0xF3 | `FUN_00495980` | `FUN_0047CAE0` | pop ×2, resolve ×6 → `FUN_0047CAE0(s6..s1, v2, v1)` → push (port CreateShortcuts) |
| 0xF4 | `FUN_00495A00` | `FUN_0047D220` | resolve list, resolve s → counted array copy → `FUN_0047D220(s, copy)` → push (port UninstProcess) |
| 0xF5 | `FUN_00495A80` | `FUN_0047D3E0` | resolve ×2 → counted array copy → push `FUN_0047D3E0(s2, copy)` (char*; port UninstAppend) |
| 0xF6 | `FUN_00495B00` | `FUN_0047CE50` | pop v, resolve ×3 → `FUN_0047CE50(s3, s2, s1, v)`; no push (port DeleteShortcuts) |
| 0xF7 | `FUN_00495B50` | `FUN_0047C9B0` | resolve ×3 → `FUN_0047C9B0(s3, s2, s1, NULL)` → push (port CreateShortcut) |
| 0xF8 | `FUN_00495BB0` | `FUN_0047CF50` | resolve ×3 → `FUN_0047CF50(s3, s2, s1)` → push (port RegGetInstallDir) |
| 0xF9 | `FUN_00495BF0` | `FUN_0047D170` | resolve ×2 → push `FUN_0047D170(s2, s1)` (port RegDeleteKey) |
| 0xFA | `FUN_00495C20` | `FUN_0047D070` | resolve ×2 → push `FUN_0047D070(s2, s1)` (port ReadWindirFile) |
| 0xFC | `FUN_00495C70` | `FUN_0047DF70` | resolve ×5 → `FUN_0047DF70(s5..s1)` → push (Shell\Open\Command association write; port RegisterAssoc) |
| 0xFD | `FUN_00495CD0` | `FUN_0047DF60` | push `FUN_0047DF60()` (launcher mode) |
| 0xFE | `FUN_00495B90` | `FUN_00427D70` | push `FUN_00427D70()` (port CheckCom) |

## Port cross-check (src/vm/ops_sys.c dispatch table)

- All **119** open ops are registered in the port — **zero vendor-only ops** in the open
  set. Port-only: `0xEF` MachineKeyXor has no slot in this binary's table (port-only
  op, like Sys1's `0x66`/`0x67`).

Correction 2026-10-13: this cross-check predates the re-arch. The eight
2026-10-11 legs (`0x03 0x09 0x26 0x27 0x9E 0x9F 0xCF 0xEA`, see
`Port_Backlog.md`) were never re-landed in THIS tree's `ops_sys.c` table;
the installer-shell set above is present here.
- Gen splits in the port match vendor slot bodies: `0x63`/`0x64`/`0x65`/`0x66` carry the
  1.58 → 1.64 reshuffle (vendor 1.669 bodies = the 1.64+ names: SetWindowPosMode,
  ShowWindow, Minimize_472, SetTitle; `0x66`'s vendor body IS SetWindowTextW+store).
  `0x31` (LoadFileRange vs Decoded), `0x4C` (ThreadNotify old/new), `0x80` (GdbLoad
  variants), `0xDC` (StrtabAdd vs AddIdx) likewise split by generation.
- Return-code parity: vendor handlers returning non-zero (`0x45`→4, `0x50`→1, `0x54`/`0xC0`/`0xC4`→2,
  `0x5E`→3, `0x6B`→5, `0xE1`→6) map 1:1 onto the port ops' roles named above.
- Error-string parity spot-check: `0x94`/`0x96` caps (arc/file/name 0x1F, msg 0xFF,
  kana 0x1FF) match the port's `MSG_HIST*_TOO_LONG` SYS_ERROR limits.
- No operand-order deltas found: every vendor pop/resolve sequence agrees with the
  port's pop order (port convention "a, b → r" = b on top).
