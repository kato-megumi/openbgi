# Ethornell BGI Reverse Engineering & Architecture Reference

This document details the internal architecture, opcode dispatch mechanism, and reverse engineering methodology of the Ethornell Buriko General Interpreter (BGI) engine, based on binary analysis of `amachoco.exe` (and related BGI engine versions).

Subsystem deep-dive specs (2026-09-22): `docs/amachoco/specs/Transition_Engine.md` (apply-side
object machinery, CProcCtrlDspObjBC, command stream, Grp0.0x29 factory; move/slide
init `FUN_00436ee0` + eased stepper `FUN_00437700` §5a; **easing evaluator
`FUN_0041f5d0(value, curve1-15)` resolved** — cosine/pow-2.5/deg-6 curves,
linear default, §11; **display-object `FUN_00431xxx` family resolved** —
sub-slot array +0x1D8 (visible/child/x/y/alpha), scroll fields +0x390/+0x394,
axis +0x398, raster-wrap advance `FUN_004314e0`, §11; **command 0x0C =
worker-signal register write `FUN_00437060`** — one-shot per list node, ack
counter at +0x10, §10a),
`docs/amachoco/specs/Renderer_Present_Chain.md`
(Grp0.0x00 → dirty flag → present tick → main frame loop `FUN_00497540`; device layer =
**Direct3D 9** — `DAT_0053c7ec` is the raw `IDirect3DDevice9*` **CONFIRMED against
the canonical dumped D3D9 vtable — no vendor wrapper; every observed offset matches
with uniform shift 0** (SetRenderState +0xE4, SetTexture +0x104, TSS +0x10C,
SetSamplerState +0x114, DrawPrimitive +0x144, SetFVF +0x164, SetStreamSource
+0x190; UpdateTexture +0x7C upload); **shader =
`ID3DXEffect*` via `GetProcAddress(d3dx9_43.dll, "D3DXCreateEffect")`** from embedded
resource 0x81 "SHADER", uniforms `g_f2SizeOfSourceTexture01`/
`g_f2AvailableAreaOfSourceTexture01` §5.0a; D3D9 startup/adapter validation §5.0b;
draw state cluster decoded (BLENDOP=ADD, SRC/DESTBLEND alpha, MODULATE stage
setup, LINEAR min/mip filters); **Grp0.0x02 =
SetFrameRateLimit** via `FUN_0046bd90`, boot default 250 fps; **staging-texture
format flag `DAT_0053c760` resolved** = X8R8G8B8(22)/A8R8G8B8(21) selector for the
SYSTEMMEM CreateTexture in `FUN_00468e00`; **boot init sequence fully annotated**
(~40 calls: volume defaults 0x80, SE registry memset, global-bank frees, input
registry + root-layer registration, key-transition table zeroing, event/timer/record
flushes, deferred-manager reset, `system.arc`+`ipl.bp` name materializer)),
`docs/amachoco/specs/Sound_Subsystem_Internals.md` (worker thread, deferred SE load pipeline,
channel/volume model; **volume contributions +0x28/+0x40 = two linear ramp cells
driven by a GetTickCount tick** (`0x004c2590`: 16 BGM + 128 SE blocks, stepper
`FUN_004c2190`); Snd0.0x16 arms ramp1 (fade volume), BGM play arms ramp2 (fade-in);
**SE registry `DAT_00585c00` = 128×0x40 spec snapshots (= verbatim BW file headers),
Snd0.0x2F = speed-adjusted
duration query** `≈ uncompressed·1000/(rate·f2)` ms, §8; **BW file header decoded
2026-09-22** (`bw` magic, +0x08 data size, +0x0C PCM sample count = OGG granule-exact,
+0x10 rate, +0x14 channels, +0x30 codec id; BURIKO ARC20 raw-entry fields +0x60 offset /
+0x64 size also pinned, Archive §3); BGM = dual-source OGG pair
loader `FUN_004c0d60`, worker
queues A=archive-read / B=async-sound-load §7; **decode backend = statically-linked
libogg/libvorbis** behind the CStreamBurikoWaveBoxOGG class family, §8),
`docs/amachoco/specs/Archive_File_Subsystem.md`
(lookup roots, 64 MB scratch, format sniff + extract with error codes;
**"CompressedBG___" = Huffman+LZ77 background codec, 24bpp auto-promoted to 32bpp**,
§4; **Sys0.0x24/0x25 = wildcard file enumeration** via FindFirstFileW
`FUN_004716b0` (engine has no `xxx` rewriting), §6; **innermost BF_Movie bit
helpers resolved**: `FUN_004aba60` = raw MSB-first bit reader, `FUN_004ab8e0` =
two-level Huffman symbol decoder (8-bit peek table + 0x18-stride tree walk), §4),
`docs/amachoco/specs/Blit_Transfer_Modes.md` (universal blit dispatcher `FUN_0040b6b0`:
**all 16 transfer modes named with formulas** — alpha-over, additive, subtractive,
multiply, screen, dst-α attenuation, overlay/hard-light, key-mask clear, tint blends,
channel-select copy — inverted-α aliases, format compat matrix, SIMD leaves; the mode
enum is script-visible via Grp1 `FUN_004a3b40` validation; **spec COMPLETE**:
format ids fmt 0 = RGB555 / fmt 3 = 32bpp channel-symmetric, tint-family +
0x41-clear leaves decoded, mode-0x88 gate keyed on the runtime blend-ramp table
`DAT_0052c4d0` (16-byte stride, row = srcα>>1), mesh/vector rasterizer
`FUN_0041ebe0`/`FUN_0041eec0`
mapped to the Grp1 type-4 objects with the `DAT_0052cd08` worker pool),
`docs/amachoco/specs/Font_Text_Engine.md` (**CFontDx glyph engine**: face-name id
registry, private GDI font loads from disk/archive, alias+charset table
`DAT_0052cd58`, factory+font cache on `DAT_0053e96c`, per-glyph 8bpp gray
LRU cells, default rasterizer = supersampled TextOutW ×4 + box downsample
with CP932 remaps ♡♥♪☆; Ext0.0xC0-0xC7 corrected),
`docs/amachoco/specs/Input_Event_Model.md` (§13 registry family resolved:
`DAT_0053ed20`/`DAT_0053ed3c` = sentinel-head input/key-floor lists,
**Sys0.0x18/0x19 = input-layer register/unregister** (`FUN_00492ce0/00492d20`,
handle `(n<<16)|0xFFFF`), `FUN_00478fa0` key-state aggregator with mouse bits;
cursor-provider registry `DAT_0053e02c`; `FUN_0046dca0/0046dcd0` click-target
resolver + capture registrar posting event 0x1000; `FUN_00468820` =
screen↔logical letterbox coordinate mapper).
**New 2026-09-22 (late): `docs/amachoco/specs/Platform_Behaviors.md`** (launch/elevation subsystem —
IsUserAnAdmin→CreateProcessWithTokenW launcher `FUN_0047db60` + Sys0.0xE2/0xE3, drive-presence
probe `FUN_0046f580`, Sys1.0x07-09 identity opcodes, special folders `FUN_00471c60` + Sys0.0xFB,
HKLM Uninstall writer; **Sys1.0x31** HTTP fetch; Grp0.0xC4/0xC5 GDI+ image load/save with
BMP/JPEG/GIF/TIFF/PNG encoders; CD-DA Snd0.0x80/81/83/84; product-key dialog **Ext0.0x86** +
debug tuner dialog 127) **and `docs/amachoco/specs/RTTI_Class_Inventory.md`** (all 162 RTTI class names:
CDspObj* DSP graph, DirectShow base classes, CProc*/DC*/DCTE* families; class↔ctor binding
recipe; libvorbis/CRT/DirectShow boundary anchors) **+ `docs/amachoco/specs/Class_VTable_Slot_Map.md`**
(all 114 bound vtables / 1620 slots with per-slot anchor status; **CDspObj/CDspObjBack 64-slot and
CProc* 49-slot virtual contracts decoded**; **slot 27 = image-cache status (constant
`0x80000001`) — Grp0.0x3F poll fatals on every valid handle, closed as no-valid-target; the four
handle families RTTI-named — CDspObjFilter `0x90000000` / CDspObjEffector `0x91000000` /
CDspObjMap `0xA0000000` / CDspObjLandscape `0xA1000000` — with lifecycle opcodes Grp0.0x60/0x61,
Grp0.0x70/0x71, Grp1.0x60/0x61 decoded**). Opcode-layer specs: `docs/amachoco/specs/{Sys0_Grp0,Grp1,Grp2_Snd0,
Eval0_objects,BGI_gdb_Save,Input_Event_Model}.md`.

