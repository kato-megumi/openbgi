# RTTI Class Inventory (`amachoco.exe`)

Complete sweep of MSVC RTTI type-descriptor names (`.?AV` strings, `.rdata` `0x00526b98..0x005281a8`),
captured 2026-09-22 via Ghidra `search_strings(".?AV")` — **162 matches, no limit truncation**.
These names enumerate the engine's entire C++ object model; the binary ships with RTTI intact.

Type-descriptor VAs are the `.?AV` string addresses (the `type_info` object starts 8 bytes earlier).
To bind a class to its vtable: vtable[-4] = Class Object Locator → COL+0xC = type-descriptor pointer.

## 1. Audio engine — wave codecs & DSP chain (static, RTTI-bearing)

**Model/device layer**: `CWaveBoxModel` (0x00526be4), `CBurikoWaveBoxModel` (0x00526bc0),
`CBurikoWaveBoxPCM16Model` (0x00526b98), `CBurikoWaveBoxADPCM4Model` (0x00526c70),
`CBurikoWaveBoxHFADPCM8Model` (0x00526cc4), `CBurikoWaveBoxOGGModel` (0x00526d18),
`CWaveDevice` (0x00526c00).

**Static (in-memory) boxes**: `CStaticBurikoWaveBoxPCM16` (0x00526c1c),
`CStaticBurikoWaveBoxADPCM4` (0x00526c44), `CStaticBurikoWaveBoxHFADPCM8` (0x00526c98),
`CStaticBurikoWaveBoxOGG` (0x00526cf0).

**Streaming boxes**: `CStreamBurikoWaveBoxPCM16` (0x00526eb0), `CStreamBurikoWaveBoxADPCM4`
(0x00526ed8), `CStreamBurikoWaveBoxHFADPCM8` (0x00526f04), `CStreamBurikoWaveBoxOGG`
(0x00526f30), `CStreamBurikoWaveBoxOGGFileExchange` (0x00526f58; ctor `FUN_004c7f10`,
see Sound_Subsystem_Internals.md §8).

**Control**: `CWaveStreamCtrl` (0x00526f8c), `CWaveStreamCtrlEventListener` (0x00526e84).

**DSP object family** (`CDspObj*`, 24 classes — the mixing/effect graph):
`CDspObj` (0x00527418), `CDspObjBack`, `CDspObjBackB`, `CDspObjBackD`, `CDspObjBackDST`,
`CDspObjBackF`, `CDspObjBackGRD`, `CDspObjBackML`, `CDspObjBackMSC`, `CDspObjBackN`,
`CDspObjBackRPL`, `CDspObjBackRTT`, `CDspObjBackS`, `CDspObjBackSTR`, `CDspObjEffector`,
`CDspObjFilter`, `CDspObjGroup`, `CDspObjKnob`, `CDspObjLandscape`, `CDspObjMap`,
`CDspObjPrtclScrn`, `CDspObjRainScrn`, `CDspObjSprite`, `CDspObjVirtual`, `CDspObjWindow`
(0x00527418..0x005276e0, contiguous block). `Back*` = per-channel bus variants, each carrying
extra payload fields at its own offsets (BackML +0x14C count, BackRPL +0x15C/+0x160,
BackSTR +0x15E/+0x164, BackRTT/DST/... slot 23 custom dispatch) — slot bodies decoded
2026-09-22, see `Class_VTable_Slot_Map.md` ("archives, Back variants" contracts section).

## 2. Storage / stream I/O

`CStorageModel` (0x00526d40), `CInputStreamModel` (0x00526d5c), `COutputStreamModel`
(0x00526d7c), `CMemoryStorage` (0x00526da0), `CArchiveFileStorage` (0x00526dc0),
`CFileStorage` (0x00526e08).

## 3. DirectSound output

`CDSSpeakerModel` (0x00526e24), `CDSStreamSpeaker` (0x00526e44), `CDSStaticSpeaker`
(0x00526e64).

## 4. Statically-linked DirectShow base classes (strmbase-style, movie playback)

`CBasePin` (0x00527110), `CEnumPins`, `CEnumMediaTypes`, `CMediaSample`, `CBaseAllocator`,
`CCritSec`, `CMemAllocator`, `CRendererInputPin`, `CBaseInputPin`, `CMediaPosition`,
`CPosPassThru`, `CRendererPosPassThru`, `CAsyncOutputPin`, `CAsyncStream`, `CMemStream`,
`CBaseFilter` (0x00527ce4), `CBaseRenderer` (0x0052808c), `CBaseVideoRenderer` (0x00527ff0),
`CAsyncReader` (0x00527c40), `CMemReader` (0x00527cc8), `CUnknown` (0x00527c7c).
This is Microsoft's DirectShow **base-class library compiled in** — proves the movie path
(BF_Movie/BMV) renders through a DirectShow filter graph, not custom blitting.

