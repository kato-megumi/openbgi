# Font & Text Engine (CFontDx) — `amachoco.exe`

Reverse-engineered from `amachoco.exe` (あまいろショコラータ, Ethornell BGI) via Ghidra
decompilation + disassembly. Every claim cites the decompiled function / VA. All
slot VAs = subtable base + subop×4; Ext0 base `0x004FBB68`.

The engine is a GDI-backed glyph rasterizer: fonts are loaded as private GDI
resources (disk or archive-memory), selected through a factory with an id-keyed
cache, and glyphs are rendered once per (font, char) into per-glyph 8bpp mask
cells through an LRU cache, then blitted by consumers (Grp2.0x9C text draw,
Transition §7a animated text) via `Blit_Transfer_Modes.md` mode-0x88 ramp.

## 1. Layer map

```
Ext0.0xC0/0xC1  intern face name  ──► string registry DAT_0053d0dc (id ↔ name)
Ext0.0xC2/0xC3  load font file    ──► GDI private resources DAT_0053e724
Ext0.0xC4/0xC5  enum system fonts (EnumFontFamiliesExW)
Ext0.0xC6       check face exists (charset probe table 0x004faf40)
Ext0.0xC7       alias registry    ──► DAT_0052cd58 (+ default DAT_0052cd48)
Grp2.0x99/0x9C/0x9D etc ──► FUN_00403a20/00404120: id → name → FUN_00409ce0
                                   factory on manager DAT_0053e96c
                                   ──► CFontDx object (0x11C bytes, FUN_00432080)
                                        glyph LRU cache + dual-path rasterizer
```

## 2. Face-name string registry (`FUN_004732a0` / `FUN_004733e0`)

- List head `DAT_0053d0dc`, id counter `DAT_0053d0d4`; node = 0xC bytes
  `{id, name*, next}` (head-insert, +8 = next).
- `FUN_004732a0(name, sel)`:
  - `sel` 0/1/2/3 also calls `FUN_004321a0(name, charset)` with charset
    **0x80 (SHIFTJIS_CHARSET) / none / 0x86 (GB2312_CHARSET) / 0x88
    (CHINESEBIG5_CHARSET)** — see §4 alias table.
  - Walks the list by `strcoll(name)`; existing → return its id (intern).
  - New → node id = `DAT_0053d0d4`, then counter++ (post-increment; boot
    resets it to 0 in `FUN_00473350`, so ids run 0,1,2,…).
- `FUN_004733e0(id)` = id → name* (walk; 0 on miss). Used by Grp2.0x99/0x9D
  (`pop` registry id resolves to the face name).

**Boot seed** (engine init `FUN_004783c0` → `FUN_004733a0`, runs before any
VM opcode): `FUN_00473350()` resets the registry, then two
`FUN_004732a0(name, −1)` registrations consume ids 0/1 unconditionally:

- id 0 = `FUN_0047a760()` (user LCID ∧ system LangID ∧ UI language all
  Japanese, 0x11) ? `DAT_0050f178` (SJIS `82 6C 82 72 20 83 53 83 56 83 62
  83 4E` = ＭＳ ゴシック) : `"MS Gothic"`
- id 1 = same gate ? `DAT_0050f160` (SJIS `82 6C 82 72 20 96 BE 92 A9` =
  ＭＳ 明朝) : `"MS Mincho"`

Every script `LoadFont/LoadFontParam` id is therefore offset by 2. The
2026-10-04 amachoco capture ran the ASCII branch (no dedup against the
full-width script names → constant +2 across all 77 registrations,
trace-verified via OPENBGI_OWN_LOG + trace_differ). Port fix 2026-10-05:
`Ext0_FontBootSeed()` in src/opcodes_ext0.c mirrors this (UTF-8 seed names,
locale gate via LC_ALL/LC_CTYPE/LANG "ja" prefix, lazy one-shot guard on
first registry use).

## 3. Font file loading (`FUN_00473410`)

`FUN_00473410(archiveOrNull, fileName)` → 1 on success; dedup walk of
`DAT_0053e724` first (strcoll by name → early 1).

- **`archive == NULL` (Ext0.0xC2)**: `AddFontResourceExW(W(fileName),
  FR_PRIVATE = 0x10, NULL)`. Success → node 0x10 bytes `{name*, wname*, 0,
  next}` pushed to `DAT_0053e724` (`FUN_004a0660` = A→W path join with cwd
  context, FUN_004a04a0 = strcpy).
- **`archive != NULL` (Ext0.0xC3)**: `FUN_00470dd0(archive, fileName)` size
  probe (Archive doc §2), read whole file (`FUN_00470620`),
  **`AddFontMemResourceEx(buf, size, NULL, &count)`**; node `{name*, 0,
  memHandle, next}`. Font bytes freed immediately after GDI copies them.
- Node stride 0x10, +0xC = next; head `DAT_0053e724`.
- `FUN_00433db0(mgr, name)` walks a **transform-registration list at mgr+0x16C**
  (0x74-byte node: name at +0 (0x60), transform block at +0x60 (4×int32),
  next at +0x70) returning `node+0x60` — the factory's per-face resource lookup.

## 4. Alias registry + charset resolution

- `FUN_00432220(alias, fontName)` (Ext0.0xC7):
  - `alias == NULL` → free + set `DAT_0052cd48` = engine **default font name**.
  - else find-or-create node in `DAT_0052cd58` keyed by alias (0x10 bytes
    `{alias*, fontName*, charset, next}`, charset init −1) and store fontName.
- `FUN_004321a0(name, charset)` (Ext0.0xC1 side effect): find-or-create the
  same-shape node keyed by name; set node+8 = charset.
- `FUN_00432330(face)` = charset for `CreateFontW`: alias-table charset if set
  (≠ −1); else probe `0x004faf40` = **{0x80 SJIS, 0x88 Big5, 0x86 GB2312}**
  via per-charset existence `FUN_00432390`; else **1 = DEFAULT_CHARSET**.
