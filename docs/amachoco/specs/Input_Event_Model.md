# Vendor Input → Event Model (amachoco.exe) — RE reference

Reverse-engineered from `amachoco.exe` (あまいろショコラータ, Ethornell BGI) via Ghidra decompilation + disassembly.
Every claim cites the decompiled function / VA. Event emitters, gates, and
queue contracts (§10) are read directly from the decompiled handlers
(`FUN_00451d40` and its call sites). No runtime capture is used.

Companion specs: `docs/amachoco/specs/Sys0_Grp0.md` (Sys0 manager channel, Grp0.0xBF/0xBC), `docs/amachoco/specs/Grp1.md` (Grp1 manager opcodes).

---

## 1. Architecture in one paragraph

The vendor input pipeline is **poll-based, not event-pushed**. WndProc (`FUN_004a56a0`) only feeds
per-key latches (key down/up, wheel pulses) and an OS message queue (`FUN_004a1ec0`,
records `{3, key, 0}`) — **there is no WM_MOUSEMOVE case at all** (verified: full case map, §9);
the cursor is polled via `GetCursorPos` when needed (`FUN_004994d0`). Each engine frame the main
loop (`FUN_00497540`) samples key bits (`FUN_00478fa0`), then pumps a global registry of UI
*managers* (`DAT_0053ed00`, nodes `{id, obj, next}`) in one of two modes selected by the global
`DAT_0053ed04` (`FUN_004772f0`): mode 0 = `FUN_004773f0` (per object whose **active arg**
`obj+0x10 ≠ 0`: run frame pulse `vt+0x04` = `FUN_00450090` — the nav controller
`FUN_00450160`); mode 1 = `FUN_00477430` (per active object: `FUN_0044f270` = dispatch all
posted command records via `vt+0x08` = `FUN_00451dc0`, then render tick). The main loop also
runs the mode-0 pump again after the frame when mode==1, so mode 1 does dispatch **and** nav.
The nav controller hit-tests the polled cursor against registered items, converts raw key bits
into abstract actions through script-configurable mapping tables, and **enqueues script-visible
events `0x10000001..0x10000007`** (`FUN_00451d40`, nodes `{code,a,b,next}` at the `+0xA0`
head-link). The BGI script drains that queue with `Grp0.0xBF` and reads status with `Grp0.0xBC`.
In the opposite direction the script commands the manager by posting dword records
(Sys0.0xAC → `FUN_0044f290`, list at `obj+0x18/+0x20`), activates it (Sys0.0xA8 → `FUN_0041fe10`
sets `obj+0x10`), and reads the flag back (Sys0.0xA9 → `FUN_0044f260`). Manager creation and
bulk item registration are synchronous Grp1 calls (0xB8/0xB9).

```
Win32 WndProc (latches only)                     script (opcode client)
  WM_KEYDOWN/UP → key block 0x0053ed60             │ Sys0.0xA8 set active, 0xA9 read,
  wheel/XBtn → pulse keys 0xE/0xF/5/6/0x8E/0x8F    │ 0xAC post {d0=code, args...}
  click → key 1/2/4 + window latches               ▼
        │                                    manager registry DAT_0053ed00 {id,obj,next}
        ▼                                            │ FUN_004773f0 / FUN_00477430 (mode DAT_0053ed04)
  per-frame poll: FUN_00478bd0 latches,              ▼
  FUN_00478fa0 bits, FUN_004994d0 cursor   DCIPIconEx vt+0x04 FUN_00450090 (nav)
  FUN_00478780 region gate                            │ FUN_00450160 nav controller
                                                      ▼
                                    event queue (this+0xA0 head, FUN_00451d40
                                    nodes {code,a,b,next})
                                                      │ Grp0.0xBF (FUN_0048a3c0) drain+dequeue
                                                      ▼
                                            script dispatch
```

---

## 2. Object infrastructure

| Piece | VA / offset | Evidence |
|---|---|---|
| DCIPIconEx ctor, size 0xD8, extends CProcDspMsg (ctor `FUN_0044f460`) | `FUN_004523a0` | decompile: writes vtable `0x0050dc94`, sets `+0x24 = 1` (type tag read by `FUN_0044ff80`) |
| vtable | `0x0050dc94` | raw bytes `0x50dc94..0x50dce8` (verified slot-by-slot) |
| Registry head-insert `{obj, id, next}` | `FUN_00477300`/`0x00477310` | disasm: head insert, count `DAT_0053ecf8`++ |
| Registry lookup by id | `FUN_00477340` | disasm `0x00477340`: walk `+8` links, match `[node]`, return `[node+4]` |
| Registry destroy-all | `FUN_004773c0` | walk, per node unlink `FUN_00477370` + dtor `CALL [EAX]` arg 1 + free |
| **Pump mode flag** | `DAT_0053ed04` | `FUN_004772f0` = `return DAT_0053ed04`; written only at `0x004772d5` (inside `FUN_004772b0`, an obj-field setter) |
| Pump A (mode 0) → vt+0x04 | `FUN_004773f0` | disasm `0x004773f0..0x00477426`: per node `FUN_0044f260(obj)` (= read `obj+0x10`) ≠ 0 → `CALL [EAX+4]` |
| Pump B (mode 1) → dispatch | `FUN_00477430` | disasm `0x00477430..0x00477459`: per node `FUN_0044f260` ≠ 0 → `FUN_0044f270` |
| `FUN_0044f270(obj)` | `0x0044f270` | disasm: `FUN_0044f320(obj)`; if (`obj+0x10`≠0) `FUN_0044f3b0(obj)` |
| **Posted-record dispatcher** | `FUN_0044f320` | disasm `0x0044f337..0x0044f380`: loop { `FUN_0044f400(obj,&buf)` → count; count>0: `buf[0]≠0` → `CALL [vtable+8]` = vt+0x08(obj, count, buf); else if count==2 → `FUN_0041fe10(obj, buf[1])` (set +0x10 arg) } |
| Record pop (frees node) | `FUN_0044f400` | node `{count, args*, next}` at `obj+0x20`; memcpy count*4 to buf; free node+args |
| Record append | `FUN_0044f290` | count range 1..0x100; node `{count, malloc(count*4) copy, next}` appended to `obj+0x18`-rooted tail walk |
| Active-arg get/set | `FUN_0044f260` / `FUN_0041fe10` | `MOV EAX,[ECX+0x10]; RET` / `this+0x10 = arg` |
| Main loop calls | `FUN_00497540` | decompile: `FUN_004772f0()` 0→`FUN_004773f0()` else `FUN_00477430()`; after frame: `if (FUN_004772f0()==1) FUN_004773f0()`; also `FUN_00478fa0(1)` and present `FUN_0046bc10` per frame |
| Dtor chain | `FUN_00452440`→`FUN_00452470`→`FUN_00453fd0`(free arrays)+`FUN_0044f620`(base) | `FUN_00451bc0` frees sprites/arrays; dtor drains queue `FUN_00451d90` loop + posted records `FUN_0044f1f0` |

`FUN_004773f0` only runs vt+0x04 for objects with `+0x10 ≠ 0` — the **Sys0.0xA8-set arg is the
per-manager active gate for both pumps** (0 = fully idle: no nav, no dispatch).

---

## 3. DCIPIconEx field map (this+…)

| Off | Meaning | Evidence |
|---|---|---|
| +0x00 | vtable | ctor |
| +0x08 | joystick ctx (`FUN_00479320`) | `FUN_00451a10` |
| +0x0A / +0x0B | render objects (vt+0x1C = surface handle) | `FUN_00450090`; +0x2C owned (dtor `FUN_0044f620` calls `FUN_0041fc10(this+0x28, this+0x2C)` + dtor(1)) |
| +0x0C | controller active flag | `FUN_00450090` |
| +0x10 / +0x11 | mode bytes; `+0x10==0` masks key bits with 0x2C3 | `FUN_00450090` |
| +0x12 | previous-frame key bits (newly-held = `~prev & live`) | `FUN_00450160` |
| +0x13 | action-map table selector (0..3) | `FUN_00450160` |
| +0x14 | emit-0x10000007 flag (with 0x10000006) | `FUN_00453e60` callers |
| +0x17 | flat item table base, 0x14 stride {+0 sprite-handle, +4 group, +8 id, +0xC cell ptr, +0x10 ext sprite obj} | `FUN_00451160`, `FUN_00452270`, builder `FUN_004524d0` |
| +0x18/+0x19 | cursor-local x/y of tracked item | `FUN_00450160` step 5 |
| +0x1D | selected item idx (−1 none) | `FUN_00450160` |
| +0x1E/+0x1F | anchor cursor pos (hover-visual) | `FUN_00450160` step 6 |
| +0x20 | last plain-hit idx | disasm `0x004501c3` (`[ESI+0x80]`) |
| +0x21 | last tracked item idx | `FUN_00450160` step 5 |
| +0x22 | hover/enable flag (from key bits) | `FUN_00450090` |
| +0x23 | live key bits this frame | `FUN_00450090` |
| +0x24 | pending/deferred item idx (decide on locked item) | `FUN_00450160` case 1 |
| +0x28 | primary render context | all `FUN_0043xxxx` layer calls |
| +0x2A / +0x29 | animation group array / count (0x40 stride) | `FUN_004531b0` |
| +0x30 | "built" flag (1 after create; cleared by cmd 0x10000000 ack) | `FUN_00451dc0`, `FUN_004524d0` tail |
| +0x33 / +0x34 | per-group cell arrays / group count (0x38 array, cells 0x34 stride) | `FUN_004531b0`, `FUN_004515d0` |
| +0x3C | selected group idx | `FUN_004515d0` tail; read at nav top (`0x00450188`) |
| +0x40 | anchor flag (hotkey scan gate) | `FUN_00451a10` |
| +0x44/+0x48/+0x4C/+0x50 | layout-record config copies [3..7] (+0x4C masked &7) | `FUN_004524d0` |
| +0x54 | per-group column mapping array (`(items+cols-1)/cols` at 8-byte stride) | `FUN_004524d0` |
| +0x58 / +0x5C | flat item count / table (0x14 stride) | `FUN_00451a10`, `FUN_00452270`, builder |
| +0x60/+0x64 | cursor-local x/y of mode-(1,0) hit | `FUN_00451300`, disasm `0x00450266` |
| +0x74 | current focus item idx (visual focus) | `FUN_00453880`; read `0x0045020e` |
| +0x78/+0x7C | cursor anchor / 0x7fffffff | `FUN_004524d0` tail (`FUN_004994d0`) |
| +0x80 | last plain-hit idx (hover change detect) | disasm `0x004501c3` |
| +0x84 | last tracked idx (mode (1,1)) | disasm `0x00450254` |
| +0x88 | hit-testing enable = **(layoutRecord[8] == 0)** (inverted); script-settable via cmd 0x10000003 | `FUN_00451160`, `FUN_00451dc0`, `FUN_004524d0` |
| +0x8C | joystick ctx for `FUN_00479320` | `FUN_00451a10` |
| +0x94/+0xA0 | **event queue**: +0x94 fake-node base, its +0xC (= +0xA0) is the head link; nodes 0x10 B `{code,a,b,next@+0xC}` | `FUN_00451d40` (enqueue walk), `FUN_00451d90` (dequeue: free head, advance +0xA0) |
| +0xA4 / +0xA8 | group count / group array (0x40 stride: +0 itemCount, +2 item-ptr-array, +8 cur-item, +0xC cells, +0x3C flags) | `FUN_00453680`, `FUN_00454070`, builder |
| +0xCC / +0xD0 / +0xD4 | per-group cell arrays / z-sorted idx array / idx count | `FUN_004531b0`, `FUN_00454420`, builder (insertion-sorted by z) |

---

## 4. vtable map (0x0050dc94 — verified raw)

| Slot | VA | Semantics |
|---|---|---|
| +0x00 | `FUN_00452440` | dtor → `FUN_00452470` → `FUN_00453fd0` (free group arrays) + `FUN_0044f620` (base: free sprites `FUN_00478750`/`FUN_0041fc10`/dtor(1) per flat entry, drain queue + posted records) |
| **+0x04** | `FUN_00450090` | **frame pulse** (§6) |
| **+0x08** | `FUN_00451dc0` | **posted-command dispatch** (§8) |
| +0x0C | `FUN_004531b0` | per-item animation tick (frame timers `FUN_004a4fc0`, counters cell +0x14/+0x18/+0x1C/+0x20/+0x24/+0x28/+0x2C, flags item+0xC0 bits 1/8, sprite ops via +0x28) |
| +0x10 | `FUN_00453680` | **decide emitter**: gate `~(itemCell0xc0>>2)&1` (bit2 = disabled → no event, return 0); else `FUN_00451d40(this,0x10000002, packed, flag)` |
| +0x14 | `FUN_0041ff40` | stub returning 0 |
| +0x18 | `FUN_004536f0` | cancel: emit 0x10000007 a=−1, b=(y<<16\|x&0xFFFF) |
| +0x1C | `FUN_00453880` | focus setter: `(this+0x74 == idx && flag==0) → 0`; else swap visual focus (layers 2/3, +0x100 show-offset, grp flags +0x3C bit1), set +0x74, return 1 |
| +0x20 | `FUN_00453750` | item art/state readout (node+0x20 art cell, 0xC0 flags bits 1/8, sub-rects node+0x24/+0x28/+0x2C, + cell+0x14 offset) |
| +0x24 | `FUN_00453ba0` | select item (group,id): validate vs +0x34/+0x38 arrays, deselect visuals, set cur-item fields |
| +0x28 | `FUN_00453df0` | can-navigate: group valid, id valid, `(cell8[id*0xc4]+0x34==0 ‖ id≠grp cur)` |
| +0x2C | `FUN_00453f20` | group/id-keyed select+emit: gate `FUN_00451b60`; optional 0x10000007(coords) then 0x10000006(a=group<<16\|id, b=flag) |
| **+0x30** | `FUN_00453e60` | **0x10000006 emitter**: gate `FUN_00451af0` (status writer +0x68/+0x6C/+0x70); param_2≠0 → first 0x10000007(a=packed, b=(localY<<16\|localX&0xFFFF)); then 0x10000006(a, b=param_2) |
| +0x34 | `FUN_00453fd0` | free group arrays (+0xA8/+0xCC/+0xD0) + `FUN_00451bc0` (full teardown incl. queue drain) |
| +0x38 | `FUN_00454070` | item sub-config (param_3<4): writes `grp[2]+0x20+(id*0x31+param_3)*4`, redraw via vt+0x20 + `FUN_00430f20`; param_3≥4 → `FUN_00451f50` |
| +0x3C | `FUN_004541c0` | **item place** (group,id,x,y,prio): cell +8/+0xC/+0x30, group 0x3C-stride copies, reposition render node |
| +0x40 | `FUN_00454390`→`FUN_00453070` | **item enable/disable**: flat-table walk, `FUN_0041fd70(ext,flag)` visibility, cell+4=flag; range errors return sentinels 0x80000001/0x80000002 |
| +0x44 | `FUN_004543a0` | item animation timing (sub +0x18/+0x1C, reset cell counters) |
| +0x48 | `FUN_00454420` | z-sorted idx iterator: `this+0xD0[idx]` if `< this+0xD4` else −1 |
| +0x4C | `FUN_00454450` | **can-decide lock gate**: 0 if group flags byte (+0x3C of group cell) & 2, or item sub-cell 0xC0 byte & 0x20; else 1 |
| +0x50 | `0x0051b910` | **points into a non-code data region** (zeros + pointers `0x52b9a0`/`0x51b8f4`); disassembles to 0 instructions; no callers found — presumed unused |
| +0x54 | `FUN_00454510` | dtor dispatch → `FUN_00454540`: vtable = `DCInnerDspObjMngr`, base dtor `FUN_00435730` |
| +0x58/+0x5C | `FUN_00427d70` | (base-class slots) |