---

## 1. Reverse Engineering Methodology

To analyze BGI engine executables (Win32 PE) without requiring heavy proprietary debuggers:

### Step 1: Identifying Core VM Diagnostic Strings
BGI compiles with descriptive Japanese error messages for every instruction category and thread exception. In the `.rdata` section, the critical error format strings are:
- `Thread [ %d ] , IP [ $%.8X ] , Instruction [ $%X ]\n\n%s` (at VA `0x0050EEF4`)
- `未定義の基本命令 $%02X を検出しました`
- `未定義のシステム制御命令 $80%02X を検出しました`
- `未定義のシステム制御命令 $81%02X を検出しました`
- `未定義のグラフィック制御命令 $90%02X を検出しました`
- `未定義のグラフィック制御命令 $91%02X を検出しました`
- `未定義のグラフィック制御命令 $92%02X を検出しました`
- `未定義のサウンド制御命令 $A0%02X を検出しました`
- `未定義の拡張命令 $B0%02X を検出しました`
- `未定義の拡張命令 $C0%02X を検出しました`
- `未定義の評価命令 $D0%02X を検出しました`
- `未定義の拡張命令 $E0%02X を検出しました`
- `未定義のユーザー定義命令 $FF%02X を検出しました`

### Step 2: Locating VM Thread Structure & Accessors
Searching for the functions that access code space and increment the instruction pointer:
- `VMThread_ReadPC8` (`0x0044C210` in `amachoco.exe`):
  ```x86asm
  MOV EAX, dword ptr [ECX + 0x2c]     ; codeSpace buffer pointer
  MOV ESI, dword ptr [ECX + 0x80]     ; nextInstructionPointer
  MOV dword ptr [ECX + 0x7c], ESI     ; instructionPointer = nextInstructionPointer
  LEA EDX, [ESI + 1]
  MOV dword ptr [ECX + 0x80], EDX     ; nextInstructionPointer++
  MOV AL, byte ptr [ESI + EAX*1]      ; fetch opcode byte
  RET
  ```
- `VMThread_ReadCode8` (`0x0044C230`): reads next byte from `codeSpace` and increments `nextInstructionPointer`.
- `VMThread_ReadCode16` (`0x0044C250`): reads little-endian uint16 and increments by 2.
- `VMThread_ReadCode32` (`0x0044C270`): reads little-endian uint32 and increments by 4.
- `VMThread_PopStack` (`0x0044C2E0`): pops a 32-bit uint from thread stack.
- `VMThread_PushStack` (`0x0044C300`): pushes a 32-bit uint onto thread stack.

### Step 3: Finding the Opcode Dispatch Loop
Tracking references (xrefs) to `VMThread_ReadPC8` leads directly to the primary interpreter execution loop at `0x0046D6E0`:
```x86asm
0046d6e0: MOV ECX, dword ptr [EDI]              ; thread pointer
0046d6e2: CALL 0x0044C210                       ; ReadPC8
0046d6e7: MOVZX EAX, AL                         ; opcode
0046d6ea: MOV dword ptr [EBP + 0x8], EAX
0046d6ed: MOV EAX, dword ptr [EAX*4 + 0x526610] ; Master Jump Table (0x00526610)
0046d6f4: TEST EAX, EAX
0046d6f6: JZ 0x0046d710                         ; Error if handler is NULL
0046d6f8: PUSH dword ptr [EDI]                  ; thread argument
0046d6fa: CALL EAX                              ; invoke handler
0046d6fc: MOV EBX, EAX                          ; return code
0046d6fe: ADD ESP, 0x4
0046d701: INC ESI                               ; increment tick counter
0046d702: TEST EBX, EBX
0046d704: JNZ 0x0046d715                        ; break loop if return != 0
0046d706: CMP ESI, 0x10000000
0046d70c: JC 0x0046d6e0                         ; continue execution
```

### Step 4: Subtable Function Pointer Resolution
To find the handler for any subopcode without guessing:
1. Determine the subtable base address (from Section 2 table).
2. Read 4 bytes at `subtable_base + subopcode * 4` using Ghidra MCP `get_data_at`:
   $$\text{Handler VA} = *(\text{uint32\_t}*)(\text{SubtableBase} + \text{Subopcode} \times 4)$$
   For example:
   - `Grp0.0x10`: `0x004FBF68 + 0x10 * 4 = 0x004FBFB8` -> points to `0x00484FC0`.
   - `Grp0.0x12`: `0x004FBF68 + 0x12 * 4 = 0x004FBFB0` -> points to `0x00485230`.
   - `Grp0.0x16`: `0x004FBF68 + 0x16 * 4 = 0x004FBF98` -> points to `0x00485380`.
   - `Grp0.0x17`: `0x004FBF68 + 0x17 * 4 = 0x004FBF94` -> points to `0x004853F0`.

### Step 5: Disassembly Parameter Counting Invariant
**Ghidra Decompiler Trap**: Ghidra's decompiler often infers inaccurate function prototypes for BGI handlers (e.g. `undefined4 __cdecl FUN_00485380(void *param_1)` or synthesizes `extraout_ECX`), completely obscuring parameters popped from the VM stack.

**Canonical Ground Truth via Raw Disassembly**:
1. Inspect raw disassembly (`disassemble_at` or Capstone):
   - Count every call to `VMThread_PopStack` (`0x0044C2E0`).
   - Note the order of pops. In BGI's stack-based bytecode, operands are evaluated and pushed left-to-right, so the opcode handler pops in reverse order:
     $$\text{First Pop} = \text{Rightmost Argument}, \quad \text{Last Pop} = \text{Leftmost Argument}$$
   - Distinguish scalar pops (`PopStack`) from memory address/buffer pops (which are passed into memory translation helpers to obtain engine pointers).
2. Check for `VMThread_PushStack` (`0x0044C300`):
   - If present, the opcode returns a value on the stack.
   - Trace the return value calculation: `0` vs `1` boolean status, error codes, or queried metrics.
3. Trace delegate calls into engine subsystems:
   - Follow calls to internal manager classes (e.g. `DAT_0053E96C` for bitmap manager, `DAT_0052CD44` for font configuration, `DAT_0052CEB0` for transitions).
4. Observe thread loop return code in `EAX`:
   - `0`: continue execution.
   - `1`: yield thread time slice.
   - `2`: sleep / timer wait.
   - `4`: terminate thread.
---

## 2. Master Opcode Taxonomy & Subtables

The BGI VM uses a 2-level dispatch table:
1. Master table at `0x00526610` indexed by top-level opcode (`0x00`..`0xFF`).
2. Multi-byte group opcodes (`0x80`, `0x81`, `0x90`, `0x91`, `0x92`, `0xA0`, `0xB0`, `0xC0`, `0xD0`, `0xE0`, `0xFF`) read a second byte via `VMThread_ReadCode8` and dispatch through a dedicated subtable.

| Opcode | Handler VA | Subtable VA | Subopcodes | Official BGI Category Name | Description |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`0x00`–`0x7F`** | Direct | `0x00526610` | 83 | **基本命令** | Basic stack/math/memory/branch instructions |
| **`0x80`** | `0x00495CF0` | `0x004FCF68` | 182 | **システム制御命令 (Sys0)** | Thread, memory, filesystem, RNG, OS facilities |
| **`0x81`** | `0x004974D0` | `0x004FD368` | 80 | **システム制御命令 (Sys1)** | Display mode, window, configuration |
| **`0x90`** | `0x0048B870` | `0x004FBF68` | 187 | **グラフィック制御命令 (Grp0)** | Render target, frame surfaces, blit |
| **`0x91`** | `0x00490040` | `0x004FC368` | 101 | **グラフィック制御命令 (Grp1)** | Sprites, layers, blend modes |
| **`0x92`** | `0x00491BC0` | `0x004FC768` | 44 | **グラフィック制御命令 (Grp2)** | Transitions, effects |
| **`0xA0`** | `0x00492840` | `0x004FCB68` | 30 | **サウンド制御命令 (Snd0)** | BGM, voice, sound effects |
| **`0xB0`** | `0x00484B40` | `0x004FBB68` | 51 | **拡張命令 (Ext0)** | Extended math and vector functions |
| **`0xC0`** | `0x004825C0` | `0x004FB368` | 45 | **拡張命令 (Ext1)** | Particle-screen / rain-screen animation objects (create/config/entries/priority; vendor throws 0x0050FB58/0x0050FE30/0x0050FC08/0x00510000; slot 0x40 = CreateRainScreen → handle family 0xC1000000, see handle table). Earlier "string/array" label was wrong — RESOLVED 2026-09-22 |
| **`0xD0`** | `0x004838D0` | `0x004FB768` | 50 | **評価命令 (Eval0)** | Expression evaluation and comparison helpers |
| **`0xE0`** | `0x004664C0` | `0x004FAF68` | 9 | **拡張命令 (Ext3)** | Secondary extensions |
| **`0xFF`** | `0x004A5430` | `0x00588D90` | Custom | **ユーザー定義命令** | Plugin / external DLL functions |