- `FUN_00433b00(face)` = substitute resolver for the creation fallback: alias
  node's fontName if aliased, else `DAT_0052cd48` (default font).

## 5. Ext0 font opcodes — corrected table (2026-09-22)

Slot dump `0x004FBE68..0x004FBE88`: `0x00484990, 004849C0, 004849F0, 00484A20,
00484A50, 00484A80, 00484AB0, 00484AE0`. All resolve args via the universal
tagged-pointer resolver `FUN_00498dc0` (Archive doc §6) and push via
`FUN_0044c300` (0xC7 pushes nothing).

| Op | Handler | Pops | Engine call | Meaning |
|----|---------|------|-------------|---------|
| 0xC0 | `FUN_00484990` | 1 (name) | `FUN_004732a0(name, −1)` | Intern face name → registry id |
| 0xC1 | `FUN_004849c0` | 1 int + 1 name | `FUN_004732a0(name, sel)` | Intern + charset stamp (sel 0/1/2/3 → SJIS/none/GB2312/Big5) |
| 0xC2 | `FUN_004849f0` | 1 (file name) | `FUN_00473410(NULL, name)` | Load font file from disk, FR_PRIVATE |
| 0xC3 | `FUN_00484a20` | 2 (name, archive) | `FUN_00473410(archive, name)` | Load font from archive via AddFontMemResourceEx |
| 0xC4 | `FUN_00484a50` | 1 (buf) | `FUN_00432410(buf, 0x80)` | EnumFontFamiliesExW into buf, SJIS; returns count (buf NULL = probe) |
| 0xC5 | `FUN_00484a80` | 1 int + 1 buf | `FUN_00432410(buf, (BYTE)charset)` | Same, explicit charset |
| 0xC6 | `FUN_00484ab0` | 2 (name, buf?) | `FUN_00432540(arg2, name)` | Face-exists probe across {0x80, 0x88, 0x86}; 1/0 |
| 0xC7 | `FUN_00484ae0` | 2 (fontName, alias) | `FUN_00432220(alias, fontName)` | Register alias; alias NULL = set engine default font |

