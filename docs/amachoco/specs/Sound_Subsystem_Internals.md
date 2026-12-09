# Sound Subsystem — engine internals (below the Snd0 opcode layer)

Static Ghidra decompile of `amachoco.exe`. The opcode wrapper layer (pops, validators,
error strings, subtable) is documented in `Grp2_Snd0.md` — this document covers the
machinery underneath: the worker thread, deferred SE load pipeline, channel/volume
model, and the SE registry tables.

## 1. Layering

```
Snd0 opcode handler (FUN_00491c30..FUN_00492820)
  └ engine call (e.g. FUN_0049dda0 BGM vol, FUN_004c1c00 pitch vol, FUN_004c1c90 SE vol)
      └ locked apply (CS @0x005281a8: FUN_004c2c50/60)
          └ channel-block store + attenuation combine (FUN_004c18d0)
              └ voice object (channel block +0x04) vt+0x18(attenuation)   [DirectSound-style SetVolume]
Deferred loads: CProcLoadSound process (vt+0x20) → job queue → sound worker thread
```

## 2. Sound worker thread `FUN_004a4b80`
```
while (DAT_00588d14 != 0):                    # run flag
    if (!FUN_004a4650()                       # drain queue A = ARCHIVE-OPEN jobs (below)
     && !FUN_004a4830()                       # drain queue B = DEFERRED BGM PLAY jobs (below)
     && !FUN_004a4a10()                       # drain queue C = SE loads (§3)
     && FUN_00401640() != 0):                 # event not already signaled
        FUN_0045a920(DAT_00588d34, 1)         # sleep on wake event
FUN_004d8ab8()                                # _endthread
```

Queue heads: A `DAT_00588d10`, B `DAT_00588d30`, C `DAT_00588d58` (all under CS
`0x00588cdc`); run flag `DAT_00588d14`; wake event `DAT_00588d34`.

**Queue A (archive open, `FUN_004a4650`)** — node `{+0 statePtr, +1 scratchOut,
+2 dir, +3 name, +4 param, +5 param2}`:
- `param2 == 0` → `FUN_00470620(scratch, dir, name)`: `FUN_00470530` primary-root
  probe; with `dir` → `FUN_00470400` subdir/archive probe; **not-found
  (`0x80000010`/`0x80000020`) formats `DAT_0050effc`/`0x0050f048` and retries in an
  infinite loop** (`FUN_00470590` = report-and-retry `[INFERENCE: modal retry dialog]`).
  State ← result (0 → 0xFFFFFFFF).
- `param2 != 0` → `FUN_004726f0(scratch, dir, name, param, param2, 0)`;
  0 → state ← `param2` (the byte count); else 0xFFFFFFFF.

**Queue B (deferred BGM play, `FUN_004a4830`)** — node `{+0 statePtr, +1 channel,
+2 file, +3 archive, +4 volume, +5 pan}`: runs
`FUN_0049e050(ch, file, archive, vol, pan)` — the **same delegate as Snd0.0x11**
(BGM play; +5 is the PAN register operand per FUN_004c05a0 param_4 ->
FUN_004c1070, not a fade and not a rate — 2026-09-24 correction).
Result → state: `0`→0 (success), `0xC`→0x80000001,
`0xE`→0x80000002 (not a BW file), else `0x8fffffff`. This is the landing spot for
Snd0.0x11's deferred path (`CProcLoadBgm` via `FUN_0045a600` when `FUN_00497ea0() != 0`).
        FUN_0045a920(DAT_00588d34, 1)         # sleep on wake event