**Vendor subtable dump — file removed**: `scripts/subtables/amachoco_all_subtables.txt` no longer exists (only the empty directory remains). Ground truth is now read **directly from the binary**: every family subtable is a 256-entry (0x400-byte) block in the contiguous range 0x004FAF68..0x004FD768 — Ext3(0xE0)=`0x004FAF68`, Ext1(0xC0)=`0x004FB368`, Eval0(0xD0)=`0x004FB768`, Ext0(0xB0)=`0x004FBB68`, Grp0(0x90)=`0x004FBF68`, Grp1(0x91)=`0x004FC368`, Grp2(0x92)=`0x004FC768`, Snd0(0xA0)=`0x004FCB68`, Sys0(0x80)=`0x004FCF68`, Sys1(0x81)=`0x004FD368`. Non-null slot counts verified 2026-09-22 by direct table reads: Grp0 187, Grp2 44, Sys0 182, Ext0 51, Eval0 50 (others per the table above). Note the reference doc's older per-opcode VA examples (e.g. `Grp0.0x16 -> 0x00485380`) contain minor drift; direct table reads are ground truth.

**Dispatch-shape parity**: the checker script `scripts/check_subtable_parity.py` is no longer present (status 2026-09-22). Parity is now verified by direct comparison: read the vendor table block at the base VA above, then compare slot-by-slot against the port's tables (`src/opcodes_*.c`). Exact-exe parity requires: every vendor-defined subopcode has a port handler; every vendor-NULL subopcode stays NULL (vendor raises `未定義の…命令` and halts the thread — a ported handler there would silently diverge). Three such divergences were found and removed from the port: `Sys0.0xEF`, `Grp0.0x8A`, `Grp0.0x8B`.

---

## 3. Opcode 0x81 (Sys1) Specifications

The `0x81` group handles window configuration, display settings, and system environment options.

### Dispatcher Implementation (`0x004974D0`)
```c
uint32_t Opcode_Sys1(Thread_t* thread) {
    uint8_t subOpcode = Thread_ReadCode8(thread);
    if (OpcodesSys1[subOpcode] == NULL) {
        printf("[Thread %d]: Error: opcode 0x81%.2X (%d) not implemented\n",
               thread->threadId, subOpcode, subOpcode);
        return 0xFFFFFFFF;
    }
    return OpcodesSys1[subOpcode](thread);
}
```

### Subopcode `0x60`: `SetDisplayModeDimension`
- Disassembly at `0x00496B10` calls `0x0046AFF0`.
- Stack layout:
  - Pops:
    1. `height` (e.g. 960 / `0x03C0`)
    2. `width` (e.g. 1280 / `0x0500`)
    3. `slot` (0..7, e.g. 7)
  - Pushes:
    - Status code `0` on success, `1` if slot >= 8, `2` if width or height is 0.
  - Returns: `0` (continue execution).
- Engine state:
  Stores dimensions into slot arrays:
  - `gDisplayWidths[slot] = width` (VA `0x0052625C + slot * 4`)
  - `gDisplayHeights[slot] = height` (VA `0x00526280 + slot * 4`)

### Subopcodes `0x61`–`0x63`: Display mode count, index and presets
BGI maintains 8 standard display mode presets in `.data` (`0x0052625C` for widths, `0x00526280` for heights):

| Slot | Width | Height | Aspect Ratio | Standard Resolution |
| :--- | :--- | :--- | :--- | :--- |
| **0** | 320 | 240 | 4:3 | QVGA |
| **1** | 640 | 480 | 4:3 | VGA |
| **2** | 800 | 600 | 4:3 | SVGA |
| **3** | 1024 | 768 | 4:3 | XGA |
| **4** | 1024 | 576 | 16:9 | 1024x576 |
| **5** | 1024 | 600 | ~17:10 | WSVGA |
| **6** | 1280 | 720 | 16:9 | 720p HD |
| **7** | 1920 | 1080 | 16:9 | 1080p FHD (overridable at runtime, e.g. 1280x960) |

- **`0x61`**: `GetDisplayModeCount()` (`0x00496B50` -> `0x004687D0`):
  - Pops nothing, pushes `DAT_0053C2F4` (8 at boot = the eight presets below).
    The vendor instead returns `0` when that value is `2` and the physical
    screen is smaller than the requested mode (it refreshes the real display
    size via `FUN_00468580`/`FUN_00468500` and compares); the port does not
    model that clamp.
- **`0x62`**: `SetDisplayModeIndex(v)` (`0x00496B70` -> `0x00468780`):
  - Pops `v`; while `v < 2` stores it in `DAT_00525C08` (read back by
    `FUN_004687A0` from six display-setup call sites) and pushes `1`, else
    pushes `0`. **Not** a width getter (corrected 2026-09-11).
- **`0x63`**: `SetDisplayModeCount(v)` (`0x00496B90` -> `0x004687B0`):
  - Pops `v`; while `v < 3` stores it in `DAT_0053C2F4` — the value `0x61`
    returns — and pushes `1`, else pushes `0`. **Not** a height getter.

### Subopcode `0x30`: `FileIO30` (Generic File Read)
- Function chain in `amachoco.exe`: `FUN_004964f0` -> `FUN_004726f0` -> `FUN_00472550` -> `FUN_00472440`.
- Stack layout:
  - Pops:
    1. `count`: requested byte count (e.g. 324 for save header, 69426 for thumbnail).
    2. `offset`: seek offset within file.
    3. `path`: relative filesystem or archive file path string.
    4. `archive`: archive hint string (e.g. `"sysprg"` or `NULL`).
    5. `dest`: memory pointer to destination buffer.
  - Pushes:
    - Status code:
      - `0`: Success (full read, `n == count`).
      - `1`: File not found or invalid parameters.
      - `2`: Offset at or past end-of-file (`offset >= fileSize`).
      - `3`: Short read (`n < count`).

---

## 3b. Opcode 0x80 (Sys0) Specifications

The `0x80` group implements core OS, memory, filesystem, thread synchronization, and persistent scenario flags.

### 1. Thread Messaging & IPC (`0x47`–`0x4B`)
The BGI engine orchestrates complex multi-threaded presentation (such as the MakerLogo splash sequence and animation controllers) through a per-thread word-oriented message queue:

- **`0x47` (`CheckThreadActive`)** (`0x004939F0`):
  - Pops `threadId`.
  - Pushes `1` if the thread exists and has not terminated (`terminated == 0`), else `0`.
- **`0x48` (`PostThreadMessageWord`)** (`0x00493A20` -> `0x0044C4F0`):
  - Pops `word`, pops `threadId`.
  - Enqueues one 32-bit word into the target thread's wait-queue linked list (at `thread + 0x64`).
  - *Critical RE Insight*: Opcode `0x48` is NOT a no-op; it drives the master-to-slave animation dispatch chain. For example, one boot thread posts `0x40FFFFFF` to the animation thread; the animation thread pops this message, initiating the scene fade-out.
- **`0x49` (`ReceiveThreadMessageWord`)** (`0x00493A70` -> `0x0044C530`):
  - Pops `destPtr` (resolved address).
  - Dequeues one word from the calling thread's message queue, writes it to `*destPtr`, and pushes `1` (got message). If the queue is empty, writes `0` to `*destPtr` and pushes `0`.
- **`0x4A` (`PostThreadMessageBuffer`)** (`0x00493AA0`):
  - Pops `destPtr`, pops `count`, pops `threadId`.
  - Posts $N$ consecutive 32-bit words from `destPtr` into the target thread's message queue.
- **`0x4B` (`ReceiveThreadMessageBuffer`)** (`0x00493B50`):
  - Pops `destPtr`, pops `count`.
  - Dequeues up to `count` words from the calling thread's queue into `destPtr`. Pushes the actual number of words received (`got`).

### 2. Script Flag Subsystem (`0x88`–`0x8B`)
BGI maintains dynamic named bitfield groups for persistent scenario flags (engine VAs `0x0044E450` / `0x0044E5A0` / `0x0044E610` / `0x0044E6D0`):