## 5. Movie decode (`DCProc*` / renderers)

`DCMovieRenderer` (0x00527c5c), `DCVideoRenderer` (0x0052804c), `DCVideoImageSender`
(0x005280a8), `DCProcDecodeBMV` (0x00527dc8), `DCProcLoadBMVHeader` (0x00527e2c),
`DCProcLoadBurikoMV` (0x00527e50), `DCProcDecodeData` (0x00527de8), `DCProcReadBinary`
(0x00527e94), `YCBFMovie2` (0x00528188; BF_Movie container class — see Archive §4).

## 6. Engine core

`CBaseObject` (0x00527bc8), `CObjectManager` (0x00527760), `CProcedure` (0x00527780) —
the VM-driven "procedure" base — `CThread` (0x00527a98), `CThreadCtrl` (0x005273a4),
`CSpline` (0x00527a80), `CArchive` (0x00527400), `CRotateBuffer` (0x005273e4),
`CRotateBufferSecurity` (0x005273c0), `CMsgOut` (0x00527370), `CDebugMsgOut` (0x00527388).

**DirectX wrappers**: `CFileDX` (0x005276fc), `CFontDx` (0x00527714), `CFontManager`
(0x0052772c), `CMemoryDX` (0x00527748).

## 7. `CProc*` procedure family (script-driven actions/anims)

`CProcCtrlDspObj` (0x0052779c), `CProcCtrlDspObjBC`, `CProcCtrlDspObjSp`, `CProcDspMsg`
(0x00527808), `CProcDspMsgEx`, `CProcDspMsgExVE`, `CProcEncodeData` (0x00527860),
`CProcEncodeStruct`, `CProcUsingThread`, `CProcLoad` (0x005278c0), `CProcLoadBitmap`,
`CProcLoadSound`, `CProcSelectIcon` (0x00527938), `CProcSelectIconEx`, `CProcSelectItem`,
`CProcSelectItemEx`, `CProcSelectItemExBlink`, `CProcShakeDspObj`, `CProcShakeScreen`,
`CProcWaitTiming`, `CProcWaitTimingEx`, `CProcWaitWndMsg`, `DCProcImageSynth` (derived, 0x005278d8).
This family is the bulk of the "0x0042 anim internals" census region; class↔ctor↔region
binding is complete (§11 tables + `Function_Inventory.md` containers, 2026-09-22).

## 8. `DC*` application-layer classes

**Loading/preload**: `DCPrlddDtMngr` (0x00527dac), `DCProcPreloadBmp`, `DCProcLoadBurikoMV`,
`DCProcInstallation`, `DCProcRgstrSound`, `DCProcSetMusic`, `DCProcDecodeData`, `DCProcReadBinary`.

**Particles/effects**: `DCParticle` (0x00527d00), `DCParticleControl`, `DCParticleEnv`,
`DCParticleEnvAir`, `DCPFirefly` (0x00527d78), `DCPSnow` (0x00527d94).

**Infrastructure**: `DCArchiveComplex` (0x00527ac8), `DCCache` (0x00527ae8),
`DCDstrbtdPrcssng` (0x00527b00 — distributed processing/worker pool), `DCExclusionControl`
(0x00527b20), `DCFlag` (0x00527b44), `DCIndProc` (0x00527b5c), `DCIPIcon` (0x00527b74),
`DCIPIconEx` (0x00527b8c; the title-menu icon manager, see Input_Event_Model findings),
`DCInnerDspObjMngr` (0x00527ba8), `DCSleep` (0x00527ef4), `DCTChildThread` (0x00527f0c).