FUN_004d8ab8()                                # _endthread
```

Job queue C (`FUN_004a4960` enqueue): 0x28-byte node
`{+0x00 statePtr, +0x04 seNumber, +0x08 fileSpecPtr, +0x0C param, +0x10 double f1,
+0x18 double f2, +0x20 next}` appended to list head `DAT_00588d58` under critical
section `0x00588cdc`; `*statePtr = 1` (running) at enqueue.

## 3. Deferred SE load pipeline

`CProcLoadSound` ctor `FUN_00441250` (0x670 bytes; base `FUN_00440a40`, vtable
`0x0050d984`). Process method = vtable slot +0x20 → `FUN_00441370`:

- First poll (`obj+0x668 == 0`): enqueue node (`FUN_004a4960`) =
  `{+0 statePtr=obj+0x66c, +1 se=obj+0x650, +2 **member buffer ptr**=obj+0x20
  (64 MiB block holding the loaded BW file — the "spec"), +3 param=obj+0x654,
  +4..5 f1=obj+0x658, +6..7 f2=obj+0x660}` (call-arg mapping decompile-verified
  2026-09-22); sets `+0x668 = 1`. Returns 0.
- Later polls read state at `obj+0x66c` (the job's statePtr):

| State | Meaning | Process result |
|-------|---------|----------------|
| 1 | running (initial) | 0 (keep polling) |
| 0 | **success** (executor cases 0 and 0x14) | 1 (complete) |
| 0x80000002 | not a BW file | fatal `DAT_0050d8fc` |
| 0xffff0101 | not in memory | fatal `DAT_0050d8a8` |
| 0xffffffff | not found | fatal `DAT_0050d938` |
| other | transient | 0 |

Return convention: **1 = finished, 0 = still working** for this process method.

Executor `FUN_004a4a10` (drain queue C): peek head under CS → `FUN_0049e5a0(se, spec,
param, f2)` → map result (`0`/`0x14`→state 0; `0xE`→0x80000002; `0x12`→0xffff0101;
default→0xFFFFFFFF) → `FUN_004a4b13` (unlink+free node).

`FUN_0049e5a0` (register + start): copies **16 dwords = the BW file header** (first
0x40 bytes of the loaded member — see the header map below) into the
**SE registry slot** `DAT_00585c00 + se*0x40` (stride 0x40), then overwrites the
slot's last dword `+0x3C` with `(u32)(u64)(65540.0 / f2)` — the derived play
duration in fixed-point time units (`FUN_004c98e1` = double→u64 convert, XMM0 in;
see §6) — then `FUN_004c1630(se, spec, param, f2)` starts the voice.

**BW (Buriko Wave) file header — RESOLVED 2026-09-22** (raw members of
`data03300.arc`/`data04400.arc`, engine-independent):

| Off | Type | Meaning | Evidence |
|-----|------|---------|----------|
| +0x00 | u32 | 0x40 — header size (data begins here) | all files |
| +0x04 | char[4] | `"bw  "` magic | all files |
| +0x08 | u32 | encoded data byte count | members are contiguous `0x40+data` blocks |
| +0x0C | u32 | **PCM sample count** | == last Ogg page granule (0x1879A, exact) |
| +0x10 | u32 | sample rate (44100) | vorbis id header cross-check |
| +0x14 | u32 | channels (1) | vorbis id header cross-check |
| +0x18..+0x2F | — | zeros observed (loop fields plausible, unobserved) `[INFERENCE]` | |
| +0x30 | u32 | codec id: 0 ADPCM4 / 1 PCM16 / 2 HFADPCM8 / 3 OGG | matches `FUN_004c12e0` factory table |
| +0x34..+0x3B | — | zeros observed | |
| +0x3C | u32 | (engine) overwritten at registration with `(u32)(65540.0/f2)` = derived play duration | `FUN_0049e5a0` + §6 |

The spec is NOT built by the loader chain — `CProcLoadSound` (`Snd0.0x20/0x21/0x23/0x27`)
stores only (se, param, f1, f2) and the base `CProcLoad` setup `FUN_00440ec0` allocates a
**64 MiB member buffer** at `obj+0x20` (count at `+0x24`), loads the archive member into it
(`FUN_0044d360`, packed-path flag `+0x648`, done-flag `+0x64C`; voice packs hold
`CompressedBG___`-wrapped members that decompress to this same BW layout), and the queue-C
node carries the **buffer pointer** — so the registry slot is the file header verbatim.

Voice start internals `FUN_004bfbb0` (under `FUN_004c1630` lock):
- Gate `DAT_005281a4 & 3` (device-ready bits, same as §4); `se >= 0x80` → return
  `0x15` (slot out of range — SE registry holds 0x80 slots of 0x40B).
- Copies the 16-dword SE spec.
- Allocates a **0x20B stream object** via `FUN_004c25c0(buf, spec[2]+spec[0])`
  (RESOLVED 2026-09-22: `spec[0]` = 0x40 header size, `spec[2]` = +0x08 data byte
  count → buffer = the complete BW file image; the backend call hands it the
  header pointer, so the stream holds header+data verbatim).
- Startup calls: `(**vt+0x10)(3)`; `(**(obj[2]+8))(spec, spec[2]+spec[0])` (hand the
  spec to the stream backend object at obj+0x08); `(**vt+0x14)(0)`.
- Registers with the mixer via `FUN_004c12e0(se, streamObj, &out, param, f1, f2)`;
  nonzero → `__CxxThrowException_8` type 0x16 (`DAT_0052259c` descriptor) — the
  voice-start failure that `FUN_0049e5a0` maps into queue-C fatal states.

**Codec factory `FUN_004c12e0` (resolved 2026-09-21)** — switch on the SE spec's
format field `spec[0xC]`; each case allocates a wave-box decoder object and sets
its vtable (RTTI names recovered by Ghidra):

| spec[0xC] | class | size | base ctor |
|-----------|-------|------|-----------|
| 0 | `CStaticBurikoWaveBoxADPCM4` | 0x110 | `FUN_004c6400` |
| 1 | `CBurikoWaveBoxPCM16Model`/`CStaticBurikoWaveBoxPCM16` | 0xF0 | `FUN_004c5a00` |
| 2 | `CStaticBurikoWaveBoxHFADPCM8` | 0x928 | `FUN_004c6cb0` |
| 3 | `CStaticBurikoWaveBoxOGG` | 0x3C8 | `FUN_004c7770` |
| other | destroys the input object, throws type 0x16 | | |

So **BWF = Buriko Wave File** with exactly these four codecs. After construction:
`wavebox.vt+0x0D(param)` passes the play param; the **per-SE voice block**
at `0x005281c8 + se*0x44` is initialized (channel object at +0x04, wavebox at
+0x08, defaults +0x18=0, +0x2C=0, +0x28=0x80, +0x40=0x80, active flag +0=1), then
`FUN_004c18d0` (§4 volume combiner) computes level and channel-object `vt+0x18`
applies it; the channel object array itself is `DAT_005281cc[se]` (stride 0x11
dwords).

**`FUN_004c25c0` = `CMemoryStorage` ctor** (base `CStorageModel`, dual vtables at
+0x00/+0x08): allocates `param_1` bytes (`FUN_004c8e7b` = new[]), stores ptr
+0x14 / size +0x18, `FUN_004c2810(this, 0)` resets the cursor. The "0x20B stream
object" of `FUN_004bfbb0` is exactly this: an in-memory byte source the wave-box
decodes from (buffer size = `spec[2]+spec[0]`).

Fatal strings (Shift-JIS, `0x0050d8xx`):
- `0x0050d8fc`: 指定されたファイル [ %s : %s ] はBWファイルではないようです
- `0x0050d8a8`: 指定されたBWFァイル [ %s : %s ] はメモリ上ではないので効果音として使用できません
- `0x0050d938`: 指定されたファイル… (file-not-found family, truncated in dump window)

## 4. Volume model

Attenuation combiner `FUN_004c18d0(channelBlock)` — byte-derived oracle
2026-09-25: divisor double `2.66666666` at `0x004f0c08`, mute threshold
double `48.0` at `0x004f0c10`:

```
div    = 2.66666666                      # [0x004f0c08], exact vendor double
thresh = 48.0                            # [0x004f0c10], exact vendor double
if any ((0x80 - f[i]) / div) >= thresh:  # per-contribution, checked FIRST
    return 0x80                          # full mute