- **Addressing & Layout**:
  - Flags are addressed bit-by-bit: `byteIndex = flag >> 3`, `bitMask = 1 << (flag & 7)`.
  - Memory buffer size for $N$ bits is `(N + 7) / 8` bytes.
- **`0x88` (`CreateFlagGroup`)** (`0x00494670` -> `0x0044E450`):
  - Pops `bitCount`, pops `groupName`.
  - Allocates or resizes the named flag group. When resizing, existing bit states are preserved up to `min(oldBytes, newBytes)`.
  - Pushes `1` on success, `0` on allocation failure (`bitCount == 0`).
- **`0x89` (`SetFlagBit`)** (`0x004946B0` -> `0x0044E5A0`):
  - Pops `value` (0 or 1), pops `flagNumber`, pops `groupName`.
  - Sets or clears the specified bit.
  - Pushes translated status: `0` (success), `1` (group not found `0x80000002`), `2` (flag out of range `0x80000003`).
- **`0x8A` (`SetFlagRange`)** (`0x004946F0` -> `0x0044E610`):
  - Pops `range`, pops `value`, pops `flagNumber`, pops `groupName`.
  - Sets or clears bits in the range `[flagNumber, flagNumber + range - 1]`.
  - Pushes translated status: `0` (success), `1` (no group), `2` (out of range), `3` (invalid range `0x80000004`).
- **`0x8B` (`GetFlagBit`)** (`0x00494740` -> `0x0044E6D0`):
  - Pops `flagNumber`, pops `groupName`, pops `outValPtr`.
  - Reads the bit value into `*outValPtr` as a 32-bit dword (`*outValPtr = bit ? 1 : 0`).
  - Pushes status code (`0` = success, `1` = no group, `2` = out of range).

---

## 4. VM Thread Lifecycle & Multi-Threading

### Thread Scheduling & Dispatch Loop
In `amachoco.exe`, threads are scheduled round-robin in the engine loop at `0x0046D830`:
1. Each active thread is dispatched via `0x0046D6C0(threadsArray, threadId)`.
2. The instruction loop at `0x0046D6E0` executes bytecodes until the opcode returns non-zero (`EBX != 0`).

### Opcode Return Codes
- **`0`**: Success / continue executing instructions within the current thread time slice.
- **`1`**: Yield / normal end of time slice.
- **`2`**: Asynchronous wait / sleep ticks (e.g. `Sys0.Sleep` or scheduled push wait).
- **`3`**: User breakpoint / debug interrupt.
- **`4`**: Thread termination. Triggered by `Opcode_Ret` (`0x17`) when the frame depth is 0.
  - `FUN_0047f3b0` (Ret) is exactly: `if (*(thread+0x84) <= *(thread+0x40)) return 4;` else `bp = FUN_0044c330(thread)` (BP −= 4, read `*(localMem + BP)`), `FUN_0044c1e0(thread, bp)` (write the return IP into `+0x7C` and `+0x80`), `FUN_0044c390` (pop/free the head frame node of the list at `+0x58`), `return 0`.
  - Field map: `+0x84` = BP, `+0x4C` = localMem base, `+0x40` = localMem region *start offset*, `+0x44` = localMem *size* (`FUN_0044be40` = `*(0x44) + *(0x40)` = region end, the bound Call `FUN_0047f360` and `0x11` `FUN_0047f190` check BP against). The port's localMem is a separate array starting at 0, so the vendor's "`BP > *(0x40)`" is exactly the port's "`basePointer != 0`".
  - `0x45` (`FUN_0045cc80`) is a bare `return 4` — the slot is *not* a no-op; executing it kills the calling thread.
  - At `0x0046D8B3`, the VM deactivates the thread slot (`[eax + edi*8] = 0`), freeing the thread from future scheduling passes.

### Thread Creation & Return Frames
- **`Sys0.0x44` (`CreateThread`)**: Pops `archiveName`, `programName`, `stackSize`, `codeSize`, `memorySize`. Loads target `._bp` program, assigns a unique `threadId`, and queues it into the active thread list.
- **Return Address Storage Architecture**:
  - In BGI bytecode, subroutine calls (`Opcode_Call` `0x16`, `Opcode_Ret` `0x17`, and `Opcode_UserCall` `0xFF`) store return instruction pointers in a dedicated call-frame structure (`Thread_WriteReturnAddr` / `Thread_ReadReturnAddr`), **not** on the data operand stack.
  - Pushing return addresses onto the operand stack corrupts function parameters and evaluation state.
- **Thread object reuse is a heap artifact, not an engine feature**:
  - `Sys0.0x44` → `FUN_00497d80`: allocates a 0x20000 scratch buffer (`FUN_004c8e7b`), loads the `._bp` program into it (`FUN_00470620`), then calls `FUN_0044bc70`, which walks the thread list to its tail and appends `FUN_004c8e3d(0x8c)` = **`operator new(0x8c)`** (which is `FUN_004db0be` + `__callnewh`) constructed by `FUN_0044b930(thread, id, stackSize, codeSize, memorySize, 1, 0)`. The value pushed to the script is `FUN_00431ec0(thread)` = `*(thread+8)`. Nothing here reuses terminated threads — the block comes from the CRT heap.
  - Terminating a thread frees its `VMThread` block back to the CRT heap, so the *next* thread created can land on a previously freed block.
  - Which freed block comes back is CRT heap free-list state and is not derivable from engine state.
  - **Port model**: create a genuinely new thread (fresh id, tick 0) per `Sys0.0x44`; the port does not replicate CRT heap block reuse.
---

## 5. Graphics & Presentation Architecture

### 1. Object Model & Handle Encoding
All graphical surfaces and display layers in the BGI engine are addressed through 32-bit typed object handles:

| Object Type | Handle Pattern | Index Range | Description |
| :--- | :--- | :--- | :--- |
| **Sprite** | `0x80000000 \| id` | `0`..`511` | Textured quads with position, opacity, scale, rotation, and flipping (`FUN_00445840` → manager+0x5C table, 512 entries) |
| **Filter** | `0x90000000 \| id` | `0`..`7` | `CDspObjFilter` (0x15C B, vt `0x0050CA24`), manager+0x864 (`FUN_004462c0`); create `Grp0.0x60`, destroy `Grp0.0x61` |
| **Effector** | `0x91000000 \| id` | `0`..`7` | `CDspObjEffector` (0x1D8 B, vt `0x0050C9A8`; global update list `DAT_0052CD34`), manager+0x88C (`FUN_004465a0`); create `Grp1.0x60`, destroy `Grp1.0x61` |
| **Map** | `0xA0000000 \| id` | `0`..`7` | `CDspObjMap` (0x1CC B, vt `0x0050CC14`), manager+0x8B4 (`FUN_00446b10`); create `Grp0.0x70`, destroy `Grp0.0x71` |
| **Landscape** | `0xA1000000 \| id` | `0`..`3` | `CDspObjLandscape` (0x18C B, vt `0x0050CB98`), manager+0x8DC (`FUN_00446f40`); create/destroy/query `Grp1.0x70/0x71/0x73` (see `Grp1.md` 0x70-0x7F) |
| **Message window / icon** | `0xB0000000 \| id` | `0`..`15` | manager+0x8F4 (`FUN_004478b0`); the handles Grp2.0x90 `WindowDrawTextAsync` pops |
| **Screen (Window)** | `0xC0000000 \| id` | `0`..`7` | Presentation windows, message layers, nameplates, text overlays (`FUN_004483f0` → manager+0x93C) |
| **Rain screen** | `0xC1000000 \| id` | `0`..`7` | `CDspObjRainScrn` (0x1C4 B, vt `0x0050CD0C`), manager+0x964 (`FUN_00448b20`); create `Ext1.0x40` (handler `0x00481e10` → `FUN_00448a00`, cap 8, config via `FUN_0042a270`, registers into draw list +0x14); destroy-all `FUN_004489c0` — RESOLVED 2026-09-22 |
| **Group** | `0xF0000000 \| id` | `0`..`31` | Hierarchical containers propagating transforms to members (`FUN_00449350` → manager+0x98C) |
| **Group family B** | `0xF1000000 \| id` | `0`..`7` | manager+0xA14 (`FUN_00449730`) |

Resolution: **`FUN_0044a330`** tries the ten tag resolvers in order (0x80000000 → … → 0xF1000000);
all tables live in the boot-created **0xA40-byte scene controller `DAT_0053e968`** (`FUN_00449940`:
draw-command list at +0x14 with 0x400 capacity, 512-entry sprite table at +0x5C, per-family tables
+0x864..+0xA14). A `NULL` handle returns the manager's +0x50 fallback sub-object.