Class chain: DCIPIconEx → DCInnerDspObjMngr (`FUN_00454540`) → DCIPIcon (`FUN_0044f620`) → CProcDspMsg/DCIndProc (`FUN_0044f1f0`).

---

## 5. Key/mouse state layer

### 5.1 Per-key block (base `DAT_0053ed60`, stride 0x18 = 6 dwords, index = VK)

| + | Addr base | Meaning |
|---|---|---|
| +0x00 | 0x0053ed60 | down-latch |
| +0x04 | 0x0053ed64 | edge-seen (fresh-press edge consumed) |
| +0x08 | 0x0053ed68 | held counter (**cleared on read** by `FUN_00478bd0`) |
| +0x0C | 0x0053ed6c | **transition counter** (monotonic; `FUN_00478d00` = plain read; **Sys0.0x12** `FUN_00492c10` sums it over a 0-terminated key array — diff between polls = new presses) |
| +0x10 | 0x0053ed70 | repeat deadline (fresh press sets `now+500`; `FUN_00478cd0` = down && `now ≥ deadline`) |
| +0x14 | 0x0053ed74 | auto-release/pulse flag (`FUN_00478ae0` reads; WM_KEYDOWN: if set → release-clear instead of latch) |

Writers (all WndProc-driven):
- **`FUN_00478b00(key)` fresh press**: mouse keys (1/2/4/5/6) clear edge-seen and always bump counters; other keys skip the bump when already down. Bumps +0x08, +0x0C, sets deadline, sets down-latch; returns wasDown==0.
- **`FUN_00478bb0(key)`**: transition counter++ ONLY (mouse-down routed through a hit window).
- **`FUN_00478b80(key)`**: release-clear (down=0, edge=0) — WM_KEYUP and pulse keys.
- Composite keys 0xC1–0xC4: `FUN_00478bd0` recurses over VK-union lists `DAT_005265c0/00526560/0052631c/005262c4`.

### 5.2 Samplers