(The earlier index §6 one-liners — "0xC0 SetFontCharset / 0xC3 ReleaseFont /
0xC5 GetFontMetrics" — were wrong and are superseded by this table.)

- `FUN_00432410(out, charset)` (disasm 2026-09-26): thiscall-ish `(ECX =
  tagged args, EDX = charset)`; zeroes ctx `{count@+0, bufptr@+4,
  size@+8}`, `EnumFontFamiliesExW(GetDC(NULL), LOGFONTW{lfCharSet},
  cb = FUN_00433b70, &ctx, 0)`. Return: `out == NULL` → `ctx.size` (the
  packed BYTE TOTAL), non-NULL → `ctx.count` (family count) — trace-proved
  (thread 2 pushed 2712 on the probe at tick 135, 137 on the fill at 145).
- `FUN_00433b70` (callback): per family converts `lfFaceName` through
  `FUN_0049fbe0(NULL, name, -1)` (malloc'd multibyte copy), strlen-scans
  it, `count++`, and when `bufptr != NULL` strcpy's it and advances the
  buffer; `size += strlen+1` ALWAYS (so the probe accumulates the same
  size the fill writes). Encoding: `FUN_0049fbe0`'s codepage = flag
  (-1 → global `DAT_00526b6c`). The game boots with Sys1.0x00 mode 1
  (setter `FUN_0049f8b0`: mode 0 → 932/0x3a4, mode 1 → 65001/0xfde9,
  flag global `DAT_005859b8`), so names pack as **UTF-8**: the probe's
  2712 = Σ(utf8_len+1) over the 137 SHIFTJIS families, and the script's
  byte-walk offsets are UTF-8 boundaries (all 77 verified against the
  captured list). With mode 0 the same list packs CP932 (Σ = 2464).
- Capture tooling: snooper hook on `FUN_00433b70` (FontEnumEntry) dumps
  every callback's raw GDI name; `tools/amachoco/dll/gen_font_table.py` splices
  the 137-name SHIFTJIS run into the port's `sSimFonts` as UTF-8
  literals. Port protocol (`src/opcodes_ext0.c`): 0xC4/0xC5 NULL probe
  returns Σ(strlen+1) over the matching-charset rows (2712), the fill
  writes exactly those bytes NUL-packed + final NUL, and the count push
  replays 137.
- `FUN_00432540(list, name)`: loops the 0-terminated charset table `0x004faf40`
  calling `FUN_00432490(list, name, charset)`; first hit → 1. `FUN_00432490`
  also collects `ntmFlags & 3` (fixed/bold-ish nibble) into `*list` when the
  enum callback accepts the face.

## 6. Parameter validation + error codes (`FUN_004339e0`)

`(face, height, widthPct, lenient)` → NULL on pass:

| Code | Condition |
|------|-----------|
| `0x80000001` | cache capacity < 2 (checked in `FUN_00432760`) |
| `0x80000002` | height outside **4..200** |
| `0x80000003` | widthPct outside **25..200** |
| `0x80000004` | face name missing or ≥ 0x60 chars |

`lenient` (retry path) only forgives empty face / zeroed dims.
`FUN_00403a20` remaps for the VM: 4→`0x80000003`, 3→`0x80000002`, 2→`0x80000001`
(the "−1 shift" noted in Grp2_Snd0.md §0x99).

## 7. Factory + font cache (`FUN_00409ce0` → `FUN_00433fa0`)

`FUN_00409ce0(this = DAT_0053e96c, outId, name, height, widthPct, bold)` — the
font factory hangs off the **central display-object manager** `DAT_0053e96c`
(same object as Renderer/Input/Transition docs).

Manager fields: `+0x78` default glyph-cache capacity (returned when the preset
list has no match), `+0x7C` preset list head, `+0x80` font-id counter, `+0xF8`
cache list, `+0x16C` per-face transform-registration list. The CFontDx factory
object is the `+4` subobject of `*DAT_0053e96c` (exported wrappers do
`ECX = [[0x0053e96c]+4]`).

`FUN_00433fa0(mgr, outId, name, height, widthPct, bold)`:

- **Cache hit**: walk mgr+0xF8 (nodes 0x7C bytes `{id, name[0x60], height
  (+0x64), widthPct (+0x68), bold (+0x6C), 0 (+0x70), CFontDx* (+0x74),
  next (+0x78)}`) matching `strcoll(name)` + all three params → `*outId =
  node[0]`. (Note: node name stored at +4 via dword-aligned strcpy.)
- **Miss**:
  1. `capacity = FUN_00433f30(mgr, name, height, widthPct, bold)` — preset
     lookup walking the **mgr+0x7C head** (0x7C-byte node: name +4 (0x60),
     params +0x60/+0x64/+0x68, 4 zero bytes +0x70, value +0x74, next +0x78);
     no match → default `[mgr+0x78]`. The value = **glyph-cache entry
     count** (validated ≥ 2 at registration).
  2. `resource = FUN_00433db0(mgr, name)` — registered per-face transform
     block (mgr+0x16C list); NULL when the face has no registered transform.
  3. Allocate 0x11C-byte `CFontDx` (`FUN_004c8e3d` + ctor `FUN_00432080`).
  4. `FUN_00432760(font, name, height, widthPct, bold, italic=0, resource,
     capacity, retry=1)` — §8.
  5. Success (0): cache node allocated, `id = ++mgr[+0x80]`, `*outId = id`.
     Failure: CFontDx released via `vt[0](1)`, error code returned.

Writers of both lists (RESOLVED 2026-09-22):

- **Preset list** — `FUN_00433e40(mgr, name, height, widthPct, bold, cacheSize)`
  (called from exported wrapper `0x004089a0` ← delegate `FUN_0046be90` ←
  **Grp0.0x0E** handler `FUN_00484ec0`, slot `0x004FBFA0`). Find-or-create
  0x7C-byte node (match = `strcoll(name)` + height + widthPct + bold-flag
  equality), head-insert at `mgr+0x7C`; refreshes `+0x74` cacheSize on match.
  NULL name skips validation and just updates/creates. Validation:
  height 4..200 → `0x80000002`, widthPct 25..200 → `0x80000003`, cacheSize ≥ 2
  → `0x80000001`. Handler fatals: 1→`0x00510610`, 2→`0x005104B0`
  ("無効なフォントサイズ…"), 3→`0x0051063C` ("無効なフォント幅…"),
  4→`0x005104E0` ("無効なフォント番号…", unknown font number from delegate).
- **Transform list** — `FUN_00433d00(mgr, name, sx, sk1, sk2, p5)`
  (exported wrapper `0x00408920` ← delegate `FUN_0046be40` ←
  **Grp1.0x0E** handler `FUN_0048ba40`, slot `0x004FC3A0`). Validates the
  transform via `FUN_00433a60` (errors → `0x80000005`/`0x80000006`, fatal via
  `0x00512968`/`0x00512938`), find-or-create 0x74-byte node by `strcoll(name)`,
  head-insert at `mgr+0x16C`; refreshes the +0x60 block on match. The stored
  block is exactly the `resource` consumed by `FUN_00432760`/`FUN_00432920`
  (§8) — scripts register per-face scale/skew transforms before font creation.
- Grp1.0x0F (`FUN_0048bb00`, slot `0x004FC3A4`) additionally force-creates the
  font immediately (`FUN_00433df0` = `FUN_00433fa0` + `FUN_00434150` +
  `FUN_004338d0` glyph-cache scratch dims) — the only path that instantiates a
  CFontDx outside the lazy factory.
- Second factory instance: exported thunk `0x00408950` tail-calls
  `FUN_00433db0` on `[[DAT_0052ceac]+4]` — a manager instance distinct from
  the display manager's `[(*DAT_0053e96c)+4]` (both share the CFontDx code).
  `[INFERENCE: DAT_0052ceac instance serves a non-display consumer]`.

## 8. `CFontDx` creation (`FUN_00432760` → `FUN_00432920`)

`FUN_00432760(font, face, h, w%, bold, italic, resource, capacity, retry)`:

- `FUN_004326e0(font)` = release previous GDI objects.
- `capacity < 2` → `0x80000001`; validator §6 first.
- Attempt 1: `FUN_00432920(font, face, h, w%, bold, italic, resource,
  capacity)` (below); non-zero → that error.
- **Fallback path** (attempt failed): `font+4 = 1` (fallback flag);
  `font+0x118 = h·7/10` (70 % size); `GetOutlineTextMetricsW(font hdc
  +0xAC)`: if requested face == OTM family name → **give up** (return 0, no
  retry — the face exists but cannot render the size); else
  `FUN_00433b00(face)` (alias table → default font) and **one recursive
  retry** with the substitute face, `retry = 0`.

`FUN_00432920(font, face, h, w%, bold, italic, resource, capacity)` — the real
setup (`resource` = optional 4×int16.16 transform validated by `FUN_00433a60`:
scale 1.0..2.0 both axes, skew bounds `65536 − 2³²/scale`; errors
`0x80000005`/`0x80000006`; NULL = identity {0x10000, 0x10000, 0, 0} stored at
font+0x28..0x34):

- Cell geometry (SS = `DAT_00525b80` = 4, shift = `DAT_00525b90` = 2):
  - `font+0x44` max glyph width = `h·w%·2/100` (≈ 2 em at 100 %)
  - `font+0x48` cell height = `font+0x50` stride = `h·3/2`
  - `font+0x54` cell bytes = maxW × stride
  - `font+0x58`/`+0x5C` offscreen bitmap dims = maxW·sx·SS / cellH·sy·SS
- **Glyph buffer**: `font+0x4C` = one allocation of `cellBytes × capacity`;
  the LRU pool `font+0x98` = `capacity × 0x30`; `font+0xA0` = capacity;
  `font+0x9C` = 0; every pool entry's +8 pre-points at its own cell slice
  (`buf + i·cellBytes`).
- **`CreateFontW`**: `nHeight = −h·sy·SS` (sign flips when the transform is
  all-zero — positive-height mapping ×2), `nWidth = (h·w%/100)·sx·SS/2`
  (average-char-width convention ≈ 0.5 em), escapement/orient 0,
  `weight = bold ? 700 : 100`, italic = `italic`, charset =
  `FUN_00432330(face)` (§4), `OutPrecision = 4 (OUT_TT_PRECIS)`, `ClipPrecision
  = 0`, `Quality = 2 (PROOF_QUALITY)` `[decompiler arg alignment at the last
  two slots slightly ambiguous — Quality constant confirmed as immediate 2]`,
  PitchAndFamily slot = capacity-derived value, face = W(face). HFONT →
  `font+0xA8`. 0 → `0x80000004`.
- **Canvas**: 0x428-byte BITMAPINFO, 8bpp, negative height (top-down), full
  256-entry gray palette (`i = 0..255: {i, i, i}`) — glyph masks are
  grayscale coverage, not bitmap text. `CreateCompatibleDC` → `font+0xAC`,
  `CreateDIBSection` bits → `font+0xB0`, HBITMAP → `font+0xA4`, stride from
  `GetObjectA` → `font+0x60`, buffered bytes → `font+0x64`. DC selects the
  DIB (+0xB4) and the font (+0xB8).
- Size/weight/italic stored at `font+0x8/+0xC/+0x10/+0x14`.
- Glyph origin: transform path → `font+0x20/+0x24` from skew params;
  default path → `font+0x24 = max(0, tmAscent − nHeight·7/8 >> SSshift)`,
  `font+0x20 = 0` (ascent from `GetOutlineTextMetricsW`).
- `GetObjectA(hfont, 0x5C, font+0xBC)` — cached LOGFONT.

## 9. Glyph metrics + LRU cache (`FUN_004337d0`)

`FUN_004337d0(font, out[11], charCode)` — consumer entry (Grp2.0x99 uses this
via `FUN_00404240`):

- **Cache**: MRU head `font+0x94`, pool `font+0x98`, count `font+0x9C`,
  capacity `font+0xA0`; entries 0x30 bytes. Hit: walk `entry[0xB]` chain on
  `entry[0] == charCode`, unlink + move-to-front. Miss: take `pool[count++]`;
  when full, the walk's tail (LRU victim) is reused in place.
- Fill: `entry[1] = FUN_004a01c0(charCode)` (**fullwidth test**: `code > 0x7F
  && !(0xFF61 ≤ code ≤ 0xFF9F)` — i.e. anything but ASCII/halfwidth-katakana);
  `FUN_00432da0(font, entry[2], entry+3, entry+7, entry+10, charCode)`.
- **Entry layout** (0x30 bytes) = `out[11]` copy: `{code, isFullwidth,
  cellPtr, metricL, metric0, metricR, metricH, advA.f32, advB.f32, advC.f32,
  flag, mruNext}`.
- `FUN_004338d0(font, a, b)` just stores `+0x38/+0x3C` (cache dims scratch).

## 10. Glyph rasterizer `FUN_00432da0(font, cellBuf, metrics[4], adv[3 f32], flag, code)`

Two engines, selected by `DAT_00525b84` (**boot value 1 → engine B**):

**Engine A (`DAT_00525b84 == 0`) — `GetGlyphOutlineW` antialiasing.**
GGO format by `DAT_00525b88` (boot 1): 0 → `GGO_GRAY4_BITMAP` (4), 1 →
`GGO_GRAY8_BITMAP` (5), else → format 6; normalize factor = multiplier
`0x5150a0` = {0xFF ×4} with shift `2/4/6` (`DAT_00525b88`-keyed) — the SSE
loop (`pmovzxbd`/`pmulld`/pshift, `_DAT_005150a0`) widens each GGO gray byte,
scales, saturates 0..255 into the cell (stride `font+0x50`, origin
`font+0x20` + `(tmAscent − font+0x24 − gmptGlyphOrigin.y)⁺` rows down).
Blackbox clamped by `font+0x44/+0x48`. Then `GetCharABCWidthsFloatW`.

**Engine B (default) — supersampled `TextOutW` + box downsample.**
- `memset(font+0xB0 canvas)`; special CP932 remaps before `TextOutW`:
  `0x1E→U+2661 ♡`, `0x1F→U+2665 ♥`, `0x7F→U+2014 —`, `0xEF40→"——"` (two em
  dashes), `0xEF41→U+266A ♪`, `0xEF42→U+FF5E ～`, `0xEF43→U+2606 ☆`,
  `0xEF44→U+2015 ―`; ≥ U+10000 → UTF-16 surrogate pair; unmapped privates →
  space. Followed by `GetCharABCWidthsFloatW` on the remapped char.
- `code == 0x20 || code == 0x3000` → blank cell; advance floats = `(A+B+C)/SS`.
- Else copy the rendered glyph from the canvas (region `font+0x20/0x24` +
  cellW/cellH) into `cellBuf`, **box-downsampling n×n blocks** (n =
  `DAT_00525b80` = 4, i.e. canvas is 4× linear): per output pixel count the
  leading-zero run in the n² block, then opacity =
  `(count·255) >> DAT_00525b8c` (boot 4) when `DAT_0052cd40 == 0`, or a
  **half-sine ramp** `sin((count±½)·(π/2)/n²)·255` when `DAT_0052cd40 == 1`
  (`FUN_004e9680` = sin, Renderer doc CRT note).
- **Metrics out**: `metrics[0]` = first nonzero column (left bearing),
  `metrics[1]` = 0, `metrics[2]` = last nonzero column (fallback `em/2 − 1`),
  `metrics[3]` = cellH − 1.
- **Advances out**: `(abcfA/SS, abcfB/SS, abcfC/SS)` from
  `GetCharABCWidthsFloatW` (space: single full advance in `[1]`).
- **Flag out** = 1 when `0xFF00 ≤ code ≤ 0xFF5F` or
  `GetTextExtentPoint32W(cx)/SS > em/2` — fullwidth classification agreeing
  with `FUN_004a01c0`.

**Config globals** (`.data`) and their **setters (decoded 2026-09-22)**:
`DAT_00525b80` = supersample n, `DAT_00525b84` = engine selector (0 = GGO
engine A, else TextOut engine B), `DAT_00525b88` = GGO gray selector,
`DAT_00525b8c` = linear fade shift, `DAT_00525b90` = log2(n), `DAT_0052cd40`
= edge-profile mode, `DAT_0052cd44` = font-match constraint flag (read at
`0x00432d10` — when set, `FUN_00432540` must classify the face as type 2 or
the bold-width path is disabled). Static boot values: `b80=4, b84=1, b88=1,
b8c=4, b90=2`.

- `FUN_004325c0()` — **no-arg fallback gate; sole caller always passes EDX = 16**
  (raw-bytes verified `0x004325c0..0x004325ef`; sole-xref check 2026-09-22):
  `ECX = DAT_00525b88` (incoming ECX discarded); **`DAT_00525b84 = 0`
  unconditionally** (engine A); then `CMP EDX,0x3 / JA → return 0`. The arm
  index `EAX = (DAT_00525b84 != 0) ? EDX : -1` (always −1: b84 was just
  zeroed) selects jump table `0x004326d0` = {`0x0043260b` → {b8c=2, b80=2,
  b90=1}, `0x00432632` → {4, 4, 2}, `0x00432659` → {6, 8, 3}, `0x00432680` →
  {8, 16, 4}}, default (`0x004326a7`) → {b8c=0, b80=1, b90=0} =
  **supersample-off**; every arm stores `b88` = EDX. **Both gates are closed in
  this build: the only caller (boot font self-test callsite `0x0047325f`) has
  EDX = 16 — the glyph-probe walk count — so `JA` always returns before any
  arm, and the b84!=0 select is impossible. The four {2,2,1}/{4,4,2}/{6,8,3}/
  {8,16,4} presets NEVER execute; the function's only live effect is flipping
  `DAT_00525b84` to engine A.** Boot values {b80=4, b84=1, b88=1, b8c=4,
  b90=2} = engine B with 4× supersample are the shipped `.data` defaults and
  run unless this fallback fires.
- `FUN_004325a0(mode)` = `DAT_0052cd40 = mode` (0/1; returns 1/0).
- `FUN_00432590(v)` = `DAT_0052cd44 = v`.
- JMP aliases `0x00473740→FUN_00432220 (alias), 00473750→FUN_00432540
  (face check), 00473760→FUN_00432590, 00473770→FUN_004325a0` — Cdecl
  wrapper thunks. Two of them ARE statically wired to VM opcodes:
  `0x00473760` = Grp1.0x0D, `0x00473770` = Grp1.0x0C (handlers
  `FUN_0048ba20`/`FUN_0048ba00`, slots `0x004FC39C`/`0x004FC398`);
  `0x00473740`/`0x00473750` remain with no static callers found
  `[INFERENCE: plugin/User0-module API surface; runtime-bound]`.
- **Boot font self-test `FUN_00473140`** (decoded 2026-09-22; called once from
  engine init `FUN_004783c0`, between the font-list load
  `FUN_0041fdb0(DAT_0053e970)`+`FUN_00406710` and `FUN_004733a0`):
  stack-constructs a temp CFontDx (`FUN_00432080`), sets its face to the
  default — locale-dependent `"ＭＳ ゴシック"` (SJIS, 0x0050f178) vs ASCII
  `"MS Gothic"`, picked by `FUN_0047a760`; setter `FUN_00432740` — then
  renders code 0x61 ('a') via `FUN_004337d0(font, out, 0x61)` and walks a
  fixed 16-entry probe list {0,0,0,0,1,1,1,1,2,2,3,4,2,2,3,4} (−1 terminator;
  each probe reads a cell-buffer byte at `entry·cellStride + carry`, stride
  from `FUN_0041fe50`). **Any nonzero probe → success (returns 1, config
  untouched). All zero — TextOutW produced no ink (broken face/DC) →
  `FUN_004325c0()` flips `DAT_00525b84 = 0`, i.e. the whole process falls back
  to engine A `GetGlyphOutlineW` — and returns 0.** The earlier "CMP
  ESI,EDX = two spec fields compare equal" reading was wrong: it compares the
  zero-probe count against the walked-entry count. `FUN_004320e0` destroys the
  temp font on both paths.

## 11. Consumers

- **Grp2.0x99 TextGlyphMetrics** (`FUN_004913B0` → `FUN_00404240` →
  `FUN_00403a20`): id→name→factory; per-glyph 12-byte records
  `{A, B, C}` = the three `FUN_004337d0` out floats [7..9] (GDI
  GetCharABCWidthsFloatW abcfA/B/C ÷ supersample) rounded half-up. NO
  timestamp field exists in the record (the 2026-09-24 "tick" reading was
  FUN_004c9700 = ftol2 misread; corrected 2026-10-04, see
  Grp2_Snd0.md §0x99 for the live marquee defect this caused).
- **Grp2.0x9C TextDrawBitmapOp3** (`FUN_00491490` → `FUN_00404120`): 21-pop
  text draw (opacity/color/mode per Grp2_Snd0.md §0x9C); glyph masks blitted
  via the Blit doc mode-0x88 ramp (the "anti-aliased soft-edge" inference
  there is confirmed — this is the glyph-edge AA path).
- **Grp1 0x9B MeasureTextWidth** (`FUN_0048F840` → `FUN_004041C0` →
  `FUN_00403a20` + `FUN_0043A420`, decompiled 2026-10-04): 7 pops —
  mode(p7)/charset(p6)/width%(p5)/height(p4) scalars, face-registry KEY
  (p3, resolved by `FUN_004733e0`; unknown key → NULL name → factory
  default face), text, out address. The p7==0 path sums per-char
  advance (glyph present → `FUN_00438150`; absent → fullwidth
  `FUN_004A01C0` ? lineHeight : lineHeight/2) + spacing
  (`FUN_0043D660`, 0 unconfigured), minus one trailing spacing;
  `*out = out[2] == out[0]`. Pushes the error code (0 = ok).
  Vendor sample 10 fullwidth @ lineHeight 28 → 0x118 = 280; the port
  (`Opcode_Grp1_MeasureTextWidth`, src/opcodes_grp1.c) matches exactly
  (free-run 4/4 calls 280 px). See Grp1.md §0x9B.
- **Staging gate (capture 2026-10-01)**: `FUN_0043ab20` (layout) resolves
  its own font id and stages every codepoint through the atlas fetch
  `FUN_004381d0`. A face without coverage for the codepoint (the caption
  calls' OEM default, no SJIS kana/kanji) produces no tinted glyph — the
  standard cell is still allocated (48x36 fmt-2, capfix 2026-10-02), the
  tint kernel `FUN_00409d60` never fires, `FUN_0043e3d0` blits
  nothing, and the pushed value stays the line/node count. Port mirror:
  `Font_HasGlyph` coverage gate + OEM "terminal"→consola.ttf mapping
  (src/font.c, src/opcodes_grp2.c 0x9C).
- **Transition §7a**: `FUN_00409d20`/`FUN_00409d60` reuse the same
  decoder family (`FUN_004a0130` CP932) and mask-blit modes for animated
  per-character text.
- Wrapper `FUN_00434e30` (callsite 0x00434e63): name→factory→builder chain
  with `0x80000002 → 0x80000009` remap — the text-bitmap build entry used by
  the Grp2.0x9C pipeline.

## 12. Port-parity notes (informational, no src claims)

Vendor facts a port must mirror: 8bpp gray glyph cells (coverage, not alpha —
compositing multiplies coverage into the color), per-glyph LRU cell reuse,
`h·3/2` cell stride, 2-em max glyph width, fullwidth = `>0x7F` minus
halfwidth-katakana, and the CP932 private-use remap table of §10 (♡♥—♪～☆
etc. — these appear literally in the game's title/menu strings).

## 13. Port implementation (`src/font.c`, `src/textdraw.c`, `src/opcodes_ext0.c`)

- **Rasterizer**: stb_truetype replaces the GDI pipeline entirely. `FontFile_t`
  holds up to 8 TTF files parsed in memory; `Font_t` holds up to 16 instances
  (file + pixel height). No factory cache params, no per-face transforms
  (Grp0.0x0E / Grp1.0x0E-0x0F accepted at the opcode layer only), no
  engine-A/B selection, no boot self-test fallback — stbtt renders
  anti-aliased coverage directly, which stands in for the 4× supersample +
  box-downsample of §10.
- **Face selection (build 1632)**: `stbtt_FindMatchingFont` is broken on the
  real `/mnt/c/Windows/Fonts/msgothic.ttc` (8990160 B, 3 faces) — it returns
  −1 for every face index (probe tmp/fontface_probe.c). `Font_MatchFace`
  walks `stbtt_GetFontOffsetForIndex` × `stbtt_GetFontNameString(3,1,0x409,1)`
  and compares the UTF-16BE family record instead; faces: 0 = "MS Gothic",
  1 = "MS UI Gothic", 2 = "MS PGothic". `Font_Pick` matches raw names in
  BOTH encodings because the two string sources differ: the Ext0 0xC0
  face-name registry stores **UTF-8** (ＭＳ Ｐゴシック = EF BC AD EF BC B3
  20 EF BC B0 E3 82 B4 E3 82 B7 E3 83 83 E3 82 AF) while script-literal
  strings are SJIS (Ｐ = 82 6F, Ｕ = 82 74, Ｉ = 82 68; ゴシック =
  83 53 83 56 83 62 83 4E). Cache key = path + face name; unmatched
  collections fall back to index 0. Before this fix every Ｐゴシック
  request silently rendered MS Gothic.
  Measured effect on the config screen (title_click_btn6_snaps): kana-tile
  band 1941 → 3733 px over tol 8 with the CORRECT face — the delta is the
  unported GDI raster (GetGlyphOutlineW, dynamic import string 0x00523cbc),
  not the face choice: stb renders unhinted, and the two faces' unhinted
  'あ' rasters at 28 px differ 275/598 px. Ghidra: the mode-1 tile path has
  no blur pass — FUN_0043ab20's mode switch (0x0043d17b) routes mode 1 →
  FUN_0041d5e0 hard shadow; the box-blur kernel FUN_004382f0 runs only on
  mode-2 outline (call 0x0043d1f6, radii (cfg x%/y% × size)/100, color
  cfg[3]). Bit-exact glyph closure needs a runtime mask capture (font-cache
  root DAT_0052ceac).
- **Glyph store**: flat 4096-entry table with a `used[]` bitmap instead of the
  vendor LRU pool (§9). `Font_GetGlyph` rasterizes on first use and caches;
  rasters are RGBA with tint applied at blit (`TextDraw_BlendGlyph`,
  alpha-over), not 8bpp cells tinted later — the compositing result matches
  the vendor mode-0x88 ramp for opaque text.
- **CP932 remaps** (§10) are applied at decode time in
  `TextDraw_Decode` (textdraw.c), before layout: single-byte 0x1E/0x1F/0x7F,
  two-byte 0xEF40-0xEF44 (0xEF40 expands to two em dashes), unmapped SJIS →
  space. Equivalent placement to the vendor's pre-`TextOutW` remap.
- **Layout** (§11 / Grp2_Snd0.md §0x9C): head control codes 0x02/0x03/0x0B,
  0x04-0x08 substitution, `'\n'` line break, `<...>` tag skip, kinsoku wrap,
  align 1=center 2=right — record pass then blit pass, mirroring
  `FUN_0043ab20` / `FUN_0043e3d0`.
- **Ext0 opcodes** (§5 table, all pop orders verified against it): 0xC0/0xC1
  face-name registry (id counter), 0xC1 selector {0,1,2,3} →
  {SJIS, none, GB2312, Big5} stamp, 0xC2/0xC3 file/archive load (port checks
  the file exists / reads through the archive layer; the GDI private-font
  registration is absent — the actual glyphs come from stbtt at use time),
  0xC4/0xC5 enumeration replays the CAPTURED machine list (137 SHIFTJIS
  families, regenerated from live EnumFontFamiliesExW captures by
  `tools/amachoco/dll/gen_font_table.py`; names stored as UTF-8 literals, NULL
  probe → Σ(strlen+1) = 2712 matching the vendor's UTF-8 packing, §5),
  0xC6 existence = membership in the enumerated
  list (vendor probes GDI charsets {0x80, 0x88, 0x86}; table DAT_004faf40
  dumped 2026-09-26 = {SHIFTJIS, CHINESEBIG5, GB2312}, no HANGUL), 0xC7
  alias registry with empty/NULL alias = engine default font.
- **Glyph metrics**: one `advance` per glyph for layout (stbtt hmetrics).
  Grp2.0x99 records (build 2026-10-04) split the ABC model from the glyph
  bitmap box: A = xoff, B = ink width, C = advance − xoff − width,
  spaces {0, advance, 0} (vendor: GDI abcfA/B/C ÷ supersample rounded).
  Unhinted stb A/B/C track GDI's within 1-2 px per char but lack GDI's
  per-char hinting variance (vendor marquee steps 27-31 px, port 28 px
  uniform) — sub-pixel layout drift class, benign next to the raster AA
  residual.

## 14. Window text wrap model (Grp2 0x90, decoded 2026-10-08, snap_006)

All item numbers from `FUN_0043ab20` (record pass) decompile:

- **Per-window pen**: window obj `+0x390` (x) / `+0x394` (y). Getter
  `FUN_00431610`, setter `FUN_004315f0`; the async 0x90 path stores the pen
  back after the draw (`FUN_0043a8d0+0x124`), so consecutive 0x90 draws on
  the same window carry the pen (title_click_btn1: `pen=(0,0)` → draw →
  next draw sees `pen=(560,43)`).
- **Pen reset on rect set**: `FUN_00430760` (rect store, from Grp0.0x88
  chain `FUN_00489420`→`FUN_0046cbb0`→`FUN_00447aa0`→`FUN_004307c0`) calls
  `FUN_00431490`: pen = (rect.x0, rect.y0) for discriminator mode 0,
  (rect.x1, rect.y0) for mode 1. Grp0.0x88 pops (h, 0, 0, 1042, 90) build
  rect {0,0,1041,89}.
- **Cell placement**: record x = pen.x + `FUN_0043d6f0(font)`>>1
  (= advance/2 = 14 in proportional mode, window+0x37c ≠ 0); pen.x += the
  glyph advance (28 full-width). Record y = pen.y + `FUN_0043d710` =
  max(4, DAT_0052f0b4<1 ? DAT_00525bf0·fontH/100 : DAT_0052f0b4) — 40·28/100
  = 11 here.
- **Wrap gate** (:1442): wrap when the candidate cell RIGHT edge
  (pen + adv/2 + adv − 1) exceeds rect.x1 − DAT_00525be4·fontH + 1
  (= 1041 − 28 + 1 = 1014; exactly 35 chars on line 1). Kinsoku hang chars
  (DAT_0050d2a0) may stay past the boundary.
- **Pitch**: pen.y += growth(0) + spacing(43); DAT_00525bd0 ≠ 0 suppresses
  the extra +fontH(28) term (:1452). Wrap resets pen.x to rect.x0 +
  nameplate/`FUN_004397e0` margins (both 0 here).
- **Blit contract**: the record's y IS the glyph-box top (cell top +
  ascent + stbtt yoff). `TextDraw_BlendGlyph` must treat its y argument as
  that box top and never add `g->y` again — a double application shifted
  line 1 by +record.y and pushed line 2 to y=114 (fully clipped, zero ink:
  snap_006's missing second line, fixed build 1849+).
- **Grp1.0x96** = tag-macro dictionary loader (`FUN_00439EE0`, dict list at
  0x52EFF0+0x24); returns 1 for any non-null string. It is NOT a text draw;
  the 0x52EFF0 block is the tag config passed as param_5 of `FUN_0043ab20`.
- **Raster residual (RESOLVED 2026-10-10, GDI hint bias)**: the uniform
  −2 px ink offset vs the vendor was measured on every affected class and
  is a GDI-hinting bias, not layout (record grid remains Ghidra-pinned).
  Evidence chain: (1) template shift-search on title_click_btn1
  snap_004/006 text bands (h=24 labels, h=28 window text) — vendor ink =
  port ink + (2,2) uniform, single-glyph SAD 52054→8807; (2) msgothic.ttc
  face 0 "MS Gothic" (unitsPerEm 256, hhea 220/−36) ships EBDT/EBLC
  bitmap strikes at ppem 7..22 ONLY (EBLC numSizes 16, sBitLineMetrics
  12 bytes — startGlyph at +40, ppem at +44), so 24/28 px text renders
  HINTED OUTLINES in GDI; (3) the engine-A rasterizer (FUN_00432da0)
  places ink at gmptGlyphOrigin from GetGlyphOutlineW, which the hint
  program (fpgm/prep) snaps 2 px right/down of stbtt's unhinted floored
  box for this face. stbtt has no TrueType interpreter, so the port
  carries the measured correction: `Font_InkBias()` (font.c) returns
  (+2,+2) for msgothic.ttc faces, applied in the TextDraw record build
  (`recs.x = g->xoff + biasX`, `recs.y = ... + g->yoff + biasY`).
  `OPENBGI_FONT_INK_BIAS=dx,dy` overrides for probing. Result: btn1
  snaps 004-006 meanR 2.11→0.55, >tol 2.47%→1.27%; post-fix shift
  search shows no coherent residual shift (0,1 improves only 5%) — the
  remaining 1.27% is hinted-vs-unhinted antialias SHAPE, irreducible
  without a TrueType hinter. btn2_adv snap_006 (1.85%) is dominated by
  scene-motion diffs (per-band shifts dy 4-6, not glyph-class); config
  snap_003-005 (0.46%) unchanged — its diffs are not glyph placement.

### 14.1 Effect cfg wiring (Grp2 0x90 pops, decoded 2026-10-10)

`FUN_00491010` builds the effect cfg itself:
`FUN_0043a320(cfg, pop9, pop8, pop7, pop6, pop5)` →
`{mode, pctX, pctY, c, opacity}` with asserts pct < 0x65,
opacity ≤ 0x100 (FUN_0043a320 decompile). All observed traces
(btn1 + btn2_adv, both draws) pass `mode=1, pctX=pctY=5, c=0,
opacity=192`. Face color = pop11 (obj+0xF8, consumed by the
`FUN_0043a8d0` vt+0x38 draw); record-pass color = pop13 (obj+0x2C).
pop7/pop8 are PERCENT offsets — the port's old `a[6]*4 / a[7]*4`
draw-origin reading was wrong (removed).

Effect paint (FUN_0043d930): offsets = max(1, pct·lineHeight/100)
(local_c/local_8; mode 2 doubles them); mode 1 draws the shadow at
(offX, offY) with alpha `0x100 − opacity` (= 64) BEFORE the face.
**c == 0 renders NO shadow**: the shadow surface is zeroed
(FUN_0040b1c0 memset 0) and the c==0 path composes it via
`FUN_0040b6b0(mode 5, alpha 0x100)` → FUN_0040e9b0, whose every
format arm computes out = dst·(1 − src/128) = 0 on a zeroed dst —
the (offX, offY) blit is a no-op. Only a non-zero c word
(FUN_00409d60 tinted raster) produces visible shadow ink. Port:
`cfg.color` gates the mode-1 pass in `TextDraw_DrawText`
(opcodes_grp2.c wires cfg.mode/pctX/pctY/color/opacity/faceColor
from a[8]/a[7]/a[6]/a[5]/a[4]/a[10]).

Open (mechanism unknown): the vendor W0 surface text RGB shows a
−3/channel offset at full alpha (0xFEFB8F → 0xFBF88C) and ≈×0.79
at alpha 239 (0xC8C66F) — the blend kernels use a
DAT_0052c4d0 LUT (runtime identity ramp, writer FUN_00408550),
but the exact path producing these values is not yet traced.

### 14.2 Ruby layer and wait-release page turn (decoded 2026-10-10)

**Page turn (pen reset + clear)**: the empty-text Grp2.0x90 draw parks
the thread on message wait; when the wait completes, the vendor page-turn
machine (FUN_00438980 finish branch: remaining scroll lines ≤ 0 →
FUN_00431490 pen reset to the text-rect corner) runs BEFORE the next
draw's layout. Behavioral proof: btn2_adv V5→V6 old-text extent — the
vendor cleared line 1 and redrew from the left margin (the port carried
the pen (476,0) and wrapped to 2 lines; 11909 + 2665 snap_006 diff px).
Port: `Grp1_WindowText_t.pageTurnPending` armed by the empty-text park
(opcodes_grp2.c), consumed by the next 0x90 draw on the window (clear
the window screen bitmap + `Grp1_SetWindowPen(rect x0, y0)`).

**Ruby layer is NOT pop3-gated**: the trace proves the ruby draw itself
pops a[2]=0 (`[1,1,0,1,0xC0,0,5,5,1,1,0xFEFB8F,1,0xFEFB8F,addr]` at
36.547 s — identical to the empty draw except the text address) while
snap_006 shows the ruby rendered. The `<r READING>` tag inside the string
drives the layer: FUN_0043ab20's tag table (0x50d0e8, idx 6) parses
`<r...>`, collects the reading from the tag body, scans the plain text
to the next `<` as the base, and inserts the pair via FUN_00439ac0.
obj+0x38/pop3 gates only the Grp1.0x94/0x95 global-dictionary expansion
path (FUN_00430580 param_2 → FUN_00439de0), unused in this game's
traces. Port: ruby enabled for all 0x90 draws; TextDraw parses
`<r...>`/base in the tag-skip branch.

**Ruby geometry (FUN_0043d770 + FUN_0043d930, asm 0x0043dc58-0x0043dcc7)**:
the ruby pass runs as CProcDspMsgEx vt+0x38 (FUN_0043d750 wrapper;
also called from FUN_0043a140 when its param_8 ≠ 0) after the layout.
Font = same face at em = fontH/2 (14 at fh 28; snap-fit: 7 kana ruby =
98 cells vs measured 95 ink px, 13 ink rows; cellYOffset 11 is too
small on both). Ruby font overrides DAT_0052eee8 (name),
DAT_0052f024 (size), DAT_00525bd4/8 (colors), DAT_0052f034/8 (x/y
adjust) are all runtime-default 0. Record chain per run:
`x_start = base record x + ((baseW − rubyW) >> 1)` when rubyW > baseW
(no shift otherwise), per glyph `x = (int)pen`, pen += natural advance
(full-width kana: advance = em); `y cell top = base cell top − rubyEm`.
The `baseW ≥ rubyW` branch would center each glyph against the whole
ruby width with pen += rubyW (dead for full-width kana; not modeled).
FUN_0043d710 = max(4, DAT_00525bf0·h/100) with DAT_00525bf0 = 40 and
the font-table node field 24 (FUN_00434150 copies 29 ints) as height →
14 requires node[24] = 35 (identity of that field still unresolved;
the em-14 value itself is snap-verified).

Verification (build after 2026-10-10 fixes): btn2_adv snap_006 ruby runs
V `(213-223)(230-237)(243-253)(257-267)(271-280)(286-293)(301-308)` vs
port `(214-224)(230-237)(243-253)(257-267)(271-280)(286-293)(300-307)`,
ink rows 581-593 both sides; snap_006 diff 1.59% → 0.86%, btn1 snaps
3-6 2.47% → 1.26%. Open: white vendor-only element x 1118-1141,
rows 648-661 (~24×13, likely the wait/continue indicator) = remaining
~376 mystery-band px.