atten = (0x200 - f[+0x0C] - f[+0x10] - f[+0x28] - f[+0x40]) / div
return (int)atten        → (voice vt+0x18)(atten)      # trunc, UNCLAMPED
```

`(0x80 - 0)/div = 48.000000000000004 >= 48.0` holds in double math, so the
mute rule is exactly `f <= 0`. The trunc value has **no `atten >= 0x80`
clamp** — the vendor returns near-zero gains for extreme totals via the
`10^(-atten/20)` conversion instead of muting. The port's `VolGain`
(src/audio.c) implements this exact shape since 2026-09-25.

Four volume contributions per channel block; `2.66666` scale = same constant as the
movie volume path (Grp2 0xF6: `-(12800 - vol*100)/2.6667)` → DirectSound 100ths-of-dB).

**Byte-derived oracle (2026-09-25):** `tools/amachoco/oracle/vendor_oracle.py` extracts these
constants straight from `amachoco.exe` (PE section mapping; no Ghidra in the loop)
and emits `tools/amachoco/oracle/vendor_oracle.h` plus a provenance JSON recording the binary
sha256. `tests/test_oracle.c` sweeps the port against vendor-exact reference
models (528 combiner / 481 stepper / 1280 quantizer vectors, seeded); the test
runner verifies the hash first and fails the build if the binary changed. The
volume-block regions (`0x0052a3c8` BGM ×16, `0x005281c8` SE ×128) are
byte-verified all-zero in the shipped .data (the SE raw extent ends at
`0x528200`; everything above is virtual-zero) — that is the PRE-CTOR file
image: CRT static construction (`§5` Boot state) then fills every block with
the 0x80 defaults.

**SE audible gain — RESOLVED 2026-09-26 (was OPEN).** The mute rule
`(0x80 - f)/2.66666 >= 48` is equivalent to `f <= 0`. Contribution **B (+0x10)
has no script-facing writer** (Snd0.0x1C validates `ch` 0..15 and writes the
BGM array at `0x0052a3d8`; SE blocks live at `0x005281c8`), but the element
ctor `FUN_004bf9a0` (see §5 Boot state) initializes B to **0x80** on every SE
block, and nothing rewrites it — SE blocks run at constant B = 0x80, so the
4-way combiner stays off the mute branch and vendor SE is audible. The port
gates registry-backed SE voices on the same 4-way `VolGain` with B seeded to
0x80 in `Sound_Init` — now matching, not a divergence.

Paths:
- BGM volume (Snd0.0x08 → `FUN_0049dda0`): `DAT_00585bc0[ch] = vol` (16 slots,
  0..0x80); if `DAT_005859b4 == 0` apply now via `FUN_004c1d20` (CS 0x5281a8 →
  `FUN_004c0230`) — writes contribution **+0x0C**; else deferred `[INFERENCE: flag
  set while sound thread mid-update]`.
- Pitch/音階 channel volume (Snd0.0x1C → `FUN_004c1c00` → `FUN_004c0150`): writes
  contribution **+0x10**.
- Both require `(byte)DAT_005281a4 & 3 == 3` (audio-device ready) else return 0x14;
  `ch > 15` → return 0x15.
- Writers of contributions **+0x28 / +0x40 RESOLVED 2026-09-22 — they are ramp
  cells**. The 0x44-byte channel block contains two 6-dword linear ramps driven
  by a periodic tick:
  - **Ramp 1** `{+0x14 active, +0x18 tStart, +0x1C tEnd, +0x20 from, +0x24 to}`
    writes its interpolated value to **+0x28** (contribution C). Armed by
    Snd0.0x16 (fade volume) core `FUN_004c1130(ch, targetVol, fadeMs)`:
    `active=1, tStart=GetTickCount(), tEnd=now+fadeMs, from=cur +0x28,
    to=min(targetVol,0x80)` — smooth volume-change fades.
  - **Ramp 2** `{+0x2C active, +0x30 tStart, +0x34 tEnd, +0x38 from, +0x3C to}`
    writes **+0x40** (contribution D). Armed ONLY by explicit fade opcodes
    (2026-09-23 correction): Snd0.0x18 `FUN_004bfd30(ch, fadeMs)` —
    `tStart=now, tEnd=now+fadeMs, from=cur +0x40, to=0x80` (fade to full) —
    and Snd0.0x19 `FUN_004bfd90(ch, fadeMs)` — same shape with `to=0` —
    both gated on `FUN_004c15a0(ch)==0` (channel active). The SE-side
    `FUN_004bfdf0` (Snd0 0x26) arms the SE block's ramp 2 with to=0
    (disasm `0x004bfe22..48`). **NO play path arms a ramp**: `0x004c0ec3`
    (inside `FUN_004c0d60`) and `0x004c002e` (SE play) are ramp-2
    CLEARS (`MOV [..+0x2C], 0`), and `0x004bfddd` is inside `FUN_004bfd90`
    itself — the earlier "fade-in to full on BGM start" claim was a
    misattribution of these sites.
  - Stepper `FUN_004c2190(cell, now)` (disasm 2026-09-25): cell layout
    `{+0x00 active, +0x04 tStart, +0x08 tEnd, +0x0C from, +0x10 to,
    +0x14 value}`; the stepper NEVER reads `active` — gating is
    caller-side. `t = (int32)(now - tStart) / (int32)(tEnd - tStart)`
    (signed 32-bit wrap); `tEnd <= tStart` → `t = 1.0` and clear active;
    `t >= 1.0` (clamp constant `1.0` at `0x00514cb8`) → `t = 1.0` and
    clear active; then `value = from + (int)((to - from)·t)` always
    written. **No `now < tStart` clamp**: a negative t drives the value
    BELOW `from` until the scheduled start time arrives.
  - Periodic tick `0x004c2590`: `now = GetTickCount()` (IAT `0x004f00f8` =
    KERNEL32 GetTickCount, confirmed via import slot EXTERNAL:00000015); then
    `FUN_004c2510(0x0052a3c8, 16, now)` = BGM channels and
    `FUN_004c2510(0x005281c8, 128, now)` = SE voices. Per active block: step both
    ramps; if either changed → recombine `FUN_004c18d0` → apply via channel
    object `vt+0x18`. (`FUN_004a4fc0` is the engine's *wrapped* clock:
    `DAT_00588d6c ? timeGetTime : GetTickCount` + backward/forward jump guards —
    the sound tick bypasses it and reads GetTickCount directly.)
  - Channel object `vt+0x14` = **pan param** (CDSStreamSpeaker `FUN_004c4630`:
    `IDirectSoundBuffer8::SetPan((v/128)·10000)` hundredths-dB), written as
    `(x−0x40)·2` (i.e. 0x40 = center) by Snd0.0x17 `FUN_004c1070`, SE play
    `FUN_004c10e0`, and the single-source BGM loader `FUN_004c05a0` (its
    `param_4`); `FUN_004c15a0`/`FUN_004c15e0` = BGM/SE status checks
    (0x14 device, 0x15 range, 0x13 inactive).

## 5. Channel block layout (16 channels, stride 0x44, base `DAT_0052a3c8`)

| Offset | Meaning | Writer |
|--------|---------|--------|
| +0x00 | active flag (1) | voice-start paths |
| +0x04 | voice object pointer (vt+0x18 = set attenuation, vt+0x14 = pan param, vt+0x10 = start voice, vt+8 = apply volume) | `FUN_004c12e0` (SE) / `FUN_004c0d60` (BGM pair) |
| +0x08 | wavebox/decoder object | `FUN_004c12e0` (SE) / `FUN_004c0d60` (BGM pair) |
| +0x0C | volume contribution A (BGM vol, Snd0 0x08 / SE vol 0x09/0x2C) | `FUN_004c0230` (BGM) / `FUN_004c0290` (SE) |
| +0x10 | volume contribution B (pitch vol, Snd0 0x1C) | `FUN_004c0150` |
| +0x14 | **ramp 1 active** (0/1) | `FUN_004c1130` (Snd0.0x16) sets 1; voice start sets 0 |
| +0x18 / +0x1C | ramp 1 tStart / tEnd (GetTickCount ms) | `FUN_004c1130` |
| +0x20 / +0x24 | ramp 1 from / to | `FUN_004c1130` (from = cur +0x28, to = target ≤ 0x80) |
| +0x28 | **contribution C = ramp 1 value**; also written directly at voice start (`FUN_004c0d60` `param_5`, `FUN_004c05a0` `param_3`, SE play `FUN_004bfff0` `param_2`) | ramp tick / voice start |
| +0x2C | **ramp 2 active** (0/1) | `FUN_004bfd30` (0x18) / `FUN_004bfd90` (0x19) / SE `FUN_004bfdf0` (0x26) set 1; voice start sets 0 |
| +0x30 / +0x34 | ramp 2 tStart / tEnd | fade-arm sites (now, now+fadeMs) |
| +0x38 / +0x3C | ramp 2 from / to | fade-arm sites (from = cur +0x40; to = 0x80 (0x18) / 0 (0x19, 0x26)) |
| +0x40 | **contribution D = ramp 2 value**; set to 0x80 on every voice start | ramp tick / voice start |

**Boot state (resolved 2026-09-26).** Both block arrays are C++ static objects
constructed by CRT dynamic initializers: `FUN_004c958c(base, 0x44, N, ctor,
dtor)` with element ctor **`FUN_004bf9a0`** — called at `0x004010c0` for BGM
(`0x0052a3c8`, N=16) and at `0x004010f0` for SE (`0x005281c8`, N=128). The ctor
sets +0x0C = +0x10 = +0x28 = +0x40 = **0x80** (all four contributions unity →
combiner 0 dB) and zeroes +0x14/+0x2C (both ramps inactive). The shipped .data
file image being all-zero is the PRE-CTOR state only; at runtime every channel
boots at unity gain. Port mirror: `Sound_Init` seeds every block with the same
defaults.

**Block lifecycle.** `FUN_004c0080(ch)` (stop): block+0x04 `vt+0x1C()` returns
the active voice object (NULL if none) → destroy it (vt slot 0, arg 1); then
box (+0x08) = 0, active (+0x00) = 0. Engine teardown `FUN_004bfb30`: walks both
arrays, stops each channel, destroys every +0x04 voice-manager and +0x08 box,
clears the ready flag `DAT_005281a4`. The +0x04 object is a persistent
per-channel voice manager (not the file storage, which is handed to the wavebox
at open and parked with `vt+0x14(0)`).

**BGM pair loader `FUN_004c0d60(ch, srcA, srcB, param_4, param_5, param_6, param_7)**
(resolved 2026-09-21)**:** BGM is a **dual-source fmt-3 (OGG) pair** — reads 0x40-byte
headers from both storage objects (vt+8), requires equal `hdr[6]==3` (OGG; mismatch or
short header → C++ throw type 0x16 after destroying both sources), allocates a
**0x9B8-byte paired decoder** (`FUN_004c7f10`), attaches both via `vt+0x40(A, B,
param_7)`, parks both sources (`vt+0x14(0)`), registers into the channel block
(wavebox at +0x08, param_5 → +0x28), applies `FUN_004c18d0` combiner via
channelObj vt+0x18, then `FUN_004c1070(ch, param_6)`. `[INFERENCE]` the pair is
loop-prefix + loop-body, the 0x9B8 class being a paired
CStaticBurikoWaveBoxOGG-like decoder.