- **`FUN_00478bd0(key)`** = the sampler (also Sys0.0x12's per-key reader): `FUN_004a3a30` range-assert (0..0xFF, else fatal); `FUN_004784c0` = GetAsyncKeyState with button-swap (key 1↔2 via `FUN_00499c30`/`FUN_004999b0`), key 7 = gamepad-any `FUN_00475950`, console gate `FUN_004a6a30`/`FUN_004784b0`; if down but now up → `FUN_00478b80` release; returns `held(+0x08) | 0x80000000` on fresh edge (then clears +0x08).
- **`FUN_00478fa0(bits, objA, objB, mask)`** = the bit set the nav switch consumes: keyboard half gated by `FUN_00478760` (`DAT_00526558` master && `key ≥ *DAT_0053ed3c` floor) → `FUN_00478d10` (walks ~18 VK-lists `DAT_005262a4..005265c0`, first-held-wins bit pattern, local bit table `{0x40,0x80,0x100,…,0x40000000}`) + `FUN_00478ed0` (any-key → bit 0x80000000; walks `DAT_005262d0` list, gated by `DAT_00526558`/`DAT_0053e844`/`DAT_0052655c`; **Sys0.0x17 script wrapper `FUN_00492cc0`**, decompile-verified 2026-09-25: entry gate `FUN_004a6a30` = window-active `DAT_0053e7f4`; unprimed scan = raw `FUN_004784c0` 0x8000 bit, primed mode (`DAT_0053ed54`, set by Sys0.0x16) samples via `FUN_00478bd0` instead (consumes edges/held); the prime clears whenever the scan finds nothing held, regardless of the other gates); mouse half gated by `FUN_00478780` (below): VK1→bit1, VK2→bit2, VK4→bit4, VK5→0x10, VK6→0x20. Also called standalone in the main loop each frame (`FUN_00478fa0(1)`).
- **`FUN_00478780`** = cursor-over-input-region gate: master `DAT_00526558`; poll cursor (`FUN_004994d0`); in-window via `FUN_0046b050`/`FUN_0046b070` (client dims); walk rect list `DAT_0053ed20` (nodes `{layer, x1, y1, x2, y2, obj, next}` at +0/+4/+8/+0xC/+0x10/+0x14/+0x18): rect contains cursor (+ optional per-rect obj callback `vt+0x100(localx,localy,1)` veto / `vt+8` active-sync + `vt+0x24(rect)`) → 1.
- **`FUN_00479320(padBits, vk)`** = joystick bit map: VK arrows → bits 0xC-0xF, letters 0x30-0x39 → 0x19.., numpad 0x60-0x69 mirrors, wheel 0xE/0xF, Xbuttons, composite 0xC1/0xC2, key 9 → bit 0x1E. Pure switch.
- **`FUN_004994d0(out)`** = cursor poll: `DAT_0053e76c==0` (WM_DESTROY) → zero; else `FUN_00475ce0` override (first provider of the `DAT_0053e02c` registry, +8/+0xC = x/y — set by the cursor subsystem, §13), or `GetCursorPos` → `ScreenToClient(hWnd_0053ec84)` → `FUN_00468820(out,x,y,1)` logical transform (§13).
- **`FUN_00499bc0()`** = OS cursor visible (`GetCursorInfo` flags==1, gated `DAT_0052660c`/`DAT_005858e4`) — suppresses hover when hidden.
- **`FUN_00479690(handle)`** = layer validity: `DAT_0053ed50` set → `handle ≥ [obj+4]`.
- **`FUN_0044f710()`** = window-active gate: `DAT_0052f134==0 → 1`, else `DAT_0053e7f4` (WM_ACTIVATE/ACTIVATEAPP).

---

## 6. Frame pulse `FUN_00450090` (vt+0x04) and nav controller `FUN_00450160`

```
FUN_00450090:                                  # per-frame, only when obj+0x10 != 0 (pump gate)
  if (this+0x0C == 0) return;                  # controller inactive
  if (this+0x22 == 0) this+0x23 = 0;
  else this+0x23 = FUN_00478fa0(bits, this+0xA, this+0xB,   # §5.2
                                this+0x10 ? 0 : 0x2C3 mask);
  FUN_00450160(this);                          # nav controller
  this+0x0C = (ret == 0);
  FUN_0044f3b0(this);                          # if +0x14: FUN_0044f3d0 render-tick gate
```

`FUN_00450160` steps (decompile + disasm `0x00450160..0x00450277`):

1. `vt+0x0C()` animation tick (disasm `0x00450185`).
2. Read selected group `this+0x3C` → its cell in the 0x34-stride array.
3. **Hover change** (disasm `0x004501c3`): `FUN_00451160(this,0,0,0)` plain hit ≠ `this+0x80` → store; ≠ −1 → **emit 0x10000001** a=`group` (flat+4, unshifted), b=`id` (flat+8); hover-off → a=b=−1. (Decompile-verified 2026-09-24; this step's earlier "a=(group<<16)|id" was a misreading — packing happens in the caller only for the 0x10000004/5 sites.)
4. **Focus change → decide notification** (disasm `0x004501f9..0x00450244`, operand-proven):
   `FUN_00451300(this)` (mode-(1,0) hit, stores +0x60/+0x64) → `vt+0x1C(hitIdx, 0)`; if returned ≠ 0
   (focus moved — `FUN_00453880` already updated `this+0x74`): read `[ESI+0x74]`; if ≠ −1:
   `EDX=(group<<16)|id` from the flat table, `ECX=(flat[idx].sub->+0x14 != -1)`; else `EDX=-1, ECX=0`;
   → `vt+0x10(EDX, ECX)` = **emit 0x10000002 for the NEWLY focused item** (or −1), gated by the
   item-enable bit inside vt+0x10. **Hovering onto an item is itself a decide notification.**
5. **Tracked-item change** (disasm `0x00450244..0x0045026d`): `FUN_00451160(…,1,1)` ≠ `this+0x84` → store idx + cursor-local (+0x60/+0x64 copied to +0x18/+0x19 fields).
6. **Hover visuals**: `this+0x22≠0 && this+0x1D≠−1 && item-state≠0 && cursor moved` → `FUN_004515d0(group)` + `vt+0x24(group,id)`; ret → **emit 0x10000004**.
7. **Action switch** over 25 config bits (1,2,4,0x10,…,0x40000000), newly-held `~this+0x12 & this+0x23`, mapped by table `this+0x13` ∈ {`DAT_0052f140`,`DAT_0052f1a0`,`DAT_0052f200`,`DAT_0052f260`} (= Grp1.0xBF SetConfigBlock slots 4–7, verified: `FUN_0048fd80` → `FUN_0044f6c0(slot,arr)` copies 0x18 dwords to `DAT_0052f140+(slot-4)*0x18` for slot∈4..7):
   - **action 1 (decide)**: `this+0x21==−1` → `vt+0x18` cancel; else `vt+0x28(group,id)` can-navigate → `vt+0x4C(idx)` **lock gate** → (pass ‖ `this+0x24≠−1`): `vt+0x30(idx,1)` = **0x10000006(b=1)** (+0x10000007 if +0x14); `this+0x14≠0` → `vt+0x24` visual select; `vt+0x14()==0` → `FUN_004515d0(group)`; clear +0x24. Locked → defer `this+0x24=idx`.
   - **action 2/4 (cancel)**: `vt+0x30(-1, 0 or 1)`.
   - **action 3**: `vt+0x28` → `vt+0x2C(group,id,flag)`.
   - **actions 5/6/9–0x12**: `vt+0x24` in-group move → **0x10000004** / **0x10000005** (edge-reject, `LAB_00450b25/0x00450b90`).
   - **actions 7/8**: `FUN_004515d0` up/down → **0x10000003**(idx, −1/+1).
   - **actions 0xD/0xE**: neighbor move → 0x10000004/5.
   - **default**: `FUN_00451a10` **hotkey scan** — per flat item: hotkey = `sub(+0xC)→+0x38 & 0x7FFFFFFF` (sign bit → also require `FUN_00478cd0` repeat-passed); held (`FUN_00478bd0`) or joystick (`FUN_00479320(this+0x8C,key)`) → `vt+0x30(idx,0)` = 0x10000006(b=0).

### Hit-test `FUN_00451160(this, outXY, modeA, modeB)`

Requires `this+0x88 ≠ 0` (hit-test enable). Coordinates: render obj `this+0x28` vt+0x1C →
`FUN_00479690` validity → `FUN_0044f710` window-active → `FUN_004994d0` cursor (+
`FUN_00499bc0` visibility). Walks items via `vt+0x48(i)` (z-order); item valid if flat-table +0
≠ 0, `FUN_0041fdb0(table+0x10) ≠ 0` (ext sprite), rect via item vt+0x24 contains cursor.
`modeA=1` additionally gates `vt+0x28(group,id)` + item vt+0x1C + `FUN_00478780` (region gate) +
item vt+0x100(localx,localy,1). Writes local x/y out. Returns idx or −1.

---

## 7. Creation: Grp1 opcodes and the bulk builder

| Opcode | Handler | Contract |
|---|---|---|
| **Grp1.0xB8** | `FUN_0048fcc0` | pop id → `FUN_004774b0(id, 1)`: alloc 0xD8 (`FUN_004c8e3d`) + ctor `FUN_004523a0` + registry insert `FUN_00477300`; type 0 would create the 0xA4 base `FUN_0044f460`. Push registered-id (0 on fail). |
| **Grp1.0xB9** | `FUN_0048fcf0` → `FUN_00477a50(id, scriptArray, thread)` | registry lookup `FUN_00477490`, type check `FUN_0044ff80` (reads +0x24, must be 1), record build `FUN_00477890`, then **`FUN_004524d0(mgr, record)`** = full rebuild. Push 0 ok / 1 no-mgr / 2 group-range / 3 item-range / 4 type. |
| **Grp1.0xBA** | `FUN_0048fd30` → `FUN_00477bc0(id, group, item, on)` | → `FUN_00453070` item enable/disable. Push 0 ok / 1 no-mgr / 2,3 range / 4 type. |
| **Grp1.0xBF** | `FUN_0048fd80` → `FUN_0044f6c0(slot, arr)` | slots 4–7: copy 0x18 dwords into `DAT_0052f140+(slot-4)*0x18` (the four action-map tables). Push 0; out-of-range slot → FatalError. |

`FUN_00477890` builds a 0x28-byte layout record from a **script array** (element reader
`FUN_00498c70`): `[0] groupCount (1..0x100)`, `[1] groupSpecArray`, `[2] initialGroup`,
`[3..7] config`, `[8] hitTestDisable`. Group specs (0x40): `[0] itemCount (≤0xFF)`, `[1] itemSpecArray`,
`[2] initialItem`, rest copied. Item specs: 0xC4 bytes each.

`FUN_004524d0(mgr, record)` = **teardown (`vt+0x34` → `FUN_00451bc0`) then build**:
1. Renders reset (`FUN_00430a90/00430ab0/00430800/004303f0/004303e0/004318d0` on +0x28).
2. Group count check; per-group column array at +0x54 (`(items+cols-1)/cols`).
3. Copies layout: +0xA4 count, +0xA8 group array (0x40), +0x34/+0x38 0x34-stride cells, +0x3C selected (validated), +0x40..+0x50 config, **+0x88 = (record[8]==0)**, +0x58/+0x5C flat table alloc.
4. Per group: 0x3C-stride sub-array; per item: 0x34-stride cell alloc + memcpy 0x31 dwords from the item spec; **sprite by name** `FUN_00408c90(DAT_0052f120, spec[8])` (or `spec[10]` if the initial-selected art applies); lookup fail → cell zeroed/invalid (idx fields −1); art flags `spec[0x30]` bits: bit6 → cell+4 enable, bit4/bit1 → coordinate source; render object `FUN_00430d60` + 0x144-byte ext sprite `FUN_0042fac0`; `spec[0xC]==-2` → `FUN_00420e90` else named overlay `FUN_00420d20`; flat entry `{spriteHandle, group, item, cellPtr, ext}`; z-sorted +0xD0 idx list (nodes `{z, idx, next}` insertion by z).
5. **Initial nav pass**: `FUN_00451300` → `vt+0x1C(idx, 1)` → ≠0 → `vt+0x10(packed, subflag)` — **creation can synchronously emit 0x10000002 for the initial focus item**; init +0x80 (plain hit), +0x84=−1, +0x30=1, cursor anchors +0x78/+0x7C, `FUN_004515d0(this, +0x3C)`.
6. `FUN_00451bc0` (teardown helper) also implements **radio-group exclusivity**: `FUN_004518a0(group)` deselects (vt+0x24(other,−1)) every other group sharing the same "+0x18 link id".

---

## 8. Script command side (posted records → `vt+0x08` `FUN_00451dc0`)

Posting: **Sys0.0xAC** `FUN_00494d70` (resolve src ptr + pop key,id → `FUN_0044f290(mgr, key, src)` —
appends `{key, copy of key dwords}`; push found). Activation: **Sys0.0xA8** `FUN_00494ce0`
(pop arg + id → `FUN_0041fe10`: `obj+0x10 = arg`; push found). Read-back: **Sys0.0xA9**
`FUN_00494d20` (resolve dest + pop id → `FUN_0044f260`: `*dest = obj+0x10`; push found).
Dispatch (pump B → `FUN_0044f270` → `FUN_0044f320`): record dwords `{d0, d1…}`;
`d0≠0` → `vt+0x08(obj, count, record)`; `d0==0 && count==2` → set `obj+0x10 = d1`.

`FUN_00451dc0(this, argc, msg)` switch on `msg[0]` (argc includes the code word):

| Code | argc | Handler | Effect |
|---|---|---|---|
| 0x10000000 | 3 | `vt+0x2C(group16, id16, arg2)` then `vt+0x14()` | select+emit (0x10000006[+7]); ret≠0 → `this+0x30=0` |
| 0x10000001 | 2 | `FUN_004515d0(group)` | select group (visual) |
| 0x10000002 | 3 | `vt+0x24(id, arg2)` | select item in current group |
| 0x10000003 | 2 | `this+0x88 = arg1` | **set hit-test enable** |
| 0x10000004 | 5 | `vt+0x38(a,b,c,d)` | item sub-config |
| 0x10000005 | 4 | `FUN_004521a0(a,b,c)` → `vt+0x3C` | item place using group-array coords |
| 0x10000006 | 5 | `vt+0x44(a,b,c,d)` | animation timing |
| 0x10000007 | 6 | `vt+0x3C(g,id,x,y,prio)` | item place/config |
| 0x10000008 | 4 | `vt+0x40(g,id,on)` | item enable/disable |

(`FUN_00451f50` sub-config ≥4 detail: cases 0/1/2 write the group 0x3C-array cells +0xC/+0x14/+0x10 then redraw via vt+0x20 + `FUN_00451930` (two named sprites over the item, blend 0x40); case 4 = set item sprite by name / −1 clear / −2 `FUN_00420e90`.)

---

## 9. WndProc `FUN_004a56a0` — input case map (fully decompiled)

| Message | Handler behavior |
|---|---|
| **WM_KEYDOWN 0x100** | `FUN_00478ae0(key)` (reads pulse flag +0x14) ≠ 0 → `FUN_00478b80` release-clear; else `FUN_00478b00(key)` fresh-press bookkeeping; if fresh: `FUN_004796c0()`, **`FUN_004a1ec0(3, key, 0)`** (script OS-queue record), `FUN_0046b7a0(key)` gate → `FUN_0046b410()` (wake) |
| WM_KEYUP 0x101 | `FUN_00478b80(key)` release-clear |
| WM_SYSKEYDOWN 0x104 | VK 0x0D (config gate `DAT_0053e844`/alt-bit), 0x73 → PostClose, 0x79 (F10): fresh-press + `{3,0x79,0}` |
| WM_SYSKEYUP 0x105 | `FUN_00478b80` |
| **WM_LBUTTONDOWN 0x201** (+0x203 dbl: pre-enqueue `{0x80,0,0}`) | `FUN_00499400(0,x,y)` store click pos; `FUN_004796c0`; **`{3,1,0}`**; SetFocus; `FUN_0046dca0()` hit-window: 0 → `FUN_00478b00(1)` plain fresh-press; else `FUN_004994d0` + `FUN_0046dcd0(win,x,y)` + **`FUN_00478bb0(1)`** (transition++ only) + `DAT_0053e7f8=1` (click latch) |
| WM_LBUTTONUP 0x202 | `DAT_0053e7f8 ? DAT_0053e7f8=0 : FUN_00478b80(1)` |
| WM_RBUTTONDOWN/UP 0x204/0x205 | same shape with key 2, latch `DAT_0053e7b8`, button-swap remap (`FUN_00499c30`: 1→send as 0x202/0x201) |
| WM_MBUTTONDOWN/UP 0x207/0x208 | key 4 (`{3,4,0}`) |
| **WM_MOUSEWHEEL 0x20A** | `{3, 0xE or 0xF, 0}` by direction; if display gates fail → `FUN_00478b00(0xE/0xF)` **then `FUN_00478b80(same)`** (a pulse: press+release same tick); else `FUN_0046de30(dir)` |
| WM_XBUTTONDOWN/UP 0x20B/0x20C | keys 5/6 (`{3,5|6,0}`), press+release pulse on up |
| WM_MOUSEHWHEEL 0x20E | keys 0x8E/0x8F, double `FUN_00478b00` pulse |
| **WM_MOUSEMOVE 0x200** | **ABSENT — no case exists. Cursor is polled (`FUN_004994d0`).** |
| WM_ACTIVATE 6 | `DAT_0053e7f4 = (LOWORD(wParam)!=0)` (window-active gate for `FUN_0044f710`) |
| WM_ACTIVATEAPP 0x86 | `DAT_0053e7f4 = wParam` |
| WM_CREATE 1 / WM_DESTROY 2 | `DAT_0053e76c = 1 / 0` (cursor-poll enable; 0 → `FUN_004994d0` returns zeros) |
| WM_SETCURSOR 0x20 | `SetCursor(DAT_0053e7bc[DAT_0053e7d0])` |
| WM_DEVICECHANGE 0x240 | `FUN_00475ae0` gamepad → key 7 |
| WM_ENTER sizemove/0x112, WM_GETMINMAXINFO 0x24, WM_PAINT 0xF, WM_CLOSE 0x10, WM_SYSCOMMAND, WM_IME 0x282-window, WM_DROPFILES 0x233, WM_SIZING 0x214, WM_POWERBROADCAST 0x218 | non-input housekeeping (fullscreen toggles, paint, power) |

`FUN_004a1ec0(code, a, b)` = append to the script-visible **OS message queue** (codes seen: 2=close,
3=key/mouse-button, 0x10/0x11=device, 0x80/0x81=double-click) — distinct from both the manager
event queue and the posted-record list.

---

## 10. Event taxonomy (manager → script, drained by Grp0.0xBF)

All enqueued by `FUN_00451d40` as `{code, a, b}`:

| Code | a / b | Producers (gates) |
|---|---|---|
| 0x10000001 | **a = group (unshifted), b = item id**; −1,−1 off | nav step 3, plain-hover change only. Decompile-verified 2026-09-24: the hover block passes `flat+4` (group) and `flat+8` (id) with NO packing — unlike the 0x10000004 sites, which pack `group<<16\|id` in the caller. (§6's earlier "packed" claim was wrong.) |
| 0x10000002 | packed **newly focused** item (−1 if none) / (sub->+0x14≠−1) | nav step 4 on focus change (`vt+0x1C` ret≠0 → `vt+0x10`); **also at creation** (initial focus, `FUN_004524d0` step 5); gate: item enable `~(cell0xc0>>2)&1` (disabled → no event, return 0) |
| 0x10000003 | idx / −1 or +1 | actions 7/8 (group up/down) |
| 0x10000004 | packed / dir | in-group moves (actions 5/6/9–0x12, 0xD/0xE) + hover-visual block |
| 0x10000005 | packed / dir | move rejected at edge |
| 0x10000006 | packed (−1 cancel-ish) / flag | `vt+0x30` (decide b=1, hotkey/nav b=0), `vt+0x2C` — **never emitted for plain motion**; gate `FUN_00451af0` |
| 0x10000007 | packed (−1 cancel) / (localY<<16\|localX&0xFFFF) | with 0x10000006 when flag≠0; cancel `vt+0x18` |

Independent channel: **Sys0.0xAC** posts dword records to the manager command
list (`obj+0x18`/`obj+0x20`, §8) — a different queue from this manager event
queue; do not conflate.

## 11. Grp0 side (drain + status)

- **Grp0.0xBF** `FUN_0048a3c0` → `FUN_00477b90` lookup → `FUN_00450030` copies `{code,a,b}` to dest **and dequeues** via `FUN_00451d90`. A poll that copies without advancing starves later events (the port's historical title-click defect class).
- **Grp0.0xBC** `FUN_0048a330` → `FUN_00477b00` → `FUN_0044ff90`: writes 6 dwords `{obj+0x30, obj+0x68, obj+0x6C, obj+0x70, x, y}`; dw[3]≠0 → `FUN_004522d0(obj,&x,+0x68,+0x6C)` → dw[4]/dw[5] = item-local x/y. The +0x68/+0x6C/+0x70 fields are exactly what `FUN_00451af0`/`FUN_00451b60` maintain (group/id/flag of the 0x10000006 status).

## 12. Port divergence table (re-audited 2026-09-23 against src/os.c, src/opcodes_sys0.c, src/opcodes_grp0.c, src/opcodes_grp1.c)

Fixed rows cite their implementation. Architectural rows stay OPEN — they need the
DCIPIconEx manager/nav-controller model, not opcode patches.

**Fixed (vendor-conformant now):**

| # | Item | Status |
|---|---|---|
| F1 | Hover/click event emission | `Window_EngineFramePoll` (src/opcodes_grp1.c ~4175): hover = 0x10000001 only, a=group, b=item id (2026-09-24 fix: was a=packed/b=0), (−1,−1) on hover-off; decide click = 0x10000006(b=1) + 0x10000002 (vendor-trace-verified pair) + `Sys0_ReportManagerDecide` (the +0x68/+0x6C/+0x70 writer). No key-transition side effects on hover. |
| F2 | Grp0.0xBC 6-dword contract | `Opcode_Grp0_GetManagerStatus` → `Sys0_GetManagerStatus` (src/opcodes_sys0.c): writes {built, group, id, flag, localX, localY}, misses leave dest untouched, pushes the found flag. `built` is **per-manager** — set by `Sys0_ReportManagerBuilt(id)` (Grp1.0xBA populate stamps `win->subObjectId`, the id Grp1.0xB8 registered; 2026-10-01 fix). The old first-registered-global stamp made a later window read built=0, so its title poll loop (`dnez(built, flag)` exit test at title._bp 0x16D1) exited instantly and the outer script re-ran the whole 0xBA build every pass — the BA-flood (~4500/20s) that repainted base art over lit-swap pixels. After the fix: 13 BA in 20s, lit frame stable across a 3s hover hold (0 px drift, 7088 px revert on leave). |
| F3 | Wheel keys | os.c SDL_MOUSEWHEEL: vertical → keys 0xE/0xF, horizontal → 0x8E/0x8F, pulse semantics (counters bump, no down-latch, no edge). Old mapping (keys 5/6 stuck down + mouseButtons 0x10/0x20 set forever) removed. |
| F4 | X buttons | os.c: SDL X1/X2 → vendor keys 5/6 with mouseButtons bits 0x10/0x20, press/release like other mouse keys (previously unmodeled). |
| F5 | Key auto-repeat | os.c: SDL `key.repeat` dropped entirely (no held/transition bumps, no parked-thread wake) — vendor FUN_00478b00 skips non-fresh presses; the wake gate fires on fresh presses only. |
| F6 | Edge-seen lifecycle | os.c: keyEdgeSeen re-armed (0) on every press and release; Sys0.0x1D then reports the held\|0x80000000 fresh-edge once per press (previously it fired only once per key per process). |
| F7 | Sys0.0x12 | Port sums keyTransitions over the 0-terminated array — same contract as `FUN_00492c10` (sum of monotonic +0x0C counters). |
| F8 | Sys0.0x17 probe gates | `Opcode_Sys0_IsConfiguredKeyDown` (src/opcodes_sys0.c): consults the Sys0.0x10 probe-enable (`DAT_00526558`) and Sys0.0x14 report gate (`DAT_0052655c`), clears the Sys0.0x16 prime when the scan finds nothing held (2026-09-25, `FUN_00478ed0` decompile). Port still scans all keys instead of the `DAT_005262d0` config binds and does not consume state in primed mode — see O6. |

**OPEN (architectural — manager/nav model absent):** — re-audited 2026-10-06:
O1/O2/O3/O5 closed by the per-manager window model (§18); O4/O6/O7 remain.

| # | Item | Vendor contract |
|---|---|---|
| O4 | No script→manager command channel | Sys0.0xA8/A9/AC exist in the port for the 0xA4-message-manager stub only; the vt+0x08 dispatch table (incl. hit-test enable 0x10000003) is unmodeled. |
| O6 | No keybind-group bits in Sys0.0x1A/0x1D | FUN_00478d10 per-config-key-group bits; FUN_00478cd0 repeat deadline; composite keys 0xC1–0xC4 (VK-union lists). Port: any-held-key + mouse bits only. |
| O7 | Script OS message queue undrained | FUN_004a1ec0 records ({3,key,0} on keydown/mouse-down, {0xE/0xF} wheel, 2=close, 0x80/0x81=dblclick, 0x10/0x11=device) have no modeled drain opcode; double-click and device-change records are not produced. |

## 13. Previously open — all resolved

Everything below (vendor-side unknowns) was closed 2026-09-21/22. Port-side open
items live in §12's OPEN table.

- **Registry family RESOLVED 2026-09-22.** `DAT_0053ed20`/`DAT_0053ed3c` are not
  loose globals but the **head-pointer fields of sentinel nodes** at `0x0053ed08`
  (list A, head = sentinel+0x18 = `0x0053ed20`) and `0x0053ed24` (list B, head =
  `0x0053ed3c`) — that is why no absolute writers exist: mutation goes through
  the sentinel base. Nodes are 0x1C bytes: `{+0x00 key, +0x04..+0x13 16-byte
  payload, +0x14 obj, +0x18 next}`, **sorted ascending by key** (insert walk
  `FUN_004785e0`). APIs: `FUN_00478650(obj)` register list A (key =
  `(obj.vt+0x1C)()`), `FUN_00478630(obj)` register list A (global key), 
  `FUN_00478680(obj)` register list B (key 0, tail), removes `FUN_004786f0`
  (list A by obj), `FUN_00478700` (list B by obj), `FUN_00478710/50` (list C by
  obj at node+0x14). Register callsites = window/display-class ctors
  (`0x004415xx/0x00444fxx/0x004452xx`, transition `0x00437022/0x00437dc1`) plus
  the **script opcode pair Sys0.0x18 = `FUN_00492ce0` (register) / Sys0.0x19 =
  `FUN_00492d20` (unregister)** (slot VAs 0x004FCFC8/0x004FCFCC): both pop one
  int, build handle `(n << 16) | 0xFFFF`, register/remove from lists A+B and
  toggle `FUN_00478fa0` aggregation. `FUN_00478fa0(key)` = **key-state
  aggregator**: if `FUN_00478760` (key ≥ list-B floor, master `DAT_00526558`)
  → base bits from `FUN_00478d10` + `FUN_00478ed0` → bit 0x80000000; plus
  mouse-button probes `FUN_00478bd0(k)` for VK 1/2/4/5/6 → bits 1/2/4/0x10/0x20.
  So **`DAT_0053ed3c` = keyboard key-floor list head** (lowest registered key =
  floor; `FUN_00478760` = `key ≥ floor` gate); `0x00465965/0x0046596c` inside
  `FUN_00465810` = debug dump walker (prints "%s - $%08X( %d )").
- Cursor override **RESOLVED**: `DAT_0053e02c` = **cursor-provider registry
  head** (0x20B nodes {id, serial from `DAT_0053e740`, …, next@+0x1C}), built by
  `FUN_00475960(provider)` (dedup by provider+0x0C id, flag provider+0x10 bit2
  = skip) — called only from the engine cursor subsystem (rebuild loop
  `0x00475ab0..0x00475ac5`, provider-array installer `FUN_00475ae0` allocating
  `count×0x28`), never from an opcode. `FUN_00475ce0` reads the first
  provider's +8/+0xC as override x/y.
- `FUN_0046dca0` **RESOLVED** = input-target resolver: walks display list
  `DAT_0053c95c` ({+0x04 obj, +0x10 next}); per node `(inner.vt+0x1C)()` then
  `FUN_00478780()`; returns the first non-consumed node — **the topmost window
  object that claims the click**. `FUN_0046dcd0(obj,x,y)` = **capture
  registrar**: `FUN_00426450(obj[1],x,y)` + posts event **{0x1000, obj[0], 0}**
  (`FUN_004a1ec0`) + sets `DAT_0053c960 = obj`, `DAT_00525c2c = x`,
  `DAT_00525c30 = y`; NULL obj → clears `DAT_0053c960` (drag end).
- `FUN_00498c70`/`FUN_00498dc0` — **RESOLVED** in
  `Archive_File_Subsystem.md` §6 (universal tagged-pointer arg resolver: top 6
  bits select global/thread/heap/object/module space).
- vt+0x50 (`0x0051b910`) — **verified non-code 2026-09-22**: bytes are
  `00×12` then pointer/data words (0x00527ba0, 0x0051b8f4, 1, −1, 0x40, …) —
  unrelated data past the vtable's end, not a method slot. Presumed unused as
  a vt entry.
- `FUN_00468820` **RESOLVED 2026-09-22** = **screen↔logical coordinate mapper**
  (`out[2], x, y, dir`; dir 0 = logical→screen, 1 = screen→logical): refreshes
  view state (`FUN_00468580`), gets display mode (`FUN_00469590`) and
  {backbuffer, logical} dims (`FUN_004686c0`/`FUN_00468500`); fit-variant
  `FUN_004687d0()`: 0 = plain proportional (`screen·x/logical` and inverse);
  1 = **aspect-fit with letterbox centering** (scale = min(w-ratios),
  offset `(screen−logical·scale)/2`, both directions); 2 = integer centering
  (`x + (screen−logical)/2` and inverse); anything else = identity. The
  `(&DAT_00515310)[−sign]` terms are the unsigned→double conversion idiom.

## 14. Vendor hover-driver + per-hover frame snapshot (snooper, build 1464)

Everything in this section is snooper runtime fact from the 2026-09-29
`title_hover_buttons` capture (112,042,245 VM entries, replay COMPLETE
fatal=0 adopt=50670), not new RE. It documents how the driver moves the vendor
through its own input path and how the composed frame is dumped per hover.

### Driver path (tools/amachoco/dll/snooper.c, RunHoverButtons)

1. **Registry wait**: spin until `DAT_0053e02c` (§13 cursor-provider registry
   head) is non-NULL — the engine's own cursor subsystem installed a provider
   (rebuild loop `0x00475ab0..0x00475ac5`, installer `FUN_00475ae0`).
2. **Activation gates**: post `WM_ACTIVATE`(1) + `WM_ACTIVATEAPP`(1) so
   `DAT_0053e7f4`/`FUN_0044f710` (§4 window-active gate) and the hover gates
   (`FUN_00499bc0` cursor-visible family) read active while the window is
   unforegrounded.
3. **Layout re-walk**: walk the `DAT_0053ed20` interactive-rect sentinel chain
   (§13) — nodes {layer,x1,y1,x2,y2,obj,next} stride 7 dwords — and collect
   client-space rects. Title menu: 7 buttons, y 599..692, x 593..1262.
4. **Hover**: for each button, write x/y into the FIRST provider node
   (+8/+0xC, the fields `FUN_00475ce0` reads as override x/y — §3's poll path),
   dwell ≥1.2 s, then remove the provider (NULL `DAT_0053e02c`) and re-register
   a fresh one for the next button (dedup by provider+0x0C id would swallow a
   second write to the same node).

### Frame snapshot path

- **Present forcing**: queue pokes and direct cross-thread present calls all
  fail (queue no-ops, loop freeze in `FUN_0046bb00`, fault exe+0x696B7, bare
   `WM_PAINT` post faults in d3d9 with no update region). The working driver
   is `InvalidateRect(hwnd,NULL,FALSE)` + `UpdateWindow(hwnd)` → a real
   WM_PAINT → real present (counted by the CorePresent hook at `FUN_0046bac0`).
- **Main-thread dump**: after the present-count increment, the driver posts
  `WM_SNAP_DUMP` (WM_APP+0x50) to the game window, which was subclassed at
  gates-post (`SetWindowLongPtrA GWL_WNDPROC`); the subclass proc runs
  `DumpDynamicFrame` inside the game's own `DispatchMessage` — same thread as
  the d3d9 device user. Original wndproc restored at driver exit.
- **Frame source**: `DAT_0053c7e8` = the CPU-side composed canvas
  (CreateTexture 2048x1024, Levels 1, Usage 0, **Pool=2 SYSTEMMEM** at
  0x00468e6b; render body AddDirtyRects it at 0x004696da vt+0x54). The dump
  = GetLevelDesc (vt+0x44) + LockRect (vt+0x4C, Level 0, flags 0x10) +
  24-bit BMP write + UnlockRect (vt+0x50). The 1280x720 client frame occupies
  the canvas TOP-LEFT (0,0)-(1279,719); pixels beyond col 1280 / row 720 are
  black canvas slack. `DAT_0053c2dc` (dynamic usage-0x200 DEFAULT-pool
  texture) is the GPU upload target; its LockRect gives a fresh write-only
  buffer (all-zero dumps) and GetRenderTargetData on it stays INVALIDCALL —
  both dead ends, do not retry.

### Observed behavior (build 1464 run)

- Vendor canvas: 3 unique frames across the 7 hovers (snaps 1, 2, 3 differ;
  4-7 byte-identical to 1) — the composed canvas stopped changing after the
  third hover reaction in this run.
- Port replay shots: all 7 PNGs identical (port title visual static across
  hovers — consistent with the port's open render gaps, §12).
- Aligned compare (crop vendor (0,0,1280,720) vs port 1280x720, offset search
  ±8 px picks (0,0)): mean |diff| ≤ 0.8/channel, worst pair 0.97% of pixels
  over tolerance 8 (replay bg_24 snaps and free-run snaps, 2026-09-30).
  Numeric only — content judgment is manual (`compare_frames.py
  --vendor-crop 0,0`).
- **2026-09-30 correction**: the previously reported "mean |diff| ≈
  51/channel, 86.6% over tolerance" was a measurement artifact. The Paeth
  defilter in `tools/oracle/compare_frames.py` `read_png()` computed
  `pa = |a-c|, pb = |b-c|` instead of the RFC 2083 `p = a+b-c; pa = |p-a|;
  pb = |p-b|` — pa/pb swapped, so every Paeth-filtered row (libspng's
  adaptive filter picks Paeth for nearly every row) decoded wrong. Port PNGs
  and the vendored `src/spng.c` encoder were correct all along: a 64x32
  gradient round-trips byte-exact through the fixed decoder, and snap_001
  (640,360) decodes to (192,143,158,255) — the value `SDL_RenderReadPixels`
  read from the canvas at snap time. Only `compare_frames.py` changed.

### Region decomposition of the frame divergence (fixed decoder, 2026-09-30)

Per-region means (vendor crop vs port replay shots, tolerance 8):

| region | vendor RGB | port RGB | mean \|d\| RGB | >tol% |
|---|---|---|---|---|
| full frame (snap_001) | 184.9, 164.9, 170.6 | 184.6, 164.7, 170.3 | 0.30, 0.26, 0.25 | 0.2% |
| title band y 0-120 | 230.5, 208.9, 210.1 | 230.5, 208.9, 210.1 | 0.00 | 0.0% |
| mid band y 240-480 | 177.3, 158.7, 168.8 | 177.3, 158.7, 168.8 | 0.00 | 0.0% |
| button rects x 593-1263, y 599-693 (snap_001) | 122.1, 86.8, 75.9 | 119.2, 84.4, 73.6 | 2.9, 2.4, 2.3 | 2.4% |
| button rects (snaps 2-3) | 128.5, 91.7, 78.9 | 119.2, 84.4, 73.6 | 9.2-9.4, 7.3, 5.4 | 12.5-12.9% |

Read (corrected): the former "vendor uniformly brighter / mid band 99.4%"
readings were decoder noise — outside the button row the port frame is
pixel-exact vs vendor (mean |d| 0.00, 0.0% over tolerance in title and mid
bands). The only real divergence is the button/menu region: the vendor
button plates brighten across hover reactions (region mean R 122 → 128.5
between snap 1 and snap 2) while the port's stays constant (119.2 — all 7
port PNGs are byte-identical, md5 `a2811ad9…`). Both sides are warm-shifted
Caption TEXT color was DISPROVEN as the driver (2026-09-29), and the strip
component of the region diff was CLOSED 2026-10-01 (vendor slots are EMPTY;
see §15 strip section — the port now reproduces the no-op). The remaining
open item in the button row is the hover-state button-plate content (W1
menu window backing), not a global blend/opacity class and not the
Grp0.0x54 operand.
Channel ordering is correct by construction (BMP writer swaps BGR→RGB on
write; compare tool swaps on read; both validated).

## 15. Focus (lit) mechanism — decompile-verified 2026-09-30

### Chain

`FUN_00450160` (nav controller) runs its focus step after the hover step each
frame: `FUN_00451300(this)` resets xy caches (`this+0x60/+0x64 = -1`) and calls
`FUN_00451160(this, &xy, 1, 0)` — **param_2 = 1 = the click class**. On a hit
the manager calls `FUN_00453880` (SetFocusedItem: redraws the old item's base
bitmap, shows overlay display-manager slots 2/3 over the new item, sets
`this+0x74`) and `FUN_00453680` (append gate). One `0x10000002` per focus
CHANGE; the decide path's own append is the same SetFocusedItem early-out, so
a press on the already-focused item adds nothing.

### FUN_00451160 gate chain (both classes share the first four)

1. `this+0x88` input enabled (= manager descriptor header dword 8 == 0,
   `FUN_004524d0`).
2. cursor-visible family: input-object vt+0x1C state → `FUN_00479690`,
   `FUN_0044f710`, `FUN_00499bc0` (param_3 overrides the last).
3. enumeration via manager vt+0x48 (`FUN_00454420`), first hit wins: record
   `[+0] bitmap-info != 0` && `FUN_0041fdb0(layer)` drawable && layer slot 9
   screen rect contains the cursor.
4. **hover class (param_2 == 0): return here.**
5. click class only: `FUN_00453df0` IsSelectable — `item[13] == 0 || item !=
   group current`; then `FUN_00478780` cursor gate; then **layer slot 25
   `0x00420eb0` HitTestPixel(x-left, y-top, 1)** — the 1-bpp mask.

### The hit mask (the per-item focus rejector)

`FUN_004524d0` (build, Grp1.0xB8) installs it per item. The invalidate
condition is `item[0] == 0 || item[12] == -2` — **item[0], not item[12],
is the operative field** (both title rejects have `item[0] = 0`;
`item[12]` is a real bitmap id 0x1806..0x1829 on all seven buttons).
Invalid → `FUN_00420e90` = `FUN_00420d20(layer, NULL)` + `+0x118 = 0`,
and `FUN_00420eb0` HitTestPixel then **returns 0 for every probe —
the item can never pass the click class while the rect-only hover
class still reports it** (btn4/btn5: 01 fires, 02 stays a=-1).
Valid id → `FUN_00420d20(layer, GetBitmapInfo(id))` builds a 1-bpp
mask from the bitmap's pixels (mode by format: 32bpp = alpha lane
`& 0xFF000000`, 24bpp = any color lane, 16bpp/8bpp = low-word/byte;
HitTestPixel also returns 1 unconditionally when the mask bits exist
but the `+0x128` buffer is NULL). Mask CONTENT was disproven as the
title rejector: the mask source is the SGDialog sheet copy, uniformly
white/opaque across all 28 copies (src 0xED0). Disproven theories:
mask content, sibling/window occlusion (94x94 rects at 96px pitch
never overlap; all 4 windows predate the items = lower ids),
visibility flag (`item[48] = 0` for every record; the engine reads
`~(item[48]>>6)&1` for layer visibility), `item[13]` lock (the
engine's record copy NEVER reads item[13]; the port's lockFlag gate is
a vestige), IsSelectable count (count=12 covers all item indices),
zero-size rects (all 12 records carry wh=(0,0); the vendor derives
the layer rect from the art sub-rect).

Port fix (build 1465 era): `WindowButton_t.hitMaskInvalid` set at
0xBA build from `idw[0] == 0 || idw[12] == -2`; the click-class block
of `Window_HitTestButton` rejects those items; the hover class is
unchanged. Free-run walk
`tools/oracle/traces/title_hover_buttons/port_walk.txt` over all seven centers:
btn1/2/3/6/7 focus, btn4 yields a=-1 with hover still reported,
btn5 emits no focus change — matches the vendor drain set.

### Event payload (FUN_00453680 + FUN_004524d0 build tail)

- `a = (group << 16) | item`; focus loss uses `a = 0xFFFFFFFF, b = 0`.
- `b = (cell+0x14 != -1)` — cell dword 5, writer not pinned; title handler
  ignores `b`. Port approximates with "has lit bitmap".
- `item[48]` bit 2 set suppresses focus-ON events only (the loss form skips
  the bounds check and is never suppressed).
- Build tail forces `FUN_00453880(idx, 1)` — the force flag bypasses the
  unchanged early-out — so every real (re)build announces exactly one
  `0x10000002`, `a = -1` when nothing is under the cursor.

### Extracted vendor event timeline (`title_hover_buttons` trace, 2026-09-30)

Deliveries = code-cell `0x80030F0` ReadMem results (state machine:
`[type0 EXEC v=8, same-thread type6 Pop cell, same-thread type5 Push value]`,
one type2 row between Pop and Push). 33340 code-cell reads, 40 nonzero.

| time (s) | input | events | vendor reaction |
|---|---|---|---|
| 12.625 | menu build | `02` (a=-1 form) | — |
| 14.093 | move → btn5 | `01` only | never lit (`item[0]=0` → mask invalidated) |
| 15.734 | move → btn7 | `01` + `02` (a=6) | lit, HOLDS |
| 17.343 | move → btn1 | `01` + `02` | lit |
| 18.672 / 18.703 | none | `01` + `02` pairs | 1-frame unlit/lit blink (engine-internal; mechanism unpinned) |
| 18.968 | move → btn4 | `01` + `02` | btn1 unlit; btn4 never lit (`item[0]=0`) |
| 20.593 | move → btn6 | `01` + `02` | lit |
| 21.031 | none | `01` + `02` | unlit; input generation stops (queue empty to 40 s — mechanism unpinned) |
| 22.218-25.484 | moves btn3/btn2/leave | none | — |

Correction to §6/skill lore: mouse motion that moves focus emits
`0x10000001` THEN `0x10000002` — not hover-only.

Post-freeze analysis (2026-10-01): the 21.031 s stop is a **deactivation
gate artifact of the capture environment, not game logic and not a hook
failure**. Evidence: (a) the snooper driver performed all 7 provider moves
(`input_resolved.txt` complete, `snooper_status.log` heartbeats clean,
capture finished normally); (b) the title thread kept polling at constant
cadence through 25.6 s (trace rows, thread 2 ≈ 9.7-12 k opcode rows per
0.5 s, no gap); (c) the wndproc (`FUN_004a56a0`) writes the hover gate
flag `DAT_0053e7f4` from WM_ACTIVATE (case 6: `wParam != 0`) and
WM_NCACTIVATE (case 0x86: verbatim `wParam`), and `FUN_0044f710` feeds
that flag to the hover gates (`DAT_0052f134 != 0`, gate armed). The game
window had no real OS activation (`gates pre: active=0`); the driver's
synthetic WM_ACTIVATE(1) post at 14.078 s set the flag once. The 21.031
pair is the gate-off signature (hover-off `01(-1,-1)` + focus-loss
02(a=-1) with no cursor motion); the 18.67/18.70 blink is the same gate
flickering. Unpinned residual: which exact message the OS delivered at
21.031 (wndproc messages are not traced); a future capture can watch
`DAT_0053e7f4` per heartbeat. Consequence: vendor snaps 5-7 (unlit btn6/
btn2/btn3) reflect the artifact — the port's continued event delivery and
lit plates there are correct-for-a-focused-window; snaps 1-4 remain valid
parity targets.

### BA-flood root cause and fix (2026-10-01)

The port's title loop rebuilt Grp1.0xBA every poll (~4500 builds in 20 s,
~222 loop iterations/s) while the vendor ran ~41 iterations/s with **zero**
BA after the 12.609 s build. Mechanism: title._bp's poll loop exits on
`dnez(built, flag==0)` (file offset 0x16D1) where `built` is
`GetManagerStatus(local[0x180])` dword 0 (Grp0.0xBC). The port's
`Sys0_ReportManagerBuilt` stamped the FIRST registered manager (iconmngr,
id 1), not the title window's sub-object id 3, so `GetManagerStatus(3)`
returned built=0, the loop exited instantly, and the outer script re-ran
the whole B8+BA build every pass — repainting base art over the lit-swap
pixels each time (the residual that masked §15's pixel-level lit display).

Fix: `Sys0_ReportManagerBuilt(id)` stamps only that manager; the Grp1.0xBA
populate stamps `win->subObjectId` (the exact id Grp1.0xB8 registered).
Verified: 13 BA in a 20 s free run; hover-hold snaps at +2 s and +5 s are
pixel-identical (0 px drift in the 94x94 button rect), leaving reverts
7088 px — the lit bitmap persists across polling. Regression:
tests/test_input.c `test_manager_status_bc` (stamping manager 2 leaves
manager 1 unbuilt).

**V2 confirmation capture (2026-10-01, `traces/title_hover_buttons_v2/`)**:
the driver gained an activation-gate watcher (samples `DAT_0053e7f4` every
25 ms through each dwell, re-posts the WM_ACTIVATE pair on a 1→0 edge).
Result: **0 gate transitions, 0 re-arms — the flag never dropped** and the
vendor delivered `01`+`02` groups for ALL of btn6 (t=20.672 s), btn2
(22.312), btn3 (23.969) and the leave (25.609) — exactly the moves the v1
freeze silenced, at their exact move instants. So the v1 stop was a one-off
OS deactivation event hitting the unfocused window, not deterministic decay
of the synthetic activation and not game logic. Pixel parity with the gate
held (port walk `v2/port_walk.txt`, crop (0,0), tol 8): full frame worst
0.59 %; per hover-target rect mean |d| — btn5 3.20 / btn7 13.20 / btn1
1.44 / btn4 0.01 / btn6 7.95 / btn2 1.08 / btn3 1.14. Vendor lit deltas
now match the port on btn6/btn2/btn3 (46.66/46.06/45.88 vs port
45.83/46.22/46.03). Remaining lit-plate deviation is bitmap-specific
(btn7 13.20, btn6 7.95; btn1/btn2/btn3 ≈ 1.1) plus the caption-strip band
at y 673-693 under the button row.

Residual: the port spins the poll loop faster than the vendor (~45 k
GetManagerStatus polls/s vs ~41/s) — the Sys0.0x5F yield ends the VM slice
(`res != 0` break in Engine_ExecuteThread) but the main loop re-dispatches
immediately; vendor pacing is frame-gated. Scheduling fidelity, not
correctness; no functional divergence observed.

### Snapshot-restore of unfocused cells (port fix, 2026-10-01)

Vendor `FUN_00453880` unfocus is a display-list detach (`FUN_0044a310`
dirty-rect tracker only): the previously focused cell returns bit-exact to
its pre-focus pixels. The port's screen is destructive and the lit swap is
an alpha blend, so re-blitting `bmpDraw` cannot reproduce that (≈49 %
residue). Port mapping: `s_buttonSnaps[64]` beside the button table
(`src/opcodes_grp1.c`, `Window_SaveButtonSnap` / `Window_RestoreButtonSnap`
/ `Window_InvalidateButtonSnaps`, band extended 12 px below the 94x94 cell
to cover caption rows; 96 px horizontal pitch prevents neighbor collision).
Focus change restores the old cell from its snapshot before saving + blitting
the new one; every `tableChanged` rebuild invalidates all snapshots (the
`memcmp(s_prevButtons)` semantics stay untouched). Verified (`v2/port_walk`,
8 snaps): residue at every previously-focused cell **0 px**; caption rows
670-710 show exactly one run per snap at the focused button only; full-frame
worst over-tol-8 **0.31 %** (was 0.59 %); per-rect mean |d| rows 599-693 —
btn7 13.20 / btn6 7.95 / btn5 3.20 / btn1 1.44 / btn2 1.08 / btn3 1.14.

Manager vtable (RTTI COL 0x0050dc90): base **0x0050dc94** — +0x00
`FUN_00452440` (BA build), +0x10 `FUN_00453680` (posts event 0x10000002),
+0x1c `FUN_00453880` (SetFocusedItem), +0x20 `FUN_00453750`
(GetDisplayValue: focused display = item[9], unfocused = item[8]), +0x24
`FUN_00453ba0` (SetCurrentItem).

Overlay slots (decompile-pinned): `FUN_004524d0` builds per-item info
(`itemInfo[7..12] = desc dwords 42..47`) and per-group info (`groupInfo[7..12]
= group header dwords 9..14`), each two (x, y, bmp) triples.
`FUN_004515d0` (SetCurrentGroup) draws group overlays on layer slots 0/1;
`FUN_00453880` draws item overlays on slots 2/3 at
(`triple.x + windowOriginX`, `triple.y + windowOriginY`), hidden when bmp
= -1. Title menu: item bmps desc[44] and desc[47] are -1 and group header
dwords 11/14 are -1 — **all four overlay slots hidden** (desc[42]/[43] hold
stale garbage 0x400/0x3AD etc.). Config-bar items do use them (e.g.
idw[42]=0x100, idw[44]=477). Button art slots 0x1806-0x182C are runtime
copies of SGDialog000000 cells (`Grp0.CopyBitmapRect(dst, src=0x0ED0, x,
y=599, 94x94)`), not archive art.

### Bottom-right strip: CLOSED 2026-10-01 (vendor slots are EMPTY)

The earlier attribution chain (glyph color → unported window-text renderer)
is superseded by capture evidence. The vendor renders NO caption text at
all: the six `Grp2.TextDrawBitmapOp3` calls (slots 6154..6179) stage zero
glyphs — the GDI face resolved for the layout has no SJIS kana/kanji
coverage, so the per-char atlas fetch (FUN_004381d0) stages no rasterized
coverage (vendor_draw.log capture: 6 T rows, 6 l rows, 0 glyph-tint
FUN_00409d60 rows; line nodes present with x=y=0 and zeroed pixel
buffers — the l rows' surface w/h were not logged in that capture; the
corrected l-hook (validated 2026-10-02, traces/capfix) shows allocated
48x36 fmt-2 glyph cells, contents unlogged — see Grp2_Snd0.md 0x9C; PUSH
1 = line count per call). The
caption sprite blits an EMPTY bitmap; the strip shows base art only.
Non-glyph strip pixels carry the same left→right art gradient as the
port's background (numeric band analysis 2026-10-01).

The 2237-px snap_001 diff was the PORT rasterizing the kana (its face
fallback resolved to msgothic.ttc). Fix: `Font_HasGlyph` coverage gate in
`Opcode_Grp2_TextDrawBitmapOp3` + the OEM "terminal" face mapping to
kana-less consola.ttf (src/font.c). After the fix the walk replay compares
clean: snap_001 maxdiff 1 (0.00% over tolerance), worst frame 0.07%.
Focus-response numbers for btn1/btn6/btn7 above remain as recorded for the
pre-fix build.

### V5 capture (2026-10-02): replay-parity root cause — thread identity spaces

The `title_hover_v5` capture (115,810,790 entries, gate watcher 0 re-arms)
first replayed DIVERGENT (R8 0x10-vs-0x16 at the titlebg CreateThread),
exposing that the port conflated two different thread-id spaces in one field:

1. **Vendor CThread ids** (monotonic global `DAT_0052f0f4`, assigned in the
   CThread ctor `FUN_0044b930` at +8; returned by Sys0.0x44
   `FUN_00493970`→`FUN_00497d80`→`FUN_00431ec0`). At boot the vendor has
   exactly ONE CThread (id 0, engine main) before `ipl._bp` loads:
   ipl = 1, sysmsg = 2, … titlebg = 15.
2. **Snooper trace tags** (`VendorTrace.thread`): pointer-keyed VMThread
   enumeration. ipl is tag 2 in every capture, and when a VMThread block is
   freed and recycled (ipl terminates, sysmsg lands on the same heap block),
   the tag is REUSED with the per-thread tick counter reset (tag 2, tick 0
   at the 4.282 s handoff).

The port's `Engine_Init` hardcoded `threadCounter = 2`, which matched the
tag space by accident and the CThread space never. On the pristine-BGI.gdb
boot (see the harness backup-restore notes) the vendor's CreateThread pushes
(2, 3, 4, …) came out +1 against the port's (3, 4, 5, …) and the replay
diverged at the first identity-sensitive compare.

Port fixes (all replay-verified on v5, fatal=0, trace fully consumed):

- `Engine_Init`: `threadCounter = 1` (vendor CThread parity).
- New `Thread_t.traceThread` decouples the replay identity (snooper tag
  space) from `threadId` (engine counter, feeds Sys0.0x44/0x45/0x46 and
  `Engine_GetThreadById`). All VendorTrace compares, the slice guard, the
  exhausted-tick skip and the res==2 yield scan use `traceThread`.
- `Thread_AdoptVendorIdentity` adopts into `traceThread` for EVERY thread at
  its first traced access (pending = trace loaded), with a claim check: a
  tag owned by a live thread is not stealable; a terminated thread's tag is
  recyclable (models the vendor's heap-block reuse). Pending threads carry
  sentinel 0xFFFFFFFF so the slice guard always yields until adopted.
- `Engine_Execute`'s round-robin wrap uses the recorded boot-thread id, not
  hardcoded 2.

Frame parity after the fix (`compare_frames.py --vendor-crop 0,0`, tol 8):
snaps 1/4 maxdiff 1 (0.00%), snaps 2/3/5/6/7 ≤0.07%, worst over-tolerance
0.07% — the v3 snaps-5/6 0.72% class is GONE. Conclusion: v3's unlit it1/
it2 plates were the same capture-environment gate artifact as v1's 21.031 s
stop (the port's stay-lit behavior was correct); the vendor lights every
idw[0]≠0 button through the whole dwell when the activation gate holds.
Remaining known residual on this scenario: none as of 2026-10-02 — the
≤0.07% lit-plate rim class was root-caused and fixed (§15.1).

Harness hardening shipped with this: `vendor_trace.sh` and
`trace_amachoco.sh` restore `BGI.gdb` from `BGI.gdb.pristine` before and
after every vendor capture AND port replay (the vendor rewrites the file
during the run; a session-rewritten gdb blocks normal game launch);
`build_trace_db.sh` mirrors each capture's CSV into an indexed SQLite
`vendor_trace.db` (table `trace(type, time_us, thread, tick, value)`,
indexes on time_us and (thread, tick)) for analysis queries.

### §15.1 Lit-plate rim divergence — RESOLVED: focus repaint composites over the window base (2026-10-02)

Residual class before the fix: on every hovered snap a ~500–680 px band (the
hovered cell's own soft-alpha rim ring, 1 px inside the 94×94 cell edge; e.g.
snap_002 btn (1169,599): 272 solvable px at alpha≥64) where the vendor plate
was brighter than the port's, warm-dominant, maxdiff 33–48. Interior was
bit-exact; snaps 1/4 (no hover) 0.00%.

**Root cause (pixel-proven, eval kernel):** the vendor's focus frame is
`lit α-over BASE ART`, not `lit α-over previous frame`. On focus the vendor
repaints the window (FUN_00453880 → FUN_0044f3a0 invalidate → layer walk:
base sprite first, then items in z order), so the unlit plate's soft rim is
NOT under the lit plate's rim. The port blitted bmpLit directly over its live
screen, whose rim pixels still held the unlit composite
`snap001_rim = t0·a + base·(1−a)`.

Decisive measurements (snap_002, btn rect (1169,599,94,94), t0/t1 =
SGTitle000000/1 rect decodes, a = shared alpha map):

- Solve `base = (snap_001 − t0·a)/(1−a)` at rim px → bright art (≈250 warm
  white ring under the plate).
- `t1·a + base·(1−a)` vs vendor snap_002: **0 px over tol 8** (235 rim px,
  mean max-channel |d| 0.56, interior max 1.0). Exact.
- Port snap_002 vs the same prediction: 235 px over tol 8; port ==
  `t1·a + snap_001_rim·(1−a)` (0 px over tol 8) — the complementary model,
  i.e. the port drew lit over the stale unlit rim.
- The apparent "glow" G = vendor − port-composite fits
  `a·(1−a)·(base − t0)` (equivalently G ≈ C·(dilate₄(A)−A), C≈(0.28,0.22,0.15),
  an artifact of the ring geometry), and solved lit RGB exceeding 255 was the
  signature of the wrong assumed dst, not of additive content.
- No halo outside the button rect (0 changed px in a 3–16 px ring outside);
  frame changes confined to the hovered rect.

**Port fix:** `Renderer_BlitBitmapRectToScreen` (rect variant of the
alpha-over blit, same FUN_0040c160 pair semantics) + at both focus sites
(`Window_EngineFramePoll` focus branch and the BA-rebuild refocus in
`Opcode_Grp1_…`): after `Window_SaveButtonSnap`, blit the window backing
bitmap's button rect (`screen->backingBitmapSlot`, 1:1 coords) before the lit
blit. Unfocus restore still replays the saved pre-focus band (base + unlit),
so the 0-px restore behavior is unchanged.

Verification (build 1561): replay v5 fatal=0, adopt=42551, starved=0;
`compare_frames.py --vendor-crop 0,0` tol 8: **all 7 snaps 0.00%, maxdiff 1**
(previously snaps 2/3/5/6/7 ≤0.07% with the rim class). Full test suite
passes.

Falsified en route (do not retry): every single-α-over model with the live
frame as dst; sprite effect workers (FUN_0041e760 types 0–5: plain copy,
XOR-lerp FUN_00411400, luma-lerp FUN_00411730, tint FUN_00411a60, add
FUN_00411e10, sub FUN_00411f40 — all per-pixel, none can leave a bit-exact
interior with a rim boost); alpha-map edits (channel-inconsistent);
bilinear rescale; double composites (t1/t2/t0 under, slopes anti-correlate);
content = SGTitle000002/3 (interior differs from the drawn plate).

Note on the art id: the ASM at 0x0045398b–0x004539a5 reads the focus art from
node+0x28 (desc[10]) — but the DRAWN content at btn (1169,599) is
SGTitle000001's (= the port's idw[9]/bmpLit, proven by the exact fit above).
Either desc[10] carries 0x1820 for this button or the dword attribution is
off by one; unresolved and non-blocking (content is pinned empirically, and
the port's bmpLit produced exact parity).

Repro: `REPLAY_ONLY=title_hover_v5 tools/amachoco/oracle/vendor_trace.sh`;
compare `python3 tools/oracle/compare_frames.py …/vendor_snaps …/port_shots
--vendor-crop 0,0`. Art decode harness kept at `/tmp/sgt/sgtdec.c` (regen:
cc sgtdec.c tools/unarc/src/dsc.c; extract via sysgrp.arc BURIKO ARC20 table).

## 16. Click injection + title-exit handshake (2026-10-03)

### Click injection recipe (snooper, `title_click_last_v3` capture)

The vendor's key/mouse state is **100% window-message driven**:
`GetAsyncKeyState` (IAT 0x00522c48), `GetKeyboardState` (0x00522b20) and
`DirectInput8Create` (0x005227c8) are dead imports — zero code references.
Everything flows through wndproc `FUN_004a56a0` into the per-key table
`DAT_0053ed60` (§5.1). Consequences for scripted input:

1. **Arm the activation gate first** (`ArmGameActivation` in snooper.c):
   post `WM_ACTIVATE(MAKEWPARAM(1,0))` + `WM_ACTIVATEAPP(1)` before every
   scripted event. Wndproc case 6 writes `DAT_0053e7f4 = (wParam != 0)`;
   the gate feeds `FUN_0044f710` and blocks ALL OS-driven event generation
   when 0 (v1 capture proof: 101.2M entries, zero delivered events, gate
   never armed).
2. **Clicks = posted window messages, not SendInput**: `PostMessageA`
   `WM_LBUTTONDOWN` (wParam MK_LBUTTON, lParam = client coords) then
   `WM_LBUTTONUP`. Wndproc 0x201/0x202 branches store the position
   (`FUN_00499400`), record the OS-queue entry (`FUN_004a1ec0(3,1,0)`),
   `SetFocus(hwnd)` themselves, and press/release internal key 1
   (`FUN_00478b0`/`FUN_00478b80`). No focus/foreground needed.
3. **Still move the real cursor** (`SendMouseAbs`) before the click: the
   click-class hit-test polls the live cursor (`FUN_004994d0`), not the
   message lParam.

Capture `title_click_last_v3` (build 1565, exit button rect
1169..1263 × 599..693, center 1215,645): 82,966,077 entries, game exited
1.4 s after the decide, before the capture deadline. Delivered events:
14.046 s `0x10000001`+`0x10000002` (hover+focus), 16.046 s
`0x10000007`+`0x10000006` (decide). Replay fatal=0, adopt=11015.

### Vendor exit handshake (decoded from v3, threads 2/3)

```
t2 (title._bp):   click → IsWindowActive(0x0F) + key-sum(0x12) ×5,
                  0x5C timed wait ×4 (fade, ~0.66 s),
                  0x40 LoadProgram bitmap._bp, 0x41 DeleteProgram,
                  0x5C wait ×1 (~0.5 s) → 0xA1 PushGlobalList → 0x5F park
t3 (sysmsg):      0xA0 PopGlobalList + 0x5F poll ×293 (16.05→17.20 s),
                  satisfied exactly at t2's 0xA1 (17.203 s),
                  then 0x5C, 0x3D GetCurrentDir, 0x39, 0x81,
                  0x6A (17.421 s, FINAL trace entry) → process exits
``+

Ghidra contracts (subtable base 0x004fcf68):

- **Sys0.0xA0** `FUN_00494c90` → `FUN_004a1f00`: pop head node, copy its
  3 dwords to the resolved address, push 1 (popped) / 0 (empty).
- **Sys0.0xA1** `FUN_00494cb0`: pop 2 values, append node
  `{0, v2, v1}` via `FUN_004a1ec0` (0x10-byte nodes: `[0]=type, [1],
  [2], [3]=next`; head `DAT_00588c74`, tail `PTR_DAT_00526b84`).
- **Sys0.0x69** `FUN_004940e0` = `PostMessageA(hwnd@DAT_0053ec84,
  WM_CLOSE, 0, 0)`, returns 0 — the engine does NOT die here; wndproc
  case 0x10 (`FUN_004796c0` counter, then the DAT_00525f4c==0 branch)
  appends the close record `(2, 0, 0)` to the same list for the script
  to poll.
- **Sys0.0x6A** `FUN_00494100` = `mov eax,6; ret` — the only clean quit:
  dispatch breaks on the non-zero handler result.

### Port defects in the exit chain (all fixed, build 1570)

1. **`Engine_PushGlobalList` was a commented-out no-op** (src/engine.c):
   `0xA1` pushed nothing, so the sysmsg thread's `0xA0` poll loop span
   forever pushing 0 — the live port never reached `0x6A`. Replay hid
   this: the harness adopts the vendor's pushed values. Fixed: real
   tail-append with the vendor node layout (empty-list pops park the
   tail at the sentinel; both NULL and sentinel mean "append as head").
2. **`Sys0.0x69` pushed `SDL_QUIT`** → `OS_Poll` killed the engine at the
   VM's fallback branch before the scripted exit could finish (observed:
   engine death at the 32 s scripted movec, no `0x6A`). Fixed: append the
   WM_CLOSE record `(2, 0, 0)` like the vendor; the script decides.
3. **`Sys0.0x6A` returned 0** (log-only stub): the script's quit was
   ignored. Fixed: return 6 — `Engine_ExecuteThread` stops the engine on
   any handler result outside 0..4 (same convention as the vendor
   dispatch `FUN_0046d6c0`).

Verification (build 1572): live run (no trace) with
`OPENBGI_INPUT_SCRIPT=…/title_click_last.txt` self-exits rc=0 in ~17.7 s
— click 16 s → Thread 2 `SaveGlobalDatabase` → `QuitMessageLoop()` →
`Non-zero result 0x00000006` → stop, matching the vendor's 1.4 s
handshake; replay `title_click_last_v3` stays COMPLETE with fatal=0
(`Vendor trace fully consumed (82966077 entries) — replay complete
(script quit)`), full test suite passes. The pre-fix runs additionally
showed a post-"Thanks for playing!" stall (process held until
`timeout` killed it, RC=124); the stall did NOT recur in either fixed
run, but its mechanism was never isolated — `Engine_Free`/`OS_Quit`
run the same code both ways, and the engine-stop cause differs
(script quit vs SDL_QUIT). If it reappears, instrument the exit path
after the banner print before assuming it is gone. The 20 s probe
scenario `title_click_last_probe.txt` is the fast smoke variant.

Repro: `OPENBGI_INPUT_SCRIPT=$PWD/tools/oracle/scenarios/title_click_last.txt
timeout 60 ./bin/openbgi "/mnt/d/VisualNovel/あまいろショコラータ"` — expect
rc=0 in ≲20 s. Back up `BGI.gdb` first (Sys0 SaveGlobalDatabase writes it).
Trace tooling: `OPENBGI_TRACE_THREAD=1` (+`OPENBGI_TRACE_AFTER_MS=<ms>` to
keep vendor pacing until the window of interest — full logging slows the VM
~10× and shifts scripted-input timing) and `OPENBGI_DUMP_THREADS=1`
(thread park-state dump at engine stop; waitInput/wakeIn fields).

### btn6 = Config button (`title_click_btn6`, 2026-10-03)

Button-row layout, derived from the two documented anchors (row start
x 593, exit btn7 rect 1169..1263 × 599..693) and the documented 94×94
cells at 96 px pitch: `x1(n) = 1169 − (7−n)·96`, so btn1..btn7 centers
run (640,646) … (1216,646), all rects y 599..693. The layout closes
exactly (btn1 x1 = 593 = documented row start). btn6 center **(1120,646)**,
scenario `tools/oracle/scenarios/title_click_btn6.txt` (movec 5,5 @1 s;
movec 1120,646 @14 s; clickc @16 s; leave-hover movec 5,5 @22 s).

Port probe at that center opens the Config screen: GetManagerStatus(3)
→ 1, DestroyWindowObject 0xC0000000, then a 15-program cascade
(bitmap, syswnd, **cnfgwnd**, cnfgwndicn1, msgwndctrl, environ,
cnfgwndenv, envinfoctrl, yesnownd, cnfgsldctrl, cnfgwndsub, PalletCtrl,
gesture, fontinfo …) + SGCnf990001/SGCnfB990000 art, VM threads 16/17
created. btn6 is 設定 (Config), confirmed.

Vendor capture (28 s window, build 1575, 141,886,759 entries): delivered
events 14.015 s `0x10000001`+`0x10000002`, 16.046 s `0x10000007`+
`0x10000006` — same timing as v3's decide. After 16.046 s the title
thread stops draining input entirely (0 pops on 0x80030f0 after 17 s);
threads 16/17 (config UI) run ~2.3 M rows each in 24–28 s. The 22 s
leave-hover produces no further delivered events (config window owns
input; constant `0x10000007/06/02` pushes after 17 s are thread-2 code
cell loads, not events). Replay: **COMPLETE**, fatal=0, adopt=26518
(benign classes only: Sys0.0x04 timer base ~1 k/s, Grp1.0xBC manager
poll, font-id offsets), port-missing=0, starved=0, 27/27 text draws.
**No port defects found in the click→config-open flow** — the port's
existing behavior matched the vendor 1:1.

Draw-stream residuals (17/48 settled objects) decompose onto known open
defects, not new ones: vendor-only full-screen `((0,0,1280,720), α, 1944)`
states ×103 = the unimplemented transition engine's config-open fade;
bottom-band pixel diffs (1033,683)/(737,684) = caption strip scrmsg2
0x8E class; sprites S38–S44 at x 2508–2676 sit right of the 2048-px
canvas (off-screen) with divergent alpha-animation timing.


### btn6 config screen render parity (build 1594, 2026-10-03)

The click→config-open flow matched 1:1 (above), but the port rendered the
config screen **black** while vendor snaps 3–5 held content (region mean
≈200, 99.9 % nonblack). Root cause = four stacked renderer defects, all
fixed and Ghidra-verified (full chains in Transition_Engine.md §13/§13a):
inverted alpha convention at the draw boundary (build 1581), `(Uint8)256 → 0`
saturation on the opaque sprite path, Grp0.0x53 misread as dst geometry
(repaint-region hint — the port shrank the art layer to a 10×10 probe
rect), and missing Grp0.0x56/0x58 blend/cross storage (S18 = cross sprite
bmp1 0x14FC/bmp2 0x0EC3 @ cross 256; a later plain 0x56 rebind shows
bmp1 while the fade ramps opacity 216→0).

Layer stack at config time (both sides): S2 0x80000002 prio 1936 (title bg
copy, slot 0x18FE), S18 0x80000018 prio 2128 (base canvas), S16 0x80000016
prio 2136 (art canvas 0x14F3 = SGCnfB990000 composite), window 0xB0000000
prio 2160, knobs 0x80000019–0x22 prio 2161 at (221–473,232) 44×44.

Post-fix replay (trace `title_click_btn6_snaps`): fatal 0, 127,395,499
entries consumed. Snaps 3–5: mean|d| 6.38 vs vendor, 9.4 % over tol 8
(was 100 % black). snap_002: 0.33 / 0.73 %.

Build 1600 update (two further defects fixed): (1) Grp0.0x19 fallback
semantics — all 248 title-config calls carry src2 = slot −1, so the vendor
runs `FUN_0040d1d0`/`FUN_0040d4a0` where RAW opacity scales the source
(0 = identity, 0x100 = copy); the port's blend-0 fold had copied src1 at
full strength (panel: gray mask over cyan art; gradient strips: full
instead of partial). (2) Grp0.0x13 FillBitmap channel order — vendor stores
the raw u32 into BGRA pixels (script word = AARRGGBB); the port wrote it
little-endian into RGBA storage, swapping red/blue on every non-gray fill
(hover-tint knobs). Both fixed; Grp2.0x17 BmpGetPixel repacks RGBA →
AARRGGBB to keep fill→getpixel round-trips vendor-consistent.
Snaps 3–5 now: mean|d| 4.41–4.52, 6.2–6.3 % over tol 8; right slider band
(y166-320 x914-1180) 64.7 % → 7.7 %, knob band (y160-300 x680-870)
22 % → 3.1 %. Remaining residuals at the time: caption band (known scrmsg2
0x8E class); a 66×72 light block at x1114-1179 y247-319 plus two 4-px dark
marks at x≈540/690 y48-58 = window-surface UI elements that the vendor
renders into screen 0 before `AssignBitmapToWindow` (FUN_00431830)
snapshots it — the port's screen 0 surface stays empty there. Update:
caption + warm block closed in §16; the surface-paint mechanism decoded in
§16b (`FUN_00431900` 3-layer composite, dual-pass via Grp0.0x87); still
open = the two 4-px marks and the port's plain blit on translucent rims.
Regression `title_hover_v5`: 7/7 snaps
pixel-identical; suite all-green (render 69 checks incl. 6 new SrcMix
kernel pins).

### Knob/scheduler engine (build 1604, 2026-10-03) — Phase 1 widget parity

The config-screen widget grid is 19 CDspObjKnob objects (Grp0.0xD0) driving
the slider/checkbox thumbs as **delegate-sprite positioners** (full RE and
port: Sys0_Grp0.md "Grp0 0xD0-0xDA"; Class_VTable_Slot_Map.md CDspObjKnob).
Handle spaces split: port groups moved to the vendor's 0xF1000000|idx,
knobs own 0xF0000000|idx (both spaces adopted by replay). Implemented:
create/destroy, positioned set (vendor knob slot 10, reached via generic
SetObjectPosition on 0xF0 handles), SetKnobPosition 0xD6 scale/step/validate
math, SetKnobScale 0xD8, SetKnobTrack 0xD9 with delegate-fit guard,
GetKnobPosition 0xD7 (push order x-then-y, vendor-trace-adopt-verified).

Settled-frame snap_003: knob track rows (y144-216/360-432/504-576 x160-420)
mean|d| 0.02-0.03, **0 px over tol 8** (was 5.22 mean / 3.1 % over); checkbox
mark (201,521) and vertical thumb (1091,188) at exact vendor positions
(0.50/0.40 mean|d|); marks (481,161)/(442,401) present both sides, glyph-edge
deltas only. Frame residual 6.2 % over tol 8 now decomposes as: caption band
~30.1 k px (52.6 %), label row y40-65 ~11.0 k (19.2 %) — both the Grp1
window-text class (Phase 2); warm block x1114-1179 y247-319 + slider strip
~4.2 k; top band ~2.4 k. Replay fatal=0 adopt=23299 port-missing=0 starved=0;
`title_hover_v5` regression and the full suite re-verified after the change.

**Span off-by-one correction (build 1629, 2026-10-04).** The build-1604 span
record above ("span = trackMax − delegateDim") was wrong by one: the vendor
span kernels subtract the delegate GetRect's INCLUSIVE dims (W−1/H−1), so
span = trackMax − delegateDim + 1 (Ghidra: sprite GetRect `FUN_004201b0`
returns {0,0,W−1,H−1}; `FUN_004267b0`/`FUN_00426810`/`FUN_00426870`
was a track-art region comparison that did not expose the thumb shift
(mechanism of the pass not investigated); a
direct vendor-vs-port draw-log comparison (all 13 delegates
0x80000003..0x80000015, 26×26 bmp 0x1060) showed every port x = vendor x − 1
(y exact — those sliders hold posY = 0). Fix in `Grp0_KnobSpanX/Y`
(src/opcodes_grp0.c): span now `bound − delegateDim + 1`; step validation
follows automatically. snap_003 residual 2153 → 1741 px over tol 8,
snap_005 2848 → 2436 (panel-edge band x480-506 y163-184 gone).

**Font-face selection fix (build 1632, 2026-10-04).** `Font_Pick` in
src/font.c now matches face names in BOTH encodings — the Ext0 font-name
registry stores UTF-8 (ＭＳ Ｐゴシック = EF BC AD EF BC B3 20 EF BC B0
E3 82 B4...), script-literal strings are SJIS — so `font=22 ＭＳ Ｐゴシック`
now actually loads TTC face 2 (MS PGothic) instead of silently falling back
to index 0 (MS Gothic). `stbtt_FindMatchingFont` is broken on msgothic.ttc
(returns −1 for every face); `Font_MatchFace` walks
`stbtt_GetFontNameString(3,1,0x409,1)` UTF-16BE records instead
(probe: tmp/fontface_probe.c). MEASURED IMPACT (replay fatal=0 adopt=14240,
title_hover_v5 7/7 mean 0.001 over8=0 unchanged): snap_003 1741 → 2916,
snap_005 2436 → 3200, kana-tile band 1941 → 3733 px over tol 8. The
trace-correct PGothic mapping is KEPT: the regression is the unported GDI
raster (GetGlyphOutlineW masks, dynamically imported at 0x00523cbc), not
the face choice — stb's unhinted PGothic raster diverges from GDI's hinted
one more than unhinted Gothic happens to (faces share kana outlines; the
fringe phases differ: 'あ' at 28 px differs 275/598 px between the two
faces). Ghidra evidence the mode-1 tile path has NO blur: FUN_0043ab20's
cfg-mode switch (0x0043d17b) routes mode 1 → FUN_0041d5e0 hard shadow;
the box-blur shadow kernel FUN_004382f0 runs only on the mode-2 outline
branch (call site 0x0043d1f6, radii = (cfg x%/y% × size)/100, color =
cfg[3]). Closing the glyph-edge class needs a vendor glyph-mask runtime
capture (snooper l-hook on the font-cache fill, DAT_0052ceac root).
Remaining residual classes after this change: kana-tile glyph edges
y224-287 x224-511 (raster class above) and the right-slider digit strip
x1056-1151 y320-351 (~380 px, same class).

**Live-only marquee defect — Grp2.0x99 record fix (build 1655, 2026-10-04).**
User live-run report: the config demo marquee showed only あ, not the whole
kana line. Free-run repro (`OPENBGI_INPUT_SCRIPT` needs an ABSOLUTE path —
the engine chdirs into the game dir before the first `OS_Poll`, so relative
paths print "cannot open"): tiles 2-11 got `SetSpriteTransform x=18243..`
(thread 16 y232 row and thread 17 y-14 offscreen row) — per-char step
18026 = a wall-clock ms value. Vendor tiles: x=221..473, step 27-31.
Root cause (Ghidra): the 0x99 per-glyph record is `{A, B, C}` GDI ABC
widths (FUN_00404240 disasm 0x004042ba-0x00404301 rounds three consecutive
metrics floats; FUN_004c9700 is ftol2, not a clock) — the port wrote
`{advance, OS_GetTicks(), inkWidth}`, so the marquee's step read the tick.
Replay hid it: PUSH adoption corrected every script ReadMem of the record
(opcode 0x08 adopts, port ink 18-27 vs vendor C 2-7) — the same
mask-first-class as the Engine_PushGlobalList stall. Fix in
`Opcode_Grp2_TextGlyphMetrics` (src/opcodes_grp2.c): A=xoff, B=ink,
C=advance−xoff−width, spaces {0, advance, 0}. Live marquee now steps 28 px
(vendor 27-31 = GDI per-char ABC variance). Gates: config replay fatal=0
adopt=14240, hover_v5 7/7 0.001 over8=0, suite ALL PASSED.

### Manager item composite — the config bands close (builds 1614-1625, 2026-10-04)

Phase 2 landing: the caption band, label row, AND the warm block were all
one defect class — the config window's Grp1 0xBA item build never ran.
Two stacked causes, both in `src/opcodes_grp1.c`:

1. **0xB8 sticky ids** — vendor `FUN_0048FCC0 → FUN_004774B0(key, 1)`
   mints a NEW 0xD8 nav-manager node per call (`FUN_00477300` counter
   `DAT_0053ecf8`, head-insert into `DAT_0053ed00`). Vendor trace adopts:
   boot win1/win2 → 1,2; scrmsg re-creates → 3,4 / 5,6 / 7,8; config
   win0 → **9** (t=12.453 s) then **0xA** (t=17.078 s). The port returned
   a sticky per-window id (win0 stayed 3), so the config 0xBA keys 9/0xA
   resolved no window and the item build never executed. Fix: 0xB8 stamps
   a fresh counter id on every call (last-wins on the window object), so
   the existing 0xBA/0xBC subObjectId scan resolves the current manager.
2. **Descriptor caps too tight** — the key=0xA header reads
   `dw[0]=0x60` (**96 groups**; [BFH] dump, `OPENBGI_BFDUMP=1`). The port
   guard `groupCount < 32` rejected the whole build. Vendor contract
   (FUN_00498c70 header): groupCount 1..0x100, group itemCount ≤ 0xFF.
   Fixed caps to match.

Post-fix: the key=0xA build parses 96 groups and blits 37 items — label
row bitmaps 0x1043/0x104A/0x1052/0x105A/0x1055 at y≈27, caption bitmaps
0x1012-0x1033 at y=653, and the "warm block" = items 0x13C0/(1114,247) +
0x13C5/(1114,278) (x1114-1179 y247-319 — mystery closed: slider
sub-panel art). snap_003: **6.20 % → 0.23 % over tol 8** (caption
30081→0 px, label row 10981→0, warm block→0); snap_002 0.45 %; snap_001
mean 154 = the known config-open fade easing (transition engine, open).
Residual 2153 px on snap_003 = light (max|d| 238) scattered edges at
panel rims y160-360 — translucency class, candidate: FUN_00431900 blend
modes (0x80 base / 1 text / dual-pass 0x40 children) vs the port's plain
blit. Regression `title_hover_v5` 7/7 snaps 0.001 mean (replayed on the
final binary), replay fatal=0 port-missing=0; suite 99 checks 0 failed
(new `test_button_config_caps`: 96-group deep-item hit + itemCount 0x100
group skip).

Operational note: the first replay of this tag reported INCOMPLETE with
garbage "thread 0, tick 0" mismatches — /tmp (7.9 G tmpfs) filled during
`vendor_trace.sh` TRACE_STAGE staging (the 3.3 G CSV copy), leaving a
truncated trace. Freeing /tmp and re-running `REPLAY_ONLY=title_click_btn6
SKIP_BUILD=1 tools/amachoco/oracle/vendor_trace.sh` gave the real verdict. Check
`df /tmp` before replaying multi-GB tags.

### 16b. Window-surface 3-layer composite — `FUN_00431900` decoded (2026-10-11)

The §16 "candidate: FUN_00431900 blend modes" resolved. The blend MODES are
the documented dispatcher table (Blit_Transfer_Modes.md); what was missing is
the composite STRUCTURE. `FUN_00431900(this, clipRect)` runs on the
CDspObjWindow surface object (ctor `FUN_0042fc90`, Grp0.0x80 factory):

- **Field map**: surface-present `+0x14c`; base layer rect descriptor
  `+0x154..+0x16b`, base surface `+0x16c`, base rect #2 `+0x174..+0x188`;
  text layer present `+0x18c`, rect `+0x194..+0x1a8`, text surface
  `+0x1a0`, **alpha table `+0x1ac`**; 8 child slots at `+0x1d8`, stride 44
  (0x2c) bytes: `{+0 present, +4 surface, +8..+0x1c surface descriptor,
  +0x20 x, +0x24 y, +0x28 alpha}` (ctor `FUN_0042fc90` builds exactly these
  8 slots); layer count `+0x338`, layer table `+0x33c`, effect object
  `+0x368`; **dual-pass flag `+0x3e8`**; per-layer mode array `+0x3ec`
  (3 dwords: base/text/effect).
- **Per-layer dispatch** (mode array `+0x3ec[i]`, i = 0..2):
  - mode 0 (base): base surface absent (`+0x16c == 0`) → `FUN_0040b1c0`
    clear; else rect-blit mode **0x80** (fixed-α copy).
  - mode 1 (text, gated by `+0x18c`): clip text rect, then
    - dual-pass clear (`+0x3e8 == 0`): text → dst with mode **1**
      (α-table blend, table `+0x1ac`); then all 8 present children → dst
      with mode **1**, per-child alpha slot[+0x28].
    - dual-pass set (`+0x3e8 != 0`): init scratch from the text surface
      (`FUN_00409ad0`), text → scratch (0x80), children → scratch with mode
      **0x40** = the key-mask clear (Blit_Transfer_Modes.md §2: zero dst
      where the child is opaque — children PUNCH THROUGH the text), scratch
      → dst (mode 1), free scratch; then the same 8-child mode-1 pass on dst
      runs UNCONDITIONALLY after the if/else — children render under AND
      over the text (opaque children cover their own punch-hole; translucent
      child pixels let the text show through).
  - mode 2 (effect, gated by `+0x368`): `FUN_00435990` render into a
    scratch of `+0x338·0x10` bytes, `FUN_004360d0` blit, free (the Grp1
    effect pair).
- **Drivers** (all funnel into `FUN_00431900`): full-rect `FUN_004318d0`
  (called by the ctor reset, `FUN_00430210/00230/00250`, `FUN_00430800`,
  `FUN_00430830`, `FUN_00430120`, the CDspMsg-family `FUN_00437d00`/
  `FUN_00438a30`, `FUN_004414a0`); sub-rect `FUN_00431b90`; per-layer
  render+composite `FUN_00431080` (layer table `+0x33c`); and the **text
  painter `FUN_00430580` +0x193** — every window text draw recomposites the
  surface, which is how manager items and window text land in the
  `AssignBitmapToWindow` (`FUN_00431830`) snapshot.
- **Dual-pass switch = Grp0.0x87** (undocumented until now): subtable slot
  `0x004FC184` (Grp0 base `0x004FBF68` + 0x87·4) → `FUN_004893e0`: pops
  **flag** then **window id** (two `FUN_0044c2e0` pops; flag popped first),
  → thunk `FUN_0046cba0` → `FUN_00447a70` → window lookup `FUN_004478b0` →
  `FUN_00430210(this, flag)` writes `+0x3e8` and recomposites the
  full rect; unknown window → fatal string at `0x00511ca0` (`FUN_0046efd0`).
- **Child-slot writers** (decoded 2026-10-11): the two direct internals are
  `FUN_00430980(this, idx, present)` = SetChildPresent (slot+0) and
  `FUN_004309b0(this, idx, x, y, alpha)` = SetChildGeometry
  (slot `+0x20/+0x24/+0x28`; decompiler shows the literal stride
  `idx*0x2c + 0x1f8/0x1fc/0x200`), each bracketed by the
  invalidate/restore `FUN_00431bd0(this, idx, 0/1)` (queries the child
  rect, offsets by its current x/y, posts dirty through the composite).
  Writers: the **BC message machinery** — draw cmd `FUN_00438c00`
  (+0x1e3 geometry, +0x1ef and +0x33e presence) and stepper `FUN_004390f0`
  (+0x247 geometry, +0x260/+0x26e/+0x27c presence; the dissolve-list walk),
  `FUN_00439000`, and the window/manager ops `FUN_00442470`, `FUN_00443180`,
  `FUN_00443300`, `FUN_00443730`, nav-manager family `FUN_00451350`,
  `FUN_004515d0`, `FUN_00453880` (SetFocusedItem). I.e. the 8 slots carry
  the BC reveal/dissolve line surfaces and manager overlay fragments —
  the class of the two 4-px marks at x≈540/690 y48-58 (exact art/coords are
  script-driven; only the mechanism is engine-static).
- **Port note**: the plain-blit residual (panel rims, ~2153 px on snap_003)
  maps to the mode-1 α-table text blend and the 0x40 punch-through pass —
  port needs the α-table blend (table `+0x1ac` = per-pixel text alpha) and
  the dual-pass child sandwich to be pixel-exact on translucent panel rims.

## 17. res==2 slice-end parks and async-completion pushes (Grp2.0x90)

`scrmsg._bp` and other code images carry a 0x10 DSC header (offset=0x10):
VM image offset = file offset − 0x10. The opcode fetch (`FUN_0044c210`)
advances `next = old + 1` (thread+0x7c/0x80, code base +0x2c); opcode
handlers never write the IP fields (`FUN_00491010`/`FUN_0049be70`
verified).

Grp2 master 0x92 subop 0x90 (WindowDrawTextAsync,
`PTR_FUN_004fc768[0x90]` = `FUN_00491010`): pops 14 args, submits via
`FUN_0049be70` with async flag 1, returns 2 (end slice) without pushing.
The slice-end runner `FUN_0046d6c0` loops opcode handlers until one
returns non-zero, then stores state text — it pushes nothing. The async
manager delivers the return push in a LATER SLICE of the same thread,
before the next fetch. Traced row order after a 0x90 park:
`PUSH <return>` → `R8 <opbyte>` (fetch) → `EXEC <op>`.

Port replay alignment (src/engine.c, src/thread.c): a res==2 park keys on
the thread's first own trace row of ANY type (`Thread_t.resumeTraceIndex`;
the scheduler holds the thread until `VendorTraceIndex` reaches it), and
the dispatch head adopts the thread's own PUSH rows onto the eval stack
(`Thread_PushStackRaw`) before the fetch — matching the vendor's
deferred-completion order. The keyed RELEASE must also clear `waitTicks`
(engine.c scheduler): once the cursor sits ON the resume row, the parked
thread is the only row producer, so any remaining hold just stalls the
cursor until the starvation counter fires (title_click_btn2_adv,
2026-10-08: scrmain parked in Grp2.0x90 with ~1500 ceiling ticks left
when its 9-second deferred PUSH row arrived).

Park hold units (2026-10-10, fresh unscripted capture
traces/20261010_005459): the old `waitTicks` fallback ceiling counted ROWS
of the park's repeat thread (arm: `parkTicks-1`) but drained one unit per
SCHEDULER PASS — a unit mismatch. On that capture thread 1 (vendor 2)
parked in Grp0.0x28 at cursor 12.58M with key row 24.77M (vendor EXEC at
5.469 s, completion PUSH 13/0 at 7.000 s = arm + 1531 ms); the ceiling
expired at cursor 23.69M, the port's 1500 ms transition timer then pushed
at arm + 1500 ms = 6.969 s — 31 ms of trace time before the vendor row —
and the fetch compare desynced fatally (10 fatals, deterministic across
runs and bias-independent). Fix: the ceiling is no longer drained while
the cursor still moves. The hold aborts only on a FROZEN cursor
(`resumeStall` passes > 100000 with `VendorTraceIndex` unchanged —
covers a genuinely unreachable key row while other threads keep ticking),
and the keyed release remains the authority. The legacy ceiling path now
only covers zero-row parks (`waitTicks <= 0` at arm).


### Offline differ (`tools/oracle/trace_differ`) — sorting and noise classes (2026-10-04)

The differ stable-sorts both per-thread streams by `(tick, type)` before the
merge. The sort is required: traces are execution-ordered and the R8 fetch
(type 1) precedes EXEC (type 0) within a tick, so the raw key sequence is not
sorted; an unsorted merge mislabels every row after the first structural
divergence (repro: one extra vendor PUSH plus one EXEC value diff reported
as 3 VENDOR-ONLY + 2 PORT-ONLY rows). `--thread N` (or `--all`, which
loads each log once and diffs every thread id present on either side) is
mandatory when a log carries more than one thread id — cross-thread ticks
collide and pair unrelated rows (the tool refuses otherwise).

Expected one-sided classes on an otherwise-conformant replay (do NOT read
these as defects):

- `VENDOR-ONLY PUSH` at Grp2.0x90 resume points: the dispatch head adopts
  async-completion pushes via `Thread_PushStackRaw`, which deliberately
  does not own-log (the row is already consumed at the dispatch head,
  `src/thread.c` "Stack store only").
- `VENDOR-ONLY` runs wherever the replay printed "skipping N vendor entries
  the port did not produce" (handler push/pop contract gaps, non-fatal).
- `VALUE-DIFF` on PUSH/POP rows the runtime replay ADOPTED — environment-
  dependent values (wall clock, saved-data, font metrics) and genuine
  defects land in this class; it is the no-masking oracle STRICT mode
  defers to (`src/thread.c` STRICT PUSH comment).

The binary loader mmaps the OBGTRACE file (a full capture is ~4.5 GB); the
sorted working copy plus scratch is the only large allocation.

## 18. Per-manager hit test: world base + replay cursor feed (2026-10-06)

Vendor `FUN_00451160` (manager step) compares the CLIENT cursor against item
rects that live inside the manager's window object (`this+0x28` container,
rect via item vt+0x24). For a window bound to a top-level full-canvas screen
the container origin is (0,0), so window-local tables hit-test in client
coords unchanged. For a window attached as a SLAVE (`Grp1.0x3E
AttachSlaveObject`) the container origin is the master position plus the
attach offset — window-local tables then only hit-test in WORLD coords.

Concrete case (title_click_btn1, capture ~27.6 s): the 15-button strip is
manager id 0x0E on window `0xB0000001` (502x172), attached
`AttachSlaveObject(master=0xB0000000, slave=0xB0000001, 486, -36)` with the
master at SetObjectPosition(120,581) → world base (606,545). Item 1 local
rect (79..128,142..170) is live (685..734,687..715); the physically drifting
capture cursor crossed it at (686,684)→(699,700), producing the hover
0x10000001 / focus 0x10000002 enqueue pairs the port used to miss. The title
manager (id 9) binds the 1280x720 full-canvas screen at (0,0), so its local
tables stay local — both managers match one rule: `hit = clientCursor −
screenWorldPos`, where world pos = master pos + attach offset (one level) or
the screen's own x/y when unattached.

Port implementation (revised 2026-10-11):

- `Renderer_GetSlaveWorldPosition(renderer, screenId, &x, &y)` — master
  position + attach offset for screens with a `masterObject`, (0,0) for
  unattached screens (the screen's OWN SetObjectPosition is NOT part of
  the base).
- `Window_PollManager` subtracts the base once for the hover hit, the
  focus hit, and the decide-report delta.

  The revision: the first implementation subtracted the screen's own
  position too, which broke the title SYSTEM BAR (window 0xC0000000 at
  (120,581), unattached): its item rects are stored in FRAME coords
  (x 593-1263, y 599-693 — the visible bar), so the subtraction moved
  every probe off every rect and the click decide never fired (free-run
  hung in an endless `[Thread 1]: GetManagerStatus(id=N)` poll, since
  the released 0x5C wait fell into the poll loop — see Sys0_Grp0.md
  0x5C). Rule: rect basis is FRAME for unattached windows, window-local
  only for attached slaves.

### Replay cursor feed (unscripted physical motion)

Under replay the scripted input file only carries the scripted click; the
capture box cursor kept DRIFTING afterwards (640,646) → (1454,1337) over
~12 s, and that unscripted motion is observable only through vendor
`Sys0.0x08` cursor reads. `Opcode_Sys0_GetCursorPos` therefore reads back the
adopted push pair (post-adoption; wrap-safe stack indices) and, when it
differs from engine state, updates `engine->mouseX/mouseY` and calls
`Window_EngineFramePoll` synchronously — the vendor's UI thread reads the
cursor and steps its manager per frame, so hover/focus edges land on the same
trace tick, before the polling script's next drain. Guarded by
`VendorTraceTotal`; live mode is unaffected (values equal own state → no-op).

Result (build 1800): thread 19 diff collapses to clock-only rows
(vendor_only 8→0, counts equal); all four hover and four focus deliveries,
the a=1 / a=-1 field reads, and the 0x10000006 companions match tick-for-
tick. Adopt count drops 14976→14251 because subsequent 0x08 reads now push
the fed-back vendor value natively instead of being adopted.

### `title_click_config` re-capture (build 1830, 2026-10-07)

Fresh vendor capture with the current tree (post Sys0.0xC1 DecodeSdcRecord +
Strlen-taint replay mechanism + 0x35 decompressed-size fix), scenario
`title_click_btn6_snaps.txt` (park 5,5; snap1 idle; hover btn6 1120,646;
snap2 lit; click 16.5 s; snaps 3-5 = config open/settled/leave-hover).
134,979,191 entries, 5 snaps, 8 resolved events. Replay: **COMPLETE**,
fatal=0, strict-diffs=0, port-missing=0, starved=0, adopt=19582, 27/27
text draws. Frame compare (`--vendor-crop 0,0`): snap_002 **0.00 % over
tol, maxdiff 1**; snaps 3-5 (config screen) **0.19 % over tol, mean|d| ≈
0.14** — the historical residuals (caption band, warm block, knob tracks)
are gone. snap_001 = the open boot-era white-canvas class (99.13 %, same
class as title_click_btn1 snap_001; see Renderer_Present_Chain.md §5.0c
"Remaining 99.13 % class"). Trace: `tools/oracle/traces/title_click_config/`.

### `title_click_btn2_adv` capture (build 1871, 2026-10-08)

45 s vendor capture, scenario `tools/oracle/scenarios/title_click_btn2_adv.txt`
(park 5,5; snaps at 12/16/19/24/30/41 s; clicks: btn2 736,646 @16.5 s
(データを選んで再開 load-data), 640,360 @25 s (save/advance — puts the game
into the message window), 1050,600 @36 s (advances the dialogue; message ink
1696 px → 3906 px). 487,296,044 entries (9.75 GB bin; CSV 12.5 GB). Replay:
**COMPLETE**, fatal=0, strict-diffs=0, port-missing=0, starved=0, adopt=33173,
6/6 text draws. Frame compare: snap_001/002 **0.00 %**; snap_003/004 99.13 %
(boot-era white-canvas class, §5.0c "Remaining 99.13 % class"); snap_005 72.59 % and snap_006
82.37 % (message-window composition era — open decomposition item A2). This
capture exposed and fixed the keyed-release starvation above: the vendor's
scrmain (snooper tag 2) ran TWO Grp2.0x90 calls at ~26.97 s and 27.016 s; the
second's deferred completion push lands 9 s later (tick 1821319, t=36.063 s,
released by the 36 s click) while the port's scrmain parked in the handler
(FUN_00491010 always returns 2 after FUN_0049be70 arms the CProcDspMsgEx wait
task via FUN_0044c3f0). Trace: `tools/oracle/traces/title_click_btn2_adv/`
(bin staged at `/home/khoi/trace_stage/`, `TRACE_STAGE_DIR` override).

### Evidence hygiene for this class

- RC32/constant-pool rows carrying event codes (0x10000002, 0x10000006) are
  comparison LITERALS loaded from the constant table, NOT buffer reads —
  874/874 such rows "matched" while the deliveries were actually missing.
  Real delivery evidence is only the 0x08-op typed-read PUSH rows.
- Diff-noise classes to exclude before hunting manager bugs: Sys0.0x04
  wall-clock ms, Sys0.0x0C sec/ms, thread-22 timer pairs, per-thread 0x8004
  monotone counters, thread-3 0xA0 flanks at ticks 24386/24652 (pump
  latency), and the 0x8008 cursor-read adoptions themselves.