### 2. Object Hierarchies & Transforms
- **Master-Slave Attachments (`Grp1.0x3E` / `0x0048F060`)**:
  - Pops `masterOffsetY`, `masterOffsetX`, `slaveHandle`, `masterHandle`.
  - Links the slave object to the master. When rendering, `slave.posX = master.posX + slave.offsetX`.
- **Group Containers (`Grp0.0xDE`, `0xE4`, `0xE5`)**:
  - `Grp0.0xDE` (`CreateGroupObject`): Allocates group handle `0xF0000000 \| id`.
  - `Grp0.0xE4` (`AttachObjectToGroup`): Pops `objectHandle`, pops `groupHandle`. Adds object to group member list.
  - `Grp0.0xE5` (`SetGroupTransform`): Pops `opacity`, `y`, `x`, `groupHandle`. Cascades position and opacity to all member objects.

### 3. Screen Object Lifecycle & Backing Surfaces
- **Window Creation (`Grp0.0x81` / `0x004890B0`)**:
  - Pops `height`, `width`. Allocates `Screen_t` and associated RGBA32 surface and backing bitmap.
  - *Allocator Architecture*: Free slots must be scanned dynamically across `0 .. RENDERER_MAX_SCREENS`. Decrementing a simple counter on destruction causes slot fragmentation and leaves inactive holes.
- **Window Destruction (`Grp0.0x82` / `0x00489110`)**:
  - Pops `handle`. Frees GPU texture, CPU surface, and pixel buffer; nulls slot and decrements allocation count.
- **Window Backing Assignment (`Grp0.0x83` / `0x00489150`)**:
  - Pops `windowHandle`, pops `bitmapSlot`. Sizes the specified bitmap slot (e.g. `0x18FF`) to the window's drawable dimensions and binds it as the window's backing drawing canvas (`FUN_00447E20`).
- **Draw Bitmap to Window (`Grp0.0x86` / `0x00489280`)**:
  - Pops `bitmapSlot`, `unknown1`, `unknown2`, `windowHandle`. Blits bitmap pixels directly to the window surface.

### 4. GPU Presentation & Opacity Scaling
- **Vendor Rendering Engine**:
  - In `amachoco.exe`, graphics are rendered via Direct3D 9 (`d3d9.dll`, initialized at `0x004692D0`) as textured screen-aligned quads using `IDirect3DDevice9::DrawPrimitive(D3DPT_TRIANGLESTRIP)` with flexible vertex format `D3DFVF_XYZRHW \| D3DFVF_DIFFUSE \| D3DFVF_TEX1`.
  - Software fallback uses GDI `CreateDIBSection` (`0x00432C34`) and `StretchDIBits` (`0x0046B92D`).
- **OpenBGI SDL2 Implementation**:
  - Implemented via hardware-accelerated `SDL_Renderer` with lazy texture creation (`Renderer_GetScreenTexture`, `Renderer_GetBitmapTexture`) and dirty invalidation flags.
  - Logical canvas scaling via `SDL_RenderSetLogicalSize(sdlRenderer, 1280, 720)` decouples authoring resolution from physical window sizing (`Sys1.0x60`).
- **Opacity Scaling & Normalization**:
  - Direct UI calls specify opacity on a `0`..`256` scale (where 256 = 100% opaque).
  - *Critical Engine Bug*: In SDL2, `(Uint8)256 == 0`. Without clamping `(opacity >= 256) ? 255 : (Uint8)opacity`, fully opaque surfaces render as 100% transparent.
- **Screen Capture vs Presentation (`Grp0.0x04` / `Grp0.0x05`)**:
  - `Grp0.0x04` (`CaptureScreen`): Pops `slot`. Captures current backbuffer pixels into `renderer->bitmaps[slot]`.
  - `Grp0.0x05` (`CaptureScreenWithTransition`): Pops `mode`, pops `slot`. Captures backbuffer with transition style into `slot`.
  - *Invariant*: In SDL2, `SDL_RenderReadPixels` must be invoked **before** `SDL_RenderPresent`; invoking it after presentation reads a swapped/cleared backbuffer (solid black).

### 5. Bitmap Storage & Management (`Grp0.0x10`–`0x17`)
BGI manages bitmap assets in a global indexed slot table (managed by `DAT_0053E96C` in `amachoco.exe`):

- **`Grp0.0x10` (`LoadBitmap`)** (`0x00484FC0`):
  - Pops: `filename` (e.g. `"brandlogo"` or `"SGTitle990000"`), `archive` (e.g. `"data02280.arc"`, `"sysgrp.arc"`), `slot` (e.g. `0x0ED0`, `0x1800`).
  - Loads image via container lookup, parses format (DSC, CompressedBG, or PNG), and stores `Bitmap_t` in `renderer->bitmaps[slot]`.
- **`Grp0.0x12` (`FreeBitmap`)** (`0x00485230` -> `0x00408A90`):
  - Pops `slot`.
  - Deallocates bitmap pixel data and GPU texture. Pushes status `1` (success) or `0` (invalid slot).
- **`Grp0.0x16` (`GetBitmapInfo`)** (`0x00485380` -> `0x00408C90`):
  - Pops `slot`, pops `dstPtr` (resolved address).
  - Writes 4 dwords to `dstPtr`:
    `dstPtr[0] = 0`, `dstPtr[1] = width`, `dstPtr[2] = height`, `dstPtr[3] = bpp` (format).
    Pushes `1` if the bitmap exists, else `0`.
- **`Grp0.0x17` (`CheckBitmapValid`)** (`0x004853F0` -> `0x00408AF0`):
  - Pops `slot`.
  - Pushes `0` if bitmap is valid and allocated; pushes `1` if slot is invalid or empty.
  - Returning non-zero when valid triggers engine error dialogs (`指定されたビットマップはBGとしては使用できません`).
---

## 6. Font Subsystem (`Ext0.0xC0`–`0xC7`)

**Deep-dive: `docs/amachoco/specs/Font_Text_Engine.md` (2026-09-22) — supersedes the
earlier one-liners here, several of which were mislabeled.** Corrected
opcode table: 0xC0/0xC1 = intern face name into the id registry
(`FUN_004732a0`, charset stamp SJIS/GB2312/Big5), 0xC2/0xC3 = private GDI
font load from disk (`AddFontResourceExW FR_PRIVATE`) / archive
(`AddFontMemResourceEx`), 0xC4/0xC5 = EnumFontFamiliesExW count/probe,
0xC6 = face-exists across {SJIS, Big5, GB2312}, 0xC7 = alias registry +
engine default font (`FUN_00432220`). Glyph rendering = `CFontDx`
(`FUN_00432080`, 0x11C bytes): factory cache on manager `DAT_0053e96c`
(`FUN_00433fa0`), per-glyph 8bpp gray cells in an LRU cache
(`FUN_004337d0`), dual-path rasterizer (`FUN_00432da0` — default engine:
supersampled `TextOutW` ×4 + box downsample with linear/sine edge fade;
CP932 private-use remaps ♡♥—♪～☆), validators + error codes 0x80000001-6.
Script-facing registration ops resolved: **Grp0.0x0E** = RegisterFontPreset
(fontNumber, height, widthPct, bold, cacheSize → mgr+0x7C list, default
capacity at mgr+0x78), **Grp1.0x0C/0x0D** = engine selector `DAT_0052cd40` /
match constraint `DAT_0052cd44`, **Grp1.0x0E** = RegisterFontTransform
(per-face scale/skew → mgr+0x16C list = the factory `resource`), **Grp1.0x0F**
= CreateFont (force-instantiate via `FUN_00433df0`). Boot font self-test
`FUN_00473140` (engine init) renders 'a' through a temp CFontDx and, if every
probe byte is empty, flips `DAT_00525b84` to engine A for the process
lifetime — the sole caller of `FUN_004325c0`, whose four quality presets are
proven dead (its only EDX input is always 16).

---

## 7. Container & File Formats

### 1. `.arc` Container (PackFile)
- **Header** (16 bytes):
  - Bytes 0–11: Identifier string (`"PackFile\0\0\0\0"` or null-padded `"PackFile"`).
  - Bytes 12–15: uint32 LE `file_count`.
- **File Table** (`file_count` entries, 32 bytes each):
  - Bytes 0–15: char `filename[16]` (null-terminated).
  - Bytes 16–19: uint32 LE `offset` (relative to data section start).
  - Bytes 20–23: uint32 LE `size` (bytes).
  - Bytes 24–31: 8 bytes reserved / null padding.