## 6. Correction to Grp2_Snd0.md

`FUN_004c98e1` is **CRT `__ftol2_u64`-style double→u64 conversion** (range-checked,
XMM0 in; calls math-error `FUN_004c989d` on overflow) — not itself a "sound-subsystem
tick counter". **RESOLVED 2026-09-22**: there is no clock on that path at all — in
`FUN_0049e5a0` the XMM0 input is `65540.0 / f2` (constant `[0x00514df8]` = 65540.0
— single image-wide byte-search hit for that double, 2026-09-25 —
divided by the play-speed double), and in Snd0.0x2F it is the derived duration
product (§8). The only clocks in the subsystem are the direct `GetTickCount` calls
(ramp arming/tick; `FUN_004bfd30`, `FUN_004c1130`, `0x004c2590`).

## 7. Worker queues (resolved 2026-09-21)


Both queues are consumed by the §2 worker thread under critical section
`00588cdc`; job layout `{resultSlot*, archiveName, fileName, d4, d5}`; the
consumer pops the head (`FUN_004a4737`/`FUN_004a491c` dequeue) and writes the
result dword through `resultSlot`:

- **Queue A** (head `DAT_00588d10`, `FUN_004a4650`) = **archive read jobs**.
  `d5 == 0` → `FUN_00470620(out, archiveName, fileName)` = path join with root
  `DAT_0053d0e0` (+ fallback root `DAT_0053dd20`, fatal strings `DAT_0050effc`/
  `0050f048`) → `FUN_00470400` archive-entry read; result or −1 → slot.
  `d5 != 0` → `FUN_004726f0(archive, name, name2, d4, d5, NULL)` (partial read /
  offset form); success → `d5`, else −1.
