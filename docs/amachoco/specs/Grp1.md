# Grp1 (VM master opcode 0x91) — Subopcode handler specs

Binary: `amachoco.exe` (Ethornell/BGI Win32 VM), analyzed in Ghidra.
All handlers are `__cdecl`-ish: single real arg = `Thread_t*`. All operands come from the VM stack:

- `FUN_0044c2e0` (0x0044C2E0) = pop raw 32-bit word (thiscall, ECX=thread).
- `FUN_00498dc0` (0x00498DC0) = **pop + translate to `char*`** (thiscall, ECX=thread). Each call = one popped string operand.
- `FUN_0044c300` (0x0044C300) = push 32-bit word.

"Pops" below list operands in **pop order** (first pop = rightmost script operand). `sN` = string (address-typed) operand; `vN` = scalar.

Common error path: format message with `FUN_00401f00(buf, fmt, ...args)` (cdecl sprintf) then throw with `FUN_0046efd0(buf, thread)` (never returns; aborts the VM thread).

Key delegates / globals identified:

| Sym | Meaning |
|---|---|
| `DAT_0053e968` | object manager instance (`FUN_0044a330(mgr,id)` = find object node) |
| `DAT_0053e96c` | generic object list head; `FUN_00408c90(list, out, id)` = object lookup |
| `DAT_0053d0dc` | linked list `{key, char* name, next}`; `FUN_004733e0(key)` = name lookup by numeric key (font-number table) |
| `FUN_00446f40(id)` | landscape lookup, handle tag `0xA1000000|n`, n<4, slots at mgr+0x8dc |
| `FUN_004465a0(id)` | effector lookup, handle tag `0x91000000|n`, n<8, slots at mgr+0x88c |
| `FUN_00445840(id)` | sprite lookup, handle tag `0x80000000|n`, n<0x200, slots at mgr+0x5c |
| mgr+0x8ec | landscape (ランドスケープ) stack depth (max 4) |
| `FUN_00435900 / FUN_0044a3d0 / FUN_004357e0` | (re)register object/effect with renderer for redraw |
| `FUN_004a3ab0(v)` | throw "無効なプライオリティ [%d]" if `v >= 0x10000` (validates priority < 65536) |
| `FUN_004a3cc0(v)` | throw "無効なエフェクトレベル／トランスペアレンシ／オパシティ／アディションレベル [%d]" if `v >= 0x101` (validates 0..256) |
| `FUN_004a3b40(v)` | throw "無効なエフェクトモード [%d]" unless v ∈ {0-9, 0x20-0x27, 0x40, 0x41, 0x80, 0xC0, 0xC1, 0xF0, 0xFF} (effect mode enum / address tags) |

Return values of handlers themselves are always `0` (EAX) unless noted; "Returns" below refers to what the handler **pushes** or the engine-visible result.

---