- **Data Section Offset**: `16 + (file_count * 32)`. Absolute file offset = `data_offset + entry.offset`.

### 2. `BURIKO ARC20` Container
Used in modern BGI games for script and large media packages (`sysprg.arc`, `data02260.arc`, `data05500.arc`):
- **Header** (16 bytes):
  - Bytes 0–11: Magic string `"BURIKO ARC20"` (null-padded).
  - Bytes 12–15: uint32 LE `file_count`.
- **File Table** (`file_count` entries, 128 bytes each):
  - Bytes 0–95: char `filename[96]` (null-terminated Shift-JIS string).
  - Bytes 96–99: uint32 LE `offset` (relative to data section start).
  - Bytes 100–103: uint32 LE `size` (bytes).
  - Bytes 104–127: 24 bytes reserved padding.
- **Data Section Offset**: `16 + (file_count * 128)`.

### 3. `._bp` / `._bs` Container (Buriko Program Bytecode)
- Offset `0x00`: uint32 LE `code_offset` within file.
- Offset `0x04`: uint32 LE `code_size` in bytes.

### 4. DSC Image Format (`DSC FORMAT 1.00`)
- Bytes 0–15: Magic string `"DSC FORMAT 1.00\0"`.
- Offset `0x10` (uint16 LE): Image width.
- Offset `0x12` (uint16 LE): Image height.
- Offset `0x14` (uint8): Bits per pixel (32, 24, or 8).
- Offset `0x18`: Decompressed payload size uint32 LE.
- Offset `0x18` onwards: Compressed stream (sliding-window LZ77 + Huffman frequency table).

### 5. `CompressedBG___` Image Format
BGI's proprietary successor to DSC for full-resolution background graphics:
- **Header** (0x30 bytes):
  - Bytes 0–15: Magic string `"CompressedBG___\0"`.
  - Offset `0x10` (uint16 LE): Width.
  - Offset `0x12` (uint16 LE): Height.
  - Offset `0x14` (uint16 LE): Bits per pixel (24 or 32).
  - Offset `0x20` (uint32 LE): Intermediate decoded stream size (`mid_sz`).
  - Offset `0x24` (uint32 LE): PRNG seed (`seed`).
  - Offset `0x28` (uint32 LE): Table size (`tbl_sz`).
  - Offset `0x2C` (uint8): Checksum additive sum (`chk_add`).
  - Offset `0x2D` (uint8): Checksum XOR sum (`chk_xor`).
- **Decompression Algorithm**:
  1. **Table Decryption**: The frequency table at `+0x30` of length `tbl_sz` is decrypted using an LCG PRNG:
     ```c
     cur_seed = cur_seed * 22695477u + 1u;
     rand_val = (cur_seed >> 16) & 0x7FFF;
     tbl[i] -= (rand_val & 0xFF);
     ```
     Verified against `actual_add == chk_add` and `actual_xor == chk_xor`.
  2. **Frequency Parsing**: 256 symbol frequencies are parsed via variable-length quantity (VLQ / 7-bit continuation bytes).
  3. **Huffman Tree**: 512-node Huffman tree built from sorted symbol frequencies until root weight matches `mid_sz`.
  4. **Bitstream Decode**: Bit-by-bit tree traversal produces intermediate stream of size `mid_sz`.
  5. **RLE Zero Expansion**: Alternating VLQ runs of raw bytes and zero runs expand into delta buffer.
  6. **2D Spatial Predictor**: Reconstructs original pixel bytes:
     $$\text{pred} = \begin{cases} \text{left} & \text{if } y = 0 \\ \text{up} & \text{if } x = 0 \\ (\text{up} + \text{left}) \gg 1 & \text{otherwise} \end{cases}$$
     $$\text{pixel}[y, x] = \text{delta}[y, x] + \text{pred}$$
  7. **Output Conversion**: Converted to 32-bit RGBA (BGR -> RGBA).

### 6. `bw ` Audio Container
Used for BGI background music and voice tracks:
- **Header** (64 bytes / `0x40`):
  - Offset `0x00` (uint32 LE): Header size (`0x00000040`).
  - Offset `0x04` (char[4]): Magic `'bw '`.
  - Offset `0x08` (uint32 LE): Compressed stream size.
  - Offset `0x0C` (uint32 LE): Uncompressed size.
  - Offset `0x10` (uint32 LE): Sample rate (e.g. 44100).
  - Offset `0x14` (uint32 LE): Channels (e.g. 2).
  - Offset `0x18` (uint32 LE): Format type.
  - Offset `0x1C` (uint32 LE): Loop start sample count.
- **Payload**: Standard Ogg Vorbis stream (`OggS`) beginning immediately at byte offset `64`.
---

## 8. Development & Reverse Engineering Workflow

1. **Static Analysis & Subtable Mapping**:
   - Use Ghidra MCP tools (`search_functions_by_name`, `get_code`, `disassemble_at`, `xrefs`, `get_data_at`) for high-level structure and control flow graph recovery.
   - Read function pointers directly from subtable VA arrays (`subtable_base + subopcode * 4`) to eliminate ambiguity.
   - *Decompiler Artifact Rule*: Ghidra decompiler fastcall/cdecl wrappers often synthesize incorrect parameter lists via `extraout_ECX`. Always verify the raw disassembly (`disassemble_at` or `eval` with Capstone) to count `POP` operations accurately before writing opcode stubs.

2. **Headless Visual Verification**:
   - Maintain headless execution via `ASAN_OPTIONS=detect_leaks=0 SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy` when running automated tests to run millions of instructions under AddressSanitizer and verify zero memory corruption or instruction divergence.
   - In headless environments where `SDL_RenderReadPixels` may return uninitialized buffers, composite directly from internal screen object memory (`screen->bitmap`) and active sprites (`renderer->sprites`).

