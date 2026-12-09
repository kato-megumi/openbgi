# Ext0 (`0xB0`) — window, child windows, text entry, dialogs, fonts

amachoco.exe and aokana_1685.exe (§13's wave). Ghidra VAs; port refs are `src/vm/ops_ext0.c`
unless noted. All 51 amachoco handler VAs in this file were taken from a direct dump of
subtable `0x004FBB68` (`/tmp/ext0_table.json`), not inferred; §13's aokana stub VAs come
from the wave task's master-table dump.

## 1. Dispatch

Master-table slot `0xB0` → `FUN_00484B40` → subtable `0x004FBB68`. 51 populated slots:
`0x00-0x06`, `0x08`, `0x10-0x1A`, `0x1C`, `0x20-0x2A`, `0x80-0x87`, `0x8C`, `0x8F`, `0xA0-0xA3`,
`0xC0-0xC7`, `0xF0`. Handlers sit in block `0x0047f3f0` (census row); stubs are the same thin
pop/resolve/impl/push glue as every family.

**Port coverage: 50/51 amachoco slots** (shared 40 + `0x06`/`0x22`/`0x2A`/`0x83` 2026-10-12
+ `0x86`/`0x8C`/`0xA0-0xA3` 2026-11-28); aokana_1685 adds the 17-op 1.678 wave (§13,
2026-11-29) for **67/68 there — `0x87` stays the only vendor-only op**. All 40 shared ops
have identical operand counts; deltas
found: `0x18` drops the colour operand inside the impl, `0xC7` reverses the last two operands,
`0x21` destroys where the port hides (§10).

## 2. Stub conventions

- Pops via `FUN_0044C2E0`, pointer resolves via `FUN_00498DC0`, pushes via `FUN_0044C300`;
  throws via `FUN_0046EFD0` with messages formatted by `FUN_00401F00`.
- Argument validators seen here: `FUN_004A3A50` (bitmap number, op `0x00`/`0x19`),
  `FUN_004A3B40` (effect enum, `0x19`), `FUN_004A3CC0` (level < `0x10000`, `0x19`),
  `FUN_004A39D0` (font number, `0x1A`) — the port's `CheckBitmapNo`/`CheckEffectMode`/
  `CheckAlpha`/`CheckFontNo`.
- Modal dialogs run `DialogBoxParamA/W` with the parent from `FUN_00466630`, bracketed by input
  suspend `FUN_00469F30(1)`, `FUN_004A5020`, sound mute `FUN_00499B20(1)` and the matching
  restores after the dialog returns.

## 3. Window and cursor (ops `0x00`-`0x08`)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x00 | `FUN_00483940` | `FUN_004A3A50` → `FUN_0046B9C0` | `x, y, bmp`: draw managed bitmap onto the window; result 2 → throw `DAT_0050FB24` | `WindowBlit` ✓ (result 1 silent) |
| 0x02 | `FUN_004839E0` | `FUN_0046B6A0` | → `ok`: centre the window when windowed | `WindowCentre` ✓ |
| 0x03 | `FUN_00483A00` | `FUN_00469590`, `FUN_0047A950`, `FUN_004A6A20`/`FUN_004A6950` | `x, y` → `inRange`: windowed only — compute on-screen range, `SetWindowPos(hWnd_0053EC84, 0, x, y, 0, 0, 0x25)` (`NOSIZE\|NOZORDER\|NOACTIVATE`) on the `FUN_004A6A20` arm, `FUN_004A6950(x, y)` on the other; fullscreen pushes 0 without moving | `WindowSetPos` ✓ shape (port computes the range in both modes; vendor only when windowed; port registers a 451-gen no-range variant, amachoco carries one handler) |
| 0x04 | `FUN_00483A90` | `FUN_004999C0` | `sprite, dx, dy`: cursor sprite; -1 → throw `DAT_0051016C` | `CursorSprite` ✓ |
| 0x05 | `FUN_00483AE0` | `FUN_00499610` | `ms`: cursor auto-hide | `CursorAutoHide` ✓ |
| 0x06 | `FUN_00483B00` | `FUN_00499BC0` | **not in port.** → `visible`: `GetCursorInfo` (`cbSize 0x14`), push `flags == 1` (`CURSOR_SHOWING`) — only when the custom-cursor feature is off (`DAT_005858E4 == 0`) and a cursor is set (`DAT_0052660C != 0`); otherwise that global | — |
| 0x08 | `FUN_00483B20` | `FUN_004C8E3D(0x70)`, `FUN_00443E60`, `FUN_00443F80`, install `FUN_0044C3F0` | `pattern, amplitude, frequency, repeat, decay, fps, skip` → wait (returns 2): screen quake on a 112-byte wait object; errors `1/2/3/4` → `DAT_00510140`/`DAT_00510264`/`DAT_00510238`/(`fps < 1 ? DAT_00510030 : DAT_005101D8`) | `Quake` ✓ exact incl. the fps<1 split |

## 4. Child windows (ops `0x10`-`0x1C`)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x10 | `FUN_00483CA0` | `FUN_00434A20` | `title, x, y, w, h` → handle; `0x80000001` → `DAT_0051034C` (size), `0x80000002` → `DAT_00510198` (slots full) | `ChildCreate` ✓ |
| 0x11 | `FUN_00483D70` | `FUN_00434B80` | `handle`; 0 → throw `DAT_0051030C` | `ChildDestroy` ✓ |
| 0x14 | `FUN_00483DA0` | `FUN_00434BB0` | `handle, show`; 0 → throw `DAT_005102D8` | `ChildShow` ✓ |
| 0x15 | `FUN_00483DE0` | `FUN_00434C90` | `handle, title` (resolve first, then pop); 0 → throw `DAT_005102D8` | `ChildSetTitle` ✓ |
| 0x16 | `FUN_00483E20` | `FUN_00434C00` | `handle, x, y`; 0 → throw `DAT_005102D8` | `ChildMove` ✓ |
| 0x17 | `FUN_00483E70` | `FUN_00434C40` | `handle` → `x, y` | `ChildGetPos` ✓ |
| 0x18 | `FUN_00483EC0` | `FUN_00434CD0` | `handle, colour`: **colour is popped and not forwarded** — the decompiled stub discards it and the impl takes only the handle; 0 → throw `DAT_005102D8`. Port forwards it (`Child_Fill(handle, colour)`) | `ChildFill` shape; operand dropped vendor-side (§10) |
| 0x19 | `FUN_00483F00` | `FUN_004A3A50`+`FUN_004A3B40`+`FUN_004A3CC0` → `FUN_00434D30` | `handle, x, y, bmp, effect, level`; errors `0x80000007` → `DAT_00510408`, `3` → `DAT_0050FB24`, `4` → `DAT_00510290`, `0xFFFFFFFF` → `DAT_005102D8` | `ChildDrawBitmap` ✓ exact |
| 0x1A | `FUN_00484030` | `FUN_004A39D0` → `FUN_00434E30` | `handle, x, y, str, fontNo, size, widthPct, bold, prop, colour` → width (10 operands, str resolved mid-order); errors `0x8000000B` → `DAT_005103B4`, `9` → `DAT_0050FAA8`, `0xA` → `DAT_005103E0`, `0xFFFFFFFF` → `DAT_005102D8` | `ChildDrawText` ✓ exact |
| 0x1C | `FUN_004841A0` | `FUN_00434F10` | `h, text` (resolve text first, then pop h); -1 → throw `DAT_005102D8` | `ChildSetCopyText` ✓ |

## 5. Text entry control (ops `0x20`-`0x2A`)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x20 | `FUN_004841E0` | `FUN_0046E4F0` | `x, y, w, h, fontNo, size, maxLen, focus`; errors `1/2/3/4` → `DAT_00510380`/`DAT_005104E0`/`DAT_005104B0`/`DAT_00510484` (size/font/size/len) | `EditSetup` ✓ exact mapping |
| 0x21 | `FUN_00484310` | `FUN_0046E770` | → `0`: `FUN_0046E770` destroys the control outright (restore wndproc `SetWindowLongW`, `DeleteObject` font, `DestroyWindow`, clear statics) | `EditDestroy` — port hides the control instead and documents the divergence; same contract (always pushes 0) |
| 0x22 | `FUN_00484330` | `FUN_0046E7E0` | **not in port.** `id` → `ok`: accepted when `id - 0x19 < 0xB0` (25..200) → stored in `DAT_00525C34`, push 1; else push 0 | — |
| 0x23 | `FUN_00484350` | `FUN_0046E870` | → IME open state | `EditImeOpen` ✓ |
| 0x24 | `FUN_00484370` | `FUN_0046E800` | `show` | `EditShow` ✓ |
| 0x25 | `FUN_00484390` | `FUN_0046E880` | `colour` (`0x00RRGGBB`) | `EditSetColour` ✓ |
| 0x26 | `FUN_004843B0` | `FUN_0046E8D0` | `str` | `EditSetText` ✓ |
| 0x27 | `FUN_004843D0` | `FUN_0046E8E0` | `buf` → length | `EditGetText` ✓ |
| 0x28 | `FUN_004843F0` | `FUN_0046E950` | `on` (IME close-on-enter flag) | `EditImeCloseOnEnter` ✓ (stored, not acted on) |
| 0x29 | `FUN_00484410` | `FUN_0046E960` | `on` (swallow ASCII `0x20-0x7F`) | `EditRejectAscii` ✓ |
| 0x2A | `FUN_00484430` | `FUN_0046E970` | **not in port.** `mode` → `ok`: mode < 3 → `DAT_0053CD98 = {0,1,2}[mode]`, push 1; else push 0 (edit-control mode selector, sits between `0x29` and the dialog block) | — |

## 6. Message boxes and modal dialogs (ops `0x80`-`0x8F`)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0x80 | `FUN_00484450` | `FUN_00466530` | `text`: info box, style `0x40` | `MsgBoxNotice` ✓ |
| 0x81 | `FUN_00484480` | `FUN_00466530` | `text, defaultYes` → yes: style `0x124` (MB_YESNO\|MB_ICONQUESTION\|MB_DEFBUTTON2) or `0x24`; push `ret == 6` (IDYES) | `MsgBoxYesNo` ✓ |
| 0x82 | `FUN_004844D0` | `FUN_00466530` | `text, style, defaultYes` → confirmed: style 1 → `0x141`/`0x41` (MB_OKCANCEL\|`0x40` info icon\|MB_DEFBUTTON2), push `ret == 1` (IDOK); else like `0x81` | `MsgBoxConfirm` ✓ |
| 0x83 | `FUN_00484570` | `FUN_004768E0` | `str`: free + heap-copy into `DAT_0053E848` (NULL → store NULL) — a global string store in the dialog block | `SetBoxCaption` ✓ (ops_ext0.c:857, 2026-11-28 wave) |
| 0x84 | `FUN_00484590` | `FUN_004668D0` | `out, title, initial, maxLen` → ok (template 0x7D family, one text field) | `DialogInput1` ✓ |
| 0x85 | `FUN_004845E0` | `FUN_00466C70` (template 0x72) | `out1, out2, title, label1, initial1, maxLen1, label2, initial2, maxLen2` → ok (7 resolves + 2 pops); the impl call hardcodes two extra params to 0 | `DialogInput2` ✓ same operand count/order |
| 0x86 | `FUN_00484680` | `FUN_00467330` (DialogBoxParam**W**, template 0x7D, `lpDialogFunc_00466EF0`) | `p1, p2, p3, int` → result: `int < 0` → negated with sign flag `DAT_0053C214`; clamped ≤ `0x20` into `wParam_0053C248` — a wide-string modal dialog variant | `DialogNumberInput` ✓ (ops_ext0.c:860, 2026-11-28 wave) |
| 0x87 | `FUN_004846D0` | `FUN_00466C70` (template 0x7E when mode ≠ 0) | **not in port.** `mode, 4 ptrs, 2 ints, 5 ptrs` (12 operands: first pop is the mode/template select, then 7 resolves and 4 more pops in interleaved order) → ok: the full-parameter variant of the `0x85` dialog | — |
| 0x8C | `FUN_00484780` | `FUN_00467CC0` (template 0x79, `lpDialogFunc_00467A50`) | `p1, p2, p3, p4` → result: the selection-list dialog core that MASTER `0x7C` wraps (`FUN_00473670` gathers entries → `FUN_00467CC0`); here invoked directly with 4 script args | `ShowMessageBox` ✓ (ops_ext0.c:862, 2026-11-28 wave — the four-pointer dialog; replaces the mis-port) |
| 0x8F | `FUN_004847D0` | `FUN_004679B0` | `surname, givenName, nickname, pronoun, monthP, dayP` → ok (profile dialog, always 1 from the port's view) | `DialogProfile` ✓ |

## 7. Modeless dialog API (ops `0xA0`-`0xA3`) — vendor-only cluster

State: node list `DAT_0053C2CC` (`0x1C` bytes: `+0` id, `+4` flags, `+8` hWnd, `+0xC` shown,
`+0x10` message queue head, `+0x14` count, `+0x18` next), id counter `DAT_0053C2B4`.

| Op | Handler | impl | Contract (push order) |
|---|---|---|---|
| 0xA0 | `FUN_00484840` | `FUN_00468290` | `lParam, mode, outP` → ok: `mode != 0` → `0x80000001`; `CreateDialogParamA` template 0x7F (`lpDialogFunc_00467E40`), `SendMessageA(hDlg, 0x8100, 0, lParam)`, prepend node, `*outP = id`; CreateDialog failure → `0xFFFFFFFF`; pushes `ret == 0` |
| 0xA1 | `FUN_00484890` | `FUN_00468330` | `id` → ok: unknown id → `0x80000000`; `SendMessageA(hWnd, WM_CLOSE)` then drain `FUN_00467DE0(NULL, id)` until non-zero; unlink + free; pushes `ret == 0` |
| 0xA2 | `FUN_004848C0` | `FUN_004683A0` (`FUN_00467D50` lookup) | `id, show` → ok: node+`0xC` flag must differ from `show`; set it, `FUN_00469F30(show)`, `ShowWindow(hWnd, show ? 8 (SW_SHOWNOACTIVATE) : 0)`; unknown id → `0x80000000`; pushes `ret == 0` |
| 0xA3 | `FUN_00484900` | `FUN_00467DE0` | `outP, id` → status: dequeue one 2-dword message from the node+`0x10` queue; 0 → `*outP = {m0, m1, 0}`, push 0; 1 → queue empty, push 1; unknown id → push `0xFFFFFFFF` |

## 8. Font registry (ops `0xC0`-`0xC7`)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0xC0 | `FUN_00484990` | `FUN_004732A0(name, -1)` | `name` → fontNo | `FontRegister` ✓ |
| 0xC1 | `FUN_004849C0` | `FUN_004732A0(name, kind)` | `name, kind` → fontNo | `FontRegisterEx` ✓ |
| 0xC2 | `FUN_004849F0` | `FUN_00473410(NULL, file)` | `file` → ok | `FontAddFile` ✓ |
| 0xC3 | `FUN_00484A20` | `FUN_00473410(arc, file)` | `arc, file` → ok | `FontAddFileArc` ✓ |
| 0xC4 | `FUN_00484A50` | `FUN_00432410(buf, 0x80)` | `buf` → count-or-bytes (Shift-JIS enum) | `FontEnum` ✓ (amachoco carries only the 1.588+ enum version; the port's 1.529-1.573 exists-version has no slot here) |
| 0xC5 | `FUN_00484A80` | `FUN_00432410(buf, charset)` | `buf, charset` → count-or-bytes | `FontEnumCharset` ✓ |
| 0xC6 | `FUN_00484AB0` | `FUN_00432540(outP, name)` | `outP, name` → found | `FontExistsEx` ✓ |
| 0xC7 | `FUN_00484AE0` | `FUN_00432220(face, fallback)` | `face, fallback`: `FUN_00432220` searches `face` in the registry (`_strcoll`, creates the entry if missing) and stores `fallback`; `face == NULL` replaces the engine-wide default fallback `DAT_0052CD48` with `fallback`. **Stack order is `face` then `fallback`** — the port pops fallback first (`FontNames_SetFallback(face, fallback)` with `face` on top), i.e. the operand order is reversed §10 | `FontSetFallback` — arg-order delta |

## 9. Desktop wallpaper (op `0xF0`)

| Op | Handler | impl | Contract (push order) | Port |
|---|---|---|---|---|
| 0xF0 | `FUN_00484B10` | `FUN_004A55C0` | `path, stretch, tile` (path resolved last) | `SetWallpaper` ✓ |

## 10. Port cross-check summary

- Shared 40 ops: operand counts identical; error-code/message mappings verified exact on
  `0x00`, `0x08`, `0x19`, `0x1A`, `0x20`.
- **`0x18` (child fill)**: vendor pops `colour` and drops it — `FUN_00434CD0` takes only the
  handle; the port forwards it. Script-visible only if a fill colour other than the impl's
  internal default matters.
- **`0xC7` (font fallback)**: operand order reversed (vendor `face, fallback`; port
  `fallback, face`). Script-visible for any script passing distinguishable strings.
- **`0x21`**: vendor destroys the edit control; port hides it. Contract identical (always 0).
- Vendor-only 11, of which 10 are ported now: `0x06` cursor-visible query, `0x22` id store
  (25..200), `0x2A` edit mode 0..2, `0x83` global string store (2026-10-12); `0x86`
  number-input dialog, `0x8C` selection-list dialog, `0xA0-0xA3` the modeless dialog +
  message-queue API (2026-11-28 wave); aokana adds 17 more slots, all ported (§13,
  2026-11-29). `0x87` — the 12-operand full-parameter dialog variant — remains unported.

## 11. Ext0 port 2026-10-12 — 4 registered, 7 deferred

- **0x06** `FUN_00483B00` → `FUN_00499bc0`: `DAT_005858E4` is not a config flag — it is the
  cursor sprite itself (`B0 04`'s `FUN_004999C0` stores the sprite there; 0 on release), and
  `DAT_0052660C` is the engine's current HCURSOR (`FUN_00499B70`). So: sprite installed →
  return the HCURSOR (truthy); no HCURSOR yet → 0; else `GetCursorInfo` (cbSize 0x14) →
  `flags == 1` (CURSOR_SHOWING). Port: `Cursor_SpriteSet()` (new, `src/sys/cursor.c`) +
  `Cursor_IsShown()`; the sprite arm pushes 1 (the original returns the handle value).
- **0x22** `FUN_0046e7e0`: `(uint32_t)(id − 25) < 0xB0` accepts 25..200 → stored in
  `DAT_00525C34`, push 1; else push 0 (no error). Not an id: the `B0 20` impl
  (`FUN_0046E4F0`) computes `local_34 = id · size / 100` and passes it as CreateFontW's
  width — a font-width percent (0 initial = GDI default width). Port: `Edit_SetWidthPct`
  (`src/sys/edit.c`) + `OS_EditSetFont(face, size, width)` (was `(face, size)`;
  win32/posix/wasm threaded; width 0 keeps each back end's `size / 2` default).
- **0x2A** `FUN_0046e970`: `mode < 3` (unsigned; negatives rejected) →
  `DAT_0053CD98 = {0,1,2}[mode]` (ES_LEFT / ES_CENTER / ES_RIGHT, ORed into the EDIT style
  at the next `B0 20`), push 1; else push 0. Port: `gEditAlign` stored, not acted on — the
  port's control is created centred (`Win32Edit_Create` hardcodes ES_CENTER; the posix field
  draws centred), so modes 0/2 are unrepresentable without style surgery (the `B0 28`
  precedent).
- **0x83** `FUN_004768e0`: frees the old text and heap-copies `str` into `DAT_0053E848`
  (NULL → store NULL). Reader `FUN_00476930`, called by the shared box impl `FUN_00466530`
  when its caption argument is NULL — which is how `B0 80` (`FUN_00484450`), `B0 81`
  (`FUN_00484480`) and `B0 82` call it (verified: caption 0 in all three handlers). The
  fallback chain: store → `FUN_004768D0` (the default caption). Port: `gMsgBoxCaption`
  consulted by all three box handlers via `Ext0_MsgCaption` (defaults unchanged:
  `MSG_NOTICE` / `MSG_CONFIRM`).
- **Table rows**: `0x06 0x22 0x2A 0x83` in `{GEN_1_669, GEN_1_669}` (amachoco attestation
  only).
- **Deferred**: `0x87` `FUN_004846D0` (the 12-operand full-parameter variant of the `0x85`
  dialog, template 0x7E) — the only unported slot after the 2026-11-28 wave took `0x86`
  (`DialogNumberInput`: the wide one-field modal — `DialogBoxParamW` +
  `lpDialogFunc_00466EF0`; `int < 0` negated with the sign flag `DAT_0053C214`, clamped
  ≤ 0x20 into `wParam_0053C248`), `0x8C` (`ShowMessageBox`, the selection-list core MASTER
  `0x7C` wraps) and `0xA0-0xA3` (`MsgWindowCreate`/`Close`/`Show`/`Receive` —
  `CreateDialogParamA` template 0x7F nodes, list `DAT_0053C2CC`, id counter
  `DAT_0053C2B4`, the 2-dword message queue).

Host smoke `/tmp/ext0_smoke.c` → `/home/khoi/ext0_smoke` (real `ops_ext0.c` + `sys/edit.c`
+ `checks.c`, the OS layers as recorded stubs): 25 checks — table rows, the 06 truth table,
the 22 range (24/25/200/201) and the width arithmetic (100%/150%/25% through `Edit_Setup`
into `OS_EditSetFont`, plus the default 0), the 2A bounds (2/3/−1), the 83 caption on all
three boxes, the NULL fallback and the re-set free. The smoke caught a real bug before it
landed: the first cut used `id − 25 < 175`, rejecting the legal 200 (the vendor's bound is
`< 0xB0` = 176) — "EXT0 SMOKE ALL PASS".

## 12. Ext0 port 2026-11-28 — 6 registered, `0x87` deferred

The wave re-ported `0x83 0x86 0x8C 0xA0-0xA3` (`ops_ext0.c:857-867`; `0x83`/`0x86`/`0x8C`
GEN_1_573, `0xA0-0xA3` GEN_1_588). `0x8C` is `Opcode_Ext0_ShowMessageBox`, the four-pointer
selection dialog the old tree mis-ported; `tests/extsnd.c` drives the caption, the
msg-window queue and the absent-dialog paths headless. `0x87` — the 12-operand
full-parameter dialog — stays unported (no vendor decode beyond §6's slot shape).

## 13. Ext0 port 2026-11-29 — the aokana 1.678 wave (17 registered)

From `aokana_1685.exe` (x64 PE; stub VAs below, impls one call in). All 17 rows
`{GEN_1_678, GEN_LAST}` per the wave's fill table. kOpSet agrees for 16 of them
(mask `0x60000000` = born `GEN_1_678`); `0xC8`'s mask is `0x7f800000` — the binaries
attest it from `GEN_1_659` on, older than its fill span (the span was not widened; the
1.659-1.669 games that carry the slot would need their own decode before it). Contracts
decoded stub-first (pops top-first, kind-5 pointers resolved where the vendor's stub
resolves them).

### Child windows with scroll bars (ops `0x12`, `0x1B`, `0x1E`, `0x1F`)

| Op | Stub | Contract (push order) | Port |
|---|---|---|---|
| 0x12 | `0x1400d5b40` → `FUN_14006db40` | `title, x, y, w, h, flags` → handle: `Child_Create` + a per-slot scroll state; `0x80000001` → `MSG_BAD_CHILD_SIZE`, `0x80000002` → `MSG_NO_MORE_CHILDREN`. `flags` bit 0 = horizontal bar, bit 1 = vertical (gates `0x1E`/`0x1F`). Both creates (`0x10` too) reset the slot's scroll state. | `ChildCreateEx` ✓ |
| 0x1B | `0x1400d54b0` → `FUN_14006d530` | `handle, x, y, bmp, sx, sy, w, h` (8 pops, no push): a raw copy (effect `0x80`, level 0) of the `(sx, sy, w, h)` part of managed bitmap `bmp` into the child's client buffer, presented at once. Error order: `CheckBitmapNo` → `sx/sy < 0` (copy-source message) → `w/h < 1` (copy-size) → handle → `BmpOp_GetInfo` (`MSG_BMP_NOT_EXIST`) → `Rect_Clip` empty vs the bitmap (copy-source) → `Bmp_Blit` 1 → `MSG_CHILD_BMP_MODE`, 4 → copy-destination. A part hanging over the edge CROPS to the intersection and blits (no error). A blit into an unused slot takes the copy-destination path, as the vendor's freed window does. | `ChildBlitRect` ✓ |
| 0x1E | `0x1400d5390` → `FUN_14006d180` | `handle, mode, value` → 0. Modes: 0/1 the horizontal/vertical RANGE (`value` = range 0..65535 in the low half, page in the high; a zero `value` resets the position and keeps the cached range; `range − 1 + page ≤ page` unsigned is the parameter-value error); 2/3 the live POSITIONS (validated against the VERTICAL range on both paths — the horizontal range the mode-3 path loads is dead code, the branch before it always taken); 5 the wheel step (stored, nothing reads it). A mode without its bar is the parameter-number error. | `ChildScrollSet` ✓ |
| 0x1F | `0x1400d52f0` → `FUN_14006d100` | `&out, handle, mode` → 0: modes 0/1 the cached ranges of the last `0x1E` (0 when never set), modes 2/3 the live positions (always 0 in the port — only a host window handler would write them); another mode is the parameter-number error. | `ChildScrollGet` ✓ |

Port divergence: the scroll state lives in the slot (`s_ext0Scroll[8]`, keyed `handle & 0xff`),
so a destroyed-but-valid-slot handle keeps the last state until the next create (the
vendor's per-window object dies with its window). Not observable headless; noted here.

### Configuration dialogs (ops `0x60`-`0x6F`)

Vendor: a registry of dialog nodes with `id = ++counter | 0xF8000001` ids — the OR makes
counters 2 and 3 collide at `0xF8000003` (kept). The port mirrors the registry as
`s_ext0CfgDialogs` nodes (the `B0 A0` precedent): the host has no config dialogs, so every
create makes a node and answers 0 (the original answers -1 when its `CreateDialog` fails).
Item kinds: 0 `%d`, 1 `%u`, 2 `0x%08X`, 3 16.16 fixed, 4 TRUE/FALSE (zero-ness), 5 string.

| Op | Stub | Contract (push order) | Port |
|---|---|---|---|
| 0x60 | `0x1400d4f40` → `FUN_1400ac960` | `&out, title, text, a, b, c, d` → 0: `*out = id`, node prepended (`a, b` the position `0x62`/`0x63` see; `c, d, text` stored). | `CfgDlgCreate` ✓ |
| 0x61 | `0x1400d4ef0` → `FUN_1400ac850` | `id` → 0 found and closed / 1 unknown | `CfgDlgClose` ✓ |
| 0x62 | `0x1400d4e70` → `FUN_1400ac7d0` | `id, x, y` → 0 moved / 1 unknown | `CfgDlgMove` ✓ |
| 0x63 | `0x1400d4e00` → `FUN_1400ac780` | `&out, id` → 0 (`out[0] = x`, `out[1] = y`) / 1 unknown | `CfgDlgGetPos` ✓ |
| 0x66 | `0x1400d4db0` → `FUN_1400acba0` | `id` → 0 ALWAYS (id 0 = every dialog): refresh the live items — kinds 0-3 re-read the cell and replace on a diff, kind 4 on a zero-ness change, kind 5 on `strcmp`. The stub's unknown-id 1 is dead code (the impl returns 0 regardless). | `CfgDlgUpdate` ✓ |
| 0x67 | `0x1400d4d30` → `FUN_1400ac700` | `&out` (four dwords)`, id` → 1 unknown / 6 queue empty (`out` untouched; nothing posts a message to these dialogs here) | `CfgDlgReceive` ✓ |
| 0x68 | `0x1400d4cb0` → `FUN_1400b07b0` | `&out, id, label` → 0 (`*out` = the button's index, count-before-append) / `0xFFFFFFFF` unknown id (the impl's `0x80000000` through the stub's default arm; its `0x80000007 → 1` branch is dead code) | `CfgDlgAddButton` ✓ |
| 0x6A | `0x1400d4c20` → `FUN_1400ac5c0` | `&out, id, str` → 0 (`*out` = the line's index; at most three lines) / 1 unknown / 5 no room | `CfgDlgAddText` ✓ |
| 0x6C | `0x1400d4b00` → `FUN_1400b0980` | `&out, id, buttonIndex, label, kind, value` → 0 (`*out` = the item's index within the button) / 1 unknown id / 2 unknown button / 4 unknown kind. A kind-5 `value` is a POINTER to the string, resolved before the dialog is looked at (the stub's order). | `CfgDlgAddItem` ✓ |
| 0x6D | `0x1400d49f0` → `FUN_1400b0980` | as `0x6C` plus `extra` (stored unused), and `value` is ALWAYS a pointer to the cell: the item starts from the cell's content and `0x66` re-reads it. | `CfgDlgAddLiveItem` ✓ |
| 0x6F | `0x1400d4920` → `FUN_1400ac430` | `&outVal, &outKind, id, buttonIndex, itemIndex` → 0 (`*outVal` = the value, kind 5 a plain `strcpy` of the string; `*outKind` = the kind) / 1 unknown id / 2 unknown button / 3 unknown item | `CfgDlgGetItem` ✓ |

Lists keep insertion order (index = order added); buttons live on the dialog, items on
their button. `0x61` frees the whole node.

### Font aliases and default faces (ops `0xC8`, `0xCF`)

| Op | Stub | Contract (push order) | Port |
|---|---|---|---|
| 0xC8 | `0x1400d3f80` → `FUN_14006b4d0` | `name, value` (no push): the alias registry — a name found gets its value replaced, a new one goes in front. The port stores the pairs (`s_ext0FontAliases`) and nothing reads them yet (the `B0 28` precedent); a hoist into the typeface registry would serve both. | `FontAlias` ✓ |
| 0xCF | `0x1400d3f60` → `FUN_1400be370` | (no operands, no push): register the default faces — the port takes `FontNames_Register(o, MSG_FONT_GOTHIC, -1)` + `MSG_FONT_MINCHO` (the wide names; the original takes the ASCII ones off a Japanese system). The original also switches locale, drops the `0xC2`/`0xC3` font files and rebuilds its screen text object — dropped here (host-side concerns; documented divergence). | `FontRegisterDefaults` ✓ |

### Verification

- `gcc -fsyntax-only` on `src/vm/ops_ext0.c` (c99, `-Wall -Wextra -pedantic`): clean.
- `/tmp/ext0_smoke.c` → "EXT0 SMOKE ALL PASS (96 checks)": the full 17-op surface through
  the real `ops_ext0.c` (scroll ranges/gates/quirks/errors incl. the mode-2/3 vRange check
  and the page-swallow wrap, 1B's every error in order + crop-to-intersection + blit-code
  mapping, the dialog lifecycle incl. the id collision and the live refresh of every kind,
  the alias replace/prepend, the default-face registrations).
- `tests/extsnd.c`: `ThrowsB0` + four new groups (childscroll, childblitrect, cfgdialogs,
  fontalias) at profile 1.685, plus birth checks (`0x12`/`0x1B`/`0x60`/`0x6F` in
  `GEN_1_678`, not in `GEN_1_669`); syntax-gated clean.

## 14. The dead watch windows (ops `0xB0`, `0xB1`, `0xB4`, `0xB8`) — 1.668-1.669 only

Decoded from koiniha_1668.exe, the only staged binary that has them: a script-driven debug
watch built from a modeless dialog (template 0xA2).  Born with 1.668, the slots are empty
again in amachoco3 1.678, so the span is `GEN_1_668..GEN_1_669` — the survey's "B0: 1.669.1"
dates are script usage; the 1.668.4 tables already carry the ops.  The host has no dialogs:
like the message windows and the configuration dialogs, a watch is a registry node and
nothing ever shows; the stack contracts, the ids (`++counter | 0xF8000001`) and the status
codes are real.

| Op | Stub → impl | Contract (push order) | Port |
|---|---|---|---|
| 0xB0 | `0x48C060` → `FUN_0046C880` | `&outId, f, e, d, c, b, a → ok`: make the watch; `*outId = ++ctr \| 0xF8000001`; 0 made / -1 the vendor's window failure (unreachable headless) | `WatchCreate` ✓ |
| 0xB1 | `0x48C0F0` → `FUN_0046CC00` | `id → status`: close it; 0 destroyed / 1 no such watch (the impl ignores DestroyWindow's own result — the stub's -1 arm is dead code) | `WatchClose` ✓ |
| 0xB4 | `0x48C140` → `FUN_0046CC20` | `&outIndex, id, str → status`: append a listbox item (control 0x445, message 0x133E); `*out` = the count before; 0 / 1 no such watch / -1 unreachable | `WatchAddItem` ✓ |
| 0xB8 | `0x48C1B0` → `FUN_0046D0D0` → `FUN_0046CEB0` | `discarded (resolved — vendor quirk), id, itemIndex, str, kind, value → status`: append the formatted entry (kinds as the config dialogs: 0 `%d`, 1 `%u`, 2 `0x%08X`, 3 `%f` scaled by `DAT_00521440`, 4 a char, 5 a string — the value itself resolved); 0 / 1 no watch / 2 item past the count / 3 kind over 5 | `WatchAddEntry` ✓ |

The span rests on the same six-exe Ext0/Ext1 subtable census that disproved the "C0 B0-B3"
phantom (Ext1_Ops.md §5.1): jeweha 1.665 and arcana 1.667 empty, koiniha 1.668.4 filled,
amachoco3 1.678 empty.  Tests: `TestWatchWindows` in `tests/extsnd.c` — birth checks, the
full contract surface at profile 1.669, and the NULL handlers back at 1.685.
