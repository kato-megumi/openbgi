# Function Coverage — amachoco.exe (every function accounted)

Generated 2026-09-22. Full per-function ledger: **`Function_Inventory.md`** (6455 rows).
Method: Ghidra function-list + call-graph dumps (`DumpAllFunctions.java`, `DumpFunctionCallers.java`
in `C:\Users\khoi\ghidra_scripts\`, outputs in `tmp/functions_amachoco.txt` / `tmp/callers_amachoco.txt`)
joined against the cited-VA set extracted from `docs/**.md` (regexes `FUN_XXXXXXXX`, `0x00XXXXXX`,
`0x4XXXXX`; filtered to `.text` 0x00401000..0x004ef5ff → **1376 distinct cited text VAs**).

## Totals — every one of 6455 functions in exactly one bucket

| Accounting bucket | Functions | Evidence |
|---|---|---|
| **doc-anchored (entry)** — entry VA cited in docs | 1228 | exact VA match |
| **doc-anchored (body range)** — a cited VA falls inside the body (function quoted at an internal anchor) | 48 | cited VA ∈ (entry, end) |
| **doc-family** — not itself cited, but a transitive callee of doc-anchored code (call-tree BFS from the 1276 roots) | 1120 | call-graph reachability |
| **symbol-named** — non-`FUN_` name recovered by Ghidra: RTTI class methods (`~X`, `operator=`), CRT runtime (`_strcoll`, `Catch@…`, `guard_check_icall`), usage-named callbacks (`lpDialogFunc_*`, `lpStartAddress_*`) | 1008 | symbol table |
| **thunk** — mechanical `jmp` thunks; each target is itself accounted | 49 | name `thunk_*` |
| **separate component** — anonymous, not reachable from documented call trees | 3002 | see gap section |
| **Total** | **6455** | |

Behavior-level claim unchanged: every statically decodable behavior has a documented contract with a
cited VA (`bgi_reverse_engineering.md` §10). This census adds the function-level ledger.

## Per-region breakdown

| Region | total | doc-entry | doc-body | thunk | named | uncited (of which: no direct callers / doc caller / undocumented callers) |
|---|---|---|---|---|---|---|
| R1 blit/graphics 0x0040-0x0041 | 490 | 160 | 0 | 2 | 4 | 324 (29 / 73 / 222) |
| R2 objects/transition 0x0042-0x0044 | 1367 | 262 | 8 | 0 | 17 | 1080 (238 / 199 / 643) |
| R3 input/window/render 0x0045-0x0046 | 878 | 245 | 12 | 32 | 8 | 581 (118 / 119 / 344) |
| R4 file/platform/opcodes 0x0047-0x0049d | 1385 | 359 | 22 | 9 | 14 | 981 (666 / 87 / 228) |
| R5 sound/movie engine 0x0049e-0x004c71 | 774 | 177 | 5 | 2 | 60 | 530 (129 / 85 / 316) |
| R6 libs/CRT zone 0x004c72-0x004ef5 | 1561 | 25 | 1 | 4 | 905 | 626 (299 / 22 / 305) |

Uncited totals: 4122 = 585 with ≥1 documented caller + 1120 more doc-family (transitive) + 3002
separate-component. Zero direct callers ≠ dead: such functions are reached through vtables, callback
registrations, worker-thread entry points, or message dispatch — the dominant case in R4 (666; e.g.
opcode-layer helpers and thread entries) and R6 (299; CRT/lib internals).

**2026-09-22 delta**: Grp0.0xF1-0xF3 handlers documented in Sys0_Grp0.md. Only 0x0048b500 (0xF1)
was truly uncited before — R4 uncited 981 → 980; 0x0048b520/0x0048b540 previously had this ledger's
own rows as their only "cites" (weak), now spec-documented; callees 0x0049a290/0x0049a2e0 were
already cited. The 3002 residual is attributed per the cluster-resolution table below. No other
counts moved (no new doc anchors).

**2026-11-28 delta**: the opcode re-port wave (109 registrations, `Port_Backlog.md`) cited
no new text VAs — its contracts re-pin rows that already cite their handlers — so no bucket
counts move. The same day's spec corrections (Sys0_Grp0 0xC6/0xC8/0xCF, Sys1
0x1D/0x2C/0x2D/0x32/0x39/0x3D/0xD0-0xD5/0xEA, Master 0x45, Grp2 0x1B/0x31, Ext0, Ext1)
re-read existing citations and add none.

## The residual 3002 — what they are, where they live

By region: R2 643+238 of its 1080, R4 894 of 981, R6 604 of 626, R3 462, R5 445, R1 251 (undocumented-callers + no-caller columns).

Attribution of the mass (evidence, not guesswork):
1. **R6 (604)** — statically-linked libvorbis/libogg + CRT + DirectShow internals. Zone already
   anchor-mapped (RTTI_Class_Inventory.md §12: vorbis ≈ 0x004b5xxx+, CRT C++ EH `0x004c9f0a`,
   DirectShow COM `0x004ce..0x004d5`, CRT math `0x004da+`, CRT support `0x004ec+`). Per-function
   attribution is region-level only — the vorbis↔engine-audio interleave is `[UNVERIFIED]`.
2. **R2/R5 RTTI class islands (1479 no-caller functions binary-wide)** — methods of the 162 named
   classes (`CProc*`/`DCTE*`/`DCParticle*` …, RTTI_Class_Inventory.md §11). Class↔ctor binding
   RESOLVED 2026-09-22: **110 engine classes fully bound** (TD → COL → vtable → ctor writesites;
   RTTI_Class_Inventory.md §11.1-11.5, 5 batch runs; 114 vtables / 1620 slots in
   Class_VTable_Slot_Map.md) — the rest of the 162 TD names are library/runtime classes
   (§10: MSVC CRT `type_info`/`std::*`, no-RTTI libogg/libvorbis attributed by exports) or
   DirectShow base classes where the name IS the attribution. Per-method bodies of the zoo
   remain open (census item 7).
3. **Engine families with contract-level docs but uncited leaves** — biggest contiguous clusters
   (start, anonymous-function count): `0x0047f3f0` (117), `0x004ca560` (92), `0x004215b0` (69),
   `0x004d0b10` (67), `0x0046c0a0` (58), `0x00423c20` (54), `0x004414a0` (52), `0x004cdf10` (51),
   `0x00482670` (48), `0x00417ec0` (41), `0x004b6a70` (41), `0x00483940` (34), `0x004cf580` (34),
   `0x0048a6d0` (32), `0x00444630` (31). This is the concrete documentation queue, ordered by mass.

### Cluster queue RESOLVED 2026-09-22 (decompile + subtable-join evidence)

| Cluster (count) | Identity | Evidence |
| :--- | :--- | :--- |
| `0x0047f3f0` (117) | **VM opcode-handler entry block**: 72 master-table handlers (opcodes 0x20-0x7F, jump table 0x00526610) + 45 Ext1 (0xC0) subtable handlers; all thin glue stubs (PopStack 0x0044c2e0 / resolve 0x00498dc0 / impl call / PushStack 0x0044c300 / throw 0x00401f00+0x0046efd0) | master/subtable xrefs (0x00526690→0x0047f3f0 etc.); dispatcher `FUN_004825c0` decompile; count 72+45=117 exact; port `src/opcodes_ext1.c` cites match. **Correction 2026-10-11**: table 0x00526610 is indexed by the full opcode byte from 0x00 (xrefs `FUN_00497a70`/`FUN_0046d6c0`), so this block holds only the stubs from op 0x20 up; the 0x00-0x1F stubs sit below it (0x47EE80+) and the 0x60-0x7F stubs above (0x480220+); `FUN_004825c0` is the Ext1 (0xC0) family dispatcher, not the main dispatcher. Per-op contracts: specs/Master_Ops.md; the 45 Ext1 handlers here (0x480DE0-0x482560) → specs/Ext1_Ops.md |
| `0x00482670` (48) | **Eval0 (0xD0) subtable handlers** (49 slots in span) + Eval0 dispatcher `0x004838d0` at tail | subtable join 0x004FB768; identity stands — but "every handler VA already cited" is REFUTED by the 2026-10-11 scan (5/50 cited), see Census refresh. **Correction 2026-10-11**: contracts for all 50 slots now in `specs/Eval0_Ops.md` (three subsystems: GrdFldMngr / SpcMngr / SLGEvaluator workers) |
| `0x00483940` (34) | **Ext0 (0xB0) subtable handlers** (50 slots in span) | subtable join 0x004FBB68; identity stands — "all 50 cited" refuted by the 2026-10-11 scan (10/51 cited), see Census refresh |
| `0x0048a6d0` (32) | **Grp0 (0x90) handler block** (33 slots, 0x9D-0xF1 range) | subtable join 0x004FBF68; the ONE undocumented handler = **Grp0.0xF1 `0x0048b500`** → now documented in Sys0_Grp0.md (with 0xF2/0xF3, whose handlers were cited only by this ledger) |
| `0x004ca560` (92), `0x004cdf10` (51), `0x004cf580` (34), `0x004d0b10` (67) | **Statically-linked DirectShow base-classes** (CEnumMediaTypes ctor `CEnumMediaTypes::vftable` literal at 0x004ca560; IQualityControl::SetSink; CDrawImage/SetRepaintStatus; CBaseList dtor family) | head decompiles + named neighbors (CompleteConnect/EndOfStream/HaveCurrentSample); zone attribution per project convention — identity proven, byte-identity to upstream NOT verified |
| `0x004b6a70` (41) | **libvorbis decode internals** (partition-class division cascade with L/R buffer alternation + tail reverse copy = coupling/residue path) | head decompile `FUN_004b7960` structure; zone per RTTI_Class_Inventory §12 |
| `0x004215b0` (69), `0x00423c20` (54), `0x00444630` (31) | **CProc* zoo class method bodies** — state-compare predicates, unnamed scalar-deleting-destructors, small accessors | head decompiles (FUN_00423c20/FUN_00444630 dtor pattern; FUN_004215b0 3-dword state compare) |
| `0x004414a0` (52) | **CProcSelectIcon family** (ctor stores `CProcSelectIcon::vftable` literal; registers input lists via 0x00478630/0x00478680/0x00478650 = Input_Event_Model §13 APIs) | head decompile with vftable literal |
| `0x0046c0a0` (58) | **Deferred-object manager wrappers** — 1:1 forwarders into FUN_0044a8e0 et al.; hit-test helpers (`FUN_0044a330(DAT_0053e968,…)` lookup + vt+0x34 rect + `FUN_0044aba0` hit test) | head + mid decompiles (FUN_0046c0a0, FUN_0046c100) |
| `0x00417ec0` (41) | **Blit transfer-mode router family** — fmt dispatch on `param[4]` (1/2) with inverted-α `0x100-param_4`, leaves FUN_00418240/FUN_00417f50/FUN_004180d0 | head decompile; cross-ref Blit_Transfer_Modes.md |

Net: of the 15 queued clusters, 10 close as *already-cited opcode handlers* (their VAs are in the
docs' opcode tables — the census's anchor-only counting hid this) or *third-party library zones*;
4 close as identified zoo/wrapper families (bodies still open per census item 7); **one true doc gap
found and closed**: Grp0.0xF1/0xF2/0xF3 (see Sys0_Grp0.md).

## Caveats (honest limits of this census)

- Cited-VA matching overstates prose coverage: a VA may be cited as a data anchor or callsite, so
  "doc-anchored (entry)" functions are at least named, most with full contracts; body-range matches
  (48) are weaker evidence (an internal line was quoted, not necessarily the whole body).
- Call-graph reachability uses Ghidra's direct-call edges only; indirect dispatch (vtables, function
  pointers, `QWORD PTR [reg]` calls) is exactly what lands functions in "no direct callers" — that
  bucket is dispatch-reached, not unreachable code.
- R6 per-function attribution is by zone + recovered symbol; the exact engine/vorbis boundary is not
  proven (interleave `[UNVERIFIED]`, RTTI_Class_Inventory.md §12).
- Deltas vs the Ghidra statistics panel (5438 auto-named / 65 thunks there vs 5381+57 here): the
  ledger counts names as dumped per-function; totals reconcile at 6455 either way.

## Census refresh 2026-10-11 — citation rescan + full subtable join

Method: all 32 `docs/**.md` scanned for bare `0x` VAs and `FUN_` names (the ledger itself
EXCLUDED — the uncited≠undocumented trap); joined against the 6455-row ledger. All 10 family
subtables re-dumped full 0x400 straight from the binary (Ext3 `0x004FAF68`, Ext1 `0x004FB368`,
Eval0 `0x004FB768`, Ext0 `0x004FBB68`, Grp0 `0x004FBF68`, Grp1 `0x004FC368`, Grp2 `0x004FC768`,
Snd0 `0x004FCB68`, Sys0 `0x004FCF68`, Sys1 `0x004FD368`) plus the master table `0x00526610`;
every populated handler VA joined against the citation set. All arithmetic tool-computed.

Headline: docs now cite 3483 distinct VAs; **2337 ledger rows are doc-anchored** (1425
ledger-yes + **912 newly cited** since the 09-22 ledger — the BC/message, transition, keyframe,
window-composite and child-slot decodes). The 4118 never-mentioned rows decompose exactly:

| bucket | rows | disposition |
| :--- | ---: | :--- |
| CRT/SEH/ATL/libs zone `0x4c9a50-0x4ef3f0` | 1844 | third-party, flank-proven (`Unwind@`/`Catch@`/`__SEH_epilog4`/`__security_init_cookie`/`CAtlBaseModule` neighbors on every cluster) — no per-function docs warranted |
| dispatch-table handlers | 575 | per-family table below; 264/839 slots had stated contracts, 360/839 after the 2026-10-11 MASTER closure, 405/839 after the same-day Eval0 closure, 449/839 after the Ext1 closure, 490/879 after the same-day Ext0 closure (denominator reframe — see correction below), 511/879 after the same-day Grp2+Ext3 closure, 579/879 after the same-day Sys1 closure, 629/879 after the same-day Grp1 closure, 753/879 after the same-day Sys0 closure, **879/879 after the same-day Grp0 closure (full closure — every populated slot contracted)** |
| engine remainder (non-table, non-CRT) | 1706 | 924 separate-component (CProc zoo / wrapper families, see 09-22 resolutions) + 782 already-attributed (680 doc-family, 39 thunk, 35 symbol-named, 28 doc-anchored-body) |

Per-family opcode contract coverage (cited = a spec states the op's contract; total = populated
slots in the binary dump):

| family | base | cited/total |
| :--- | :--- | :--- |
| MASTER `0x00-0x7F` | `0x00526610` | 4/60 → **100/100** (see correction below) |
| Ext3 `0xE0` | `0x004FAF68` | 2/9 → **9/9** (see correction below; the old 2 counted family-level citations only) |
| Ext1 `0xC0` | `0x004FB368` | 1/45 → **45/45** (see correction below) |
| Eval0 `0xD0` | `0x004FB768` | 5/50 → **50/50** (see correction below) |
| Ext0 `0xB0` | `0x004FBB68` | 10/51 → **51/51** (see correction below) |
| Grp0 `0x90` | `0x004FBF68` | 61/187 → **187/187** (see correction below) |
| Grp1 `0x91` | `0x004FC368` | 101/101 |
| Grp2 `0x92` | `0x004FC768` | 30/44 → **44/44** (see correction below) |
| Snd0 `0xA0` | `0x004FCB68` | 30/30 |
| Sys0 `0x80` | `0x004FCF68` | 58/182 → **182/182** (see correction below) |
| Sys1 `0x81` | `0x004FD368` | 80/80 |
| **total** | | **264/839 → 360/839 → 405/839 → 449/839 → 490/879 → 511/879 → 579/879 → 629/879 → 753/879 → 879/879** (MASTER, Eval0, Ext1, Ext0, Grp2+Ext3 closures, Sys1 closure, Grp1 closure, Sys0 closure, Grp0 closure, 2026-10-11; denominator reframed 839 → 879 — see Ext0 correction) |

Correction to the 09-22 resolution rows: the claims "every handler VA already cited in docs'
opcode tables" (Eval0) / "all 50 cited" (Ext0) / the MASTER+Ext1 "already-cited" closure are
refuted by the direct scan (4/60, 1/45, 5/50, 10/51). The cluster IDENTITIES stand; what the
docs enumerate is the family level (`bgi_reverse_engineering.md` dispatch table) plus per-opcode
contracts only for the cited subset. Per the repo's stated policy (deliberately not citing
mechanical wrapper glue) this is not a defect — but the 575 uncited slots are exactly the
opcodes with NO stated semantics, i.e. the work queue if a non-amachoco target (universal BGI
engine) needs them. Snd0 is the only family with 100 % per-opcode coverage. Biggest blocks:
MASTER basic-command ops (0x41-0x7b range), Sys0 system ops, Grp0 graphic ops, Sys1 display/
window ops, Eval0 expression ops. *(2026-10-11: MASTER and Eval0 since closed — see the two
corrections below.)*

**Correction 2026-10-11 — MASTER row reframed and closed.** The row "MASTER
`0x20-0x7F` … 4/60" used a wrong opcode range: table `0x00526610` is indexed by the
full opcode byte (xrefs `FUN_00497a70+0x10a` and `FUN_0046d6c0+0x2d`), so the
populated slots are 100, not 60 — 60 core ops (0x00-0x5F region), 30 mem/string/
debug ops (0x60-0x7F), and the 10 family dispatchers (0x80-0xFF). The earlier "4
cited" counted only contract-bearing mentions; the other 96 were address-only
ledger/inventory citations. All 100 slots now have stated contracts in
`specs/Master_Ops.md` (per-op handler VA + stack effect + impl VAs + port
cross-reference), so MASTER joins Snd0 at 100 % coverage and the totals move
264/839 → **360/839** (uncited work queue 575 → 479). The "Biggest blocks" list
above predates the closure: MASTER is no longer an open block. Notable decode
results: ops 0x64 (pattern fill), 0x65 (bounded binary search), 0x77 (config
query), 0x7c (selection dialog) have no port counterpart; 0x69 compares
codepage-autodetected wide chars vs the port's byte strcmp; 0x43 atan2 and 0x7e
clipboard-set are present in this binary while the port registers both only from
GEN_1_69_472 (`src/ops_base.c` — tags documented as suspect, code untouched).

**Correction 2026-10-11 — Eval0 row closed.** All 50 populated slots of subtable `0x004FB768`
now have stated contracts in `specs/Eval0_Ops.md` (per-op stack shape in push order, impl VAs,
status-translator mapping, port cross-ref). The family is three RTTI-named subsystems behind one
opcode: `DCTELgclGrdFldMngr` (ops 0x00-0x2D), `DCTELgclSpcMngr` (0x40/0x41 + 0x60-0x7B), and
`DCTESLGEvaluator` worker threads (0x80-0x8E, async protocol with 0x834-byte payload rows).
The port registers the dispatcher but fills the table empty (ops_base.c:1199) — every D0 op
throws `MSG_UNDEF_EVAL`, so the spec is a port backlog, not a delta audit. Totals move
360/839 → **405/839** (work queue 479 → 434); Eval0 joins MASTER and Snd0 at 100 %. Method-body
internals (`FUN_0045B2C0`…`FUN_0045F700`, `FUN_00461220`…`FUN_00461750`) remain out of scope.
The "Biggest blocks" list drops Eval0; remaining open: Sys0 (58/182), Grp0 (61/187), Sys1
(12/80), Grp1 (51/101), Grp2 (30/44), Ext0 (10/51), Ext1 (1/45), Ext3 (2/9). *(2026-10-11
addition: Sys1 since closed — see the correction below.)*

**Correction 2026-10-11 — Ext1 row closed.** All 45 populated slots of subtable `0x004FB368`
now have stated contracts in `specs/Ext1_Ops.md` (handler VAs re-verified against the table
dump after 31 rows initially carried unverified addresses — every VA in that spec is now
dump-checked). The family = particle screens (0x00-0x2D), rain screens (0x40-0x4F), a
vendor-only `CSpline` object family (0xC0-0xC3), and the "bwef" wind-table loader (0xF0).
Port cross-check: 38/45 registered, identical arg counts; 7 vendor-only ops (0x06, 0x1A,
0x1B, 0xC0-0xC3); deltas: 0xF0 pushes `out,&count` FIRST (port pops them last — script-visible
stack-layout delta), 0x20/0x28 error-code plumbing differs (vendor 6/0xA vs port 5/6, both
throw), 0x1F mode-2 has no vendor gen gate. Totals move 405/839 → **449/839** (work queue
479 → 390 across the three same-day closures); Ext1 joins MASTER, Snd0, Eval0 at 100 %.
Remaining open: Sys0 (58/182), Grp0 (61/187), Sys1 (12/80), Grp1 (51/101), Grp2 (30/44),
Ext0 (10/51), Ext3 (2/9). *(2026-10-11 addition: every remaining family since closed — see the
corrections below; the ledger finished the same day at 879/879.)*

**Correction 2026-10-11 — Ext0 row closed.** All 51 populated slots of subtable `0x004FBB68`
now have stated contracts in `specs/Ext0_Ops.md` (every handler VA dump-verified on write —
a machine diff of the spec against the table dump reports zero mismatches). The family =
window/cursor ops (0x00-0x08), child windows (0x10-0x1C), the text entry control (0x20-0x2A),
message boxes and modal dialogs (0x80-0x8F), a vendor-only modeless-dialog + message-queue API
(0xA0-0xA3), the font registry (0xC0-0xC7), and the wallpaper op (0xF0). Port cross-check:
40/51 registered, identical operand counts; 11 vendor-only ops (0x06 cursor-visible query,
0x22 id store, 0x2A edit-mode selector, 0x83 global string store, 0x86/0x87 dialog variants,
0x8C selection-list dialog, 0xA0-0xA3 modeless dialog API). Deltas: 0xC7 operand order
reversed (vendor `face, fallback`; port `fallback, face` — script-visible), 0x18 pops the
colour and drops it vendor-side, 0x21 destroys the edit control where the port hides it.
Totals move 449/839 → **490/879**. Denominator note: 839 counted MASTER as 60 slots; the
MASTER reframe above makes the true population 879 (the per-family table above sums to 879),
so the true same-day chain is 360/879 (MASTER), 405/879, 449/879, **490/879**, and the uncited
queue is **389** — the 839-based queue chains in the earlier corrections (479 → 434 → 390 →
349) are each 40 low. Ext0 joins MASTER, Snd0, Eval0, Ext1 at 100 %. Remaining open:
Sys0 (58/182), Grp0 (61/187), Sys1 (12/80), Grp1 (51/101), Grp2 (30/44), Ext3 (2/9).
*(2026-10-11 addition: Sys1 since closed — see the correction below.)*

**Correction 2026-10-11 — Grp2 and Ext3 rows closed.** Grp2: the 15 slots without stated
contracts (0x00, 0x01, 0x10, 0x11, 0x15, 0x18, 0x19, 0x1C, 0x1D, 0x1E, 0x1F, 0x89, 0x8D,
0x91, 0x98) are now contracted in the "Grp2 closure" section of `specs/Grp2_Snd0.md`
(every handler VA dump-verified, machine-checked); `0x97`'s prior citation was the `Grp1.md`
cross-ref. The port registers all 15 (`ops_gfx2.c`): ripple/vec-dist definitions (0x00/0x01,
0x10/0x11), image-synth helpers (0x15, 0x18/0x19, 0x1F), bitmap text draws (0x1C/0x1D/0x1E),
window layer draws (0x89/0x8D), styled window text (0x91), and the private-code char image
(0x98, whose two "dropped" operands are register-passed — disassembly-proven, no delta).
Deltas: 0x1E has a vendor-only `0x80000000` throw arm; 0x00/0x01 throw on impl result `0x10`
where the port clamps zeros (trigger unverified). Ext3: all 9 slots of `0x004FAF68` contracted
in `specs/Ext3_Ops.md` — a gdb-slot debug + census-dialog family (object/thread/display-list
dialogs through `FUN_00467CC0`, slot poke/peek/dump/clear, save-data load/store with a shell
folder or special-path root). The old "2/9" counted only family-level citations (dispatcher +
subtable); zero ops had contracts. The port fills `vm_optable_E0` empty
(`ops_base.c:1200`) — backlog, like Eval0. Totals move 490/879 → **511/879** (queue 389 →
368); Grp2 and Ext3 join MASTER, Snd0, Eval0, Ext1, Ext0 at 100 %. Remaining open: Sys0
(58/182), Grp0 (61/187), Sys1 (12/80), Grp1 (51/101). *(2026-10-11 addition: Sys1 since
closed — see the correction below.)*

**Correction 2026-10-11 — Sys1 row closed.** All 80 populated slots of subtable `0x004FD368`
now carry stated contracts: the 13 previously documented ops (`0x00`, `0x07`-`0x09`, `0x30`,
`0x31`, `0x44`, `0x60`, `0x61`-`0x63`, `0xB8`, `0xB9` — cited from
`bgi_reverse_engineering.md` §3/§9.2, `Platform_Behaviors.md`,
`Font_Text_Engine.md`) plus the 67 newly decoded in `docs/amachoco/specs/Sys1_Ops.md`
(all 67 handler VAs + primary impl VAs machine-diffed against fresh dumps, 0 mismatches).
Highlights: environment queries (`0x0A`-`0x11` CPU/adapter/OS/memory/desktop), point-track
define/sample (`0x16`/`0x17`), the 36-entry table store (`0x1B`), text sniffer `0x27`,
name-registry family `0x28`-`0x2B`, archive timestamps `0x2C`/`0x2D`, disk/volume/drive ops
(`0x32`, `0x36`-`0x38`), the common file-open dialog (`0x38`), second fire-and-forget
CreateThreadSized `0x48` (same error strings as `0x44`), PrintScreen hotkeys `0x69`,
gdb 3.00 parse `0x80`, UTF-16 split `0xB7`, async stream-object API `0xD0`-`0xD5`,
named-mutex guard `0xEC`/`0xED`, elevated relaunch `0xE0`, the installer object
`0xF2` (DCProcInstallation, arms a wait, returns 2). Deltas: `0x00` vendor accepts code
pages 50..0xEA80 (port only 0/1), `0xF7` operand order reversed (vendor
`folder, name, target, args`), port-only `0x66`/`0x67` have no slot in this binary.
Sys1 joins the 100 % families. Cited 511/879 → **579/879** (+68; queue 368 → 300).
Remaining open: Sys0 (58/182), Grp0 (61/187), Grp1 (51/101). *(2026-10-11 addition: all three since
closed — see the corrections below; the ledger finished the same day at 879/879.)*

**Correction 2026-10-11 — Grp1 row closed.** All 101 populated slots of subtable
`0x004FC368` now carry stated contracts. The census's 51 = 47 `Grp1.md` contract headers +
`0x3E` (`bgi_reverse_engineering.md` §5 stack contract) + `0xB8`/`0xBA`/`0xBF`
(`Input_Event_Model.md` §7 contract table) — verified by adjudicating all 58 pattern
mentions (the `0x19`/`0x1F`/`0x8B`/`0x8C`/`0x94`-`0x96` mentions are field-writer notes,
not contracts). The remaining 50 are decoded in the "Grp1 closure 2026-10-11" section of
`Grp1.md`: all 50 handler VAs + direct impl VAs machine-diffed against fresh dumps
(0 mismatches). Highlights: the vector-deform family `0x10`-`0x19`, resample/duplicate/gray
`0x1C`/`0x1F`/`0x1E`, the bg-layer setter cluster `0x40`-`0x4A`, the effector family
`0x64`-`0x68`, the window cursor ops `0x89`-`0x8E` (`0x8D` pushes 3), and the text stack
`0x90`-`0x9D` (`0x90`/`0x92` return **2** = async wait; `0x9C`/`0x9D` push the written
count; ruby dictionary at `0x52EFF0` served by `0x94`/`0x95`/`0x96`). Port cross-check:
49/50 registered; the only unregistered op is `0x3D` (`FUN_0044AC60`, vendor-only); no
operand-order deltas (`0x98`'s apparent 5-input delta is the GEN_1_58 `_158` variant; the
active GEN_1_64+ port op takes 6, matching vendor). Grp1 joins the 100 % families.
Cited 579/879 → **629/879** (+50; queue 300 → 250).
Remaining open: Sys0 (58/182), Grp0 (61/187). *(2026-10-11 addition: Sys0 since closed —
see the correction below.)*

**Correction 2026-10-11 — Sys0 row closed.** All 182 populated slots of subtable
`0x004FCF68` now carry stated contracts. Reconciliation of the census's 58: a fresh
contract-level join found **63** already contracted (28 `Sys0_Grp0.md` headers + `0x44`
(bgi RE §4) + the nine §3b bare-number headers `0x47`-`0x4B`/`0x88`-`0x8B` that
`Sys0.`-prefixed scans missed + the IEM/Archive_File/BGI_gdb_Save/Platform_Behaviors
contracts `04 08 0C 12 17 18 19 1D 30 34 58 5F 69 6A 80 81 A0 A1 A8 A9 AC C5 E2 E3 FB`);
mentions of `10 14 16 1A 45 46 94` were gate/global stores, name-drops, or a
registry-flush note — not contracts. The remaining **119** are decoded in
`specs/Sys0_Ops.md` (new file): all 119 handler VAs + direct impl callees machine-diffed
against fresh decompiles (0 mismatches; 14 Win32/disasm-form callees verified against the
raw stub text). Highlights: the reschedule-code map (0 continue; 1 blocking wait `0x50`;
2 async wait `0x54`/`0xC0`/`0xC4`; 3 switch `0x5E`; 4 thread exit `0x45` (a bare
`return 4` stub at `FUN_0045CC80`); 5 reboot `0x6B`; 6 exec-on-exit `0xE1`); system-area
read/write `0x82`/`0x83` (`DAT_0053E954` base, 1 MiB bounds); the history/backlog family
`0x90`-`0x97` (registry flush `FUN_004769B0`, cap errors 0x1F/0xFF/0x1FF) and rings
`0x98`-`0x9D`; the async SDC/DCFS encoders `0xC0`/`0xC4` (return 2); the launch/exit
chain `0xE0`-`0xE1` (impersonated launcher `FUN_0047DB60`; `0xE1` sets three globals,
`DestroyWindow`, return 6); and the installer/uninstaller shell `0xF0`-`0xFE`
(`0x65` Minimize_472 = USER32 `CloseWindow` — IAT slot `0x4F03B0`, PE-verified). Port
cross-check: **all 119 registered** — zero vendor-only ops in the open set; port-only
`0xEF` (MachineKeyXor) has no vendor slot; the 1.58→1.64 reshuffle (`0x63`-`0x66`) and
gen splits (`0x31`, `0x4C`, `0x80`, `0xDC`) match the vendor 1.669 slot bodies; no
operand-order deltas. Sys0 joins the 100 % families. Cited 629/879 → **753/879**
(+124; queue 250 → 126). Remaining open: Grp0 (61/187). *(2026-10-11 addition: Grp0 since closed —
see the correction below.)*

**Correction 2026-10-11 — Grp0 row closed (all 11 families at 100 %).** All 187 populated slots of
subtable `0x004FBF68` now carry stated contracts. Reconciliation of the census's 61: a fresh
contract-level join found **76** already contracted — 46 `Sys0_Grp0.md` contract headers plus 30
contract-grade mentions outside them (`0x00/04/05` RPC-render and capture contracts, `0x10/12/16/17`
BGI §5 bitmap block, `0x29` Transition_Engine factory row, `0x32` opacity cascade, `0x37` X/Y scale
pair, `0x1D` blend-0 convention note, `0x3F/0x50` class slot map, `0x80-83/86/88` window lifecycle,
`0x98-9D` transition subsystem, `0xBC/0xBF` IEM, `0xC4/0xC5` GDI+ codecs, `0xDE/E4/E5` group
containers); `0xD2/0xD3` are unpopulated slots inside the documented knob range and do not count. The
remaining **111** were decompiled and contracted in `specs/Sys0_Grp0.md` §"Grp0 closure 2026-10-11"
(machine-diff: 111/111 rows, VAs exact, every impl callee verified against the stub text). Highlights:
object-motion ops `0x20-0x24` all arm async via FUN_0049C6B0/FUN_0049C7A0 and **return 2**; `0x90`
TextOut and `0xA0`/`0xB0`/`0xB1` menus also return 2 on success; the sprite-mode trio `0x59/0x5A/0x5B`
(1.66 renumber: transform/wipe/ripple) and `0x51` sprite delete (op-bracket FUN_0046F200/220 pair)
match the port; **13 vendor-only ops have no port registration — `0x5D` (projection sprite,
FUN_0046C540) and the whole `0xC0-0xCF` image / tone-curve / encode block minus `0xC4/0xC5`** (BG-format
loaders `0xC0/0xC1/0xC6/0xC7`, composites `0xC2/0xC3/0xC8/0xCA`, tone-curve `0xCC/0xCD/0xCF`, encoder
`0xCE` with 0xFFFFFFFE "encode failed"); port gen splits (`0x17`, `0x59-0x5B`, `0x87`, `0x8A-0x8D`,
`0xF4`) match the vendor 1.669 slot bodies; no operand-order deltas. Grp0 joins the 100 % families.
Cited 753/879 → **879/879** (+126; queue 126 → **0**). **Every populated dispatch-table slot in all 11
families now has a stated contract**; remaining engine work is census item 7 (per-method docs for
non-table bodies), out of scope for the opcode ledger.

**Addition 2026-10-11 — port-side coverage audit of the upstream-shape tree.** The ledger states
vendor contracts; how many of them the reimplementation serves is a separate question. A machine
join of the `opset.c` 1.669 bits, the `ops_*.c` registration rows and the census dumps
(`Port_Backlog.md`): **0 opset-vs-census contradictions, 201-op port backlog** — vendor-populated
slots the engine stubs "not implemented" on the 1.669 profile, incl. the two whole families
upstream has not begun (Eval0, Ext3). The Grp0 vendor-only list above (13 ops) stands; the
pre-cited trio `0x92/0xC4/0xC5` left it the same day (`Transition_Engine.md` §12a).
*(Addition 2026-10-11, later the same day: MASTER ported down to `0x77` — `0x44 0x45 0x55-0x5B
0x5D-0x5F 0x64 0x65 0x7C` registered with disassembly-pinned contracts and a host smoke pass;
`0x77` blocked on the Sys0 `0x26`/`0x27` config-block cluster; `0x43`/`0x7E` gate-widened with
single-gen 1.669 rows per the census Finding. Backlog 201 → 186. This corrects the MASTER
correction's "no port counterpart" note for `0x64`/`0x65`/`0x7c`.)*
*(Addition 2026-11-28: `0x77` ported — the last MASTER op of the module-tree census.
`FUN_0044a200` reads the scene controller's per-family live-object counters, not game
config; the 2026-10-11 "blocked on the Sys0 `0x26`/`0x27` config-block cluster" theory
above was wrong (`Master_Ops.md` row 0x77 correction). Port: `Gfx_SceneCount` (gfxmgr.c)
behind `Opcode_SceneCount` (ops_base.c), gated `GEN_1_492..GEN_LAST` per the opset bits;
mnemonic `scene_count`. Same day, `0x44` `vec_len` followed into this tree
(`Opcode_VecLen`, ops_base.c, gated `GEN_1_573..GEN_LAST` — the opset's own birth),
leaving `0x45 0x55-0x5B 0x5D-0x5F 0x64 0x65 0x7C` of the MASTER set stubbed at 1.669.)*

### Engine remainder highlights (separate-component, biggest bodies, non-table, non-CRT)

`0x4632e0` (5616 B, R3), `0x40efd0` (3500 B, R1 blit), `0x414970` (2743 B, R1), `0x47b050`
(2483 B, R4, zero callers), `0x43f700` (1854 B, R2), `0x41a790` (1769 B, R1), `0x462b40`
(1744 B, R3), `0x44f730` (1735 B, R2) — 324 functions ≥ 200 B. These sit in the already-identified
zoo/wrapper families (09-22 resolutions); per-method docs remain out of scope per census item 7.