3. **Build hygiene (WSL2)**:
   - The makefile carries no header dependencies. After changing any struct in a
     header, run `make -s -B`: a stale object still compiled against the old
     layout links silently and then dies at runtime (`main.c` stack-allocates
     `Engine_t`, so growing it trips ASan's `stack-buffer-overflow in
     Engine_Init`).
   - `make -s -B` also unmasks edits that never got compiled — e.g. a deleted
     prototype in `engine.h` stays invisible while `make` believes the object is
     current.

---

## 9. Remaining-Opcode Sweep (2026-09-07, static)

Authoritative ground truth: the vendor subtables read **directly from the binary** (the
`scripts/subtables/amachoco_all_subtables.txt` dump file was removed — see the family table above
for the subtable base VAs). `scripts/check_subtable_parity.py` diffs the port tables against them;
exit 0 = every vendor-defined slot has a port handler.

### 9.1 Ext1 (0xC0) missing 9 = particle-screen subsystem

- Registry: id counter `0x00526B5C`, node list head `0x00526B68`; nodes
  `{id, obj*, count, next}`, 0x2638-byte particle objects; ctor `0x0049ECC0`.
- `0xC0` create (push id) / `0xC1` delete (push 0 found / 1 absent).
- `0xC2` (0x0049EDF0) register entries: pops (count2, entriesPtr res, count1,
  id); returns 0 ok / 1 bad id / 2 count1>=2 / 3 count2>=2; stores count at
  node+8; entries are 0x10-byte records, dwords 0-2 used.
- `0xC3` (0x0049EE70) query: pops (index, id, outPtr res); 0 ok (writes 3
  dwords) / 1 bad id / 4 index>=count / -1 no data.
- `0x06/0x18/0x1A/0x1B/0x29` configure ops: pop N args, call 0x0049B9D0/
  0x0049BAA0/0x0049BC00/0x0049BD70/0x0049BDF0; failure codes throw with
  messages: invalid layer count / particle screen handle / relative priority /
  particle type / object pattern / bitmap count / pattern number etc.
  (strings 0x50FB24..0x50FF54). Validator `0x004A3D10`: arg > 0x100 throws.
- Port: full VM contract + particle registry for create/delete/entries/query;
  configure ops validate and log the vendor error then return 4.

### 9.2 Sys1 missing 3

- `0x44` (0x00496930) CreateThreadSized: pops (initialIp, stackSize, codeSize,
  providerRef); vendor throws "cannot allocate code area [a3]" (0x80000002),
  "stack area [a2]" (0x80000003), "initial IP $%X exceeds code size"
  (strings 0x514130/0x5140E0/0x514090); pushes new thread id (obj field +8 via
  0x00431EC0). providerRef is ignored by getter 0x0044BC60.
- `0xB8` (0x00496DA0) MemorySearchFirst / `0xB9` (0x00496E20) MemorySearchAll:
  pops (opFlags, sizeMode, threshold, stride, count, startPtr res [, outPtr
  res]); comparator 0x004A16D0: size = 1<<(sizeMode&3) (<=stride, <=4);
  opFlags>>16 bit0 requires nonzero element; op = opFlags&0xFFFF:
  0 byte-equal, 1 byte-unequal, 2 (thr&val)==0, 3 (thr&val)!=0, 4..7 ordered
  (signed when sizeMode>=4, sign-extended by size). 0xB8 pushes first-match
  index or -1; 0xB9 writes match indices to outPtr, pushes match count.
  Trace calls 0x0046F200/0x0046F220 bracket both (log-only, omitted).

### 9.3 Eval0 (0xD0) — script object subsystem, all 50 handlers

VM wrappers 0x00482630-0x004838C9; delegates 0x004a2130-0x004a3760; full
struct map in `docs/amachoco/specs/Eval0_objects.md`. Registries: A "Fld" (counter
0x588CC4, head 0x588CCC; 0x498-byte GrdFld objects), B "Spc" (counter
0x588C9C, head 0x588CC0; element stores, SpcElem 0x70 bytes), C render jobs
(counter 0x588C7C, head 0x588C78; result sentinel 0xFFFF0000).
Error translation table 0x004a1fa0 (HRESULT -> small script index). All
registry-B delegates: ECX = spcId for 0x004a28a0 lookup, bad id -> 0xA0000000.
Float args are fixed 16.16 ints converted by CVTDQ2PS * (1/65536.0)
(constant 0x00514BC8). Port implements the full element store and error
contracts; Fld sub-object renderer calls and job worker threads are
flag/synchronous equivalents (documented in src/opcodes_eval0.c).

### 9.4 Verification policy

"dont run. Strictly static only": parity checker + compile-only builds
(`gcc -fsyntax-only` / WSL `make`). No engine or game execution.

### 9.1 Global fade/slide transition subsystem (Grp0.0x98-0x9D, decoded 2026-09-07)

Root cause of the "black screen at boot" gap: the port was discarding the
Grp0 transition values applied **every frame** during the splash/title fade
(the old `animatorBlend[]` store was write-only). The vendor has **no
engine-side per-frame advance** — `0x00439460` merely snapshots the globals
into a newly constructed object.

State block (vendor global, applied at window-draw time in `0x00438e60` /
`FUN_00438c00`):

| Global        | Meaning                                          | Writer |
|---------------|--------------------------------------------------|--------|
| `DAT_00525ba8`| transition enable flag                           | Grp0.0x9C |
| `DAT_00525bac`| scroll offset X, percent of size                 | Grp0.0x9D |
| `DAT_00525bb0`| scroll offset Y, percent of size                 | Grp0.0x9D |
| `DAT_00525bb8`| fade alpha 0..256; draw alpha = 0x100 - value    | Grp0.0x9D |
| `DAT_00525bcc`| speed param passed to window vtable call         | Grp0.0x99 |
| `DAT_0052cebc`| scroll phase state (checked ==1 / ==2)           | Grp0.0x9A |
| `DAT_0052e6d0`| scroll step X (per frame)                        | Grp0.0x9A |
| `DAT_0052e6d4`| scroll step Y (per frame)                        | Grp0.0x9A |
| `DAT_0052ceb4`| base offset X                                    | Grp0.0x9B |
| `DAT_0052ceb8`| base offset Y                                    | Grp0.0x9B |
| `DAT_0052ceb0`| transition surface list (0x18-byte entries)      | Grp0.0x98 |
| `DAT_0052e6e0`| transition surface count                         | Grp0.0x98 |

Opcode bodies (handlers at `0x00489710`-`0x00489830`, pop via `0x0044c2e0`):

- **Grp0.0x98(addr, count)** — pop resolved addr (`0x00498dc0`), pop count;
  `FUN_004384a0(count, ids, &failedId)` rebuilds the surface list from the
  VM array; id `0xFFFFFFFF` = empty slot; unknown bitmap id → vendor throw.
- **Grp0.0x99(a)** — `DAT_00525bcc = a`.
- **Grp0.0x9A(a, b, c)** — `cebc=a, e6d0=b, e6d4=c`.
- **Grp0.0x9B(a, b)** — `ceb4=a, ceb8=b` (unconditional; handler returns 0).
- **Grp0.0x9C(flag)** — `ba8 = flag`.
- **Grp0.0x9D(offX, offY, alpha)** — fatal (`0x511fec` string + throw) when
  `offX < 0 || offY < 0 || alpha > 0x100`; inner `0x004386d0` silently
  rejects `offX/offY > 100` (returns 0, keeps old state); otherwise stores
  `bac=offX, bb0=offY, bb4=0, bb8=alpha`.

Per-window params (`Grp1.139`/`140` → `FUN_0046cc30`/`FUN_0046d160`) are a
separate two-phase scroll machinery: window object `+0x398` mode, `+0x390`
X progress/duration, `+0x394` Y progress, start-tick quad `+0x1b0..0x1bc`;
predicate `FUN_00431560`, phase hand-off `FUN_004314e0`, per-frame advance
`FUN_004315c0`.

Port implementation (build 972): `Renderer_t.transition*` fields mirror the
globals; `Renderer_DrawScreen` draws each sprite/screen a second time offset
by `off% * size / 100` at combined alpha `ownOpacity * (256-alpha) / 256`
while enabled; handlers `Opcode_Grp0_SetTransition*` store/validate exactly
as above (fatal = printf + return 4, the port's vendor-throw convention).

---

## 10. Binary Coverage Census (2026-09-22)

Audit of how much of `amachoco.exe` the docs account for. Method: every code
VA cited anywhere under `docs/` extracted by regex (`FUN_004xxxxx`,
`0x004xxxxx`, bare `004xxxxx`), deduped, bucketed against Ghidra's function
census (6455 functions total = 1017 named + 5438 auto `FUN_`; 65 thunks;
898,415 bytes of `.text` @ `0x00401000-0x004ef5ff`).

### Per-64KB-block citation coverage

| Block | funcs | cited VAs | note |
|-------|------:|----------:|------|
| 0x0040 | 310 | 118 | blit/core engine |
| 0x0041 | 181 | 64 | blit leaves + mesh rasterizer |
| 0x0042 | 441 | 27 | anim/effect-object classes (contract-documented) |
| 0x0043 | 422 | 148 | transition + font engine (deep-dive specs) |
| 0x0044 | 527 | 124 | VM core, object/handle mgmt |
| 0x0045 | 369 | 128 | input/selection emitters, event queue |
| 0x0046 | 466 | 163 | renderer/present/main loop (deep-dive specs) |
| 0x0047 | 350 | 114 | archive/file, input pump, window mgmt |
| 0x0048 | 468 | 85 | opcode handler wrappers (mechanical pop/push/call) |
| 0x0049 | 583 | 182 | Sys0 opcode handlers + main frame loop |
| 0x004a | 311 | 121 | event queue, perf clock, BF_Movie codec |
| 0x004b | 125 | 8 | sound demuxer (bw) + libogg framing |
| 0x004c | 545 | 51 | sound engine classes + operator new/delete + vorbis |
| 0x004d | 229 | 5 | vorbis DSP + CRT math (`pow` 0x004da4e0) |
| 0x004e | 111 | 6 | MSVC CRT (sin/cos, `_alldiv`, security, SEH) |
| **Σ** | **5438** | **1344 (25%)** | cited set includes callsites + data anchors, not only entry points |

### How to read the 25%

- **VM opcode surface: 100% enumerated at family level** — all 10 subtable
  slots dumped (`Grp0/Grp1/Grp2/Snd0/Sys0/Sys1/Ext0/Ext1/Eval0/Ext3` + master
  table); handler wrappers are mechanical and deliberately not cited
  function-by-function. Per-opcode CONTRACT coverage is partial: 264/839
  populated slots have stated semantics (Snd0 30/30 complete; MASTER 4/60,
  Ext1 1/45, Eval0 5/50, Ext0 10/51 thinnest) — quantified in
  Function_Coverage.md "Census refresh 2026-10-11"; the uncited slots are the
  queue for any non-amachoco engine target.
- **Statically linked libraries — documented at subsystem level only**: libogg
  + libvorbis (RTTI `.?AVCStreamBurikoWaveBoxOGG*`, credit string
  `0x005a4650`, Sound_Subsystem_Internals.md §8) and the MSVC CRT/C++
  runtime (`__security_check_cookie`, `__libm_sse2_sqrt_precise`, SEH support,
  `0x004c8e7b`/`0x004c8e27` new/delete). Combined region ≈
  `0x004bf000-0x004ef000` ≈ 1100-1400 functions
  `[INFERENCE by region; stripped release carries no lib version strings]`.
- **Engine leaf helpers**: covered by contract at the subsystem level; not
  every internal function is cited.

### Import surface (355 imports, 15 DLLs) — all enumerated

D3D9 (Direct3DCreate9), DINPUT8, WINMM ×10 (time*/mci/PlaySound), IMM32,
VERSION, KERNEL32 (~150), USER32 (~100), GDI32 ×29 (font/GDI text ops — all
covered by Font_Text_Engine.md), COMDLG32 (file dialogs), ADVAPI32 ×16
(registry + privilege/impersonation cluster), SHELL32 ×12, OLE32 ×6
(DirectShow movie path — Grp2_Snd0.md), WININET ×7, GDIPLUS ×16 (image
codecs), DSOUND (DirectSoundCreate8).

### Known unaccounted behavior — RESOLVED 2026-09-22 (Platform_Behaviors.md)

All items 1-6 decoded in `docs/amachoco/specs/Platform_Behaviors.md`; 7-8 mapped at family level in
`docs/amachoco/specs/RTTI_Class_Inventory.md`:

1. ~~Config dialog~~ → dialogs 125 = product-key input modal (**Ext0.0x86**, 4 fields joined `-`),
   127 = modeless debug tuner (5 trackbars + 4 radio pairs); proc VAs + control IDs documented
   (§5). Remaining `.rsrc` templates: all ten launcher/installer modals decoded 2026-09-22
   (Platform_Behaviors.md §5.3).
2. ~~WININET cluster~~ → single capability: **Sys1.0x31** HTTP GET w/ byte-range
   (`FUN_00472c00`, agent "Ethornell - BURIKO General Interpreter") (§2).
3. ~~ADVAPI32 impersonation cluster~~ → **not DRM**: elevation workaround set
   (IsUserAnAdmin → token dup → CreateProcessWithTokenW / impersonated ShellExecuteW;
   SeDebugPrivilege; shell-user account via GetShellWindow+GetUserObjectSecurity) + the
   Add/Remove-Programs uninstall-entry writer (HKLM\...\Uninstall, Publisher/DisplayName) (§1).
   `GetVolumeInformationW` = drive/media-presence probe (IOCTL_STORAGE_CHECK_VERIFY) for the
   launcher retry loop. `GetComputerNameA`/`GetUserNameA` = Sys1.0x08/0x09.
4. ~~GDI+ codecs~~ → **Grp0.0xC4** (load file → bitmap object) and **Grp0.0xC5** (save engine
   bitmap as BMP/JPEG/GIF/TIFF/PNG, JPEG quality param) (§3).
5. ~~CreateProcessW/mutex~~ → launcher `FUN_0047db60`: elevated relaunch via
   CreateProcessWithTokenW, media-probe retry loop, wait-for-exit + named-mutex-release wait;
   opcodes Sys0.0xE2 (ExecuteProgram) / Sys0.0xE3 (OpenURL) (§1).
6. ~~mciSendCommandA~~ → legacy **CD-DA** path: Snd0.0x80 open ("cdaudio", only if game root is
   DRIVE_CDROM), 0x81 close, 0x83 pause, 0x84 play track N (MSF) (§4).
7. **0x0042 anim/effect-object internals** → class families named via RTTI
   (`CProc*` factory `FUN_00443a00/0x00443b10`, `DCTE*` transition-engine classes, `DCParticle*`,
   162 classes total); class↔ctor↔vtable binding COMPLETE 2026-09-22 — 106 classes bound this
   sweep (RTTI_Class_Inventory.md §11.1-§11.5). Function-by-function bodies remain open.
8. ~~lib/CRT boundary 0x004b-0x004e~~ → anchor-backed map: libvorbis ≈ 0x004b5xxx (MDCT
   butterfly × √0.5 pool `0x00514bf8`), CRT C++ EH at `0x004c9f0a`, DirectShow COM at
   `0x004ce..0x004d5`, CRT math `0x004da+`, CRT support `0x004ec+` (RTTI_Class_Inventory.md §12;
   interleave between vorbis and engine audio noted `[UNVERIFIED]`).

Everything statically decodable has a documented contract with a cited VA.

**Function-level accounting (2026-09-22)**: all 6455 functions bucketed — 1228 doc-anchored
(entry) + 48 doc-anchored (body) + 1120 doc-family (transitive callees) + 1008 symbol-named
(RTTI/CRT/callback) + 49 thunks + 3002 separate-component (vtable/dispatch-reached islands, the
0x0042 class zoo, lib/CRT internals). Ledger: `docs/Function_Inventory.md`; method, region table
and the ordered cluster queue: `docs/Function_Coverage.md`. **Cluster queue resolved same day**:
**The 15 biggest anonymous clusters are now attributed — 0x0047f3f0(117) = VM opcode-handler entry
block (72 master 0x20-0x7F + 45 Ext1; range framing corrected 2026-10-11 — the master table
0x00526610 is indexed from opcode 0x00 with 100 populated slots, see specs/Master_Ops.md),
0x00482670/0x00483940/0x0048a6d0 = Eval0/Ext0/Grp0 subtable
handler blocks (identities stand; the "all VAs already in the docs' opcode tables" citation claim
was refuted by the 2026-10-11 rescan — see Function_Coverage.md Census refresh), 4 clusters =
statically-linked
DirectShow base-classes + libvorbis decode, 0x004414a0 = CProcSelectIcon family, remainder = zoo
method bodies/forwarders; one real doc gap found and closed (Grp0.0xF1/0xF2/0xF3 → Sys0_Grp0.md).
Ext1's stale "string/array" label corrected to particle/rain-screen objects (vendor throw strings
0x0050FB58/0x0050FE30).

**Genuinely remaining after the 2026-09-22 sweep** (the named per-spec unknown queues — Archive §7,
Sound §8, Transition §11, Blit §5, Renderer §8, Input §13 — are all fully resolved):

1. **Zoo class bodies** — `RTTI_Class_Inventory.md`: Class↔ctor↔vtable binding is
   **complete** as of 2026-09-22: 106 classes fully bound this sweep (108 rows, §11.1-§11.5),
   only `CBaseObject` and `DCExclusionControl` COLs structurally unbindable (documented dead
   ends).
   **Slot bodies (2026-09-22, complete)**: decompile-verified method contracts for **all 457
   island VAs with decodable bodies** (100% of the island set) now live in
   `Class_VTable_Slot_Map.md` ("Slot contracts" sections, 7 sections): storage protocol
   (CStorageModel 11-slot byte-stream contract + 4 subclasses),
   CWaveDevice, DSSpeaker trio (`f:\program\wavemaster\wavelib` provenance strings — vendor
   audio library), wave-box model stack (PCM16/ADPCM4/HFADPCM8/OGG codecs, slot 12 DecodeInto
   with gain, slot 14 format ids 0/1/2/3) + Static/Stream runtime boxes (engine objects, reader
   threads), CProc procedures (input-mask filters 0x3FFF3C3/0x3FF0203, CProcDspMsg event pump +
   fade stepper, wait/timing primitives), and the DCTE logical-field family (six-way direction
   classifier, 65536ths-degree angle table).
   **Headline**: `DCTraditionalVR` identified as a statically-linked **DirectShow video
   renderer** (Ghidra FID: `CBaseRenderer::SetRepaintStatus`; VFW HRESULTs; CoCreateInstance
   activation at `0x004cca60`; reference-clock EWMA + `timeBeginPeriod`) — the engine's
   DirectShow movie substrate, distinct from the in-process BF_Movie codec path.
2. **Dialog template resources** — ~~resolved~~: all ten `.rsrc` launcher/installer templates
   decoded with full control inventories (`Platform_Behaviors.md` §5.3, 2026-09-22).
3. **vorbisfile `ov_*` entry naming** — ~~resolved~~: 7 `ov_*` entry points + `ogg_sync_pageseek`
   named (`Sound_Subsystem_Internals.md` §8.1, 2026-09-22).
4. **Removed repo artifacts** — `scripts/subtables/amachoco_all_subtables.txt` and
   `scripts/check_subtable_parity.py` are gone; docs now treat direct binary table reads as
   ground truth (see the family table above).