- **Queue B** (head `DAT_00588d30`, `FUN_004a4830`) = **async sound loads**.
  Worker `FUN_0049e050(ch, archiveName, fileName, p4, p5)`: `FUN_004c2390(ch)`
  pre-clear, `FUN_0049df30` direct load from root; miss (0xC) → archive resolve
  `FUN_00407730(DAT_0053ec8c, entry, join(root, archiveName), fileName)` →
  `FUN_004c1e40(ch, entry, fileName, p4, p5, DBL_MAX)` stream create. Result
  mapping to the slot: 0 → 0, 0xC → 0x80000001, 0xE → 0x80000002, other →
  0x8fffffff.
- **SE registry RESOLVED 2026-09-22.** Base `DAT_00585c00`, **128 slots × 0x40**.
  `FUN_0049e5a0(slot, spec, param, f2)` (queue-C completion) snapshots the first
  0x40 bytes of the SE **spec struct** (= the bw-file header fields, 4×`MOVUPS`)
  into the slot, then overwrites `+0x3C` with `(u32)(65540.0 / f2)` — a
  **speed-adjusted scale, not a timestamp**. Spec layout (consistent with the
  extraction-verified bw header): `d0` (+0x00) = header size 0x40, `d2` (+0x08) =
  payload size (`d0+d2` = whole-file byte count → `CMemoryStorage` buffer),
  `d3` (+0x0C) = uncompressed size, `d4` (+0x10) = sample rate, `d0xC` (+0x30) =
  codec id (§3 table) `[INFERENCE: d3 counts sample-frames, else duration is
  approximate by block-align]`. **Snd0.0x2F** `FUN_0049e6a0(slot)`: if
  `slot+0x10` (rate) == 0 → push 0; else push
  `(u64)((d3·1000.0/d4)·(double)stamp) >> 16` — i.e. ≈ `uncompressed·1000 /
  (rate·f2)` ms = **total play duration adjusted by speed f2** (65540/65536 ≈
  1.000061 fudge from the stamp/shift pair). Constant `[0x00514db0]` = 1000.0.
  Unregister = `FUN_0049e630(slot)` (Snd0.0x22 stop): `memset` 0x40 +
  `FUN_004c1b70(slot)`. Status codes `FUN_004c15e0`: 0x14 device not ready,
  0x15 slot ≥ 0x80, 0x13 slot inactive. Single-source BGM loader sibling
  `FUN_004c05a0` (stream codecs 0/1/2/3 → `CStreamBurikoWaveBox*`, sizes
  0xD0/0xB0/0x8E8/0x388, ctors `FUN_004c67b0`/`FUN_004c5ee0`/`FUN_004c7170`/
  `FUN_004c7a70`) applies the same block init (`+0x28 = param_3` volume,
  ramp2 off, `+0x40 = 0x80`) and `FUN_004c1070(ch, param_4)` pan.

  **Loop contract (resolved 2026-09-26).** The wavebox carries a loop config
  at +0x68 (bits) / +0x6C (0), written only by `FUN_004c5bb0(box, param_6 & 2, 0)`
  and only when `(param_6 & 1) != 0` inside `FUN_004c05a0`. The base ctor chain
  (`FUN_004c7a70` → `FUN_004c7770` → `FUN_004c5a00`, which `memset`s +0x50..+0x8F)
  leaves both fields **0 = no loop**. `FUN_004c5bb0` has exactly one caller
  (0x004c06cf), so nothing else ever sets it. Callers:
  - **Snd0.0x11** → `FUN_004c1ef0` → `FUN_004c0450(..., param_6 = 0)` — no
    configure call → box stays 0 → **BGM plays once** (port matches).
  - **Snd0.0x12 single-source** (`FUN_004c0850`, fileA == fileB): loop pop maps
    `0 → 1` (configure, no loop), `nonzero → 3` (configure + loop).
  - **Snd0.0x12 pair** (fileA != fileB): the **raw pop** is forwarded as
    `FUN_004c0d60` `param_4` (no 1/3 mapping); the pair's loop query returns
    it raw and the driver tests nonzero — see the loop consumer below.

  The streaming consumer is **Wavelib** (`f:\program\wavemaster\wavelib\src\
  dsspeakermodel.cpp` assert strings in `FUN_004c3fd0`): the per-channel voice
  manager (block+0x04) is a DsSpeakerModel; `FUN_004c3fd0` = voice start (pulls
  the wave format via box vt+0x10, creates the DSound buffer, stores the box at
  speaker+0x6C, sets speaker+0x68 = 1 via `FUN_004c4700`).

  **Loop consumer (fully resolved 2026-09-26, was `[INFERENCE]`).** The DSound
  pump `FUN_004c4170` locks the buffer and calls box **vt+0x08 = `FUN_004c58d0`**
  (shared fill driver) per region. The driver decodes until end-of-stream, then:
  `if (box vt+0x24() == 0) stop; else box vt+0x28()` —
  - vt+0x24 (loop query), single box: `FUN_0044c780` = `return *(box+0x68)` —
    the raw loop-config field. Default 0 → **play once**.
  - vt+0x24, pair box (vtable `0x004f126c`): `FUN_004c80f0` = return the RAW
    +0x9B4 loop pop (set by `FUN_004c81f0`) while the pair is active (+0x9B0),
    else 1. The driver tests **nonzero**, so any nonzero pop loops the pair.
  - vt+0x28 (rewind): `FUN_004c60e0` = `*(box+0x1C) = *(box+0x6C)` — seek to
    the loop-start frame (+0x6C, always 0 from `FUN_004c5bb0(box, v, 0)`; the
    pair's ctor memset also leaves it 0) → loop restarts at frame 0.

  Consequence for the port: `loop = (pop != 0)` is **exact for every pop
  value on both 0x12 paths** (single: the 1/3 mapping makes +0x68 = 0/2;
  pair: raw nonzero test). 0x10/0x11 play-once is exact (field stays 0).
- Resolved 2026-09-21: `FUN_004c1630` = thin wrapper (enter/leave critical
  section `0x5281a8` around the §3 voice start `FUN_004bfbb0`). `DAT_00588d14`
  = **worker-thread alive flag**, written only inside `FUN_004a4b80` itself
  (`0x004a4c39`/`0x004a4cb5`), read by its own loop — not an external spawner.
- Decode backend below the bw→OggS unwrap **RESOLVED** (2026-09-21):
  **statically-linked libogg + libvorbis (vorbisfile)**. Evidence: credit
  string at `0x005a4650` "BURIKO General Interpreter uses the OggVorbis
  libraries…"; RTTI class family `.?AVCStaticBurikoWaveBoxOGG@@`
  (`0x00526cf0`), `.?AVCBurikoWaveBoxOGGModel@@` (`0x00526d18`),
  `.?AVCStreamBurikoWaveBoxOGG@@` (`0x00526f30`),
  `.?AVCStreamBurikoWaveBoxOGGFileExchange@@` (`0x00526f58`); the only
  "OggS" magic constant in the exe sits at `0x00514ba8`, consumed by
  `FUN_004bf000` (≥0x1B-byte header check → capture compare → hand pages
  to the codec layer) — **named 2026-09-22 as `ogg_sync_pageseek`**
  (libogg, see §8.1). `FUN_004c7f10` = ctor of the
  0x9B8-byte `CStreamBurikoWaveBoxOGGFileExchange` (base
  `CWaveStreamCtrlEventListener`, vt at +0x380, own vt at +0, last field
  +0x9B4) — the "paired decoder" is this class instance, not vendor DSP
  code.

### 8.1 vorbisfile/libogg naming (RESOLVED 2026-09-22, statically-linked — no import thunks)

Named by structural decompile match against libvorbis `vorbisfile` / libogg sources, exhaustively
enumerated over the vorbisfile block `0x004ad700-0x004b0c00`.

Public `ov_*` API (7 pinned):

| VA | Name | Evidence |
|---|---|---|
| `0x004aefb0` | `ov_clear` | frees os body/lacing/granule, clears vi/vc per link, callbacks.close at vf+0x2C8, memset(vf,0,0x2D0) |
| `0x004af110` | `ov_open_callbacks` | calls `_ov_open1` (0x004aec30) then `_ov_open2` (0x004aedf0) |
| `0x004af150` | `ov_pcm_total` | returns int64 pcmlengths[i*2+1] (vf+0x44, 0x10 stride); i==-1 recursion |
| `0x004af1f0` | `ov_raw_seek` | `_seek_helper` + ogg_stream_init(current_serialno), pcm_offset rebuild from prior links |
| `0x004af6d0` | `ov_pcm_seek_page` | granulepos bisection, 0x10000 `_get_next_page` windows, converges via ov_raw_seek |
| `0x004b0160` | `ov_pcm_seek` | ov_pcm_seek_page then decode-until-target via `_fetch_and_process_packet` |
| `0x004b0610` | `ov_read` | 7 params; float→int ×32768.0/×128.0 clamps, bigendianp swap, word/sgned branches; thunk 0x004b0a30 tail-calls it |

Internals: `_ov_open1` 0x004aec30, `_ov_open2` 0x004aedf0, `_fetch_headers` 0x004add50,
`_get_next_page` 0x004ad980, `_get_prev_page_serial` 0x004adaa0, `_seek_helper` 0x004ad8f0,
`_fetch_and_process_packet` 0x004ae880, `_make_decode_ready` 0x004ae720, `_initial_pcmoffset`
0x004ae150, `_bisect_forward_serialno_candidate` 0x004ae2a0.

libogg/libvorbis anchors: `ogg_sync_pageseek` **0x004bf000** (corrects the earlier "bw demuxer"
label — the OggS check here is libogg page validation), `ogg_page_checksum_set` 0x004beed0,
`ogg_sync_buffer` 0x004bef60, `ogg_page_serialno` 0x004becc0, `ogg_page_granulepos` 0x004bec40,
`ogg_stream_pagein` 0x004bf180, `ogg_stream_reset` 0x004bf510, `ogg_stream_clear` 0x004bf480,
`ogg_stream_packetout` 0x004bf530 (discard variant 0x004bf650), `oggpack_read` 0x004bf8a0,
`vorbis_synthesis_headerin` 0x004b2050, `vorbis_packet_blocksize` 0x004b2580,
`vorbis_info_clear` 0x004b1b60, `vorbis_comment_clear` 0x004b1af0.

Engine glue: the `OggVorbis_File` (0x2D0 bytes) is embedded at `CStreamBurikoWaveBoxOGG`+0xA8
(class size 0x388, opened flag +0x378); callbacks table at `0x005252c0` (read `0x004c76b0`, seek
`0x004c76d0`, close `0x0041ff40`, tell `0x004c7750`); open `0x004c78b0` (ov_open_callbacks, copies
vf to this+0xA8); decode loop `0x004c7950` (ov_read word=2 sgned=1 LE + volume scale); rewind
`0x004c7be0` (ov_pcm_seek(vf,0) under critical section); close `0x004c7880` (ov_clear when
opened). BW-container header offset = 0x40 bytes (seek adds, tell subtracts — header consumed
before ov_open).

Not pinned: `ov_time_seek(_page)`, `ov_info`, `ov_comment`, `ov_streams`, `ov_seekable`,
`ov_serialnumber`, `ov_bitrate*`, `ov_*_total/tell` (except ov_pcm_total), `ov_read_float`,
`ov_crosslap` — block exhaustively enumerated, no unnamed gap slots
`[INFERENCE: linker dropped unreferenced publics; engine reads channels/rate from bw-header
fields and tracks position in its wave-buffer layer]`.