### Grp1 0x00 (FUN_0048B8E0) — SetGlobal53C92C
- Pops: `v1` (scalar)
- Pushes: none
- Reads: none
- Does: `FUN_0046bb40(v1)` → `DAT_0053c92c = v1;` plain global store (module of the same globals family as 0xDB's getter `DAT_0053c960`).
- Returns: 0
- Strings: none

### Grp1 0x03 (FUN_0048B900) — TraceLogAppend
- Pops: `v1` (scalar, byte count), `s2` (string: data buffer address), `s3` (string: tag/name 2), `s4` (string: tag/name 1)
- Pushes: `0` on success, `-1` (0xFFFFFFFF) on failure
- Reads: none
- Does: `ret = FUN_004022b0(s4, s3, s2, v1)` (fastcall: ECX=s4, EDX=s3) → `FUN_00440d00` → if stream `DAT_0052f0d0` is open: `FUN_0044d250(s4, s3, s2, v1)` appends a record node `{char* name1, char* name2, void* data(copy), uint size, timeGetTime(), prev}` to the trace/replay stream (evicting old entries as needed) and returns 1, else 0. Push `(ret != 0) - 1`.
  - The stream is configured elsewhere (stream object `DAT_0052f0d0`); Grp1 0x97 is NOT its config (that was a misreading — 0x97 is the window text-layout setter).
- Returns (pushed): 0 = recorded, -1 = stream closed
- Strings: none referenced in handler

### Grp1 0x0A (FUN_0048B9A0) — SysParamSetByKey
- Pops: `v1` (scalar value), `v2` (scalar key)
- Pushes: `1` if key matched, else `0`
- Reads: none
- Does: `ret = FUN_004088d0(v2, v1)`: if `v2 == 0x01220000` → `DAT_0052cd04 = v1`, ret 0; else if `v2 == 0x80011600` → `DAT_0052cce0 = v1`, ret 0; else ret 0x19 (25). Push `(ret == 0)`. Magic-keyed engine config setter (0x01220000 / 0x80011600 are fixed param IDs, not handles).
- Returns (pushed): 1 = one of the two keys matched (value stored)
- Strings: none

### Grp1 0x0B (FUN_0048B9E0) — SetGlobal526604
- Pops: `v1` (scalar)
- Pushes: none
- Reads: none
- Does: `FUN_00497f20(v1)` → `DAT_00526604 = v1;` plain global store.
- Returns: 0
- Strings: none

### Grp1 0x0C (FUN_0048BA00) — SetGlobal52CD40_Bounded
- Pops: `v1` (scalar)
- Pushes: `1` if stored (v1 < 2), else `0`
- Reads: none
- Does: `FUN_004325a0(v1)`: `if (v1 < 2) { DAT_0052cd40 = v1; return 1; } return 0;` — a 0/1 (boolean) engine global (e.g. a switch), value validated < 2.
- Returns (pushed): 1 = accepted, 0 = rejected
- Strings: none
- Deep-dive: the global is the **CFontDx rasterizer engine selector**
  (`DAT_0052cd40`: 0 = engine A `GetGlyphOutlineW`, 1 = engine B
  `TextOutW` + 4× supersample + box downsample) — see
  `Font_Text_Engine.md` §9. Companion scalar `DAT_0052cd44` (below).

### Grp1 0x0D (FUN_0048BA20) — SetFontMatchConstraint
- Pops: `v1` (scalar)
- Pushes: none
- Reads: none
- Does: `FUN_00473760(v1)` = thunk `FUN_00432590` → `DAT_0052cd44 = v1` —
  the font-match constraint flag read by the CFontDx font-selection path
  (`Font_Text_Engine.md` §8).
- Returns: 0
- Strings: none

### Grp1 0x0E (FUN_0048BA40) — RegisterFontTransform
- Pops (4): `v1`, `v2`, `v3`, `v4` + resolves 1 tagged arg = face `name`
- Pushes: none
- Reads: none
- Does: `FUN_0046be40(name, v4, v3, v2, v1)` → `FUN_00408920(name, sx, sk1,
  sk2, p5)` → `FUN_00433d00(mgr, name, …)` registers a per-face transform
  block (find-or-create in the `mgr+0x16C` list; stored block is the
  `resource` consumed by `FUN_00432760`/`FUN_00432920` at font creation —
  see `Font_Text_Engine.md` §7/§8). Transform validation
  (`FUN_00433a60`): scale 0x10000..0x20000, skew bounds per §6; failures →
  `0x80000005`/`0x80000006`.
- Returns: 0 (nothing pushed)
- Strings (fatal): `0x80000005` → `"無効な倍率 [ 0x%05X , 0x%05X ] を指定されました"`
  (0x00512968, bad scale), `0x80000006` → `"無効な変換 [ 0x%05X , 0x%05X ] を指定されました"`
  (0x00512938, bad skew) — both print the offending transform word pair.

### Grp1 0x0F (FUN_0048BB00) — CreateFont
- Pops: `v1`, `v2` (width), `v3`, `v4`, `v5` (size), `v6` (font number) — all scalars
- Pushes: **none**
- Reads: none
- Does: `h = FUN_0046be60(v6, v5, v4, v3, v2, v1)` (fastcall ECX=v6, EDX=v5):
  - `name = FUN_004733e0(v6)` — look up font `v6` in the key→name list `DAT_0053d0dc`; if NULL → error sentinel `0x80000004`;
  - else `FUN_00408970(name, v5, v4, v3, v2, v1)` → `FUN_00433df0(*(mgr+4), name, size=v5, v4, v3, width=v2, v1)` builds/registers the font; may return sentinels `0x80000002` (bad size) / `0x80000003` (bad width).
  - Error handling in handler: `0x80000002` → throw `sprintf("無効なフォントサイズ [ %d ] が指定されました", v5)`; `0x80000003` → throw `"無効なフォント幅 [ %d ] が指定されました", v2`; `0x80000004` → throw `"無効なフォント番号 [ %d ] が指定されました", v6`. On success returns 0 without pushing (new font handle kept internally by the font manager).
- Returns: 0 (nothing pushed)
- Strings: "無効なフォントサイズ [ %d ] が指定されました" (0x5104B0), "無効なフォント幅 [ %d ] が指定されました" (0x51063C), "無効なフォント番号 [ %d ] が指定されました" (0x5104E0)

### Grp1 0x16 (FUN_0048C0D0) — BitmapWaveSet
- Pops: `v1` (y amplitude), `v2` (y phase), `v3` (y period), `v4` (x amplitude), `v5` (x phase), `v6` (x period), `v7` (bitmap handle) — scalars
- Pushes: none
- Reads: none
- Does: `FUN_00405560(v7, v6, v5, v4, v3, v2, v1)`: lookup bitmap `v7` via `FUN_00408c90(DAT_0053e96c,…)`; if missing → `0x80000001`; else `FUN_00405350(obj, v6, v5, v4, v3, v2, v1)`: requires object type field `[+0x10] == 4` (wave/mesh bitmap) with non-zero w/h at `[+8]/[+C]`, else `0x80000003`. Builds sine displacement tables: for each row/col `offset = sin(((i + phase) * 2π) / period) * amp * 16` (amp scaled ×16, i.e. 4 fractional bits) and fills the mesh xy pairs.
  - Errors: `0x80000001` → throw `"指定された出力先ビットマップ [ %d ] は存在しません", v7` (0x51083C — disasm 0x0048c171 `PUSH 0x51083c`; NOT 0x510D2C); `0x80000003` → throw `"指定された出力先ビットマップ [ %d ] はベクトルマップではありません，\n\n…"` (0x5128C8).
- Returns: 0
- Strings: "指定された出力先ビットマップ [ %d ] は存在しません" (0x51083C), "指定された出力先ビットマップ [ %d ] はベクトルマップではありません…" (0x5128C8)

### Grp1 0x17 (FUN_0048C1B0) — BitmapLensSet
- Pops: `v1` (strength), `v2` (y center), `v3` (x center), `v4`, `v5`, `v6` (bitmap handle) — scalars
- Pushes: none
- Reads: none
- Does: `FUN_00405780(v6, v5, v4, v3, v2, v1)`: lookup `v6` (missing → `0x80000001`); else `FUN_004055b0(obj, v5, v4, v3, v2, v1)`: type==4 mesh only, else `0x80000003`. Takes two control points `(p2=v5, p3=v4)` and `(p4=v3, p5=v2)` plus strength `p6=v1`: per pixel computes radial offset `off = (d * π/2) / (dist² + strength)` where `d` = pixel radius and `dist` = distance between the two points, writes `<<4` scaled xy offsets into the mesh (lens/bulge warp).
  - Errors: `0x80000001` → throw 0x51083C "指定された出力先ビットマップ [ %d ] は存在しません" (disasm 0x0048c246 `PUSH 0x51083c`); `0x80000003` → 0x5128C8 "ベクトルマップではありません".
- Returns: 0
- Strings: "指定された出力先ビットマップ [ %d ] は存在しません" (0x51083C), "…ベクトルマップではありません…" (0x5128C8)

### Grp1 0x1A (FUN_0048C540) — BitmapExchange
- Pops: `v1` (mode), `v2` (bitmap B id), `v3` (bitmap A id)
- Pushes: none
- Reads: none
- Does: `FUN_00403970(v3, v2, v1)`: lookup A (fail → 1), lookup B (fail → 2); fetch both rects (`FUN_00409be0`), swap them (`FUN_00409b60`/`FUN_00409c00`), then `FUN_0041d5e0(objA, objB, v1)` which swaps the two bitmaps' image data only if **both are type 2** (`[+0x10]==2`).
  - Errors: `1` → throw `"指定された出力先ビットマップ [ %d ] は無効です", v3`; `2` → throw `"指定された参照元ビットマップ [ %d ] は無効です", v2`.
- Returns: 0
- Strings: "指定された出力先ビットマップ [ %d ] は無効です" (0x510D2C), "指定された参照元ビットマップ [ %d ] は無効です" (0x512AF8)

### Grp1 0x1B (FUN_0048C5D0) — BitmapBlend
- Pops: `v1` (attenuation 0..256), `v2` (mix rate 2, 16.16 ≤ 1.0), `v3` (mix rate 1, 16.16 ≤ 1.0), `v4` (bitmap B id), `v5` (bitmap A id)
- Pushes: none
- Reads: none
- Does: `FUN_00403520(v5, v4, v3, v2, v1)`: lookup A (fail → 1), lookup B (fail → 2); validate `v3 < 0x10001 && v2 < 0x10001` (two 16.16 fixed mix rates ≤ 1.0) else 4; validate `v1 < 0x101` (0..256) else 5; then `FUN_0041d990(objA, objB, v3, v2, v1)` → applies blend only if **both are type 1** (`[+0x10]==1`) via `FUN_0041d9c0`.
  - Errors: `1` → 0x510D2C (出力先…無効, arg v5); `2` → 0x512AF8 (参照元…無効, arg v4); `4` → throw `"指定された集合度 [ %d ／ %d ] は無効です", v3, v2`; `5` → throw `"輝度減衰量 [ %d ] は無効です", v1`.
- Returns: 0
- Strings: 0x510D2C, 0x512AF8, "指定された集合度 [ %d ／ %d ] は無効です" (0x512ACC), "輝度減衰量 [ %d ] は無効です" (0x512AA4)

### Grp1 0x1D (FUN_0048C7B0) — BitmapApplyProcess
- Pops: `v1` (level, validated 0..256), `v2` (aux param), `v3` (process type 0..5), `v4` (bitmap B id), `v5` (bitmap A id)
- Pushes: none
- Reads: none
- Does: validate `v1` with `FUN_004a3cc0` (0..256). Then `FUN_004035c0(v5, v4, v3, v2, v1)`: lookup A (fail → 1), lookup B (fail → 2); `FUN_0041e760(objA, objB, v3, v2, v1, 1)`: if `type > 5` → error 0x18; optionally applies to children (callback `FUN_0041f280`), then dispatches per-type handler via jump table (image process: blur/mosaic/etc., level = v1). Any failure is collapsed to return 6.
  - Errors: `1` → 0x510D2C (arg v5); `2` → 0x512AF8 (arg v4); `6` → throw `"指定された処理タイプ [ %d ] は無効です", v3`.
- Returns: 0
- Strings: 0x510D2C, 0x512AF8, "指定された処理タイプ [ %d ] は無効です" (0x512B58)

### Grp1 0x31 (FUN_0048C9B0) — ObjSetParamRecursive
- Pops: `v1` (value), `v2` (object handle)
- Pushes: none
- Reads: none
- Does: `FUN_0046bfc0(v2, v1)` → `FUN_0044a4a0(v2, v1)`: find object `v2` in manager `DAT_0053e968` (missing → ret 0 → error); `FUN_0041fdd0(obj, v1)` sets `obj->[+0xC] = v1` and **recursively** does the same for all child objects linked at `obj->[+0x13C]` when `obj->[+0x10] != 0`; ref-count/dirty marks via vtbl+8/+0xC.
  - Errors: object not found → throw `"無効なオブジェクトハンドルが指定されました"` (0x510E44).
- Returns: 0
- Strings: "無効なオブジェクトハンドルが指定されました" (0x510E44)

### Grp1 0x36 (FUN_0048CA40) — ObjSetPos3
- Pops: `v1`, `v2`, `v3` (3 scalars: e.g. z/src-x/param triple), `v4` (object handle)
- Pushes: none
- Reads: none
- Does: `FUN_0046c080(v4, v3, v2, v1)` → `FUN_0044a860(v4, v3, v2, v1)`: find object (not found → ret 0 → error); lock via vtbl+8/0xC; snapshot `vtbl+0x1C()` state; `FUN_00420610(obj, v3, v2, v1)` (3-arg position/geometry setter); if state changed → `FUN_0044a3d0(mgr, obj)` re-sort; unlock.
  - Errors: not found → throw 0x510E44 ("無効なオブジェクトハンドル…").
- Returns: 0
- Strings: 0x510E44

### Grp1 0x37 (FUN_0048CA90) — ObjSetPos3B
- Pops: `v1`, `v2`, `v3`, `v4` (handle)
- Pushes: none
- Reads: none
- Does: identical wrapper to 0x36 but calls `FUN_0044a7e0(v4, v3, v2, v1)` → `vtbl+0x44(v3, v2, v1)` (different geometry setter slot), same lock/snapshot/re-sort (`FUN_0044a3d0`) sequence.
  - Errors: not found → throw 0x510E44.
- Returns: 0
- Strings: 0x510E44

### Grp1 0x38 (FUN_0048CAE0) — ObjGetParamById *(corrected 2026-10-03)*
- Pops: `v1` (parameter id), `v2` (object handle); pushes nothing the VM reads
- Operands: `s3` is the **out buffer** (VM cell) — a zero-filled cell at every call site in the trace, not a string
- Does: `FUN_0046c0c0(s3, v2, v1)` → `FUN_0044a990(s3, v2, v1)`: find object `v2` (missing → `0xFF`); call `obj->vtbl+0x60(s3, v1)` = **`FUN_00420bb0` GetParamById(outBuf, id)** — a property **READ** into the buffer, not a named-property write (the earlier "ObjSetNamedParam" reading was wrong; the error strings' "設定されました" wording misled it).
  - `FUN_00420bb0(out, id)` by id: `0` position (vt+0x30, 2 dwords), `1` alpha `FUN_004206a0` (+0xB4), `2` +0x4C, `3` +0x58, `0x20` bounds (vt+0x40, 3 dwords), `0x7FFFFFFF` `FUN_00421360` read-modify-write, `0xFFFFFFFE` +0x1C, `0xFFFFFFFF` `FUN_00421260`; other ids → `-0xffff` (unsupported).
  - Return codes: `0` ok; `0x10001` → `5`; other nonzero → `0xFE`; `0xFF` (no object) → throw 0x510E44.
  - Errors: `5` → throw `"サポートされていないパラメータ番号 [ 0x%.8X ] が設定されました", v1`; `0xFE` → throw `"取得対象パラメータ [ 0x%.8X ] に渡された引数 …"` (0x512C58); `0xFF` → throw 0x510E44.
- Returns: 0
- Strings: 0x510F30, 0x512C58, 0x510E44

### Grp1 0x55 (FUN_0048D570) — SpriteSetParent
- Pops: `v1` (new parent handle or 0), `v2` (sprite handle)
- Pushes: status code (see below)
- Reads: none
- Does: `FUN_0046c5b0(v2, v1)` → `FUN_00446010(v2, v1)`: find sprite `v2` via `FUN_00445840` (tag `0x80000000|n`, n<0x200; missing → `0xFF`); find parent (same table); self-parent or (parent missing and ≠0) → `0xB`; `FUN_0042dd80(sprite, parent)` reparents the sprite in the group tree: `0x8000000C/0x8000000B` → `0xD` (cycle), `0x8000000D` → `0xE`, `0x8000000E` → `0xF`, `0` → activate + `0`, other → returns `v1` (parent handle) verbatim.
- Returns (pushed): `0` = reparented; `0xB/0xD/0xE/0xF` = error codes; `0xFF` = sprite not found; possibly parent handle for unrecognized codes
- Strings: none

### Grp1 0x69 (FUN_0048DC90) — EffectorSetLevel
- Pops: `v1` (priority, validated < 0x10000), `v2` (level, validated 0..256), `v3` (effector handle)
- Pushes: none
- Reads: none
- Does: validate `v1` (`FUN_004a3ab0`), `v2` (`FUN_004a3cc0`). `FUN_0046c6f0(v3, v2, v1)` → `FUN_00446920(v3, v2, v1)`: find effector `v3` (`FUN_004465a0`, tag `0x91000000|n`, n<8; missing → `0xFF`); `FUN_00425720(obj, v2, v1)` (level+priority); if active (vtbl+8) → `FUN_00435f10(mgr->0x14)`; `FUN_00435900(mgr->0x14, obj)` re-register.
  - Errors: `0xFF` → throw `"無効なエフェクターハンドルが指定されました"` (0x512E5C).
- Returns: 0
- Strings: "無効なエフェクターハンドルが指定されました" (0x512E5C)

### Grp1 0x60 (0x0048D5A0) — EffectorCreate
- Pops: none
- Pushes: new effector handle `0x91000000|slot`
- Reads: none
- Does: thunk `0x0046C640` → factory `FUN_004464C0`: live count
  `mgr+0x8AC > 7` → return 0 (8 effectors max); `operator new(0x1D8)`,
  ctor `FUN_00424F20(obj, ++mgr+0x8B0 seq)` = **`CDspObjEffector`**
  (base ctor `FUN_0041F2C0(obj, 6, seq, 1)` — family type id 6; vtable
  `0x0050C9A8`; sets `+0x144 = -1`, zeroes `+0x15C..+0x18C` and
  `+0x184`; head-inserts `{obj,next}` into the global effector update
  list `DAT_0052CD34`); store into `mgr+0x88C[8]`; register on draw
  list; self-tag `0x91000000|slot`.
  - Errors: table full → fatal `"これ以上、エフェクターオブジェクトを生成する事は出来ません"` (0x00512E88).
- Returns (pushed): `0x91000000|slot`
- Strings: 0x00512E88

### Grp1 0x61 (0x0048D5D0) — EffectorDestroy
- Pops: `v1` (effector handle)
- Pushes: none
- Does: pop → thunk `0x0046C650` → remove from `mgr+0x88C` by tag
  `0x91000000` (resolver `FUN_004465A0`, n<8). Removal body not
  decompiled.
  - Errors: invalid handle → fatal `"無効なエフェクターハンドルが指定されました"` (0x00512E5C; same string as Grp1 0x69).
- Returns: 0
- Strings: 0x00512E5C

### Grp1 0x70 (FUN_0048DCF0) — LandscapeCreate
- Pops: `v1`, `v2`, `v3`, `v4`, `v5`, `v6` (6 config scalars)
- Pushes: new landscape handle `0xA1000000|slot` on success
- Reads: none
- Does: `FUN_0046c7d0(v6, v5, v4, v3, v2, v1)` → `FUN_00446e50(v6, v5, v4, v3, v2, v1)`: if `mgr->[0x8EC] > 3` (already 4 landscapes) → return 0; allocates a 0x18C-byte landscape object, `FUN_00426930(obj, next_id, v6, v5, v4, v3, v2, v1)` constructs it with the 6 params, stores into slot `mgr+0x8DC+4*n`, registers with renderer (`FUN_004357E0`), assigns handle `0xA1000000|n` (`FUN_00420F50(obj, n+0xA1000000)`), depth++.
  - Errors: depth exhausted → throw `"これ以上、ランドスケープオブジェクトを生成する事は出来ません"` (0x512EEC).
- Returns (pushed): `0xA1000000|n` handle
- Strings: 0x512EEC

### Grp1 0x71 (FUN_0048DD60) — LandscapeDestroy
- Pops: `v1` (landscape handle)
- Pushes: none
- Reads: none
- Does: `FUN_0046c7f0(v1)` → `FUN_00446f70(mgr, v1)`: find landscape (tag `0xA1`); destroy: `FUN_00435870(mgr->0x14, obj)` deregister, `vtbl[0](1)` destructor, clear slot `mgr+0x8DC+4*n`, depth--.
  - Errors: handle invalid → throw `"無効なランドスケープハンドルが指定されました"` (0x513104).
- Returns: 0
- Strings: 0x513104

### Grp1 0x73 (FUN_0048DD90) — LandscapeMapQuery
- Pops: `v1` (scalar coordinate/index), `v2` (landscape handle), `s3` (string: out buffer address)
- Pushes: `1` on success, `0` on failure
- Reads: none
- Does: `FUN_0046c800(s3, v2, v1)`: find landscape `v2` (missing → `0xFF`); `vtbl+0x34(out)` fetches map metrics; `FUN_004994D0` + `FUN_00446FE0(s3, v2, col, row, v1)` samples/reads map data for coordinate `v1` into buffer `s3`.
  - Errors: `0xD` → throw `"指定されたランドスケープオブジェクトにはマップが設定されていません"` (0x5130C0); `0xFF` → throw 0x513104.
- Returns (pushed): 1 = ret 0, 0 = otherwise
- Strings: 0x5130C0, 0x513104

### Grp1 0x74 (FUN_0048DE00) — LandscapeSetParam
- Pops: `v1` (value), `v2` (landscape handle)
- Pushes: none
- Reads: none
- Does: `FUN_0046c870(v2, v1)` → `FUN_00447050(v2, v1)`: find landscape; `vtbl+4(v1)` single-value setter with lock/dirty bookkeeping; returns found-bool.
  - Errors: not found → throw 0x513104.
- Returns: 0
- Strings: 0x513104

### Grp1 0x75 (FUN_0048DE40) — LandscapeSetEffect
- Pops: `v1` (priority, < 0x10000), `v2` (level, 0..256), `v3` (effect mode enum), `v4`, `v5`, `v6` (landscape handle)
- Pushes: none
- Reads: none
- Does: validate `v1` (`FUN_004a3ab0`), `v2` (`FUN_004a3cc0`), `v3` (`FUN_004a3b40` mode enum). `FUN_0046c880(v6, v5, v4, v3, v2, v1)` → `FUN_004470B0(v6, v5, v4, v3, v2, v1)`: find landscape (missing → `0xFF`); `FUN_00427D20(obj, v5, v4, v3, v2, v1)` configures the effect (mode v3, level v2, priority v1 + 2 free params); `FUN_00435900(mgr->0x14, obj)` re-register.
  - Errors: `0xFF` → throw 0x513104.
- Returns: 0
- Strings: 0x513104 (plus validator messages for out-of-range priority/level/mode)

### Grp1 0x76 (FUN_0048DED0) — LandscapeSetLayout
- Pops: `v1`, `v2`, `v3`, `v4`, `v5`, `v6` (landscape handle last popped... see mapping)
- Pushes: none
- Reads: none
- Does: `FUN_0046c8a0(v6, v5, v4, v3, v2, v1)` → `FUN_00447130(v6, v5, v4, v3, v2, v1)`: find landscape `v6` (missing → `0xFF`); `FUN_00427930(obj, v5, v4, v3, v2, v1)` sets layout/map geometry (pillar/line/column/silhouette config). Error mapping: `0x8000000B`→`0xB`, `0x8000000C`→`0xC`, `0x8000000D`→`0xD`, `0x80000012`→`0x12`, `0x80000013`→`0x13`, else `0xFE`; `0` → ok.
  - Errors: `0xB` → throw `"無効なライン番号 [ %d ] が指定されました"` (0x513090); `0xC` → throw `"無効なカラム番号 [ %d ] が指定されました"` (0x513064); `0xD` → throw raw 0x5130C0 (map not set); `0x12` → throw `"無効なシルエットタイプ [ %d ] が指定されました"` (0x5131C4); `0x13` → throw `"無効なシルエットレベル [ %d ] が指定されました"` (0x513194); `0xFF` → throw 0x513104.
- Returns: 0
- Strings: 0x513090, 0x513064, 0x5130C0, 0x5131C4, 0x513194, 0x513104

### Grp1 0x78 (FUN_0048E0E0) — LandscapeBuildPart
- Pops: `s1` (string: name/config addr), `v2`, `v3` (scalars), `s4` (string: param addr), `v5`, `v6` (scalars), `v7` (landscape handle)
- Pushes: none
- Reads: none
- Does: `FUN_0046c8c0(v7, v6, v5, s4, v3, v2, s1)` (fastcall ECX=v7, EDX=v6, stack: v5, s4, v3, v2, s1) → `FUN_004471D0(v7, v6, v5, s4, v3, v2, s1)`: find landscape `v7` (missing → `0xFF`); `FUN_00426B10(obj, v6, v5, s4, v3, v2, s1)` builds/attaches a part (部品) using the two string-addressed blobs; on success activates obj (vtbl+8/0xC) and re-registers (`FUN_00435900`). Codes: `0`→0, `0x80000001`→1, `0x80000002`→2, `0x80000003`→3, else `0xFE`.
  - Errors: `1` → throw `"指定されたビットマップ [ %d ] は存在しません"` (0x50FB24); `2` → query offending id via `FUN_0046c0c0(&code, v7, -1)` then throw `"部品番号 [ %d ] に無効な情報が設定されています"` (0x513164); `3` → same query then throw `"柱番号 [ %d ] に無効な情報が設定されています"` (0x513134); `0xFF` → throw 0x513104.
- Returns: 0
- Strings: 0x50FB24, 0x513164, 0x513134, 0x513104

### Grp1 0x79 (FUN_0048E340) — LandscapeMapLoad
- Pops: `s1` (string: map source/buffer address, first pop), `v2`, `v3` (scalars), `v4` (landscape handle, last pop)
- Pushes: none
- Reads: none
- Does: `FUN_0046c8e0(v4, v3, v2, s1)` (per disasm: ECX=v4, EDX=v3, stack push v2, push s1) → `FUN_00447290(v4, v3, v2, s1)`: find landscape `v4` (missing → `0xFF`); `FUN_00427030(obj, v3, v2, s1)` loads/sets map info from `s1` (used as `uint*` out/param). Codes: `0x80000005`→5, `0x80000004`→4, `0x80000006`→6, `0`→0 (activate + register), else `0xFE`.
  - Errors: `4` → throw `"指定されたランドスケープオブジェクトには柱が設定されていません"` (0x51329C); `5` → throw `"無効なマップサイズ [ %d , %d ] が指定されました"` (0x51326C); `6` → throw `"無効なマップ情報が指定されました"` (0x513248); `0xFF` → throw 0x513104.
- Returns: 0
- Strings: 0x51329C, 0x51326C, 0x513248, 0x513104

### Grp1 0x7A (FUN_0048E520) — LandscapeMapInfo
- Pops: `s1` (string: buffer address, first pop), `v2`, `v3` (scalars), `v4` (landscape handle, last pop)
- Pushes: none
- Reads: none
- Does: `FUN_0046c900(v4, v3, v2, s1)` (ECX=v4, EDX=v3, stack push v2, push s1) → `FUN_00447350(v4, v3, v2, s1)`: find landscape `v4` (missing → `0xFF`); `FUN_004276C0(obj, v3, v2, s1)` map info query/set. Codes: `0`→0, `0x80000001`→1, `0x80000002`→2, else `0xFE`.
  - Errors: `1` → throw 0x50FB24 ("ビットマップ [ %d ] は存在しません"); `2` → FUN_0046C0C0(`&code`, `v4`, -1) query then throw 0x513164 ("部品番号 [ %d ] に無効な情報…"); `0xFF` → throw 0x513104.
- Returns: 0
- Strings: 0x50FB24, 0x513164, 0x513104

### Grp1 0x7B (FUN_0048E610) — LandscapeSetFloorCells
- Pops: `v1` (validated 0..256), `v2`, `v3` (scalars), `s4` (string: array address), `v5` (pair count), `v6` (landscape handle)
- Pushes: none
- Reads: none
- Does: validate `v1` (`FUN_004a3cc0`). `FUN_0046c920(v6, v5, s4, v3, v2, v1)` → `FUN_004473C0(v6, v5, s4, v3, v2, v1)`: find landscape `v6` (missing → `0xFF`); loop `v5` times calling `FUN_00427870(obj, pairs[2i+1], pairs[2i], v3, v2, v1)` where `pairs` = 8-byte-stride array at `s4` — sets floor cell (column, line) entries. Error codes: `0x8000000B`→`0xB`, `0x8000000C`→`0xC`, `0x8000000D`→`0xD`, `0x80000010`→`0x10`, `0x80000011`→`0x11`, else `0xFE`.
  - Errors: `0xB` → throw `"指定されたフロア情報の中に無効なライン番号が設定されているものが検出されました"` (0x5131F8); `0xC` → throw `"指定されたフロア情報の中に無効なカラム番号が設定されているものが…"` (0x513360); `0xD` → throw raw 0x5130C0 (map not set); `0x10` → throw `"無効なレイヤー番号 [ %d ] が指定されました"` (0x513330); `0x11` → throw `"無効なガイド番号 [ %d ] が指定されました"` (0x513304); `0xFF` → throw 0x513104.
- Returns: 0
- Strings: 0x5131F8, 0x513360, 0x5130C0, 0x513330, 0x513304, 0x513104

### Grp1 0x7C (FUN_0048E850) — LandscapeTransferPart
- Pops: `v1`, `v2`, `v3` (landscape handle)
- Pushes: none
- Reads: none
- Does: `FUN_0046c940(v3, v2, v1)` → `FUN_004474B0(v3, v2, v1)`: find landscape (missing → `0xFF`); `FUN_00427210(obj, v2, v1)` transfers/copies a part image (転送元部品 v2 → 転送先部品 v1). Codes: `0x80000004`→4, `0x80000001`→1, `0x80000008`→8, `0x80000009`→9, `0`→0, else `0xFE`.
  - Errors: `1` → throw 0x50FB24 (bitmap %d doesn't exist); `4` → throw raw 0x51329C (柱が設定されていません); `8` → throw `"無効な部品番号 [ %d ] が指定されました"` (0x5132DC); `9` → throw `"指定された転送元部品 [ %d ] のイメージは転送先部品 [ %d ] のイメージと互換性がありません"` (0x513438); `0xFF` → throw 0x513104.
- Returns: 0
- Strings: 0x50FB24, 0x51329C, 0x5132DC, 0x513438, 0x513104

### Grp1 0x7D (FUN_0048EA30) — LandscapeSetPillarCell
- Pops: `v1`, `v2`, `v3`, `v4` (landscape handle)
- Pushes: none
- Reads: none
- Does: `FUN_0046c950(v4, v3, v2, v1)` → `FUN_00447530(v4, v3, v2, v1)`: find landscape `v4` (missing → `0xFF`); `FUN_004274A0(obj, v3, v2, v1)` sets a pillar (柱) cell (pillar v3, line v2, column v1). `0` → activate + register (`FUN_00435900`). Codes: `0x8000000A`→`0xA`, `0x8000000B`→`0xB`, `0x8000000C`→`0xC`, `0x8000000D`→`0xD`, else `0xFE`.
  - Errors: `0xA` → throw `"無効な柱番号 [ %d ] が指定されました"` (0x513410); `0xB` → 0x513090 (ライン番号); `0xC` → 0x513064 (カラム番号); `0xD` → throw raw 0x5130C0; `0xFF` → 0x513104.
- Returns: 0
- Strings: 0x513410, 0x513090, 0x513064, 0x5130C0, 0x513104

### Grp1 0x7E (FUN_0048EC10) — LandscapeMapScan
- Pops: `v1`, `v2` (coords), `v3` (landscape handle), `s4` (string: out buffer)
- Pushes: `1` success, `0` on code `0xE`
- Reads: none
- Does: `FUN_0046c970(s4, v3, v2, v1)` (ECX=s4, EDX=v3, stack v2, v1) → `FUN_004475F0(s4, v3, v2, v1)`: find landscape `v3` (missing → `0xFF`); `FUN_00427AD0(obj, s4, v2, v1)` scans/reads map region into `s4`. Codes: `0xE`→`0xE`, `0`→0, `0x8000000B/C/D`→`0xB/0xC/0xD`, else `0xFE`.
  - Errors: `0xB/0xC` → formatted throws 0x513090 / 0x513064; `0xD` → throw raw 0x5130C0; `0xFF` → throw 0x513104; `0xE` → not an error: pushes 0.
- Returns (pushed): 1 (ret 0) / 0 (ret 0xE)
- Strings: 0x513090, 0x513064, 0x5130C0, 0x513104

### Grp1 0x7F (FUN_0048EDF0) — LandscapeMapWrite
- Pops: `v1`, `v2`, `v3` (landscape handle), `v4` (value/data)
- Pushes: `1` success, `0` on code `0xE`
- Reads: none
- Does: `FUN_0046c990(v4, v3, v2, v1)` → `FUN_00447670(v4, v3, v2, v1)`: find landscape `v3` (missing → `0xFF`); `FUN_004279E0(obj, v4, v2, v1)` writes cell/data. Codes: `0xE`→`0xE`, `0`→0, `0x8000000B/C/D`→`0xB/0xC/0xD`, `0x8000000F`→`0xF`, else `0xFE`.
  - Errors: `0xB/0xC` → 0x513090 / 0x513064 formatted; `0xD` → raw 0x5130C0; `0xF` → throw 0x51083C ("指定された出力先ビットマップ [ %d ] は存在しません"); `0xFF` → 0x513104.
- Returns (pushed): 1 (ret 0) / 0 (ret 0xE)
- Strings: 0x513090, 0x513064, 0x5130C0, 0x51083C, 0x513104

### Grp1 0x97 (FUN_0048F690) — SetTextStyle (window text layout)
- Pops: `v1`, `v2`, `v3`, `v4`, `v5` (v5 = font-registry KEY, see below)
- Pushes: none
- Reads: none
- Does: `FUN_0046d340(v5, v4, v3, v2, v1, -1, -1)`: `name = FUN_004733e0(v5)` — v5 is a KEY into the font name registry (DAT_0053D0DC list; keys minted by Ext0 0xC0/0xC1 via FUN_004732a0, counter DAT_0053D0D4; unknown key → NULL, no fallback), then `FUN_00439750(name, v4, v3, v2, v1, -1, -1)` stores the **window text-layout config**, identical storage to Grp2 0x97 (FUN_00491250): if name NULL → `memset(DAT_0052EEE8, 0, 0x100)` (clear default font name), else copy name (len ≤ 255); sets `DAT_0052F0B4 = v4` (line-height override), `DAT_0052F024 = v3` (min size), `DAT_0052F034 = v2` (x offset), `DAT_0052F038 = v1` (y offset), `DAT_00525BD4 = DAT_00525BD8 = -1` (this variant always resets the color overrides). Read back by the layout engine FUN_0043ab20 and the glyph stager FUN_0043d770. NOT a trace-subsystem config — the earlier "TraceConfigSet" reading was wrong (the 0x03 stream note stands on its own RE). Port: `Opcode_Grp1_SetTextStyle` → shared `Grp2_SetWinTextLayout`, name via `Ext0_FontNameById`.
- Returns: 0 (always)

### Grp1 0x9B (FUN_0048F840) — MeasureTextWidth (string width)
- Pops (first to last): `mode` (p7), `charset` (p6), `widthPct` (p5), `height` (p4), `faceKey` (p3 = font-registry KEY, same resolution as Grp1 0x97 v5), `s6` (text string), `s7` (out address)
- Pushes: error code (0 = success, else 0x80000001-4 from the font resolver)
- Reads: the face name and the measured text
- Does: `FUN_004041c0(s7, s6, p3..p7)`: `FUN_00403A20(&fontId, p3, p4, p5, p6)` resolves the font (`FUN_004733E0` p3 KEY→name + `FUN_00409CE0` GDI cache keyed name/height/width%/charset; non-NULL return = error, pushed verbatim). On success: `FUN_0049FB60(NULL, s6)` SJIS→WCHAR, `FUN_00409D00(DAT_0053E96C, metrics, fontId)` font metrics, `FUN_0043A420(out[3], wstr, metrics, p7)`: the **p7 == 0 path** sums per-char `advance + spacing` (spacing = `FUN_0043D660(0, font)`, 0 unconfigured), minus one trailing spacing; advance = glyph present ? GDI ABC advance (`FUN_00438150`) : (`FUN_004A01C0(cp)` fullwidth ? lineHeight : lineHeight/2) where lineHeight = `FUN_0043D6F0(font)`. The bearing accumulators stay 0 on this path, so `*s7 = out[2] == out[0]` (total width). NOT an object factory — the "ObjCreateNamed" reading was wrong. Vendor sample: 10 fullwidth glyphs @ lineHeight 28 → 0x118 = 280 px; port free run matches exactly (280 px, 4/4 calls). OPEN divergence: the vendor trace's adjacent TextGlyphMetrics carries `font=22 "ＭＳ Ｐゴシック"` while the port free run registers the same call site with `font=20 "ＭＳ ゴシック"` — both the registry id and the face string diverge upstream of 0x9B (mechanism unpinned: registry counter origin and/or an earlier alias default). Numerically harmless for this data (both gothic faces, fullwidth advance == lineHeight).
- Returns (pushed): 0 = ok (width written to `*s7`); nonzero = error

### Grp1 0x9E (FUN_0048FC60) — ParseTaggedLines
- Pops: `s1` (string: text), `s2` (string: out array base, 0x80-byte slots)
- Pushes: number of extracted lines
- Reads: none
- Does: `FUN_0046d3b0(s2, s1)` → thunk to `FUN_0043E900(s2, s1)`: scans `s1` for `<l>`/`<L>` tags (delimiters at 0x50D32C/0x50D358), copies each tag-enclosed chunk (up to 0x5F chars) into consecutive 0x80-byte slots at `s2`, stops at `</l>`/`</L>` (0x50D350/0x50D360); returns the line count.
- Returns (pushed): count of `<l>` lines extracted
- Strings: "<l>", "<L>", "</l>", "</L>" (tag literals)

### Grp1 0x9F (FUN_0048FC90) — StripTags
- Pops: `s1` (string: input text), `s2` (string: out buffer address)
- Pushes: none
- Reads: none
- Does: `FUN_0046d400(s2, s1)` → thunk to `FUN_0043EAC0(s2, s1)`: copies `s1` to `s2` while stripping XML-ish tags: on `<`, if the following char is not `[A-Za-z/]` the `<` is copied literally; otherwise skips to the matching `>` (delimiter 0x50D37C) dropping the tag; remainder appended via `FUN_004A04A0`.
- Returns: 0
- Strings: "<", ">" (tag delimiters)

### Grp1 0xBB (FUN_0048FD30) — GridCellSetValue
- Pops: `v1` (value), `v2` (row index), `v3` (column index), `v4` (grid object id)
- Pushes: status code
- Reads: none
- Does: `FUN_00477BC0(v4, v3, v2, v1)`: `FUN_00477490(v4)` finds a type-0x80 object (fail → 1); `FUN_0044FF80(obj)` must be 1 (state check, else → 4); `FUN_00453070(obj, v3, v2, v1)`: bounds-check `v3 < obj->[0xA4]` (cols, else `0x80000001`→2) and `v2 < colTable[v3]` (rows, else `0x80000002`→3); writes the cell record and propagates `v1` to the object mapped at that cell (`FUN_0041FD70(mapped, v1)`), triggers redraw (`FUN_00430EE0`/`FUN_00431080`/`FUN_0044F3A0`), returns 0.
- Returns (pushed): 0 ok; 1 unknown id; 2 col out of range; 3 row out of range; 4 wrong object state
- Strings: none

### Grp1 0xDB (FUN_0048FDF0) — GetGlobal53C960
- Pops: none
- Pushes: `FUN_0046DEB0()` → `DAT_0053C960` (0 if the sub-getter yields null)
- Reads: none
- Does: pure global getter (counter/last-value slot in the same globals region as 0x00's setter `DAT_0053C92C`).
- Returns (pushed): current value of `DAT_0053C960`
- Strings: none

### Grp1 0xF0 (FUN_0048FE10) — LayerLoadImage
- Pops: `v1`, `v2` (scalars), `s3` (string: image file name), `v4` (layer index)
- Pushes: mapped status (see below)
- Reads: none
- Does: `FUN_0049A3A0(v4, NULL, s3, v2, v1)`: search `s3` in the game dirs (`lpPathName_0053E098`, `DAT_0053D3F0`) via `FUN_00470F50`; if not found and param_2==NULL → return current layer id; else build a fallback via `FUN_00472330`; finally `FUN_004091A0(v4, path, 0, 0, v2, v1)` loads the image into layer slot `v4` of the layer table (mgr+8, 0x48-byte entries).
- Returns (pushed): `0`→0, `1`→1, `0x80000001`→1, `0x80000002`→2, `0x80000003`→3, `0x80000004`→4, any other raw value verbatim
- Strings: none in handler (file name comes from the stack)

### Grp1 0xF1 (FUN_0048FED0) — LayerQueryRelease
- Pops: `v1` (layer index), `s2` (string: out info buffer address)
- Pushes: `0`, `1`, `4`, or raw code
- Reads: none
- Does: `FUN_0049A470(s2, v1)` → `FUN_004091F0(s2, v1)`: index bounds/validity (`0x80000004` if slot id == -1); if layer in use: `FUN_00454F30(obj, s2)` writes layer info to `s2`; if it reports "finished" (`!= 0`) the layer is released via `FUN_00409260` (destroy object, free slot) and returns `0x80000001`.
- Returns (pushed): `0`→0, `0x80000001`→1 (layer released/empty), `0x80000004`→4 (bad index), else raw
- Strings: none

### Grp1 0xF2 (FUN_0048FF40) — LayerFree
- Pops: `v1` (layer index)
- Pushes: `0`, `1`, or `4`
- Reads: none
- Does: `FUN_0049A480(v1)` → `FUN_00409260(DAT_0053E96C, v1)`: frees layer `v1` (`FUN_00455310`/`FUN_00455290`/`FUN_00455010` teardown, `FUN_00409820` id release, slot id = -1).
- Returns (pushed): `0`→0 (freed), `0x80000001`→1 (slot already empty), `0x80000004`→4 (bad index), else raw
- Strings: none

### Grp1 0xF3 (FUN_0048FFA0) — LayerSetFlag
- Pops: `v1` (flag/value), `v2` (layer index)
- Pushes: `0`, `1`, or `4`
- Reads: none
- Does: `FUN_0049A490(v2, v1)` → `FUN_00409300(v2, v1)`: layer table lookup (slot id == -1 → `0x80000004`; slot unused → `0x80000001`); `FUN_00455030(obj, v1)` applies flag/value to the layer's object; returns `0x80000001` if it returned nonzero else 0.
- Returns (pushed): `0`→0, `0x80000001`→1, `0x80000004`→4, else raw
- Strings: none

### Grp1 0xF7 (FUN_00490010) — LayerQueryInfo
- Pops: `v1` (layer index), `s2` (string: out buffer address)
- Pushes: bool result
- Reads: none
- Does: `FUN_0049A4D0(s2, v1)` → `FUN_00408CE0(s2, v1)`: layer slot in use → get object (`FUN_00409890`); `FUN_00455420(obj)` check; `FUN_00455310(obj, s2)` writes layer info/handle to `s2` (returns true, false if query fails); empty-slot fallback writes `slot[+0x24]` to `*s2`; out-of-range → false.
- Returns (pushed): 1 = info written, 0 = not available
- Strings: none

### Grp1 0x88-0x96 — window text family (Phase 2 RE anchors, 2026-10-03)

Grp1 0x88 (0x0048EFE0, 7 pops) → `FUN_0046CC50` (SJIS-converts the face
name via FUN_004733E0, maps core codes 5→1, 6→2, 7→3, 0xFF→−1) →
`FUN_00447B90(window, face, p3, p4, p5, p6, p7)`:
resolve window `FUN_004478B0(id)` (0xFF = bad handle), `FUN_004313C0(win,
p6)` + `FUN_004313E0(win, p7)` (two single-value setters), then
`FUN_00431250(win, face, p2=size, p3, p4)` = **SetFont**:
`FUN_00409CE0(fontRegistry DAT_0052CD24, &win+0x378, face, size, p3, p4)`
builds the font layout (returns 0 = ok; 0x80000002/3/4 = error classes);
on success stores size at `win+0x380`, derived line height
`(size*p3)/100` at `win+0x384`, then re-layout via `FUN_004313F0(win)` /
`FUN_00431160(win, &rect)` with height clamp through `FUN_00430760`.

Status: handlers 0x88/0x89/0x8D/0x8E/0x90/0x92/0x94/0x96 are port stubs
("text renderer not ported").

**Full architecture map (2026-10-03, decompile-verified)** — the window is a
3-layer compositor; the config-screen label/caption residuals come from the
manager→window-child composite, not from a VM text op:

- **Window object fields**: surface +0x14C; rect +0x154..+0x168; base flag
  +0x16C; base bitmap descriptor +0x174 (7 dwords, set by Grp0 0x86
  `FUN_00430120`: src −1 = clear-only via FUN_0040b1c0, else resolve
  FUN_00408c90 + copy FUN_0040b0f0; both paths set the flag via
  `FUN_00430230` then re-render `FUN_004318d0`); text-layer flag +0x18C;
  text-layer descriptor +0x194 (6 dwords); alpha table +0x1AC; 8 child slots
  at +0x1E0 (0x2C stride: bitmap descriptor + x@+0x18, y@+0x1C, blend@+0x20);
  child-object table +0x338 count / +0x33C pointers; effect object +0x368;
  font layout +0x378, size +0x380, line height +0x384, flag +0x38C;
  dual-pass flag +0x3E8 (Grp0 SetWindowBorderStyle `FUN_00430210` writes
  exactly this); layer types at +0x3EC/+0x3F0/+0x3F4 (0 = base, 1 = text,
  2 = effect).
- **Composite** `FUN_00431900` (called from FUN_004318d0 = attach/0x86 tail,
  FUN_00431b90, FUN_00430700-region, FUN_00431080): intersects rects, then
  per layer: base blit (blend 0x80); text layer (blend 1, alpha table; when
  +0x3E8 set: dual-pass — temp surface, 8 children blitted blend 0x40 flag 1,
  composite, then children again blend child[8]); effect via +0x368
  (FUN_00435990/FUN_004360d0). AssignBitmapToWindow core `FUN_00431830` =
  plain surface copy (FUN_0040bd20) — no composite.
- **Text painter** `FUN_00430580` (only caller `FUN_004480a0`, only caller
  the VM thunk `FUN_0046d100`; its callers = Grp1 handlers at 0x0048F45C /
  0x0048F5D0 (≈0x90/0x92) and a Sys0 handler at 0x0049119D): font resolve
  DAT_0052CEAC → styleSpec `FUN_00439ee0` (the same named-string table the
  port resolves NULL — open port defect) → layout `FUN_0043ab20` → paint
  `FUN_0043e6a0` + `FUN_0043e3d0` (glyph staging, the caption-strip snooper
  hook) into +0x194 → composite per line. Grp1 0x9B is NOT an object
  factory: `FUN_0048F840` → `FUN_004041C0` → `FUN_0043A420` = **string
  width measure** (per-glyph FUN_004381d0; the config sample-text threads
  push 0x118 = 280 px for 10 glyphs @ 28).
- **Window-child positioner** `FUN_00431080` (rect, index): picks child
  object from +0x33C table, positions via child vt+0x24, composites
  FUN_00431900. Its callers = the nav-manager vtable ops cluster
  0x00452A41…0x00454307 (item place/sub-config/enable/disable etc.) —
  **manager items render INTO the window surface**, not onto the draw list.
- **Sub-object registry** (0xB8/0xBA): `FUN_004774B0(window, type)` — type 0
  allocates the 0xA4-byte message manager (FUN_0044f460), type 1 the 0xD8
  nav manager (FUN_004523a0); `FUN_00477300` head-inserts {tag, obj, next}
  into DAT_0053ed00 with counter DAT_0053ecf8 — **every 0xB8 call mints a
  fresh id** (vendor adopts: win1→1, win2→2, repeats 3/4, 5/6, 7/8, config
  win0 → 9 then 0xA). `FUN_00477A50` (0xBA) resolves by that id, copies the
  descriptor (FUN_00477890), rebuilds via `FUN_004524d0`. The port's 0xB8
  previously returned a sticky per-window id (3 for win0) so the config
  0xBA keys 9/0xA resolved nothing and the item build never ran — fixed
  2026-10-03: 0xB8 now stamps a fresh counter id per call (last wins on the
  window), so the existing 0xBA/0xBC scan resolves the current manager and
  the FUN_004524d0-style build + item blits execute for the config screen.

  Outcome (2026-10-04, builds 1614-1625): with the ids fixed, the config
  0xBA(key 0xA) header still parsed zero groups — `dw[0] = 0x60` = 96
  groups vs the port's `groupCount < 32` guard. Vendor header contract
  (FUN_00498c70): groupCount 1..0x100, group itemCount ≤ 0xFF; caps
  fixed to match. The 96-group build then blits 37 items (label row y≈27,
  caption y=653, slider sub-panel 0x13C0/0x13C5 at x1114) and snap_003
  drops 6.20 % → 0.23 % over tol 8. Full numbers:
  Input_Event_Model.md §16 "Manager item composite".

---

## Cross-handler patterns

1. **Landscape family (0x70-0x7F, amachoco-specific)**: all dispatch through `FUN_00446F40(handle)` which requires handle tag `0xA1000000|n` with `n < 4` (4 landscape slots, depth counter at `mgr+0x8EC`). All error paths funnel into a shared code→string mapper: `0xB`=line no, `0xC`=column no, `0xD`=map-not-set, `0xE`=scan-empty, `0xF/0x10`=layer, `0x11`=guide, `0x12/0x13`=silhouette type/level, `0xFF`=invalid landscape handle (0x513104).
2. **Effector family (0x69)**: handle tag `0x91000000|n`, n<8; invalid → 0x512E5C ("エフェクターハンドル").
3. **Sprite/group handles (0x55, 0xF0-0xF7)**: `0x80000000|n` sprite table (512 slots) is used both by the group reparent op (0x55) and by the **layer-index** ops 0xF0-0xF7 (these use a separate 0x48-byte-stride layer table at mgr+8 indexed by plain int, not by handle).
4. **Generic object ops (0x31, 0x36, 0x37, 0x38)** share the "find node via `FUN_0044A330(DAT_0053E968, id)` → lock (vtbl+8) → mutate → re-sort if state (vtbl+0x1C) changed → unlock, re-register" skeleton; invalid handle uniformly throws 0x510E44. 0x31 additionally recurses into children (`FUN_0041FDD0`, field +0xC, child list +0x13C) and 0x38 is the by-id property reader `FUN_00420bb0` (vtbl+0x60) writing into a VM out-buffer cell (see §0x38).
5. **Bitmap ops (0x16-0x1D)** share lookup via `FUN_00408C90(DAT_0053E96C, …)`; error code 1 = destination bitmap missing, 2 = source bitmap missing — but the STRING differs by handler: 0x16/0x17 throw 0x51083C "…は存在しません" (disasm 0x0048c171/0x0048c246) while 0x1A/0x1B/0x1D throw 0x510D2C "…は無効です" (disasm 0x0048c5a5); code 2 → 0x512AF8 "参照元…は無効です". They switch on object type byte at `[+0x10]` (1 = blendable, 2 = exchangable, 4 = vector/wave mesh). 0x1F (`FUN_0048c930`, decompile 2026-09-26) throws 0x510D2C on core result 1 and 0x510CFC on result 2 — no push on either path.
6. **Operand validation helpers**: `FUN_004a3ab0` (priority < 0x10000), `FUN_004a3cc0` (level/opacity 0..256), `FUN_004a3b40` (effect-mode enum {0-9,0x20-0x27,0x40,0x41,0x80,0xC0,0xC1,0xF0,0xFF}) — Grp1 handlers validate *popped scalars* before use, throwing with a formatted message that includes the value.
7. **Trace stream (0x03) + text layout (0x97, corrected 2026-10-04)**: 0x03 appends `(name1, name2, buffer, size)` records timestamped with `timeGetTime` into the stream at `DAT_0052F0D0`. Grp1 0x97 was previously mislabeled the stream config; the 2026-10-04 decompile chain (`FUN_0048F690 → FUN_0046d340 → FUN_004733E0 → FUN_00439750`) shows it is the window text-layout setter (same globals as Grp2 0x97). The 0x97→0x03 pairing is RETRACTED.
8. **Text utilities (0x9E/0x9F)**: `<l>…</l>` line splitter (returns count + fills 0x80-byte slot array) and tag stripper (in place into caller buffer) — string-side helpers for building landscape/floor definitions from script text blobs.

---

## Grp1 closure 2026-10-11 — the 50 remaining slots

All 101 populated slots of subtable `0x004FC368` now carry stated contracts. This section
covers the 50 that had no contract before (47 `Grp1.md` headers + `0x3E`, `0xB8`, `0xBA`,
`0xBF` were already contracted elsewhere). Handler + impl VAs are dump-sourced and
machine-diffed (0 mismatches). "inputs" = pops + resolves; handlers return 0 (continue)
unless stated. `0x11CA0` = the invalid-handle throw string used by most error paths
(FUN_0046EFD0).

### Bitmap/vector family (0x06, 0x09, 0x10-0x1F)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0x06 | `FUN_0048B950` | `FUN_0046BEF0` → `FUN_00449F30` | 2 inputs: SetGlobalOffset pass-through |
| 0x09 | `FUN_0048B980` | `FUN_00465160` | 1 pop: value < 2 → `DAT_0052F2CC = value`, push 1; else push 0 |
| 0x10 | `FUN_0048BBE0` | `FUN_00404610`→`FUN_00404520` | 5 inputs (handle + 2 shorts + 2); manager lookup `FUN_00408C90`; errors `0x80000001`→`0x51083C`, `0x80000003`→`0x5128C8`, `0x80000005`→`0x51289C` |
| 0x11 | `FUN_0048BCD0` | `FUN_00404730`→`FUN_00404660` | 2 inputs; errors `1`/`3` |
| 0x12 | `FUN_0048BD50` | `FUN_00404B20` | 6 inputs, handler uses inputs 3, 4, 6 (1, 2, 5 popped and ignored); error `0x8000000A`→`0x512A48` |
| 0x13 | `FUN_0048BE30` | `FUN_00404E00` → `FUN_00404B70` | 5 inputs, all forwarded; errors `1`/`3` |
| 0x14 | `FUN_0048BEF0` | `FUN_004050F0` → `FUN_00404E50` | 5 inputs; errors `1`/`3`, `0x80000008`→`0x512A0C` |
| 0x15 | `FUN_0048BFE0` | `FUN_00405300` → `FUN_00405140` | 5 inputs; errors `1`/`3`, `0x80000008`→`0x5129D0` |
| 0x18 | `FUN_0048C280` | `FUN_004033E0`→`FUN_00419BF0` | 11 inputs (2 handles + 9); `FUN_004A3CC0` on input 2; errors: dst-miss→`0x512998`, src-miss→`0x510870`, core `0x13`→`0x511724` |
| 0x19 | `FUN_0048C3E0` | `FUN_00403480`→`FUN_0041B280` | 11 inputs, same error map as 0x18 (XformCopy variant) |
| 0x1C | `FUN_0048C6C0` | `FUN_00403060` | 5 inputs (dst, src, sx 16.16, sy 16.16, filter); src type must be 1/2; scaled dims `sx*w>>16`; alloc `FUN_00408B30` + resample `FUN_00403120`; errors 1..4→`0x512A74`/`0x512AF8`/`0x512BB0`/`0x512B80` |
| 0x1E | `FUN_0048C880` | `FUN_00403640` | 4 inputs (2 handles + 2); gray conversion `FUN_00417EC0` on type 2/3; errors 1/2/3→`0x512B28`/`0x512AF8`/`0x512CA8` |
| 0x1F | `FUN_0048C930` | `FUN_004038C0` | 2 inputs (new handle, src): alloc + copy, then `src+0x28/+0x2C → new+0x28/+0x2C`; errors: alloc→`0x510D2C`, src-miss→`0x510CFC` |

### Object/bg-layer/effector families (0x33, 0x3D, 0x3F-0x4A, 0x64-0x68)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0x33 | `FUN_0048C9F0` | `FUN_0046BFF0` → `FUN_0044A5B0` | 4 inputs: fixed-position store; non-zero result → ok, else throw `0x510E44` |
| 0x3D | `FUN_0048CBA0` | `FUN_0046C170` → `FUN_0044AC60` | 1 pop + 1 resolve; result `0xFF` → throw `0x510E44`. **No port registration** (vendor-only) |
| 0x3F | `FUN_0048CD80` | `FUN_0046C1A0` → `FUN_0044AD30` | 2 inputs: detach; `6`→`0x512BF0`, `9`→`0x512D20`, `0xFF`→`0x512C24` |
| 0x40 | `FUN_0048CDE0` | `FUN_0046C2E0` → `FUN_00444F10` | 9 inputs; `FUN_004A3A50` on input 4; `3`→`0x5110C0`, `4`→`0x511724` |
| 0x41 | `FUN_0048CF10` | `FUN_0046C310` → `FUN_00444FB0` | 1 pop: bg-layer select; `1`→`0x512CEC`, `2`→`0x512EC4` |
| 0x42 | `FUN_0048CF90` | `FUN_0046C320` → `FUN_00445000` | 2 inputs: show flag; `1`/`2` |
| 0x43 | `FUN_0048D010` | `FUN_0046C330` → `FUN_00445070` | 3 inputs: position; `1`/`2` |
| 0x44 | `FUN_0048D0B0` | `FUN_0046C340` → `FUN_004450F0` | 2 inputs; `FUN_004A3B40` on input 1; `1`/`2` |
| 0x45 | `FUN_0048D140` | `FUN_0046C350` → `FUN_00445170` | 2 inputs; `FUN_004A3CC0` on input 1; `1`/`2` |
| 0x46 | `FUN_0048D1D0` | `FUN_0046C360` → `FUN_004451F0` | 4 inputs; `FUN_004A3A50` on input 3; `1`/`2`/`3`→`0x5110C0` |
| 0x47 | `FUN_0048D290` | `FUN_0046C380` → `FUN_00445290` | 5 inputs: transform; `1`/`2`, `4`→`0x511724` |
| 0x48 | `FUN_0048D380` | `FUN_0046C3A0` → `FUN_00445330` | 3 inputs: curves; `1`/`2` |
| 0x49 | `FUN_0048D420` | `FUN_0046C3B0` → `FUN_00445380` | 3 inputs: centre delta; `1`/`2` |
| 0x4A | `FUN_0048D4C0` | `FUN_0046C3C0` → `FUN_004453D0` | 4 inputs: xform delta; `1`/`2` |
| 0x64 | `FUN_0048D600` | `FUN_0046C700` → `FUN_00446980` | 2 inputs: effector show; zero result → throw `0x512E5C` |
| 0x65 | `FUN_0048D640` | `FUN_004A3AB0`+`FUN_0046C660` → `FUN_00446640` | 6 inputs; `FUN_004A3AB0` on input 1, `FUN_004A3CC0` on input 3; `1`→`0x510A38`, `2`→`0x510960`, `3`→`0x512DD0`, `4`→`0x512FD8`, `0xFF`→`0x512E5C` |
| 0x66 | `FUN_0048D860` | `FUN_004A3AB0`+`FUN_0046C680` → `FUN_00446710` | 4 inputs; both validators; `5`→`0x512FA4`, `0xFF`→`0x512E5C` |
| 0x67 | `FUN_0048D920` | `FUN_004A3AB0`+`FUN_0046C6A0` → `FUN_004467A0` | 6 inputs; both validators; `1`→`0x511870`, `3`→`0x512F30`, `6`→`0x5117B8`, `7`→`0x5112E8`, `8`→`0x511508`, `0xFF`→`0x512E5C` |
| 0x68 | `FUN_0048DB60` | `FUN_004A3AB0`+`FUN_0046C6C0` → `FUN_00446880` | 9 inputs; both validators; `9`→`0x511724`, `0xFF`→`0x512E5C` |

### Window cursor + text families (0x89-0x8E, 0x90-0x9D, 0x99, 0x9A)

| Op | Handler | impl | Contract |
|---|---|---|---|
| 0x89 | `FUN_0048F0F0` | `FUN_0046CCC0`→`FUN_00447C20` | 2 inputs: spacing; core `0`→ok, `8`→result 1→throw `0x5133E8`, `0xFF`→throw `0x511CA0` |
| 0x8A | `FUN_0048F170` | `FUN_0046CC10`→`FUN_00447B10` | 2 inputs: draw style; `0x12`→throw `0x5133B0`, `0xFF`→`0x511CA0` |
| 0x8B | `FUN_0048F1F0` | `FUN_0046CC30`→`FUN_00447B50` | 2 inputs: swing style; `0x13`→throw `0x513538`, `0xFF`→`0x511CA0` |
| 0x8C | `FUN_0048F270` | `FUN_0046D160` → `FUN_00448170` | 3 inputs: set cursor; any error → throw `0x511CA0` |
| 0x8D | `FUN_0048F2C0` | `FUN_0046D170`→`FUN_004481A0` | 1 pop: get cursor; error → `0x511CA0`; else **pushes 3** (status, x, y) |
| 0x8E | `FUN_0048F320` | `FUN_0046D180`→`FUN_004481D0` | 1 pop: cursor status; `0xFFFFFFFF`→`0x511CA0`; else pushes 1 |
| 0x90 | `FUN_0048F360` | `FUN_0049BE40`→`FUN_0049BE70` | 9 pops + 1 resolve into `FUN_0049BE70` (async text draw, style arg 0); `0x80000001`→`0x511F38`, `-1`→`0x511CA0`, else **returns 2 (wait)** |
| 0x91 | `FUN_0048F410` | `FUN_0046D100`→`FUN_004480A0` | 4 pops + 1 resolve; style = defaults `FUN_00438720` (`DAT_00525BA8..B8`); `1`→`0x511F38`, `0xFFFFFFFF`→`0x511CA0` |
| 0x92 | `FUN_0048F4A0` | `FUN_0049BE40` | 10 pops + 1 resolve: TextOut with the style argument forwarded (not 0); errors as 0x90, **returns 2** |
| 0x93 | `FUN_0048F560` | `FUN_0046D100` | 5 pops + 1 resolve; style argument 0 → defaults, else zero-style `FUN_0043A320(out,0,0,0,0,0)`; errors as 0x91 |
| 0x94 | `FUN_0048F610` | `FUN_0046D2F0` | 2 resolves, no pushes: bottom NULL → clear `FUN_00439C30`; top non-NULL → set `FUN_004397F0`; else fill list `FUN_00439B20` = `FUN_00439EE0(0x52EFF0, out)` |
| 0x95 | `FUN_0048F640` | `FUN_00439DE0` | 2 resolves → push entry count (parses ruby pairs into the `0x52EFF0` dictionary via `FUN_00439D10`/`FUN_00439C90`) |
| 0x96 | `FUN_0048F670` | → `FUN_00439B10` | 1 resolve → push `FUN_00439EE0(0x52EFF0, out)` result (dictionary list build) |
| 0x98 | `FUN_0048F6E0` | `FUN_0046D370` → `FUN_004395E0` | 6 pops: rich params (charDelay, fadeSteps, pitch, rubySizePct, rubyMargin, hangBrackets); `0x80000002`→`0x5134C8`, `0x80000001`→throw (string register-passed) |
| 0x99 | `FUN_0048F7A0` | `FUN_00408860` | 1 pop: `DAT_00525B78 = value == 0 ? 0 : (value + 0xFFFF) / value`; always pushes 1 |
| 0x9A | `FUN_0048F7C0` | `FUN_00439640` | 2 inputs (id, value): id 0→`DAT_00525BD0`, 1→`DAT_00525BDC` (negative → `0x80000008`→`0x5135E0`), `0x80000000`→`DAT_0052E6E4`, `0x80000002`→`DAT_0052F018`, `0x80000003`→`DAT_0052F0C0`, `0x80000004`→`DAT_0052F028`; bad id → `0x80000007`→`0x513494` |
| 0x9C | `FUN_0048F8B0` | `FUN_00404120`→`FUN_00403A20`+`FUN_0043A090` | 12 pops + 2 resolves; `FUN_004A3A50` + `FUN_004A39D0`; defaults style; errors `0x80000001..4`→`0x50FAA8`/`0x5103E0`/`0x5103B4`/`0x50FB24`; success pushes the written count |
| 0x9D | `FUN_0048FA80` | `FUN_00404120` | 13 pops + 2 resolves; same validators; style argument 0 → defaults else zero-style; errors as 0x9C, success pushes the written count |

Port cross-check (`src/vm/ops_gfx1.c`, 81 registered ops incl. 8C-8E aliased to Gfx2
handlers): 49 of these 50 are registered; vendor input counts match the port trailing
comments throughout (`0x98` = the 6-input GEN_1_64+ variant, not the 5-input 1.58 one).
Only `0x3D` is unregistered (vendor-only). No operand-order deltas found.

## Grp1 port 2026-10-11 — 9 registered, corrections to the census

Nine of the backlog ops are now registered in `src/vm/ops_gfx1.c` as
`{GEN_1_669, GEN_1_669}` rows (amachoco-only attestation): `0x03 0x0A 0x0B 0x0C
0x17 0x31 0x3D 0x69 0xDB`. This supersedes the "only 0x3D is unregistered" note
above. Host smoke: 37 checks, "GRP1 SMOKE ALL PASS".

Correction 2026-10-13: that registration happened on the since-deleted
`openbgi/` module tree; THIS tree's `ops_gfx1.c` still lacks all nine.

- **0x0A key correction**: the second magic key is `0x80111600`
  (the decompiler's `-0x7feeea00`; the earlier census/notes reading
  `0x80011A00` or `0x80011600` was a transcription slip — verified against the
  `FUN_004088d0` decompile). Keys: `0x01220000` → `DAT_0052cd04`, `0x80111600` →
  `DAT_0052cce0`; anything else returns `0x19` and the op pushes 0.
- **0x17 kernel correction**: the census "Does" formula
  (`off = (d·π/2)/(dist² + strength)`) is wrong. Pinned from the
  `FUN_004055b0` DISASSEMBLY (the decompile drops the sqrt): denom =
  `sqrt((cx−ax)² + (cy−ay)²) + strength + (strength < 0 ? 4294967296.0 : 0.0)`
  (constant table `0x00515310` = {0.0, 2³²}, multiplier `0x00514CD8` = π/2);
  per pixel (x = cx − col, y = cy − row): u = `sin(sqrt(dx² + y²)·π/2/denom)`
  ·(x − cx) + ay − col, word = `(int16)(trunc(u) << 4)`; v = `(int16)((ax−cy) << 4)`
  constant (v5 − v2; the r term cancels). Errors `0x80000001`/`0x80000003` as
  the census says.
- **0x3D pop order**: the vendor pops the scalar handle FIRST
  (`FUN_0044C2E0`), then resolves the out pointer (`FUN_00498DC0`). The port
  handler pops `h` then `&out`, and the read is the raw position + offset
  fields (base `DispObj_GetDrawPos`), no sprite vtable override. Smoke-verified
  (position alone, +`0x37` offset, unknown-handle throw).
- **0x31**: writes CDspObj `+0xC` recursively over the child chain
  (`FUN_0041FDD0` via `FUN_0044A4A0`, gate `+0x10`). No reader exists in the
  binary (ctor `FUN_0041F2C0` + this opcode are the only writers); the port
  stores it in `DispObj_t.pad84[1]`. Unknown handle throws.
- **0x69**: sets a live effector's level then priority with repaint + re-sort
  (`FUN_0048DC90` → `FUN_0046C6F0` → `FUN_00446920` → `FUN_00425720` setParam
  `0x6B`); validators `FUN_004A3AB0` (prio < 0x10000) and `FUN_004A3CC0`
  (level 0..256); unknown handle throws `0x512E5C`.
- **0x03**: the port logs through `Dbg_Log` and pushes 0 (trace/replay stream
  `DAT_0052F0D0` not ported; the same treatment as Grp0 `0x7C`).
- **0x0B/0x0C**: stored-only statics (`DAT_00526604` present-chain tracer gate;
  `DAT_0052CD40` CFontDx rasterizer selector, ≥ 2 rejected, push 1/0).
- **0xDB**: pushes the drag-record id (`*DAT_0053C960`, 0 when null); the
  port's input model has no generic-object drag registrar, so it always pushes 0.
- **Deferred (15)**: `0xBB` (vendor type-`0x80` icon-grid registry; the port's
  icon select is wait-object based) and the landscape cluster `0x70 0x71
  0x73-0x76 0x78-0x7F` (no port landscape subsystem; handles
  `0xA1000000|slot`, see the cross-handler notes above).

## Grp1 of the Aokana line (aokana_1685.exe, x64) — 04, 05, BC, BD, F8 .. FB

The x64 family-91 additions the 32-bit census has no slot for. Handler
VAs are the subtable-91 slots (`0x140161dd0`); the master dispatcher is
`0x1400e2ca0`, its null arm the fatal `未定義のグラフィック命令 $91%02X を検出しました`
(`FUN_1400013c0`, `DAT_140180b98`). Pops use `FUN_140087fc0` (raw word)
and `FUN_1400ef5e0` (pop + resolve); a resolve of 0 is NULL.
`FUN_140088d80` is RetObj: the old proc at thread+0xa0 is destroyed, the
new one stored, thread+0xd8 |= 1 (`FUN_140088340`) and the handler
returns 2 — the scheduler (`FUN_1400ec9a0`) parks the thread on that
bit until the proc's poll is done, and the result at proc+0x38 goes to
the script.

| Op | Handler | Stack (script order) | Contract |
|---|---|---|---|
| 04 | `0x1400e2b30` | slot, data, size, arc, name, mode → code | DCProcRegisterBmp: `size` bytes at `data` decoded by the worker (`FUN_1400fe290` / `FUN_1400fd7d0`; thread-create failure → fatal デコーディング用スレッドの作成に失敗しました) — DSC cover first (magic `FUN_1400f4a50`, decode `FUN_1400f4440`, outSize at src+0x14), else the extractor `FUN_1400bccd0` (CompressedBG `FUN_1400b81a0`/`FUN_1400b81d0`, a pass-through format, a raw-image header) — then registered as `FUN_140036dc0` registers (format `FUN_140037730` → 1 "not an image", 24 bpp widened `FUN_140037ba0`, `FUN_1400422f0` → 2). Poll `FUN_14009d4b0`: an empty decode → −1; slot −1 skips the registration; a code of 0 files the DECODED buffer under (arc, name) — mode ≠ 0 into the always-on SJIS registry (`FUN_14009af20`, skipped when present), mode = 0 into the "90 03"-gated UNICODE cache (`FUN_1400374a0` → `FUN_14007b2b0` / `FUN_14008b5d0`). Codes 0 ok / 1 not an image / 2 slot refused / −1 empty decode |
| 05 | `0x1400e2ac0` | bmp, x, y, prio → code | Offscreen capture: the slot's record via `FUN_1400424a0` (none → 2; mode ≠ 1 → 1), then `FUN_14006ec80`: a full-screen clip from the manager's dims translated by the camera (−x, −y), the destination cleared (`FUN_140041310`), every object of priority ≤ (prio << 16) \| 0xFFFF drawn (`FUN_1400561b0`, object vtable+0x30), all nodes dirty → 0 |
| BC | `0x1400de630` | h → id | Create a kind-2 DCIPIconEEx panel on window h: window lookup `FUN_140083310` (tag 0xB0000000, index h & 0xFFFFFF, pointer at mgr+0x4190+8*idx); a miss is the fatal 無効なウィンドウハンドル [ $%08X ] が指定されました (`DAT_140184358`). EEx ctor `FUN_140094a40` on base `FUN_14008e240` (+0xc = 0x80 panel tag, id from counter `DAT_1401d281c` at +0x08; the EEx adds the cell tree at +0x130, kind *(+0x38) = 2); the id is minted by `FUN_1400c2c00` (counter `DAT_1401e9110`, list `DAT_1401e9120`) and pushed. 91 B8 is the same function with kind 1 |
| BD | `0x1400de540` | id, cell, layer, count, points, v6 .. v11 → code | Configure and start the EEx: `FUN_1400c2da0` (id miss or +0xc ≠ 0x80 → 1), kind *(+0x38) ≠ 2 → 4; `FUN_1400946e0`: the cell index against the count at proc+0xe8 (0x48-stride cells at +0xf0, flags bit 0x10000) → 2, the (cell, layer) lookup (count +0x88, 0x20-stride at +0x90) → 3, count < 2 → 5; `FUN_1400f6240`: the shared palette pool dry → the status is read from [RSP+0x60] (a reachable quirk); v10 < 2 → 8. The points are 4 ints per entry, each <<0x10; the tree insert at proc+0x130 is keyed (cell << 16) \| layer; vtable+0x78 starts the panel. Codes 6 / 7 unreachable |
| F8 | `0x1400de1d0` | arc, name, volume → code | DCProcPlayMovieByMF (ctor `FUN_14009d020`, vtable `0x14017f5f8`, poll `FUN_14009cf00`): a null name → −3 at once (the previous movie, if any, untouched); else `FUN_1400f0af0` stops the current movie, stores the volume in the slot (`DAT_14027427c`) and opens the new one (`FUN_14010feb0`): 0x80000003 (open) → −3, 0x80000004 (start) → −4, other → −1; the wait ends when the MF movie's state (+0x84) is done → 0 |
| F9 | `0x1400de180` | → code | `FUN_1400f03a0`: no movie → −2; teardown `FUN_14010fbf0` (`FUN_14010f2a0`, its error → `FUN_1400134a4`); ≥ 0 → 0, else −1; the singleton (`DAT_140274290`) cleared |
| FA | `0x1400de150` | → over | `FUN_1400f0ad0`: no movie → 0; the movie finished (state *(+0x84) == 3 or the flag at +0xb8) → 1, else 0 |
| FB | `0x1400de0f0` | volume → code | `FUN_1400f0430`: no movie → −2; the volume stored raw for the next movie and clamped to 0 .. 0x80 onto the current one (`FUN_14010fa20`, scale `DAT_1401899a0` = 1/128, kept at movie+0x90) → 0, else −1 |

Port (`src/vm/ops_gfx1.c`): 04 decodes in place (one thread) and pushes
the poll's code at once; the cache add is the port's single loader
cache — both vendor stores take the decoded buffer, and the port's
`Loader_CacheAdd` is the "90 03" one, a no-op until that opcode made a
cache; its extractor covers the DSC and CompressedBG covers. 05 draws
through `Compositor_Snapshot`: the port's sort keys are prio << 20, not
the vendor's << 16, and it has no camera — x / y are taken and dropped
(a documented divergence). BC / BD keep an id registry without the
panel class: BC validates the window exactly as the vendor does
(`MSG_BAD_WINDOW_HANDLE`), its ids are 0x40000000 on (disjoint from the
SubObj serials); BD answers 2 for a known EEx (the port's cell array is
empty: every cell index is out of range), 4 for a 91 B8 sprite-panel id
and 1 otherwise — the vendor's 3 / 5 / 8 sit behind the cell lookup of
a live panel and are unreachable here. F8 .. FB play through the host
decoder; F9 / FB answer −2 without a movie. FA answers 1 while playing.
This differs from the vendor-state interpretation above: EX1's script
loops on a nonzero FA result, just as it does for 90 F2.

Mask spans (`kOpset`): 04 / F8 / F9 / FA / FB 0x7f800000 =
GEN_1_659 .. GEN_LAST, 05 0x70000000 = GEN_1_669 .., BC / BD
0x40000000 = GEN_1_685 .. (one generation).