**Transition engine object model** (`DCTE*` — "TE" = Transition Engine, matches
Transition_Engine.md's `FUN_0043xxxx` objects):
`DCTELogicalField` (0x00527f6c), `DCTELgclFldMngr` (0x00527f2c), `DCTELgclGrdFld`
(0x00527f4c), `DCTELgclGrdFldMngr` (0x00527f8c), `DCTELgclSpcMngr` (0x00527fb0),
`DCTESLGEvaluator` (0x00527fd0 — "SLG" evaluator), `DCTraditionalVR` (0x0052802c).
`[INFERENCE: LogicalField/GrdFld/Spc = the per-object wipe masks and fields; SLG evaluator =
the easing/stepper class feeding FUN_0041f5d0]`

## 9. Window chrome / GDI+

`NCPainter` (0x00528148), `NCPainter32` (0x0052812c) — non-client-area painters (skinned
window frame), `GdiplusBase@Gdiplus` (0x005280cc), `Image@Gdiplus` (0x005280f0),
`Bitmap@Gdiplus` (0x0052810c) — GDI+ C++ wrapper (Platform_Behaviors.md §3).

## 10. Library/runtime attribution

- `type_info` (0x00526fac), `exception@std`, `bad_array_new_length@std`, `logic_error@std`,
  `length_error@std`, `bad_exception@std`, `bad_alloc@std` — MSVC C++ runtime (statically linked).
- libogg/libvorbis: **no RTTI** (C library) — attributed via credit string `0x005a4650` +
  `ogg_sync_pageseek` `FUN_004bf000` and the 7 named vorbisfile `ov_*` entry points
  (Sound_Subsystem_Internals.md §8.1).
- MSVC CRT: no RTTI — attributed via helpers (`__security_check_cookie`, `alloca_probe`,
  `__CxxThrowException`, math `pow`/`sin`/`cos` at `0x004da4e0`/`0x004e9680`/`0x004e8f50`).

## 11. Class ↔ code binding recipe + results (RESOLVED 2026-09-22: 108 targeted classes fully bound this sweep, 110 rows incl. 2 prior-session)

Slot-level census of all 114 vtables (1620 slots): **`Class_VTable_Slot_Map.md`** (443 doc-anchored
/ 1158 islands / 19 no-inventory; base-class virtual contracts decoded at its Observations section).

**Recipe** (validated on 108 classes, 5 batch runs): type-descriptor name @ `X` → TD base `X-8` →
`search_bytes` the 4-byte TD pointer (`X-8` LE) → exactly 2 hits per class (multiple-inheritance
bases can have more) → hits are Class Object Locator candidates (TD at COL+0xC) → `xrefs` on each
COL candidate → the DATA ref `V` with `vtable = V+4` wins (vtable[-4] = COL); candidates with no
xrefs are BaseClassArray residue → `xrefs` on the vtable → code DATA refs = vftable-store
writesites → containing functions = ctor / dtor-pattern pair (second fn of each class calls the
base teardown; some are 2-insn `MOV [ECX],vtable; RET` scalar-dtor stubs: `FUN_00455600`,
`FUN_00456e60`).

**Anchor correction (RESOLVED)**: `FUN_0044f460` is the **`DCIPIcon` ctor** (vtable
`0x0050dc40`), NOT `CProcDspMsg` — earlier doc note mislabeled it. True `CProcDspMsg` ctors:
`FUN_00437d00` / `FUN_00437e60` (vtable `0x0050d0a8`).

### 11.1 Core / engine services (from `CBaseObject`/`CObjectManager` RTTI neighborhood)

| Class | TD name | COL | vtable | ctor fn(s) [writesites] |
|---|---|---|---|---|
| `CObjectManager` | 0x00527760 | 0x0051ae24 | 0x0050cfa4 | `FUN_004355e0` [0x0043560d], `FUN_00435730` [0x00435755] |
| `CThread` | 0x00527a98 | 0x0051b640 | 0x0050dba4 | `FUN_0044b930` [0x0044b968], `FUN_0044bb90` [0x0044bbba] |
| `CThreadCtrl` | 0x005273a4 | 0x0051a410 | 0x004fae48 | `FUN_004e7360` [0x004e7360], `FUN_004e7380` [0x004e73a5] |
| `CSpline` | 0x00527a80 | 0x0051b5e0 | 0x0050db9c | `FUN_0044b1c0` [0x0044b1e6], `FUN_0044b2b0` [0x0044b2da] |
| `CArchive` | 0x00527400 | 0x0051a558 | 0x004faedc | `FUN_00407470` [0x0040747d], `FUN_004074f0` [0x00407517] |
| `CRotateBuffer` | 0x005273e4 | 0x0051a4fc | 0x004fae80 | `FUN_004e76e0` [0x004e7726], `FUN_004e7770` [0x004e779a] |
| `CRotateBufferSecurity` | 0x005273c0 | 0x0051a458 | 0x004fae50 | `FUN_004e7500` [0x004e753b, single site] |
| `CMsgOut` | 0x00527370 | 0x0051a37c | 0x004fadf4 | `FUN_004e7140` [0x004e714b], `FUN_004e7180` [0x004e7186] |
| `CDebugMsgOut` | 0x00527388 | 0x0051a3c4 | 0x004fae24 | `FUN_004e7220` [0x004e725f], `FUN_004e72a0` [0x004e72c9] |
| `CFileDX` | 0x005276fc | 0x0051ad38 | 0x0050cf00 | `FUN_00431c30` [0x00431c30], `FUN_00431c80` [0x00431ca2] |
| `CFontDx` | 0x00527714 | 0x0051ad64 | 0x0050cf64 | `FUN_00432080` [0x00432084], `FUN_004320e0` [0x00432105] |
| `CFontManager` | 0x0052772c | 0x0051ad94 | 0x0050cf6c | `FUN_00433c00` [0x00433c0a], `FUN_00433c80` [0x00433c87] |
| `CMemoryDX` | 0x00527748 | 0x0051addc | 0x0050cf9c | `FUN_00435240` [0x00435240], `FUN_00435290` [0x004352b2] |
| `DCIPIcon` | 0x00527b74 | 0x0051b864 | 0x0050dc40 | `FUN_0044f460` [0x0044f49d], `FUN_0044f620` [0x0044f649] |
| `DCIPIconEx` | 0x00527b8c | 0x0051b8e0 | 0x0050dc94 | `FUN_004523a0` [0x004523db], `FUN_00452470` [0x00452499] ✓ reproduces known anchor |
| `DCPrlddDtMngr` | 0x00527dac | 0x0051bee8 | 0x0050de44 | `FUN_00458240` [0x00458240], `FUN_004582c0` [0x004582e2] |
| `DCArchiveComplex` | 0x00527ac8 | 0x0051b6c0 | 0x0050dbd4 | `FUN_0044c880` [0x0044c8bc], `FUN_0044c940` [0x0044c96a] |
| `DCCache` | 0x00527ae8 | 0x0051b708 | 0x0050dbfc | `FUN_0044d1b0` [0x0044d1c0], `FUN_0044d230` [0x0044d233] |

Unbindable COLs (documented dead ends, not gaps): **`CBaseObject`** (TD 0x00527bc8) — 4 TD-ptr
hits, no COL candidate carries a vtable xref, byte-search of all 4 candidates = 0 matches (root
base never instantiated polymorphically); **`DCExclusionControl`** (TD 0x00527b20) — 2 candidates,
0 xrefs, 0 byte matches anywhere.

### 11.2 `CProc*` scripted-procedure objects (the `0x0042-0x00446` census region)

| Class | TD name | COL | vtable | ctor fn(s) [writesites] |
|---|---|---|---|---|
| `CProcedure` | 0x00527780 | 0x0051aea0 | 0x0050cfec | `FUN_00436a00` [0x00436a19], `FUN_00436a80` [0x00436a87] |
| `CProcCtrlDspObj` | 0x0052779c | 0x0051aec0 | 0x0050d00c | `FUN_00436d20` [0x00436d62], `FUN_00436df0` [0x00436e1a] |
| `CProcCtrlDspObjBC` | 0x005277bc | 0x0051af20 | 0x0050d060 | `FUN_004374a0` [0x004374e0], `FUN_00437560` [0x00437589] |
| `CProcCtrlDspObjSp` | 0x005277dc | 0x0051af60 | 0x0050d084 | `FUN_00437980` [0x004379bb], `FUN_00437a20` [0x00437a49] |
| `CProcDspMsg` | 0x00527808 | 0x0051afbc | 0x0050d0a8 | `FUN_00437d00` [0x00437d3d], `FUN_00437e60` [0x00437e89] |
| `CProcDspMsgEx` | 0x00527824 | 0x0051afec | 0x0050d398 | `FUN_00439460` [0x004394a3], `FUN_00439570` [0x00439599] |
| `CProcDspMsgExVE` | 0x00527840 | 0x0051b03c | 0x0050d590 | `FUN_0043f4d0` [0x0043f50b], `FUN_0043f560` [0x0043f586] |
| `CProcEncodeData` | 0x00527860 | 0x0051b0d8 | 0x0050d604 | `FUN_004407b0` [0x004407f1], `FUN_00440870` [0x00440899] |
| `CProcEncodeStruct` | 0x005278a0 | 0x0051b154 | 0x0050d624 | `FUN_00440910` [0x00440954], `FUN_004409d0` [0x004409f9] |
| `CProcUsingThread` | 0x00527880 | 0x0051b4cc | 0x0050dad4 | `FUN_00444360` [0x00444395], `FUN_004443f0` [0x00444416] |
| `CProcLoad` | 0x005278c0 | 0x0051b178 | 0x0050d674 | 4 ctors: `FUN_00440a40` [0x00440a81], `FUN_00440af0` [0x00440b33], `FUN_00440ba0` [0x00440be7], `FUN_00440c20` [0x00440c49] |
| `DCProcImageSynth` | 0x005278d8 | 0x0051bfd0 | 0x0050df54 | `FUN_00458990` [0x004589da], `FUN_00458a70` [0x00458a9a] |
| `CProcLoadBitmap` | 0x005278f8 | 0x0051b1c8 | 0x0050d69c | `FUN_00441040` [0x00441081], `FUN_004410e0` [0x00441106] |
| `CProcLoadSound` | 0x00527918 | 0x0051b260 | 0x0050d984 | `FUN_00441250` [0x004412af], `FUN_00441320` [0x00441346] |
| `CProcSelectIcon` | 0x00527938 | 0x0051b2a4 | 0x0050d9ac | `FUN_004414a0` [0x004414e3], `FUN_00441610` [0x00441639] |
| `CProcSelectIconEx` | 0x00527958 | 0x0051b2f0 | 0x0050d9d0 | `FUN_00442080` [0x004420be], `FUN_00442110` [0x00442136] |
| `CProcSelectItem` | 0x00527978 | 0x0051b340 | 0x0050d9f4 | `FUN_00442590` [0x004425ce], `FUN_004426d0` [0x004426fb] |
| `CProcSelectItemEx` | 0x00527998 | 0x0051b38c | 0x0050da28 | `FUN_004434e0` [0x0044351b], `FUN_00443580` [0x004435a6] |
| `CProcSelectItemExBlink` | 0x005279b8 | 0x0051b3dc | 0x0050da5c | `FUN_004438b0` [0x004438eb], `FUN_00443950` [0x00443976] |
| `CProcShakeDspObj` | 0x005279e0 | 0x0051b46c | 0x0050da90 | `FUN_00443a00` [0x00443a3b], `FUN_00443aa0` [0x00443ac9] |
| `CProcWaitTiming` | 0x00527a20 | 0x0051b508 | 0x0050daf4 | `FUN_00444470` [0x004444ab], `FUN_00444510` [0x00444536] |
| `CProcWaitTimingEx` | 0x00527a40 | 0x0051b564 | 0x0050db14 | `FUN_00444590` [0x004445cc], `FUN_00444660` [0x0044468a] |
| `CProcWaitWndMsg` | 0x00527a60 | 0x0051b578 | 0x0050db7c | `FUN_00444780` [0x004447be], `FUN_00444820` [0x00444849] |
| `CProcShakeScreen` *(prior session)* | 0x00527a00 | — | 0x0050dab4 | `FUN_00443a00`, `FUN_00443b10` [0x00443e99, 0x00443f29] — the `CProc*` factory behind `FUN_0049cad0` |

### 11.3 `CDspObj*` display objects (vtables cluster 0x0050c210-0x0050ce84, ctors 0x0041f2c0-0x0042fea0)

| Class | TD name | COL | vtable | ctor fn pair (each 1 writesite) |
|---|---|---|---|---|
| `CDspObj` | 0x00527418 | 0x0051a5a0 | 0x0050c210 | `FUN_0041f2c0`, `FUN_0041f500` |
| `CDspObjBack` | 0x00527430 | 0x0051a5d0 | 0x0050c28c | `FUN_004213c0`, `FUN_00421480` |
| `CDspObjBackB` | 0x0052744c | 0x0051a62c | 0x0050c318 | `FUN_00421640`, `FUN_004216f0` |
| `CDspObjBackD` | 0x00527468 | 0x0051a670 | 0x0050c3a4 | `FUN_00421930`, `FUN_00421a00` |
| `CDspObjBackDST` | 0x00527484 | 0x0051a6b0 | 0x0050c430 | `FUN_00421ff0`, `FUN_004220a0` |
| `CDspObjBackF` | 0x005274a4 | 0x0051a6f0 | 0x0050c4bc | `FUN_004223d0`, `FUN_00422490` |
| `CDspObjBackGRD` | 0x005274c0 | 0x0051a740 | 0x0050c548 | `FUN_00422af0`, `FUN_00422b80` |
| `CDspObjBackML` | 0x005274e0 | 0x0051a7bc | 0x0050c5d4 | `FUN_00422ce0`, `FUN_00422d90` |
| `CDspObjBackMSC` | 0x005274fc | 0x0051a7fc | 0x0050c660 | `FUN_00423860`, `FUN_00423910` |
| `CDspObjBackN` | 0x0052751c | 0x0051a85c | 0x0050c6ec | `FUN_00423bc0`, `FUN_00423c50` |
| `CDspObjBackRPL` | 0x00527538 | 0x0051a890 | 0x0050c778 | `FUN_00423d60`, `FUN_00423e20` |
| `CDspObjBackRTT` | 0x00527558 | 0x0051a8ec | 0x0050c804 | `FUN_00424320`, `FUN_004243b0` |
| `CDspObjBackS` | 0x00527578 | 0x0051a95c | 0x0050c890 | `FUN_00424690`, `FUN_00424750` |
| `CDspObjBackSTR` | 0x00527594 | 0x0051a98c | 0x0050c91c | `FUN_00424b30`, `FUN_00424bc0` |
| `CDspObjEffector` | 0x005275b4 | 0x0051a9dc | 0x0050c9a8 | `FUN_00424f20`, `FUN_00425010` |
| `CDspObjFilter` | 0x005275d4 | 0x0051aa18 | 0x0050ca24 | `FUN_00425c00`, `FUN_00425cb0` |
| `CDspObjGroup` | 0x005275f0 | 0x0051aa64 | 0x0050caa0 | `FUN_00425fd0`, `FUN_00426060` |
| `CDspObjKnob` | 0x0052760c | 0x0051aaa4 | 0x0050cb1c | `FUN_004260b0`, `FUN_00426200` |
| `CDspObjLandscape` | 0x00527628 | 0x0051ab28 | 0x0050cb98 | `FUN_00426930`, `FUN_00426aa0` |
| `CDspObjMap` | 0x00527648 | 0x0051ab3c | 0x0050cc14 | `FUN_00428ae0`, `FUN_00428ba0` |
| `CDspObjPrtclScrn` | 0x00527664 | 0x0051abc0 | 0x0050cc90 | `FUN_004295f0`, `FUN_00429720` |
| `CDspObjRainScrn` | 0x00527684 | 0x0051ac00 | 0x0050cd0c | `FUN_00429f50`, `FUN_0042a100` |
| `CDspObjSprite` | 0x005276a4 | 0x0051ac20 | 0x0050cd88 | `FUN_0042a910`, `FUN_0042aaa0` |
| `CDspObjVirtual` | 0x005276c0 | 0x0051ac94 | 0x0050ce04 | `FUN_0042fac0`, `FUN_0042fb60` |
| `CDspObjWindow` | 0x005276e0 | 0x0051acf0 | 0x0050ce84 | `FUN_0042fc90`, `FUN_0042fea0` |

### 11.4 `DCTE*` transition-engine + `DC*` particle/thread services

| Class | TD name | COL | vtable | ctor fn(s) [writesites] |
|---|---|---|---|---|
| `DCTELogicalField` | 0x00527f6c | 0x0051c414 | 0x0050e268 | `FUN_00460690` [0x00460699], `FUN_00460710` [0x00460713] |
| `DCTELgclFldMngr` | 0x00527f2c | 0x0051c2dc | 0x0050e1c8 | `FUN_0045afa0` [0x0045afab], `FUN_0045b060` [0x0045b082] |
| `DCTELgclGrdFld` | 0x00527f4c | 0x0051c300 | 0x0050e208 | `FUN_0045c310` [0x0045c345], `FUN_0045c3a0` [0x0045c3c6] |
| `DCTELgclGrdFldMngr` | 0x00527f8c | 0x0051c3b8 | 0x0050e220 | `FUN_0045c7f0` [0x0045c864], `FUN_0045c950` [0x0045c979] |
| `DCTELgclSpcMngr` | 0x00527fb0 | 0x0051c3f8 | 0x0050e260 | `FUN_0045d7e0` [0x0045d7ea], `FUN_0045d850` [0x0045d875] |
| `DCTraditionalVR` | 0x0052802c | 5 MI COLs: 0x0051c538/0x0051c578/0x0051c5ec/0x0051c600/0x0051c75c | 5 vtables: 0x0050e288/0x0050e2c8/0x0050e2e0/0x0050e3a8/0x0050e3c0 (written at this+0x00/0xC/0x10/0xE0/0xE4) | `FUN_004649c0` (ctor, 5 writesites 0x004649f9-0x00464a17), `FUN_00464a70` (dtor, 5 writesites) |
| `DCTESLGEvaluator` *(prior session)* | 0x00527fd0 | — | 0x0050e280 | writesites `0x004610ae`, `0x004611db` |
| `DCParticle` | 0x00527d00 | 0x0051bd34 | 0x0050ddd4 | `FUN_00455570` [0x00455583], `FUN_00455600` (2-insn dtor stub) |
| `DCParticleControl` | 0x00527d1c | 0x0051bda8 | 0x0050ddec | `FUN_004559a0` [0x004559c7], `FUN_00455b00` [0x00455b25] |
| `DCParticleEnv` | 0x00527d3c | 0x0051bde8 | 0x0050ddf4 | `FUN_00456e00` [0x00456e00], `FUN_00456e60` (2-insn dtor stub) |
| `DCParticleEnvAir` | 0x00527d58 | 0x0051be20 | 0x0050de04 | `FUN_00456ef0` [0x00456f22], `FUN_00456f70` [0x00456f96] |
| `DCPFirefly` | 0x00527d78 | 0x0051be88 | 0x0050de14 | `FUN_00457250` [0x00457299], `FUN_00457440` [0x00457469] |
| `DCPSnow` | 0x00527d94 | 0x0051be9c | 0x0050de2c | `FUN_00457ea0` [0x00457ee8], `FUN_00457fe0` [0x00458006] |
| `DCDstrbtdPrcssng` | 0x00527b00 | 0x0051b738 | 0x0050dc04 | `FUN_0044d500` [0x0044d519], `FUN_0044d720` [0x0044d74c] |
| `DCInnerDspObjMngr` | 0x00527ba8 | 0x0051b910 | 0x0050dce8 | `FUN_004544b0` [0x004544ef], `FUN_00454540` [0x00454566] |
| `DCSleep` | 0x00527ef4 | 0x0051c250 | 0x0050e190 | `FUN_0045a810` [0x0045a834; uses CreateWaitableTimerA], `FUN_0045a8d0` [0x0045a8f8] |
| `DCTChildThread` | 0x00527f0c | 0x0051c288 | 0x0050e198 | `FUN_0045ad00` [0x0045ad44; spawns thread], `FUN_0045ada0` [0x0045adc9] |

So the **"0x0042 anim internals" census region** resolves as: `CDspObj*` ctor pairs across
`0x0041f2c0-0x0042fea0` (§11.3), `CProc*` ctor pairs across `0x00436a00-0x00444820` (§11.2), and
the `DCTE*`/particle transition-engine classes at `0x00455570-0x004649c0` + `0x0045afa0-0x00460690`
(§11.4; see Transition_Engine.md). Discarded false COL candidates (BCD residue, TD ptr at +0 not
+0xC): 0x0051c390 (GrdFldMngr region), 0x0051beb0 (DCPSnow region) — DATA refs only from inside
RTTI blobs, never from the 0x0050c-0x0050e vtable region.

### 11.5 Audio wave-box + storage classes (COL cluster 0x00518b20-0x00519538, vtables 0x004f0aa8-0x004f12c0, ctors FUN_004c12e0-0x004c8729)

| Class | TD name | COL | vtable | ctor fn(s) [writesites] |
|---|---|---|---|---|
| `CWaveBoxModel` | 0x00526be4 | 0x005191c0 | 0x004f0fdc | `FUN_004c5780` [0x004c57b9], `FUN_004c5810` [0x004c5839] |
| `CBurikoWaveBoxModel` | 0x00526bc0 | 0x005191d4 | 0x004f1014 | `FUN_004c5a00` [0x004c5a42], `FUN_004c5aa0` [0x004c5ac9] |
| `CBurikoWaveBoxPCM16Model` | 0x00526b98 | 0x00518b20 | 0x004f0aa8 | `FUN_004c12e0` [0x004c13a4], `FUN_004c5d60` [0x004c5d89], `FUN_004c5ee0` [0x004c5f15] |
| `CBurikoWaveBoxADPCM4Model` | 0x00526c70 | 0x005192bc | 0x004f10b4 | `FUN_004c6400` [0x004c6435], `FUN_004c6460` [0x004c6489] |
| `CBurikoWaveBoxHFADPCM8Model` | 0x00526cc4 | 0x0051935c | 0x004f1144 | `FUN_004c6cb0` [0x004c6ceb], `FUN_004c6d30` [0x004c6d59] |
| `CBurikoWaveBoxOGGModel` | 0x00526d18 | 0x005193fc | 0x004f11dc | `FUN_004c7770` [0x004c77a5], `FUN_004c77d0` [0x004c77f9] |
| `CWaveDevice` | 0x00526c00 | 0x005190cc | 0x004f0d64 | `FUN_004c3b70` [0x004c3b70, 0x004c3b96 — same fn] |
| `CStaticBurikoWaveBoxPCM16` | 0x00526c1c | 0x00518c1c | 0x004f0aec | `FUN_004c12e0` [0x004c13ae], `FUN_004c61d0` [0x004c61f9] |
| `CStaticBurikoWaveBoxADPCM4` | 0x00526c44 | 0x00518c74 | 0x004f0b30 | `FUN_004c12e0` [0x004c1359], `FUN_004c6b10` [0x004c6b39] |
| `CStaticBurikoWaveBoxHFADPCM8` | 0x00526c98 | 0x00518d0c | 0x004f0b74 | `FUN_004c12e0` [0x004c13f5], `FUN_004c7510` [0x004c7539] |
| `CStaticBurikoWaveBoxOGG` | 0x00526cf0 | 0x00518da4 | 0x004f0bbc | `FUN_004c12e0` [0x004c1439], `FUN_004c7d70` [0x004c7d99] |
| `CStreamBurikoWaveBoxPCM16` | 0x00526eb0 | 0x00519230 | 0x004f1068 | `FUN_004c5ee0` [0x004c5f22], `FUN_004c5f60` [0x004c5f89] |
| `CStreamBurikoWaveBoxADPCM4` | 0x00526ed8 | 0x005192d0 | 0x004f10f8 | `FUN_004c67b0` [0x004c67ef], `FUN_004c6830` [0x004c6859] |
| `CStreamBurikoWaveBoxHFADPCM8` | 0x00526f04 | 0x00519370 | 0x004f118c | `FUN_004c7170` [0x004c71af], `FUN_004c71f0` [0x004c7219] |
| `CStreamBurikoWaveBoxOGG` | 0x00526f30 | 0x00519410 | 0x004f1220 | `FUN_004c7a70` [0x004c7aaf], `FUN_004c7af0` [0x004c7b19] |
| `CWaveStreamCtrl` | 0x00526f8c | 0x0051950c | 0x004f12c0 | `FUN_004c8660` [0x004c868d], `FUN_004c8700` [0x004c8729] |
| `CWaveStreamCtrlEventListener` | 0x00526e84 | 0x005191e8 | 0x004f1060 | base-vtable writers = all 4 stream ctors + `FUN_004c7f10` (the §8 `CStreamBurikoWaveBoxOGGFileExchange` ctor ✓ — writesites 0x004c5f22, 0x004c67e5, 0x004c71a5, 0x004c7aa5, 0x004c7f45) |
| `CStorageModel` | 0x00526d40 | 0x00518e3c | 0x004f0c1c | 4 ctors: `FUN_004c25c0` [0x004c2602], `FUN_004c28d0` [0x004c2912], `FUN_004c2c70` [0x004c2cb2], `FUN_004c3180` [0x004c31aa] |
| `CInputStreamModel` | 0x00526d5c | 0x005190b8 | 0x004f0d50 | `FUN_004c3070` [0x004c3078], `FUN_004c3090` [0x004c3096] |
| `COutputStreamModel` | 0x00526d7c | 0x005190a4 | 0x004f0d3c | `FUN_004c2f60` [0x004c2f68], `FUN_004c2f80` [0x004c2f86] |
| `CMemoryStorage` | 0x00526da0 | 0x00518f24 | 0x004f0c60 | `FUN_004c25c0` [0x004c261a], `FUN_004c2660` [0x004c2689] |
| `CArchiveFileStorage` | 0x00526dc0 | 0x00518f8c | 0x004f0cac | `FUN_004c28d0` [0x004c292c], `FUN_004c2970` [0x004c2999] |
| `CFileStorage` | 0x00526e08 | 0x0051903c | 0x004f0cf8 | `FUN_004c2c70` [0x004c2cc6], `FUN_004c2d00` [0x004c2d29] |
| `CDSSpeakerModel` | 0x00526e24 | 0x005190e0 | 0x004f0d88 | `FUN_004c3c90` [0x004c3cc0], `FUN_004c3e70` [0x004c3e92] |
| `CDSStreamSpeaker` | 0x00526e3c | 0x00519128 | 0x004f0f04 | `FUN_004c47a0` [0x004c47e1], `FUN_004c48b0` [0x004c48db] |
| `CDSStaticSpeaker` | 0x00526e5c | 0x00519174 | 0x004f0f7c | `FUN_004c50b0` [0x004c50ea], `FUN_004c5110` [0x004c5138] |

Structural facts: all four `CStaticBurikoWaveBox*` codecs share base ctor `FUN_004c12e0` (also a
writesite of `CBurikoWaveBoxPCM16Model`); `CWaveStreamCtrlEventListener`'s vtable is written by
every concrete stream class (it is the polymorphic listener base of §8's FileExchange class).
26/26 classes have TD/COL/vtable; `CDSStreamSpeaker` ctor `FUN_004c47a0` confirmed by decompile
(base `CDSSpeakerModel::FUN_004c3c90`, buffers +0x94/+0x98, `CDSStreamSpeaker::vftable` symbol
applied by Ghidra FID) — RESOLVED 2026-09-22.

## 12. Library boundary map (0x004b-0x004e span)

The span is **interleaved, not layered**. Anchor-backed boundaries (fingerprints observed this
session):

| Range (approx) | Attribution | Fingerprint |
|---|---|---|
| `0x004b52f0/0x004b56f0/0x004b6620` | **libvorbis** (MDCT/codec) | in-place float pair butterfly × `0x3F3504F3` (√0.5) @ float pool `0x00514bf8`, 80 bytes from the `"OggS"` magic `0x00514ba8` |
| `0x004b7..0x004c8e` | engine audio (wave boxes, `ogg_sync_pageseek` `FUN_004bf000`, stream ctor `FUN_004c7f10`, `ov_*` publics `0x004aefb0-0x004b0a30`) + vorbis interleaved | RTTI ctors, credit string `0x005a4650` |
| `0x004c8exx` | compiler support (`operator new`/`delete` wrappers `FUN_004c8e27/e3d/e7b/e38`) | no SEH, plain heap calls |
| `0x004c9f0a` | **MSVC C++ exception machinery** | exception filter checking magic `0xE06D7363` + version tags `0x19930520/21/22`, `0x1994000` |
| `0x004c9f60..` | CRT SEH frame helpers | `FS:[0]` install, cookie `0x005252f8` |
| `0x004ce..0x004d5` | **DirectShow base classes** (COM) | HRESULT ABI: `0x80004003`/`0x8007000E` returns, vtable stores (`0x004f16a4`), `SUB [ESP+4],0x8c; JMP` this-adjust thunks (`0x004cf06f`), COM dispatch at `0x004d2000` |
| `0x004da1f0`/`0x004da4e0`/`0x004e9680`/`0x004e8f50` | **CRT** (strncmp, pow, sin, cos) | known anchors |
| `0x004ecec6`/`0x004ed9xx` | CRT alloca-probe / unwind support | seen as SEH tails in engine decompiles |

`[UNVERIFIED: exact start/end VAs of the vorbis vs engine-audio interleave — the two are compiled
into adjacent/overlapping ranges 0x004b5-0x004c8; a per-function audit would need vorbis book
table cross-referencing]`
