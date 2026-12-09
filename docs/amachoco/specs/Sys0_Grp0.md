# Vendor opcode specs — Sys0 (VM master 0x80) & Grp0 (VM master 0x90)

Binary: `amachoco.exe` (Win32 PE, BGI/Ethornell engine). All VAs are file VAs as loaded in Ghidra.

Conventions used below:
- **pop1** = first `Thread_PopStack` (FUN_0044C2E0) call = **rightmost script operand**.
- `resolve(v)` = FUN_00498DC0 — this helper **pops a value itself** (it contains a call to FUN_0044C2E0) and
  converts it to `char*` via FUN_00498C70 using the value's tag (0x00 global / 0x10 local / 0x11 code / 0x20+ aux).
  Handlers that show only `resolve` calls therefore consume one stack word per resolve.
- Return value = EAX handed back to the VM dispatcher: `0` = continue, `2` = thread suspended on a wait-task
  (task registered via FUN_0044C3F0 = replace thread+0x5C task, release old, `thread->flags |= 1`).
- Error/status constants seen in graphics ops: `0x80000003` = bad id / not found, `0x80000004` = index out of
  range, `0x80000005` = key/format mismatch, `0x80000006`, `0x80000007` = already open, `0x8000000A/0xB` =
  decode errors. Handlers map `0x8000000N` → pushed `N`.

---

## Sys0 — system control (システム制御命令)

### Sys0 0x03 (FUN_00492970) — GetFrameTimeLog
- Pops: pop1 = int `count` (scalar); pop2 = address of destination buffer (resolved as pointer)
- Pushes: 1 (ok) / 0 (bad count)
- Reads: none
- Does:
  ```c
  n = pop(); dst = (uint32_t*)resolve_pop();
  if (n - 1u < 600u) {                       // 1..600
      avail = 600 - g_ringIdx;               // g_ringIdx = DAT_00541404
      k = min(n, avail);
      memcpy(dst,        &g_ring + g_ringIdx*4, k*4);        // FUN_004D4020
      if (k < n) memcpy(dst+k, &g_ring, (n-k)*4);            // wrap-around
      push(1);                               // EDX = bytes copied (ignored)
  } else push(0);
  ```
  `g_ring` = 600-entry dword ring at `0x00540AA0`; the render loop (writer @ `0x00497944`) decrements
  `g_ringIdx` (mod 600) each frame and stores `now_ms - last_ms` (FUN_004A4FC0 monotonic ms) — i.e. the last
  600 **frame-time deltas, newest first**. This opcode copies them out for performance readout.
- Returns: 0
- Strings: none

### Sys0 0x24 (FUN_00493020) — CountFilesWildcard
- Pops: pop1 = int (scalar, → arg5 of FUN_004716b0); pop2 = string `pattern` (resolved)
  — **2 pops, decompile-verified 2026-09-22** (the earlier "pattern only"
  row was wrong; the first popped int IS passed as the enumeration arg)
- Pushes: int file count
- Reads: filesystem
- Does: `FUN_004716b0(NULL, NULL, 0, pattern, pop1, 0, INT32_MAX)` —
  `FindFirstFileW(pattern)` enumeration, directories skipped.
  Only native `*`/`?` wildcards (pattern passed verbatim to the OS; there is
  no engine-side `xxx` rewriting — see Archive_File_Subsystem.md §6).
- Returns: 0
- Strings: none

### Sys0 0x25 (FUN_00493060) — ListFilesWildcard
- Pops (5, decompile-verified 2026-09-22): pop1 = int (count slot init +
  arg7); pop2 = int (arg5); pop3 = string `pattern` (resolved, arg4);
  pop4 = int raw (arg3); pop5 = out buffer (resolved, arg1)
- Pushes: the FUN_004716b0 return (count) when the out buffer is non-NULL,
  otherwise the count slot written through `&local_8`
- Reads: filesystem
- Does: `FUN_004716b0(out, &n, cap, pattern, …)` — fills the buffer with
  NUL-separated SJIS filenames (W→A converted), same enumeration as 0x24.
- Returns: 0
- Strings: none

### Sys0 0x05 (FUN_004929C0) — GetPreciseTime
- Pops: pop1 = address of an 8-byte destination
- Pushes: 1 (always)
- Reads: none
- Does (FUN_004A5170; decompile-verified 2026-09-23):
  ```c
  dst = resolve_pop();
  QueryPerformanceCounter(&c);   // FUN_004A5130, fallback c = {timeGetTime(), 0}
  QueryPerformanceFrequency(&f); // FUN_004A50F0, fallback f = {1000, 0}
  v = (u64)(((double)c / (double)f) * 1e9);  // constant 1e9 @0x00514E28
  *(u64*)dst = v;                // low dword at dst+0, high at dst+4
  push(1);
  ```
  Result: **monotonic nanoseconds since boot**, truncated to u64. (An earlier
  revision documented a double-seconds write — wrong.)
- Returns: 0
- Strings: none

### Sys0 0x06 (FUN_004929E0) — TimerStart (frame-profiler arm)
- Pops: pop1 = int `arm` (scalar)
- Pushes: none
- Reads: none
- Does (FUN_00401770; decompile-verified 2026-09-23):
  ```c
  g_profArm /*DAT_0052B410*/ = arm;
  if (arm != 0) {
      freq = QueryPerformanceFrequency();          // FUN_0047A3E0 numerator
      rate = refreshRate();                        // FUN_00468400 = DAT_0053C2EC, default 0x3C (60 Hz)
      latch /*DAT_0052B418:41C*/ = (freq / rate) * 96 / 100;  // 96% of one refresh period,
                                                   // in perf-counter units (all 64-bit int math)
      *(u64*)0x0052B420 = 0;   // aux (Σ frame deltas)
      DAT_0052B414 = 0;        // sampled frame count
      DAT_0052B430 = 0;        // on-time frame count
      *(u64*)0x0052B438 = 0;   // carry
  }
  ```
  arm 0 stores 0 into `DAT_0052B410` only (accumulators left as-is). The
  latch is **not** a wall-clock stamp — an earlier revision documented a
  `t·64/100` time base; the actual scale is `·96/100` of a refresh period.
- Returns: 0
- Strings: none

### Sys0 0x07 (FUN_00492A00) — TimerRead (frame-profiler read)
- Pops: pop1 = int `selector` (scalar); pop2 = address of a 4-byte destination
- Pushes: none
- Reads: none
- Does (FUN_004017E0; decompile-verified 2026-09-23), writes exactly one
  dword to pop2 in every path:
  ```c
  switch (sel) {
  case 0: *out = frames /*DAT_0052B414*/; break;
  case 1: if (frames)
              *out = (u32)((double)aux / ((double)(i32)frames * (double)QPF) * 1e6);
          // mean frame cost in µs (FUN_004A5110 = QPF; aux holds ΣΔt in the
          // same counter units, so the counter-rate factors cancel)
          else *out = 0; break;
  case 2: if ((i64)aux > 0)   // gate: signed 64-bit DAT_0052B420:424 > 0
              *out = (u32)((double)((i64)latch >> 1) * (double)(i32)frames / (double)aux * 1e4);
          else *out = 0; break;
  case 3: if (frames)
              *out = (u32)(((double)(i32)onTime)² / ((double)(i32)frames)² * 1e4);
          else *out = 0; break;
  default: *out = 0;
  }
  ```
  Constants: 1e6 @`0x00514E00`, 1e4 @`0x00514DC0`. The vendor converts
  frames/onTime with the UNSIGNED u32→double idiom (CVTDQ2PD + 2^32
  correction table @`0x00515310`); the `(i32)` casts above are
  value-identical for all realistic counters (< 2^31). An earlier revision
  documented cases 1-3 as "elapsed_now()" — wrong; they are the ratio
  formulas above.
- Feeding the accumulators — the vendor sampler (`FUN_0046BB00`, per frame):
  ```c
  FUN_00401970();      // frame open:  DAT_0052B428 = now; raster sample -> DAT_0052B40C
  ... VM work ...      // FUN_0044A120
  FUN_004019B0();      // frame close: delta = now + carry - start
                       //   if raster sample valid (scan line != 0):
                       //     aux += delta;
                       //     if ((rasterFailed || prevScan <= scan) && delta < latch) onTime++;
                       //     frames++; carry = 0;
                       //   else carry = delta   // frame sampled at scan line 0: span deferred
  ```
  `FUN_004695D0` = `GetRasterStatus` through the D3D9 device vtable slot
  +0x4C: fail -> 0xffffffff, in-VBlank -> 0x81000000, else the scan line.
  The scan-line sample compares the previous frame's line
  (`DAT_0052B40C`) against the current one.
- Returns: 0
- Strings: none

### Sys0 0x09 (FUN_00492A60) — GetLastPresentTick
- Pops: none
- Pushes: `g_lastPresentMs` (DAT_0053C7DC)
- Reads: none
- Does: pushes the global written by the render loop right after `IDirect3DDevice9::Present(0,0,0,0)`
  (writer @ `0x00469F0C`, device object at DAT_0053C7EC): `g_lastPresentMs = FUN_004A4FC0()` — a monotonic
  millisecond tick (timeGetTime/GetTickCount with wrap fix-ups). 0 until the first present.
- Returns: 0
- Strings: none

### Sys0 0x26 (FUN_004930D0) — ListDirectories
- Pops: pop1 = int `maxEntries` (scalar); pop2 = string `pattern` (wildcard); pop3 = int `capacity` bytes (scalar);
  pop4 = address of output buffer
- Pushes: number of directory names written; `0` if no match / FindFirstFileW failed; `0xFFFFFFFF` on buffer overflow
- Reads: none
- Does (FUN_004719F0):
  ```c
  // called as FUN_004719F0(out=pop4, cap=pop3, pattern=pop2, max=pop1)  (fastcall ECX,EDX + 2 stack)
  h = FindFirstFileW(ansi2wide(pattern), &fd);
  if (h == INVALID_HANDLE_VALUE) { push(0); return; }
  count = 0;
  for (;;) {
      if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && name!="." && name!="..") {
          ansi = wide2ansi(fd.cFileName);                 // FUN_0049FBE0
          if (out) {
              if (remaining < strlen(ansi)+1) { FindClose(h); push(-1); return; }  // 0xFFFFFFFF
              memcpy(out, ansi, len+1); out += len+1; remaining -= len+1;          // NUL-terminated, packed
          }
          count++;
      }
      if (maxEntries != 0 && count >= maxEntries) break;
      if (!FindNextFileW(h, &fd)) break;
  }
  FindClose(h); push(count);
  ```
  Directories only; names are written back-to-back as NUL-terminated ANSI strings. `out == NULL` → count-only.
- Returns: 0
- Strings: none (pattern comes from the stack)

### Sys0 0x27 (FUN_00493120) — MoveFile
- Pops: pop1 = string `existingPath` (source); pop2 = string `newPath` (destination)
- Pushes: MoveFileW BOOL result (nonzero = success)
- Reads: none
- Does:
  ```c
  src = resolve_pop(); dstname = resolve_pop();
  wsrc = ansi2wide(src);  wdst = ansi2wide(dstname);      // FUN_0049FB60 (local converters, freed after)
  ok = MoveFileW(wsrc, wdst);                              // import via [0x004F018C]
  delete wsrc; delete wdst;
  push(ok);
  ```
- Returns: 0
- Strings: none (both from the stack)

### Sys0 0x2B (FUN_00493250) — SplitPath
- Pops (5, all resolved as strings): pop1 = `path` (the input; NULL-checked); pop2 = ext out; pop3 = fname out;
  pop4 = dir out; pop5 = drive out
- Pushes: 1 if pop1 != NULL, else 0
- Reads: none
- Does:
  ```c
  path = resolve_pop(); ext = resolve_pop(); fname = resolve_pop();
  dir  = resolve_pop(); drive = resolve_pop();
  if (path) {
      // FUN_00431CC0 -> FUN_00431DC0: _wsplitpath(ansi2wide(path), driveW, dirW, fnameW, extW)
      splitpath(path, driveW[780], dirW[780], fnameW[780], extW[780]);
      WideCharToMultiByte(CP_UTF8 /*65001*/, 0, driveW, -1, drive, 0x30C, 0, 0);  // 780-byte cap each
      WideCharToMultiByte(CP_UTF8, 0, dirW,   -1, dir,   0x30C, 0, 0);
      WideCharToMultiByte(CP_UTF8, 0, fnameW, -1, fname, 0x30C, 0, 0);
      WideCharToMultiByte(CP_UTF8, 0, extW,   -1, ext,   0x30C, 0, 0);
  }
  push(path != NULL);
  ```
  Output buffers are VM memory addresses; each receives up to 780 bytes UTF-8 (component + NUL). Components not
  present in the path are left as empty strings.
- Returns: 0
- Strings: none (all from the stack)

### Sys0 0x39 (FUN_00493660) — SetDataFolder
- Pops: pop1 = string `path`
- Pushes: 1 if the path is an existing directory, else 0
- Reads: none
- Does (FUN_00475EE0):
  ```c
  path = resolve_pop();
  attr = GetFileAttributesW(ansi2wide(path));
  if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) { push(0); return; }
  if (last char != '\\') sprintf(g_dataFolder /*0x0053E978*/, "%s\\", path);   // FUN_00401F00
  else                   strcpy(g_dataFolder, path);                           // FUN_004A04A0
  push(1);
  ```
  `g_dataFolder` (0x0053E978) is the engine's current data/save folder used by later file ops.
  On failure the global is left unchanged.
- Returns: 0
- Strings: `"%s\\"` (format)

### Sys0 0x53 (stub @ 0x00493CB0) — SetAsyncFrameDecodeMode
- Pops: none
- Pushes: none
- Reads: none
- Does — explicit 12-byte stub:
  ```c
  FUN_00497E90(1);   // g_mvAsyncMode (DAT_00540A9C) = 1
  return 0;
  ```
  Puts the Grp0 0xF6 frame-decode opcode into **asynchronous** mode (queued task + thread suspend instead of
  inline decode). There is no other writer of DAT_00540A9C; Grp0 0xF6 itself clears it back to 0 after queuing.
- Returns: 0
- Strings: none

### Sys0 0x5A (FUN_00493D90) — WaitUntilTimerDeadline (decompile-verified 2026-09-23)
- Pops: none
- Pushes: 1 when a wait was installed, 0 when the deadline had already passed
- Reads: none
- Does:
  ```c
  remaining = FUN_0044C4A0(thread);   // max(0, thread->[0x88] - NowMs())
                                      // [0x88] = deadline set by Sys0.0x58 SetTimer
  if (remaining != 0) {
      obj = alloc(0x20);
      FUN_00444470(obj, thread, remaining);   // CProcWaitTiming: sleep `remaining` ms
      FUN_0044C3F0(thread, obj);              // register as thread's wait task
  }
  push(remaining != 0);
  return 2;                            // end dispatch pass (yield)
  ```
- Returns: 2 (always yields the dispatch pass)
- Strings: none

### Sys0 0x5C (FUN_00493E20) — WaitTimingEx Create (decompile-verified 2026-09-23)
- Pops: pop1 = int `keyMask`; pop2 = int `keyEnable`; pop3 = int `waitMs` (deepest pop
  = wait duration; `FUN_00436B40` budget)
- Pushes: none
- Reads: none
- Does:
  ```c
  a = pop(); b = pop(); waitMs = pop();
  obj = alloc(0x2C);
  FUN_00444590(obj, thread, waitMs, keyEnable, keyMask);   // CProcWaitTimingEx ctor:
      //   base ctor FUN_00436A00; vtable = CProcWaitTimingEx;
      //   FUN_00436B40(waitMs)           -> time budget
      //   obj[+0x20] = keyEnable
      //   if (keyEnable != 0): obj[+0x24] = keyMask;
      //     FUN_00478630/680/FUN_00478FA0((keyMask << 16) | 0xFFFF)  // prime key state
      //   obj[+0x28] = 0
  FUN_0044C3F0(thread, obj);           // register as thread's wait task
  return 2;                            // end dispatch pass (yield)
  ```
  The proc sleeps `waitMs` or completes early on an edge of the masked key group
  (`keyEnable != 0`). Vendor trace (2026-09-20 capture, since deleted) showed boot
  call sites with `keyEnable = 0` (pure timed wait).

  **Armed waits re-arm on timeout (trace-decoded 2026-10-11, title_click_btn1
  bin)**: with `keyEnable != 0` the VM thread NEVER resumes on the timer. Title
  idle call `0x5C(keyMask=0x710, enable=1, wait=2000)` at t=7.141 s left thread 2
  row-silent until the click at t=12.313 s (5.17 s >> 2.0 s budget), resuming
  with deferred PUSH 1. The vendor's other armed call (t=12.329,
  `keyMask=0x790, enable=0x100, wait=1`) released on the same in-flight click.
  Port (`Opcode_Sys0_Unknown_92`, 2026-10-11): `keyEnable != 0` → park on the
  `waitInput` mechanism + queued PUSH 1 (drained before the next opcode);
  `keyEnable == 0` keeps the timed sleep + PUSH 0. The old flat-sleep model
  resumed the title script on the 2 s timer; its timeout path fell into the
  Grp0.0xBC manager poll loop — the free-run "infinite
  `[Thread 1]: GetManagerStatus(id=N)`" hang. Full 0x5C arg census of the
  btn1 capture (20 calls): 17 pure timed (5/50/100/120/500/2000 ms class,
  enable=0), 3 armed (all released by clicks).
- Returns: 2 (always yields the dispatch pass)
- Strings: none

### Sys0 0x6E (FUN_00494180) — ApplyDisplayMode
- Pops: pop1 = int display-config flag (scalar) → stored to DAT_00525C04 (read back by the D3D device
  create/reset path as a boolean gate)
- Pushes: none
- Reads: none
- Does:
  ```c
  g_dispFlag /*DAT_00525C04*/ = pop();
  ApplyDisplayMode(g_dispW /*DAT_0052627C*/, g_dispH /*DAT_0053E95C*/, g_fullscreen /*DAT_0053C7F8*/);
  ```
  FUN_0046B0F0 reapplies the stored display mode:
  - fills the client rect black (`GetStockObject(BLACK_BRUSH)`);
  - saves `w,h` back into DAT_0052627C/DAT_0053E95C;
  - **fullscreen** (`param3 != 0`): `SetWindowLongA(GWL_STYLE, WS_POPUP)`, `MoveWindow` onto the monitor rect,
    on D3D reset failure (FUN_004692C0(1) error codes 3/5/7/0xB/0xD) shows an error box and **recurses into the
    windowed branch**;
  - **windowed** (`param3 == 0`): styled window (`SetWindowLongA(GWL_STYLE, ...)`), `SetWindowPos` sized
    client + border metrics (DAT_0053E974/DAT_0053EC88); D3D errors show message boxes:
    - `0x0050EC90`: "Direct3Dデバイスが作成できませんでした" ("Direct3D device could not be created")
    - `0x0050ECB8`: "Direct3Dリソースが確保できませんでした" ("Direct3D resources could not be allocated");
  - resizes render targets / reloads screen textures (FUN_00449DA0, FUN_0044A070).
  `g_fullscreen` (DAT_0053C7F8) is itself set by FUN_004692C0 (the D3D mode-set routine), so this opcode
  re-applies the *last requested* mode after changing the config flag.
- Returns: 0
- Strings: the two Direct3D error messages above

### Sys0 0x9E (FUN_00494C20) — QueueFreeEntries
- Pops (3, all scalar): pop1 = `count` (stack arg); pop2 = `skip` (EDX arg); pop3 = `queueId` (ECX arg)
- Pushes: status: `0` = ok, `1` = queue id not found, `2` = broken queue chain
- Reads: none
- Does (FUN_00477220, thiscall):
  ```c
  rec = findQueueById(queueId);            // FUN_00477050: walk global registry DAT_0053ECB0, node[0]==id
  if (!rec) return 1;
  link = &rec->head;                       // rec + 0x10
  node = *link;
  for (i = 0; i < skip; i++) {             // walk past `skip` entries
      if (!node) return 2;
      link = &node->next; node = node->next;      // node layout: {+0 ?, +4 data*, +8 next*}, 12 bytes
  }
  if (!node) return 2;
  for (n = 0; n < count && node; n++) {    // free up to `count` entries
      next = node->next;
      operator_delete(node->data);          // FUN_004C8E38
      operator_delete(node);                // FUN_004C8E6D, 12 bytes
      node = next;
  }
  *link = node;                            // unlink
  return 0;
  ```
  Effectively: keep the first `skip` entries of the queue, free up to `count` entries after them.
- Returns: 0
- Strings: none

### Sys0 0x9F (FUN_00494C60) — QueueSetFlag
- Pops (2, both scalar): pop1 = `value` (EDX arg, must be 0 or 1); pop2 = `queueId` (ECX arg)
- Pushes: `0` = stored, `1` = queue id not found, `2` = value rejected (>= 2)
- Reads: none
- Does (FUN_004772B0):
  ```c
  rec = findQueueById(queueId);
  if (!rec) return 1;
  if (value < 2) { *(uint32*)(rec + 0xC) = value; return 0; }   // 4-byte write
  return 2;
  ```
  (pop1 is passed in EDX and *is* used — it is the value written; the earlier "discarded pop" in the raw
  decompilation is a Ghidra artifact because FUN_00477050 returns only EAX.)
- Returns: 0
- Strings: none

### Sys0 0xCF (FUN_00495060) — StartDecodeThread
- Pops: pop1 = int `param` (scalar); pop2 = string `nameB`; pop3 = string `nameA`
- Pushes: none
- Reads: none
- Does:
  ```c
  v   = pop(); nameB = resolve_pop(); nameA = resolve_pop();
  obj = new DCProcDecodeData(0x28 bytes);            // FUN_004C8E3D + FUN_00458820
  //  ctor: base task stores thread; obj+0x20 = 0;
  //  obj+0x24 = FUN_004A4F00(nameA, nameB, v):
  //      argrec = {hThread, 0, nameA, 0, nameB, v};
  //      h = _beginthread(FUN_004A4E50, 0, argrec);  SetThreadPriority(h, THREAD_PRIORITY_HIGHEST);
  //      returns 0x18-byte thread record, or NULL on failure
  //  on NULL: fatal error dialog FUN_0046EFD0("デコーディング用スレッドの作成に失敗しました", thread)
  thread->wait = obj;                                 // FUN_0044C3F0: release old task @thread+0x5C,
                                                      // store new, thread->flags |= 1 (suspend)
  return 2;
  ```
  Worker thread (FUN_004A4E50): if `FUN_0049DBF0(nameB)` — nameB exists inside the ARC archive — read it via
  `FUN_0049DBA0(nameA, nameB)`; otherwise decode from the file system with
  `FUN_0046FE20(nameA, &result, nameB, param, 0, 0)`. Result handle lands in the task and wakes the VM thread.
- Returns: 2 (thread suspends until the decode task completes)
- Strings: `0x0050DEA4` = "デコーディング用スレッドの作成に失敗しました" ("Failed to create the decoding thread")

### Sys0 0xD0 (FUN_004950F0) — CreateMap
- Pops (2): pop1 = `valueSize` (scalar, PopStack); pop2 = `outMapId` (address, PopAndResolve)
- Does: `FUN_004a1a40(outMapId, valueSize)`:
  ```c
  if (valueSize < 2) return 0x80000001;
  node = alloc(0xC);
  node[0] = ++DAT_00588c2c;          // global map-id counter, first map = 1
  node[1] = FUN_0045a9a0(alloc(0x18), valueSize);  // hash-map ctor
  node[2] = DAT_00588c34; DAT_00588c34 = node;     // global map list head
  *outMapId = node[0];
  return 0;
  ```
- Returns (pushed): 0 (created) / 0x80000001 (valueSize < 2)
- Strings: none

### Sys0 0xD2 (FUN_00495140) — MapInsert
- Pops (3, this order): pop1 = `value` (address); pop2 = `key` (string address); pop3 = `mapId` (scalar)
- Does: `v = resolve_pop(); k = resolve_pop(); id = pop(); push(FUN_004a1b70(id, k, v))` — inserts/replaces the
  `valueSize`-byte blob at `value` under string `key` in map `mapId`.
- Returns (pushed): 0 on success, 0x8000000N error
- Strings: none

### Sys0 0xD4 (FUN_004951B0) — MapLookup
- Pops (4, THIS exact order — verified against disassembly; the port previously swapped pops 2 and 4,
  which broke every macro resolution incl. `_Wait`/`_PlayVoice`/`_FadeScene` from `framework._bs` in map 3):
  1. `flags` (scalar, PopStack)
  2. `key` (string address, PopAndResolve)
  3. `mapId` (scalar, PopStack)
  4. `outBuffer` (address, PopAndResolve)
- Does: `FUN_004a1bd0(outBuffer, mapId, key, flags)` (__fastcall ECX=outBuffer, EDX=mapId):
  ```c
  m = FUN_004a1b50(mapId);            // find map node; NULL -> 0x80000002
  if (key != NULL):
      // FUN_0045aba0: h = hash(key) (h = h*0xE9 + byte); walk buckets; _strcoll(key, node->key) == 0 ->
      // copy node->value (valueSize bytes, or node->value[0] region when map->flags==0) to outBuffer; 0
      // not found -> 0x80000003
  else:
      // FUN_0045ac20: integer-keyed variant using `flags` as the key; same error codes
  ```
- Returns (pushed): 0 (found, `valueSize` bytes copied to outBuffer) / 0x80000002 (no such map) / 0x80000003 (no such key)
- Strings: none

### Sys0 0xC1 (FUN_00494f10) — DecodeSdcRecord (2026-10-07)
- Pops (2): pop1 = SDC source buffer (resolved); pop2 = destination buffer (resolved)
- Pushes: decompressed byte count; **0** when the source lacks the SDC magic or fails
  checksum/consistency
- Does: `FUN_0049dba0(dst, src)`:
  ```c
  if (!FUN_0049dbf0(src))          // memcmp(src, "SDC FORMAT 1.00", 15) != 0 -> bail
      return 0;
  inner = FUN_0049daf0(src);       // decrypt + verify (see BGI_gdb_Save.md for the layout)
  if (!inner) return 0;            // sum16/xor16 mismatch at +0x1C/+0x1E
  out = FUN_0049d9c0(dst, inner, *(u32*)(src+0x14));   // LZSS-decompress stream
  free(inner); return out;         // out == rawSize (field at +0x18)
  ```
- Role: decodes one SDC-wrapped record (same container as BGI.gdb, see
  `docs/amachoco/specs/BGI_gdb_Save.md`) into a plain VM heap buffer. The StringsDB pool
  (95038-entry string list 0 used for CG/scene names) arrives this way: the
  record is read from game data into an aux buffer, 0xC1 decodes it, Sys0.0xDA
  splits it into list 0, and Sys0.0xDD fetches names by index (observed
  `[33867] == "hv204a"` -> `Grp0.0x10 LoadBitmap(slot=0x80, data02xxx.arc, "hv204a")`).
- Port: `Opcode_Sys0_Unknown_193` in src/opcodes_sys0.c reuses `GDB_DecodeBuffer`.

### Sys0 0xDA (FUN_00495230) — SetStringList (2026-10-07)
- Pops (3): pop1 = string blob buffer (resolved); pop2 = int `count`; pop3 = int `listId`
- Pushes: 1 on success
- Does: `FUN_004a1050(listId, count, buffer)` builds an array of `count` pointers into
  a **contiguous NUL-separated** string blob (in-place walk, no copies): each of the
  `count` entries consumes `strlen(entry)+1` bytes. Entry i may be the empty string
  when two NULs are adjacent — the StringsDB pool uses sparse non-empty entries
  (95038 entries, only 1282 non-empty in the title trace).
- Port: `Engine_SetStringList` in src/engine.c.

### Sys0 0xDB (FUN_00495270) — JoinStringList (2026-10-07)
- Pops (3): pop1 = destination buffer (resolved); pop2 = int `count` (entries to join);
  pop3 = int `listId`
- Pushes: total joined byte count
- Does: `FUN_004a1160(listId, count, dst)` concatenates `count` entries from list
  `listId` into `dst` (NUL-separated, `strlen+1` each); NOT a search — the old port
  name "FindStringInList" was wrong. Used right after 0xDA to rebuild archive
  inventory blobs (observed join totals 28/126/14/28/14 bytes for data01-05).
- Port: `Engine_JoinStringList` in src/engine.c.

### Sys0 0xDD (FUN_004952d0) — GetStringFromList (2026-10-07)
- Pops (3): pop1 = destination buffer (resolved); pop2 = int `index`; pop3 = int `listId`
- Pushes: 0 on success (string copied to dst); **0x80000001** no such list;
  **0x80000002** index >= count
- Does: `FUN_004a13d0(dst, listId, index)` — plain copy of the entry pointer's target.
- Port: `Engine_GetStringFromList` (status codes already matched).

### Sys0 0x35 (FUN_00493360) — GetFileSize returns DECOMPRESSED size (2026-10-07)
- The pushed value for DSC-carried entries is the **post-decompression** size, not the
  compacted archive size (observed: AC_06general compacted 0x22B13 -> pushed 0x8830E;
  Main 779 -> 455). Scripts use it to allocate destination buffers; returning the
  compacted size under-allocates (overflow risk in live mode).
- Port: `Archive_GetFileSizeDecompressed` in src/archive.c peeks the
  "DSC FORMAT 1.00" header (+20 u32) instead of decompressing.

### Replay-only value adoption: Strlen taint (2026-10-07)
- Symptom: replay adoptions of `Sys0.0xC9 Strlen` results (base dir 50 vs 46 bytes,
  UTF-8 port vs SJIS vendor) shifted later string patterns and emptied the archive
  inventory scan (loop ran past its end marker), which ultimately broke the
  StringsDB chain and CG loading.
- Mechanism (src/thread.c): PushStack keeps the PORT value when the mismatching push
  belongs to opcode 0x68 (Strlen) or when the thread carries a pending taint; the
  taint ring (16 entries) marks downstream stack values derived from a kept port
  value so their later pops also keep port state instead of adopting vendor rows.
  The `data != 0` guard is required: tainting zero poisons every zero comparison
  (fatal desync at t=4.375 s without it). taintPending clears at each opcode fetch.

### Sys0 0xE9 (FUN_00495530) — FileChecksum
- Pops: pop1 = string `path`; pop2 = address of an 8-byte checksum record
- Pushes: 1 (file opened & hashed) / 0 (open failed; memory untouched)
- Reads: none
- Does:
  ```c
  path = resolve_pop(); rec = resolve_pop();
  char full[780];
  if (path[0]=='\\' || path[1]==':')        // FUN_0046F450: absolute (UNC or drive letter)
      strcpy(full, path);                   // FUN_004A04A0
  else
      buildPath(full, g_dir /*DAT_0053D0E0*/, 0 /*no sep*/, path);  // FUN_004730C0 (wide→ANSI + concat)
  push(FUN_00401AC0(rec, full));
  ```
  FUN_00401AC0: opens the file; on success zeroes 8 bytes at `rec`, then reads the file in 64 KB (0x10000)
  chunks, accumulating per byte `b`:
  ```c
  hash  = hash * 233 + b;   // dword at rec+0
  rec[4] += b; rec[5] ^= b; rec[6] += b; rec[7] ^= b;
  ```
  Returns 0 without touching memory if the file cannot be opened.
- Returns: 0
- Strings: none (path from the stack; DAT_0053D0E0 is a runtime-filled folder global)

### Sys0 0xEA (FUN_004955C0) — FormatUninstallerMsg
- Pops: pop1 = address of destination buffer
- Pushes: none
- Reads: none
- Does (FUN_0047DB40):
  ```c
  dst = resolve_pop();
  sprintf(dst, "Uninstaller for %s is executing.", g_titleBuf /*0x00540638, runtime-filled*/);  // FUN_00401F00
  ```
  No bounds checking. `g_titleBuf` is all zeros in the file and filled at runtime (game title/window name).
- Returns: 0
- Strings: `"Uninstaller for %s is executing."` (0x0050F698)

---

## Grp0 — graphics control (グラフィック制御命令)


### Grp0 0x02 (FUN_00484C00) — SetFrameRateLimit
- Pops: pop1 = int `fps` (scalar)
- Pushes: none
- Reads: none
- Does: `FUN_0046bd90(fps)` — clamps 1..1000; stores interval `1000/fps` ms in
  `DAT_00525c24` (0 = unlimited when fps < 1) and resets the next-due tick
  `DAT_0053c90c = 0`. `fps > 1000` returns 0 → the handler raises the fatal
  string at `0x00510030` via `FUN_0046efd0`. Boot default (engine init
  `0x00497608`): **250 fps** (4 ms).
- Returns: 0
- Strings: fatal @ `0x00510030`

### Grp0 0x09 (FUN_00484E60) — SetTransitionMode
- Pops: pop1 = int mode (scalar)
- Pushes: none
- Reads: none
- Does: mode 0x480 (`FUN_00435f20`) sets objList+0x48 = mode<<16 and the
  scene manager swaps the **CDspObjBackF** class in at `mgr+0x50`
  (mode-4 factory `FUN_00445430`, vt `0x0050c4bc`); mode 0 swaps it out
  (the painted canvas persists). The layer is both the settled base
  painter and the transition holder — full recipe in
  Renderer_Present_Chain.md §5.0c "CDspObjBackF transition layer".
- Port: `Renderer_SetBackFActive(mode != 0)` arms/disarms the BackF
  compose branch (`backFActive`); config via Grp0 0x43
  (`Renderer_ConfigBackF`); fade timing via the 0x28 root proc.
- Returns: 0
- Strings: none

### Grp0 0x0E (FUN_00484EC0) — RegisterFontPreset
- Pops (5): pop1 = `cacheSize`, pop2 = `bold`, pop3 = `widthPct`, pop4 =
  `height`, pop5 = `fontNumber` (font number resolved via `DAT_0053d0dc`)
- Pushes: none
- Reads: none
- Does: `FUN_0046be90(fontNumber, height, widthPct, bold, cacheSize)` →
  `FUN_004089a0(name, height, widthPct, bold, cacheSize)` →
  `FUN_00433e40(mgr, …)` registers a glyph-cache-size preset for the face
  (find-or-create in the `mgr+0x7C` list; consumed later by
  `FUN_00433f30` during font creation — see
  `Font_Text_Engine.md` §7). Validation: `cacheSize ≥ 2` → `0x80000001`,
  `height 4..200` → `0x80000002`, `widthPct 25..200` → `0x80000003`,
  unknown font number → `0x80000004`.
- Returns: 0 (nothing pushed)
- Strings (fatal): `"無効なキャッシュ量 [ %d ] が指定されました"` (0x00510610,
  err 1), `"無効なフォントサイズ [ %d ] が指定されました"`
  (0x005104B0, err 2), `"無効なフォント幅 [ %d ] が指定されました"`
  (0x0051063C, err 3), `"無効なフォント番号 [ %d ] が指定されました"`
  (0x005104E0, err 4)

### Grp0 0x28 (FUN_00486380) — MoveTransitionSpawn
- Pops (12): pop1..pop12 (operand order reversed into the spawn call:
  `FUN_0049c8c0(thread, pop12, pop11, pop10, pop9, pop8, pop7, pop6,
  pop5, pop4, pop3, pop2, pop1)`). pop1 passes through int converter
  `FUN_004a3ab0`, pop6 through `FUN_004a3c60`, pop8 through
  `FUN_004a3cc0` before the call.
- Pushes: nothing directly. The spawned proc's completion is delivered
  to this thread later as (elapsed ms, status) — delivery position
  trace-proven (fontdump2 capture, thread 2 tick 287519, 2026-09-26):
  2 PUSH rows landing between the suspended thread's resume and its
  next opcode fetch, in the same VM tick as the resuming opcode, with
  NO matching POP rows; the completion turn executes no opcode (the
  thread's next op rows follow other threads' rows). The vendor's
  RunStep (`FUN_00437060`, vtable slot 1) computes/pushes the pair;
  the visual step is driven by the frame controller (the trace shows
  the pushes ~1.5 s of wall time after the spawn op's rows, while the
  thread's VM tick counter stays frozen at the suspend tick).
  Observed pair: (55, 0); earlier captures showed (43, 0) / (15, 0).
- Does: spawn a MOVE/SLIDE transition proc via `FUN_0049c8c0` (12 args;
  decompiled 2026-09-23): `param_10` (= pop4, the rate register) == 0 →
  return `0x80000001` → fatal formatted via 0x00510030; registry
  `FUN_0044a330(DAT_0053e968, handle)` miss → return -1 → fatal
  `DAT_00510e44`; success → allocates **0xa8 bytes** (ctor
  inits move/slide state via `FUN_00436ee0(pop11,
  pop10, pop9, pop8, pop7, pop6, pop5, pop4, pop3)` = (dstX, dstY, p3,
  dstA, p5, dstS, **duration**, rate, timebase) per §4 of
  Transition_Engine.md (`+0x30 = duration ? duration : 1`; the title
  fades pass 0x5DC here — corrected 2026-10-08, btn1 evidence),
  `FUN_00436fd0(pop2, pop1)`, registers via `FUN_0044c3f0`,
  returns 0. Handler returns 2 = this thread suspends until the proc
  completes (completion delivery above).
- Returns: 2 (suspend; only reachable on successful spawn)
- Strings: 0x00510030, 0x00510e44

### Grp0 0x2C (FUN_00486670) — ShakeTransitionSpawn
- Pops (9): pop1..pop9 (reversed into `FUN_0049cad0(thread, pop9, pop8,
  …, pop1)`). pop1 = key group, pop2 = input enable, pop3 = fps (step
  rate), pop4 = amplitude decay % per cycle, pop5 = cycles, pop6 = wave
  Hz, pop7 = amplitude (16.16; pixel peak = amp/2 at wave 0x8000),
  pop8 = mode 0..5, pop9 = display-object handle.
- Pushes: nothing directly; completion = shared BC RunStep `FUN_00437060`
  delivers (elapsed ms, status) per the 0x28 delivery contract above.
- Does (decompiled 2026-09-23): `FUN_0049cad0` validates the object id
  (`FUN_0044a330(DAT_0053e968, pop9)` miss → -1 → fatal `DAT_00510e44`),
  allocates **0xc8 bytes** = class **CProcShakeDspObj** (ctor
  `FUN_00443a00` over base `FUN_00436d20`), then `FUN_00443b10(pop8,
  pop7, pop6, pop5, pop4, pop3)`: mode > 5 → `0x80000001`; pop6 == 0 →
  `0x80000002`; pop5 == 0 → `0x80000003`; pop3 == 0 or pop6 > pop3 →
  `0x80000004` (all fatal-formatted). On success it snapshots the object
  position (object vt+0x30 into +0x44/+0x48), builds the wave table
  (+0xc4, `pop3/pop6` entries: folded triangle; one-sided `-|x|` for
  modes 0/2, `+|x|` for 1/3, `|x|-0x8000` symmetric for 4/5) and the
  decay table (+0xc0, `pop5` entries: amp·((100-pct)/100)^cycle), and
  registers via `FUN_0044c3f0`. Stepper `FUN_00443d80`: phase advances
  one step per 1000/pop3 ms (`FUN_00437230`, limit = `pop3/pop6·pop5`
  steps); sample = `decay[phase/period]·wave[phase%period] >> 16`
  applied to **Y for modes 0/1/4, X for 2/3/5**; the done phase skips
  sampling. Handler returns 2 = suspend until completion.
- Returns: 2 (suspend; only reachable on successful spawn)
- Strings: the FUN_00486670 status dialogs (0x00510030 family)

### Grp0 0x54 (0x004877D0) — SetObjectGroup
- Pops (2): pop1 = value, pop2 = handle `0x80000000|idx`
- Pushes: nothing
- Does: thunk `FUN_0046C5C0` → `FUN_004460D0(handle, value)`. Resolves the
  handle via `FUN_00445840`: requires `(h & 0xFF000000) == 0x80000000` and
  `idx < 0x200`, table at `mgr+0x5C` (the sprite/layer object table). On the
  resolved object it queries `vt+8`, applies the value through `vt+4`, queries
  `vt+8` again, and calls the commit slot `vt+0xC` when the two queries
  differ (query-apply-commit bracketing, same shape as `FUN_00431BD0`).
  `vt+4` = CDspObj slot 1 = `0x0041FE60` (**SetGroup**, family-wide: every
  CDspObj-variant vtable in `0x0050C210..0x0050CF00` carries it): stores
  `obj+0x14 = value` and forwards the value to the child chain's own vt+4.
  `vt+8` = NeedsRefresh (slot 2) gates on `+0x14 != 0`, so value 0 leaves
  the object without commit-arming (undrawn) and nonzero arms the
  NeedsRefresh→Commit draw path — a group/enable arm, NOT an opacity or
  scalar operand. (The earlier "ApplySpriteScalar" name and the port's
  historical SetSpriteOpacity interpretation — the 10%-ghost-skin defect —
  were both wrong; the port now models the drawn/not-drawn outcome with its
  visible flag and leaves the commit bracket unmodeled.)
- Errors: unresolvable handle → `FUN_004460D0` returns 0 → handler fatal
  `DAT_0051016C` (non-returning throw `FUN_0046EFD0`).
- Note: subtable slot address = `0x004FBF68 + 4*0x54` = `0x004FC0B8` →
  `0x004877D0`. (An older note claiming slot 0x54 at `0x004FC2D8` was wrong:
  `0x004FC2D8` is slot 0xDC, `FUN_0048B150`.)

### Grp0 0x53 (0x00487760) — SetSpriteRect (repaint-region hint; 2026-10-03)
- Pops (5): pop1 = h, pop2 = w, pop3 = y, pop4 = x, pop5 = handle
- Does: thunk `FUN_0046C5D0` → `FUN_00446130`: builds
  `{x, y, x+w−1, y+h−1}` and calls `FUN_0042DCD0(obj, rect)`:
  `FUN_0042F230` translates the rect into world space (sprite position
  vt+0x24 + rect, modes 0/1/3; mode 5 via `FUN_0042F2A0`; modes 2/4/6
  return 0 untouched) and `FUN_0044A310(DAT_0052CD0C, state, worldRect)`
  registers it with the presenter manager — a **repaint/damage-region
  hint**. Object bounds/geometry NEVER change: vendor D-rows keep sprite
  0x80000016 at (0,0,1280,960) across every 0x53 (scripts feed hit-probe
  rects like (909,161,10,10)). The port's old reading (dst x/y/w/h)
  shrank sprites and blanked the config screen; `Renderer_SetSpriteRect`
  is now a no-op for geometry (build 1594). Details: Transition_Engine.md
  §13a item 2.
- Returns: 0 (rect rejected as empty → also 0 via the caller's
  `(−(ok) & 0xFFFFFFF6) + 10` fold)

### Grp0 0x56 (0x004878A0) — SetSpriteTransform
- Pops (7): pop1 = priority (`FUN_004A3AB0` < 0x10000), pop2 = opacity
  (`FUN_004A3CC0` ≤ 0x100), pop3 = blend mode (`FUN_004A3B40`),
  pop4 = bitmap slot (`FUN_004A3A50` < 0x4000), pop5 = y, pop6 = x,
  pop7 = handle.
- Does: thunk `FUN_0046C420` → core `FUN_0042BEC0(obj, x, y, bmp, blend,
  op, prio)`: bitmap bind `FUN_0042C370` (plain mode, sprite sized to the
  bitmap via vt+0x74), position vt+0x2C(x,y), **blend stored via
  `FUN_00420690(obj, blend)` (+0xB0)**, opacity vt+0x48, priority vt+0x54.
  Port (build 1594): `Renderer_SetSpriteBlend` now stores the operand —
  the port previously left the 0x80 default (opacity ignored, fades
  broken). A plain rebind clears any 0x58 cross state.
- Returns: 0

### Grp0 0x57 (0x004879C0) — SetSpriteBitmap
- Pops (2): pop1 = bitmap slot (0..0x3FFF), pop2 = handle.
- Does: thunk `FUN_0046C590` → `FUN_00445F10` → `FUN_0042C260`: plain
  bitmap rebind (leaves cross mode; port clears cross fields).
- Returns: 0


### Grp0 0x19 (FUN_00485550) — TwoSurfaceBlit (2026-10-03, implemented)
- Pops (7): pop1 = opacity (`FUN_004a3cc0`, ≤ 0x100), pop2 = blend,
  pop3 = src2 slot, pop4 = src1 slot (`FUN_004a3a50`), pop5 = y, pop6 = x,
  pop7 = dst slot (`FUN_004a3a50`).
- Core `FUN_00402cb0(dst, x, y, src1, src2, blend, opacity)`:
  - **src2 resolvable** → `FUN_004186e0` masked composite (requires src2
    fmt 3, src1/src2 equal dims, opacity ≤ 0x100; kernel `FUN_004188e0`:
    per pixel `w = (src2BlueByte << blend) + 0x100 − (opacity << blend) −
    opacity`; `w ≤ 0` skip, `w ≥ 0x100` copy src1 (4 bytes), else
    `out = sat8(dst + ((src1 − dst)·(w>>1) >> 7))` per RGB lane with the
    alpha lane preserved — LUT `DAT_0052b4b0` entry (w>>1) = shorts
    `{i,i,i,0}` ×2, runtime-filled by `FUN_00408550`).
  - **src2 unresolvable** (observed: slot `0xFFFFFFFF` on ALL 248
    title-config calls, trace t=16.875s) → rect setup → fallback
    `FUN_0040d1d0(dst, dst, src1, opacity, flag 1)`; flag 1 queues the
    same call through `FUN_0041ebe0`/`FUN_0041ef00` (worker recurses with
    flag 0). 32bpp dst → kernel `FUN_0040d4a0`: source lanes weighted by
    the RAW opacity, destination lanes by `0x100 − opacity`,
    reciprocal-normalized (rcpps + 129-entry weight ramp). **op 0 =
    identity (no write), op 0x100 = verbatim copy** — the OPPOSITE of the
    main Grp0.0x1D BlitBitmap op convention (op 0 = full there, from
    `FUN_0040c3a0`). The port's blend-0 fold `opacity<=0 → 256` therefore
    does NOT apply to this opcode.
- Statuses: 1/2 lock failures, 4–9 compositor/fallback errors (vendor
  dialogs); 0/3 OK.
- Port: `Opcode_Grp0_Unknown_25` logs all 7 operands and dispatches to
  `Renderer_BlitBitmapMasked` (resolvable src2) or `Renderer_BlitBitmapSrcMix`
  (fallback; integer form of the normalized-weight kernel, ±1 LSB vs the
  vendor's rcpps approximation).
- Verification (build 1600, `title_click_btn6_snaps`): the panel call
  (dst 0x13D1, src1 0x13AD, op 0) previously copied the gray mask over the
  cyan art (port panel gray, vendor cyan); now identity → panel matches.
  The 247 gradient-strip calls (src1 0x13D0 → dst 0x13CF, op ramp
  2,4,…,0xFD) now blend at partial opacity instead of full copy. Right
  band (y166-320 x914-1180) 64.7% → 7.7% over tol 8; frame 9.4% → 6.2%.

### Grp0 0x13 (FUN_00485250) — FillBitmap channel order (2026-10-03, fixed)
- Core `FUN_00402bc0` → `FUN_00408da0` → `FUN_0040b320`: fmt 2 stores the
  RAW u32 per pixel (`FUN_0040b430`); vendor pixels are BGRA (byte 0 =
  blue), so the script word is **AARRGGBB** (fill `0xFFFEFB8F` renders
  RGB (254,251,143)). Fmt 1 masks to `0xFFFFFF`. The port stores RGBA
  (byte 0 = red) and previously wrote the u32 little-endian verbatim —
  red/blue swapped for any non-gray fill (hover-tint knobs). Fixed:
  `Renderer_FillBitmap` unpacks AARRGGBB → RGBA; fmt-24 fills force
  A=255. `Grp2.0x17 BmpGetPixel` repacks storage RGBA → AARRGGBB so
  fill→getpixel round-trips like the vendor.
- Verification: knobsL band (y160-300 x680-870) 15.0% → 3.1% over tol 8
  (`title_click_btn6_snaps` snap_003).

### Grp0 0x58 (0x00487A50) — SetSpriteTransformCross (2026-10-03)
- Pops (9): pop1 = blend/transition ratio, pop2 = priority, pop3 =
  opacity, pop4 = blend mode → **cross position** (+0x250), pop5 = bmp2,
  pop6 = bmp1, pop7 = y, pop8 = x, pop9 = handle.
- Does: thunk `FUN_0046C440` → core `FUN_0042BF10` → **`FUN_0042C410(obj,
  bmp1, bmp2, crossPos, blend)`**: requires both bitmaps alive with EQUAL
  dims (else error codes), arms cross mode (+0x144 = 1), +0x160 = bmp1,
  +0x164 = bmp2, +0x250 = cross position, +0x254 = blend operand, caches
  surface pointers (+0x168/+0x16C), sizes the sprite via vt+0x74. The
  outer core then FORCES blend 1 (`FUN_00420690(obj, 1)`), sets opacity
  vt+0x48, priority vt+0x54. Draw path: slot-6 update `FUN_0042AB40` →
  mode-1 worker 0x0042AEF9 → `FUN_0040CE20` → cross-dissolve kernel
  **`FUN_0040CE70`**: per-pixel lerp of alpha-premultiplied sources by
  +0x250/0x100, weights scaled (0x100−eff)>>8, over-composited. Cross
  0x100 + eff 0 = plain opaque blit of bmp2; cross 0 = plain blit of
  bmp1. Trace example: config base S18 = cross(bmp1 0x14FC, bmp2 0x0EC3,
  256). Port (build 1594): `Renderer_SetSpriteCross` +
  `Renderer_CrossBlend` (endpoints exact; mid positions straight-alpha
  lerp, not trace-verified). Details: Transition_Engine.md §13a item 4.
- Returns: 0

### Grp0 0x5C (FUN_00488220 → FUN_0046C500 → FUN_00445D20 → FUN_0042C0C0 → FUN_0042CA00) — SetSpriteTransformEx (full pop map 2026-10-08)
- Pops 17 (p1 = first/deepest read last): p17 = object id (`FUN_00445840`,
  `0x80000000|idx`); p16..p14 → vt+0x3C packed colors; **p13 = bitmap slot**
  (display-mgr lookup → sprite `+0x160` primary source; `+0x164` secondary
  = −1); p12 = cross bitmap (−1 = none); p11 = cross position (`+0x250`);
  p10 → `+0x254`; **p9/p8 = 16.16 map size → `+0x258/+0x25C`** (feeds the
  `FUN_0042E6F0` affine map machinery — **no effect on the painted rect**:
  btn2_adv sprite 4 passes (990,570) = its logical pair, yet vendor D-rows
  stay full bitmap dims `(x_pan, 360, 1980, 1140)`; sprite 5 passes (0,0));
  p7 → `+0x260`; p6 → `+0x288`; p5 → `+0x294`; p4 = blend mode
  (`FUN_00420690` → `+0xB0`); p3 → `+0x298`; p2 = opacity (vt+0x48,
  `FUN_004A3CC0`); p1 → vt+0x54 priority.
- `FUN_0042CA00` sizes the sprite from the mapped quad (vt+0x74 SetSize)
  and re-caches `+0x168`; the 0x5C bind writes scale identity `0x10000`
  to `+0x2B4/+0x2B8`.
- Port: `Opcode_Grp0_Unknown_92` → `Grp0_ApplyObjectTransform`
  (`src/opcodes_grp0.c`); the bitmap attach (p13) is the part scripts ride
  for message-scene BGs (A2 defect 2, btn2_adv sprite 4/5 = bg31DAY_ex /
  bg31day on slots 0x20/0x2A).
- Returns: 0

### Grp0 0x60 (0x004888B0) — FilterCreate
- Pops: none
- Pushes: new filter handle `0x90000000|slot`
- Reads: none
- Does: thunk `0x0046C5F0` → factory `FUN_004461E0`: live count
  `mgr+0x884 > 7` → return 0 (8 filters max); `operator new(0x15C)`
  (`FUN_004C8E3D`), ctor `FUN_00425C00(obj, ++mgr+0x888 seq)` =
  **`CDspObjFilter`** (base ctor `FUN_0041F2C0(obj, 7, seq, 1)` — family
  type id 7; vtable `0x0050CA24`; initializes `+0xB0 = 0xC0` via the raw
  setter `FUN_00420690`); store into first NULL of `mgr+0x864[8]`;
  register on the root draw list `mgr+0x14` (`FUN_004357E0`); self-tag
  `FUN_00420F50(obj, slot-0x70000000)` = `0x90000000|slot`.
  - Errors: table full → fatal `"これ以上、フィルターオブジェクトを生成する事は出来ません"` (0x00511920).
- Returns (pushed): `0x90000000|slot`
- Strings: 0x00511920

### Grp0 0x61 (0x004888E0) — FilterDestroy
- Pops: `v1` (filter handle)
- Pushes: none
- Does: pop → thunk `0x0046C600` (saves handle as stack arg, ECX=mgr)
  → `FUN_004462F0(mgr, v1)`: resolve tag `0x90000000` (resolver
  `FUN_004462C0`, n<8) and remove from `mgr+0x864`. Removal body not
  decompiled; both destroy paths share the invalid-handle string.
  - Errors: invalid handle → fatal `"無効なフィルターハンドルが指定されました"` (0x005118F4).
- Returns: 0
- Strings: 0x005118F4

### Grp0 0x64 (0x00488910) — FilterLinkEffector (provisional name)
- Pops: 2 scalars/handles (`pop2` → ECX arg, `pop1` → EDX arg)
- Pushes: none
- Does: thunk `0x0046C630` → `FUN_00446420` — resolves the filter
  handle (pop2; family table +0x864 via `FUN_004462c0`), then calls
  vt+8 (query), vt+4 with the pop1 value (apply), vt+8 again; when
  the two query results differ, calls vt+0xC (commit). Body decoded
  2026-09-22 (decompile of `FUN_00446420`). Returns bool = "filter
  handle resolved" (NULL → 0). Failure → fatal 0x005118F4.
- Pops: exactly 4 (decompile-verified 2026-09-22: four `FUN_0044c2e0` calls;
  `FUN_0046c610(pop4, 0, pop3, -1, 0, pop2, pop1)`); status != 0 → fatal 0x005118F4
- Strings: 0x005118F4

### Grp0 0x65 (0x00488950) — FilterConfig (provisional name)
- Pops: ≥1 (continues past first pop into thunk args)
- Does: thunk `0x0046C610` → `FUN_00446360` (7 args: filter handle +
  6 config values); a second callsite `0x00488A5B` (later Grp0 slot)
  shares the thunk. Body decoded 2026-09-22: resolve filter
  (`FUN_004462c0`; NULL → return 0xFF), apply
  `FUN_00425e50(f, p2, p3, p6, p7)`, then status =
  `FUN_00425e90(f, p4, p5)`; status 1/2/3 → returned verbatim (these
  are the `0x80000001/2/3` literal-key result codes); status 0 →
  optional vt+0xC commit (only if vt+8 query nonzero), remove the
  filter from the scene controller's draw list (+0x14) via
  `FUN_00435900`, return 0; any other value → the handle id is passed
  through unchanged.
- Returns: 0xFF (bad handle), 0/1/2/3 (config result), or handle id

### Grp0 0x70 (0x00488C00) — MapCreate
- Pops: none
- Pushes: new map handle `0xA0000000|slot`
- Does: thunk `0x0046C710` → factory `FUN_00446A30`: live count
  `mgr+0x8D4 > 7` → return 0 (8 maps max); `operator new(0x1CC)`, ctor
  `FUN_00428AE0(obj, ++mgr+0x8D8 seq)` = **`CDspObjMap`** (base ctor
  family type id 1; vtable `0x0050CC14`; zeroes `+0x144/+0x180/+0x190/
  +0x1B8`); store into `mgr+0x8B4[8]`; register on draw list; self-tag
  `0xA0000000|slot`.
  - Errors: table full → fatal `"これ以上、マップオブジェクトを生成する事は出来ません"` (0x005119FC).
- Returns (pushed): `0xA0000000|slot`
- Strings: 0x005119FC

### Grp0 0x71 (0x00488C30) — MapDestroy
- Pops: `v1` (map handle)
- Pushes: none
- Does: pop → thunk `0x0046C720` → remove from `mgr+0x8B4` by tag
  `0xA0000000` (resolver `FUN_00446B10`, n<8). Removal body not
  decompiled.
  - Errors: invalid handle → fatal `"無効なマップハンドルが指定されました"` (0x005119D4).
- Returns: 0
- Strings: 0x005119D4

### Grp0 0x92 (FUN_00489640) — SetClockGate
- Pops: pop1 = int flag (scalar)
- Pushes: none
- Reads: none
- Does: call 0x0046D2E0 (JMP thunk → FUN_00437F30):
  ```c
  g_clockGate /*0x0052E6DC*/ = pop();
  ```
  The only reader (thunk @ `0x00438950`, in the game-clock/timesource object methods around 0x00436B40-0x00436BC0)
  is `if (g_clockGate == 0) this->enabled = 1;` — i.e. while the flag is nonzero, that clock's enable/update is
  suppressed (clock held frozen); 0 restores normal operation. Typical use: freeze the game clock during movies.
- Returns: 0
- Strings: none

### Grp0 0xD0-0xDA (0x0048ADD0-0x0048B0F0) — CDspObjKnob scheduler/knob engine (2026-10-03)

Grp0 0xD0 allocates a **CDspObjKnob** (family id 10, vtable 0x0050CB1C) in the
32-slot table at sceneMgr+0x98C (count at +0xA0C) and pushes handle
`0xF0000000|idx` (idx < 0x20, `FUN_00449210`). Knobs are **position drivers**:
they never draw; they move their parent (delegate) sprite across a track.

Creation chain (0x0048ADD0 → FUN_0046D470 → FUN_00449210): parent resolve
FUN_0044A330 + type check FUN_00420100 (≤ 7), alloc new(0x184), ctor
FUN_004260B0:
- attach to parent FUN_0041FC70 (delegate = obj+0x144); inherits blend /
  opacity / priority from the parent vtable;
- FUN_00426380(0,0): scaleX/Y (+0x15C/+0x160) = 0;
- FUN_004263B0(parentW, parentH): track {min 0,0; max W-1,H-1} at
  +0x164..+0x170;
- FUN_00426440(1): +0x150 = 1;
- knob positioned at the parent's current +0x34/+0x38 (parent slot 12 →
  FUN_00420230 → knob slot 10 = FUN_004262D0), which also re-places the
  delegate at (parentX + offset(pos), parentY + offset(pos)).

Knob math (all Ghidra-verified):
- `span` = trackMax − (delegateDim − 1) (trackMin is always 0). The
  delegate dim comes from the sprite GetRect vt slot 8 (FUN_004201B0),
  which returns the INCLUSIVE rect {0, 0, W−1, H−1}; FUN_004267B0 /
  FUN_00426810 / FUN_00426870 subtract that W−1/H−1, so the span is one
  larger than trackMax − W. Confirmed 2026-10-04: with the old
  `trackMax − W` span all 13 config knob delegates (26×26 thumbs,
  sprites 0x80000003..0x80000015) sat exactly 1 px left of the vendor
  draw positions (Y unaffected because those sliders hold posY = 0);
- `fullRange` = scale > 2 ? max(span·0x10000/(scale−1), 1)
  : max(span·0x10000, 1) — FUN_004267B0;
- `step` = scale 0 → span; 1 → 0; ≥ 2 → span·0x10000/fullRange — FUN_00426870;
- `offset(pos)` = scale > 0 ? (pos·(fullRange+1)) SAR 16 : pos.

| Op | Handler | Chain | Semantics |
|----|---------|-------|-----------|
| 0xD0 | 0x0048ADD0 | →FUN_0046D470→FUN_00449210 | CreateKnobObject(parent); pushes 0xF0000000\|idx |
| 0xD1 | 0x0048AE60 | →FUN_0046D4C0 | DestroySchedulerObject(handle) |
| 0xD4 | 0x0048AEA0 | →FUN_00449390→FUN_00426640 | SetSchedulerParam(handle, value) → obj+0x150-adjacent store |
| 0xD5 | 0x0048AEE0 | →FUN_00449430→FUN_00426560 | SetSchedulerPair(handle, a, b) |
| 0xD6 | 0x0048AF30 | →FUN_0046D4F0→FUN_00449510→FUN_004265E0 | **SetKnobPosition(posX, posY)**: per-axis valid = 0 ≤ pos ≤ step; valid values stored at +0x148/+0x14C; when BOTH valid the delegate moves to (knob + offset(pos)); wrapped in IsDrawable FUN_0041FE90 + invalidate FUN_0041FEC0 |
| 0xD7 | 0x0048AF80 | →FUN_00449600→FUN_004266B0 | **GetKnobPosition**: pushes stored (+0x148, +0x14C) = (x, y), x FIRST (vendor-trace-adopt-verified) |
| 0xD8 | 0x0048AFD0 | →FUN_0046D520→FUN_00449490→FUN_00426380 | **SetKnobScale(scaleX, scaleY)** (a.k.a. SetSchedulerCounts): both ≥ 0 else fatal status 4; the N-step slider stores scale = N (config sliders use 101, vertical volume 257) |
| 0xD9 | 0x0048B060 | →FUN_0046D560→FUN_004494D0→FUN_004263B0 | **SetKnobTrack(w, h)** (a.k.a. SetSchedulerBounds): requires delegateW ≤ w && delegateH ≤ h else fatal status 5; stores {0, 0, w−1, h−1} |
| 0xDA | 0x0048B0F0 | →FUN_004495A0→FUN_00426730 | FetchSchedulerEvent(handle): fetch-and-clear event record +0x174..+0x180; pushes (evt3 != 0) ? evt2 : 0 |

Handle spaces (both vendor-verified): knobs `0xF0000000|idx` (idx < 0x20) vs
groups `0xF1000000|idx` (idx < 8, FUN_00449730). Generic object ops
(SetObjectPosition/Visible/etc.) resolve through the scene object table, so a
0xF0 handle reaching SetObjectPosition is the knob **positioned set**
(FUN_004262D0): stores knob x/y then re-places the delegate at
(x + offset(posX), y + offset(posY)). The port mints the same spaces
(`Renderer_CreateGroup` → 0xF1, `Opcode_Grp0_CreateKnobObject` → 0xF0).

Config-screen instantiation (trace `title_click_btn6_snaps`, replay lines
26411-26707): 19 knobs over sprites 0x80000003..0x80000015. Delegate 26x26
marks (bitmaps 0x1060/0x1063) with 328x26 / 248x26 tracks, scale 101; two
10x10 vertical thumbs (bitmap 0x108F) with 10x123 tracks, scale (0, 257).
Positioned sets: knob bases (183,161) (174,164) (174,264) (174,364) (174,464)
(183,401) (183,521) (183,541) (1091,188) (1118,464) (903,225)×8.

- Port: `src/opcodes_grp0.c` Grp0Knob_t table + Grp0_KnobSetObjectPosition;
  `src/renderer.c` splits 0xF0 (knob) from 0xF1 (group) in every object-op
  dispatch.
- Verification (snap_003 settled config frame): knob track rows mean|d|
  0.02-0.03 with 0 px over tol 8 (was 5.22/3.1%); checkbox mark (201,521) and
  vertical thumb (1091,188) render at the exact vendor positions (0.50/0.40
  mean|d|); marks (481,161)/(442,401) present on both sides with glyph-edge
  deltas only. Replay fatal=0, adopt=23299, full suite green.

### Grp0 0xDB (0x0048B130) — DrainSchedulerEvent
- Pops: none. Pushes: `FUN_0046DE80()` result.
- Does: `CALL FUN_0046de80` → `PUSH EAX` → push (0x0048b130-0x0048b144).
  `FUN_0046DE80` walks the scheduler list at `DAT_0053C95C`, takes the
  value of the LAST node whose pending flag (+0xC) is set, clears that
  flag, and returns the value; 0 when nothing is pending
  (`FUN_0046D470`/`FUN_0046DBB0` build the list, e.g. Grp0 0xD0 knobs).
- Returns: 0
- Strings: none
- Subtable slot address: `0x004FBF68 + 4*0xDB` = `0x004FC2D4` → `0x0048B130`.

### Grp0 0xDC (0x0048B150) — SetSchedulerField
- Pops (2): pop1 = value, pop2 = handle `0xF0000000|idx`
- Pushes: nothing
- Does: thunk `FUN_0046D5A0` → `FUN_004495F0(handle, value)`: resolve via
  `FUN_00449350` (requires `(h & 0xFF000000) == 0xF0000000`, `idx < 0x20`,
  knob table at `mgr+0x98C`); on hit `FUN_00426440(obj, value)` stores at
  `obj+0x150` (single field write; read back as a knob mode by
  `FUN_004265E0`).
- Errors: unresolvable handle → returns 0 → handler fatal `DAT_005125E0`
  (throw `FUN_0046EFD0`).
- Returns: 0
- Subtable slot address: `0x004FBF68 + 4*0xDC` = `0x004FC2D8` → `0x0048B150`.

### Grp0 0xDD (0x0048B190) — SwapSchedulerGlobal
- Pops (1): new value
- Pushes: the OLD value
- Does: `FUN_0046DD50()` reads the scheduler global `DAT_00525C28`
  (initial 1), `FUN_0046DD40(pop)` stores the new value, then pushes the
  old value (0x0048b190-0x0048b1ab).
- Returns: 0
- Strings: none
- Subtable slot address: `0x004FBF68 + 4*0xDD` = `0x004FC2DC` → `0x0048B190`.
  Vendor trace (thread 2, tick 49594): POP 1, PUSH 1 — the initial value is 1.

### Grp0 0x87 (0x004893E0) — SetWindowDualPass (decoded 2026-10-11)
- Pops (2, pop order): pop1 = flag, pop2 = window id (two `FUN_0044C2E0`
  pops; disasm 0x004893e0-0x004893f8 — flag lands in EDX, id in ECX).
- Does: thunk `FUN_0046CBA0` → `FUN_00447A70`: window lookup `FUN_004478B0(id)`
  → `FUN_00430210(win, flag)` writes the CDspObjWindow dual-pass flag
  `+0x3E8` and recomposites the full base rect (`FUN_004318D0` →
  `FUN_00431900`; composite contract in Input_Event_Model.md §16b).
  Flag 0 = single-pass (text straight to dst), non-zero = the
  punch-through child sandwich (text→scratch, children 0x40-clear the
  scratch, scratch→dst, children again on dst).
- Errors: unknown window id → fatal string at `0x00511CA0` (`FUN_0046EFD0`).
- Returns: 0
- Subtable slot address: `0x004FBF68 + 4*0x87` = `0x004FC184` → `0x004893E0`.

### Grp0 0xF1 (0x0048B500) — ForceSyncPresent
- Pops: none. Pushes: none. Returns 0.
- Body (disasm 0x0048b500-0x0048b518; Ghidra had no function defined here — raw slot target):
  `CALL FUN_00499ea0` (device/present-path ensure, see Renderer_Present_Chain §2 render gate),
  then `FUN_0046bac0(1, NULL, 0, 0)` = full-screen immediate present (count=1, no rects),
  `return 0`.
- Semantics: script-requested synchronous full redraw + present (the same call shape the present
  tick uses for needRestore / mode≠0 presents). RESOLVED 2026-09-22 — was the only Grp0 handler
  absent from the docs (subtable slot 0xF1 → 0x0048b500, uncited anywhere).

### Grp0 0xF2 (0x0048B520) — PushRegionProbe
- Pops: none. Pushes: 1 (`FUN_0049a290()` result). Returns 0.
- Callee `FUN_0049a290`: gate `FUN_0049a280() != 0` (exclusive/lockout state, Renderer_Present_Chain §2)
  AND manager object `DAT_0058594c` non-null, then its `vt+0x3c(&out_c,&out_14)` fills an
  interval/rect pair; pushes 1 iff the interval is non-empty
  (`a<=b && (a<b || c<d)`), else 0. `[INFERENCE: exact meaning of the DAT_0058594c rect]`

### Grp0 0xF3 (0x0048B540) — SetMasterVolume
- Pops: 1 (0-128). Pushes: none. Returns 0.
- Callee `FUN_0049a2e0(v)`: `v==0 → -10000`; else `t = v*-100 + 0x3200 (12800)`,
  `vol = -(t rounded) / 2.666…` → DirectSound SetVolume hundredths-of-dB scale
  (0 → -10000 = silence, 128 → 0 dB = full) applied via object `DAT_00585974` `vt+0x1c`
  when `DAT_00585950 == 0`; cached to `DAT_00585978`. `v > 0x80` rejected (returns false, no apply).

### Grp0 0xF4 (FUN_0048B560) — LoadBurikoMV
- Pops (4, all resolved as strings): pop1 `s1`, pop2 `s2`, pop3 `s3`, pop4 `s4`
- Pushes: none
- Reads: none
- Does:
  ```c
  s1 = resolve_pop(); s2 = resolve_pop(); s3 = resolve_pop(); s4 = resolve_pop();
  obj = new(0x65C) DCProcLoadBurikoMV;               // FUN_004C8E3D + FUN_0045A000
  //  ctor: CProcLoad base (FUN_00440A40) with (thread, s2, s1, 1):
  //    - s1 == NULL  -> fatal dialog FUN_0046EFD0("ファイル名へのポインタにNULLが指定されています")
  //    - FUN_004710F0(s2, s1) existence probe fails -> task status +0x644 = 1 (silent early-out)
  //    - name buffers: obj+0x28 = s2 (0x30C bytes), obj+0x334 = s1 (0x30C bytes)
  //    - allocates 64 MB (0x4000000) decode buffer at obj+0x20; streams file(s) via FUN_004A4530
  //      (a name whose first char is '0' is treated as absent)
  //  subclass fields: obj+0x650 = s4;  obj+0x654 = s3;  obj+0x658 = 1
  thread->wait = obj;                                 // FUN_0044C3F0, suspend
  return 2;
  ```
  Pops 4 strings total (each FUN_00498DC0 pops one word). `s1` (rightmost operand) is the mandatory primary
  filename, `s2` the secondary name given to the CProcLoad loader; `s3`/`s4` are stored on the MV object
  (+0x650/+0x654).
- Returns: 2 (suspends until load completes)
- Strings: `0x0050D640` = "ファイル名へのポインタにNULLが指定されています" ("A NULL pointer has been specified
  for the file name pointer")

### Grp0 0xF5 (FUN_0048B600) — CloseMVObject
- Pops: pop1 = int `objectId` (scalar)
- Pushes: 0 (deleted) / 3 (id not found) / raw code otherwise
- Reads: none
- Does (FUN_004069E0, under global CS FUN_00406840/50):
  ```c
  id = pop();
  r = close_by_id(id);
  // close_by_id: walk registry list DAT_0052B4A0 (node[0]==id, node[0xC]=next);
  //   not found -> 0x80000003
  //   found: Enter/Leave/DeleteCriticalSection(node+4); unlink node; if both link slots empty,
  //   free node[7] buffer and node[9] struct (two ptrs, deleted); delete 0x34-byte node; return 0
  if (r == 0) push(0);
  else if (r == 0x80000003) push(3);
  else push(r);
  ```
- Returns: 0
- Strings: none

### Grp0 0xF6 (FUN_0048B640) — DecodeMVFrame
- Pops (3): pop1 = int `frameIndex` (scalar); pop2 = int `objectId` (scalar); pop3 = int `screenKey` (popped raw)
- Pushes: status code (see below); **nothing** when an async task is queued
- Reads: none
- Does:
  ```c
  v1 = pop(); v2 = pop(); v3 = pop();
  async = g_mvAsyncMode;                   // FUN_00497EA0: DAT_00540A9C (set by Sys0 0x53)
  if (async != 0) {
      r = FUN_00406B30(v3, v2, v1, thread);   // async start (fastcall ECX=v3, EDX=v2, stack v1, thread)
      g_mvAsyncMode = 0;                      // FUN_00497E90(0)
  } else {
      r = FUN_00406C30(v3, v2, v1);           // synchronous inline decode
  }
  switch (r) {
    case 0:           if (!async) push(0); else return 2; break;  // async: result delivered by task
    case 0x80000003:  push(3); break;         // bad id
    case 0x80000004:  push(4); break;         // frameIndex >= frame count (obj+0x28)
    case 0x80000005:  push(5); break;         // surface mismatch
    case 0x80000006:  push(6); break;
    default:          push(r); break;         // e.g. 0x8000000A / 0x8000000B -> pushed raw
  }
  ```
  `v3` is a **raw integer index** into the global screen/surface registry `DAT_0053E96C` (lookup
  `FUN_00408C90` walks 0x48-byte entries {valid, outPtr, w, h, flag}), NOT a string. The found entry's
  w/h/flag are compared against the movie header props; on match the decoded RGBA rows are written
  **directly into the entry's pixel buffer**, which persists across frames — this is what makes
  slice-level frame diffing work (absent columns keep the previous frame's pixels).
  Sync decode (FUN_00406C30): if inner+0x10 == 0 → `FUN_004A6B40(out, inner->buf, frame)`; if a
  secondary stream exists (inner+0x24) the frame is fetched compressed (FUN_004A7EB0), decompressed
  (FUN_004726F0) and blitted (FUN_004A93B0); failures yield `0x8000000A` / `0x8000000B`. Async path
  queues a 0x34-byte task (FUN_004585F0) via FUN_0044C3F0 and returns 0.
- Port note: accepts `0xB0000000|slot` / `0xC0000000|slot` handles and raw slot numbers, decodes into
  the `Screen_t` backing bitmap and marks the texture dirty; the whole-file image is shared with any
  0xF7 child (ownership transfers when the parent closes first).
- Returns: 0 normally; **2** when the async decode task was queued (status 0, async mode)
- Strings: none


### Grp0 0xF7 (FUN_0048B730) — OpenMVChild
- Pops: pop1 = int `sourceId` (scalar); pop2 = address of an int32 destination for the new handle
- Pushes: 0 (ok) / 3 (not found) / 7 (already open)
- Reads: none
- Does (FUN_00406E30, under global CS):
  ```c
  v1 = pop(); out = resolve_pop();
  r = FUN_00406E30(out, v1);
  // find node by sourceId else 0x80000003;
  // if node->inner+0x2C already nonzero -> 0x80000007 (child already open)
  // else create 0x34-byte node: id = ++g_handleCounter(DAT_0052B470); InitializeCS(node+4);
  //   copy 3 buffer ptrs from parent (inner+0x1C/0x20/0x24); node[0xA] = parent id;
  //   push front onto DAT_0052B4A0; parent->inner+0x2C = new id;
  //   *(int32*)out = new id (4-byte write); return 0
  if (r == 0) push(0);
  else if (r == 0x80000003) push(3);
  else if (r == 0x80000007) push(7);
  else push(r);
  ```
- Returns: 0
- Strings: none


### BurikoMV (BF_Movie) container format — as used by Grp0 0xF4-0xF7

Fully RE'd from the static-decode chain (factory `FUN_00406860`, frame setup `FUN_004A93E0`,
slice job loop `FUN_004A9A80`, DC pass `FUN_004AB580`, AC pass `FUN_004AB7D0`, Huffman builder
`FUN_004ABDC0`, symbol decoder `FUN_004AB8E0` (two-level: 8-bit peek table + tree walk,
node stride 0x18, children +0x10/+0x14), raw MSB-first bit reader `FUN_004ABA60`,
IDCT+color `FUN_004A9C20`, quant parsers `FUN_004A7CC0` luma / `FUN_004A7DB0` chroma,
zigzag table `0x4FD8F0`, AAN scale table `0x4FD970`,
YCbCr LUT ctor `FUN_004A77E0`). No encryption anywhere; the archive read helpers
`FUN_00472440`/`FUN_004726F0` are plain file reads. Sample: `shuchu.bm` in `data02260.arc`
(BURIKO ARC20), 1280x720, 298 frames, 9,858,409 bytes.

File layout (all u32 LE):

```
+0x00  magic "BF_Movie____" (12 bytes compared by the factory; full 16-byte field
       "BF_Movie_______\0")
+0x14  u32 width          (1280)
+0x18  u32 height         (720)
+0x1C  u32 depth          24 = YCbCr 4:4:4 blocks; 32 = RGBA passthrough (unused here)
+0x20  u32 flag           (1)
+0x24  u32 sixty          60 (fps hint)
+0x28  u32 frameCount     (298)
+0x40  u8 quantY[64]      luma quant, RASTER order
+0x80  u8 quantC[64]      chroma quant, raster order
+0xC0  u32 frameOff[frameCount]   absolute file offsets of each frame
```

Frame layout:

```
varint dcW[16]                    Huffman DC symbol weights (LEB128, 7 bits/byte)
varint acW[176]                   Huffman AC symbol weights
u32   sliceOff[(h+7)/8 + 1]       offsets RELATIVE to frame start; entry 0xFFFFFFFF
                                  in the final slot = "poster frame" sentinel
slice 0..(h+7)/8-1:               8-row band
  u8 presenceBitmap[wBlocks/8]    wBlocks = w/8 bits, LSB-first, one bit per 8-px
                                  column block, shared by all 3 components; an
                                  absent column KEEPS the previous frame's pixels
                                  (slice-level frame diffing)
  varint coeffCount               in shorts; must equal 64 * 3 * presentColumns
  DC bitstream                    all blocks: DC symbol + category bits
  AC bitstream                    starts at the next byte boundary after the DC
                                  stream; all blocks' run/size symbols + extra bits;
                                  ends exactly at the slice boundary
```

Entropy codec (JPEG-baseline-like):

- Huffman trees rebuilt **per frame** from the weights: classic two-minimum-picks Huffman,
  ties broken by lowest node index; the FIRST pick becomes the bit-0 child, internal nodes
  are appended after the leaves (leaf index = symbol). Single-symbol trees keep the leaf as root.
- Bit reader MSB-first, no byte stuffing, bounds-checked against the slice end.
- DC: differential — ONE running predictor across ALL blocks of the slice (component-major
  order: Y columns, then Cb, then Cr), category s (0..15) + s extra bits, JPEG sign extension
  `if (!(v & (1 << (s-1)))) v = (v | (-1 << s)) + 1`.
- AC symbol = `(size << 4) | run` — nibbles SWAPPED vs JPEG's (run<<4)|size. 0 = EOB,
  0x0F = skip 16 coefficients. Coefficient stored at raster position `zigzag[k]`
  (standard JPEG zigzag, table at 0x4FD8F0).

Transform:

- Dequant: `F[u][v] = coeff[raster(u,v)] * quant[raster(u,v)]`; Y uses quantY, Cb/Cr quantC.
- IDCT: vendor AAN float with dequant scale folded in (raster outer product of the 64-entry
  float table at 0x4FD970, f = {1.0, 1.38704, 1.30656, 1.17588, 1.0, 0.78570, 0.54120,
  0.27590}); a plain separable reference IDCT with C(0)=1/sqrt(2) and the 1/4 factor is
  mathematically identical up to 1 LSB rounding.
- Level shift +128, then BT.601 (LUTs runtime-built, equations from ctor FUN_004A77E0):
  R = Y + 1.402(Cr-128); G = Y - 0.34414(Cb-128) - 0.71414(Cr-128); B = Y + 1.772(Cb-128);
  +0.5 rounding, truncate toward zero, clamp 0..255, A = 255. Output stride w*4 RGBA.

Port implementation: `src/bfmovie.c` (+ `tools/bfmvdec` test CLI). Validated against
`shuchu.bm`: all 90 slices of frame 0 entropy-decode with the AC stream ending exactly at
each slice boundary; frames 0/1/149 render coherent radial speed-line art (frame 1 has zero
present columns early on = static diff frame, as expected).

---

## Grp0 object-parameter opcodes 0x34/0x35/0x39 (resolved 2026-09-23)

All three pop `value` first, then `object handle`; a bad handle throws 0x510E44
(`FUN_0044a330` miss). `value` is validated 0..0x100 by `FUN_004a3cc0`
(0x35 validated by the same validator through its manager wrapper).

### Grp0 0x34 (FUN_004868c0 → FUN_0044a630 → FUN_004206f0) — SetObjectMasterFade
- Writes `obj+0xB8` = value, **recursively** over the slave chain `obj+0x13C`
  (`FUN_004206f0` recurses directly). The write is gated on flag bit
  `(byte)obj+0x114 & 1`; the ctor (`FUN_0041f2c0`) calls `FUN_00421390(this,0,1)`
  which sets `+0x114 = 0xFFFFFFFF`, so the gate passes by default.
- Role: `+0xB8` is the **master fade factor** of the effective-opacity math
  `FUN_00420810` and a drawability conjunct (`FUN_0041fe90` requires
  `+0xB8 < 0x100`). `+0xB8 = 0x100` makes the object UNDRAWABLE.

### Grp0 0x39 (FUN_00486ad0 → FUN_0044a680 → FUN_00420740) — SetObjectMasterGain
- Writes `obj+0xBC` = value, recursively over the slave chain (unconditional).
- Role: `+0xBC` is the **master gain** multiplier in `FUN_00420810`
  (identity 0x100; 0 makes the object undrawable via `FUN_0041fe90`).
- NOT a scale: the scale fields live at `+0xC0` (uniform, 16.16) and the
  vt+0x38 pair. Earlier "0x39 = obj+0xbc scale" readings are wrong; the
  vendor trace 0x100 pop was the unity GAIN, numerically equal to scale 1.0.

### Grp0 0x35 (FUN_00486950 → FUN_0044a6d0 → FUN_00420780 → vt+0x50(0,v)) — SetObjectUniformScale
- `FUN_004207a0` selector 0: `obj+0xC0 = value << 16` (16.16, 256 = 1.0) —
  the UNIFORM scale. Selector 1 (vt+0x50(1,v)) stores raw (rotation).
- The X/Y scale pair is Grp0 0x37 (`FUN_0044a720`, vt+0x38 = `FUN_00420350`).
- **Draw-inert (Ghidra 2026-10-08)**: byte-scan `8B ?? C0 00 00 00` over the
  0x0042xxxx CDspObj draw family finds NO reader of `+0xC0` — only proc/audio
  families read their own `+0xC0`. Sprite draws scale via `+0x2B4/+0x2B8`
  (0x5C bind writes identity 0x10000); SetParam 0x28 → `+0x28C/+0x290`
  (range-checked 0x1000..0x100000). btn2_adv proof: script issues
  `SetObjectScaleX(0x80000005, 0)` right after the 0x5C bind; vendor D-rows
  stay full-size `(0,0,1320,760)`. Port: handler is log-only
  (`src/opcodes_grp0.c` 0x35) — a port-side scale-to-0 zeroed dstW and
  killed the sprite (A2 defect 3, fixed 2026-10-08).

### Grp0 0x43 (FUN_00486e80 → FUN_0046c200 → FUN_004449f0) — ConfigBackFLayer
- Pops (9): pop1..pop9 (reversed into `FUN_0046c200(pop9, pop8,
  pop7, pop6, pop5, pop4, pop3, pop2, pop1)` → `FUN_004449f0`): p1=pop9 → scrollX
  (+0x14c), p2=pop8 → scrollY (+0x150), p3=pop7 → mainSlot (+0x154),
  p4=pop6 → maskScrollX (+0x15c), p5=pop5 → maskScrollY (+0x160),
  p6=pop4 → maskSlot/special (+0x164), p7=pop3 → thirdSlot (+0x16c),
  p8=pop2 → +0x170, p9=pop1 → flag. (The closing vt+0x48 call in the
  decompile is the +0xB4 opacity GETTER `FUN_004206e0` — a read.)
- Target: the **CDspObjBackF** persistent object at `mgr+0x50` (vt
  `0x0050c4bc`) — present only while the 0x09(0x480) transition mode is
  armed; draw semantics (slot 33 `FUN_00422770`): mask blit opaque at
  −(+0x15c),−(+0x160), then main at blend-1/eff-transparency at
  −(+0x14c),−(+0x150); p6 special values 0x7000 = black fill + mode
  0xC0, 0x7001 = white fill + mode 0xC1, 0x7FFF = plain opaque main.
- Port: `Opcode_Grp0_Unknown_67` → `Renderer_ConfigBackF`; full
  transition recipe and btn1 evidence: Renderer_Present_Chain.md §5.0c
  "CDspObjBackF transition layer".
- Returns: 0

Port: `src/renderer.c` `Renderer_SetObjectMasterA/MasterB` (deep cascade over
`masterObject` links; group handles forward to members), `Renderer_EffectiveOpacity`
(FUN_00420810 exact), `Renderer_ObjectDrawable` (FUN_0041fe90 exact);
`src/opcodes_grp0.c` slots 0x34/0x35/0x39.

---

## Cross-opcode notes

- **Sys0 0x53 ↔ Grp0 0xF6**: 0x53 sets `g_mvAsyncMode` (DAT_00540A9C) = 1; 0xF6 branches to the queued-task
  implementation when it is set and clears it afterwards. Default (flag 0) is synchronous decoding.
- **FUN_00498DC0 pops**: every `resolve` consumes one stack word; pop counts above were verified against
  disassembly (the decompiler hides the embedded FUN_0044C2E0 call inside it).
- **Shared queue registry** (DAT_0053ECB0, ids matched by FUN_00477050) backs Sys0 0x9E/0x9F; the graphics
  object registry DAT_0052B4A0 (ids from counter DAT_0052B470) backs Grp0 0xF5/0xF6/0xF7.
- **Handlers returning 2** (Sys0 0xCF, Grp0 0xF4, Grp0 0xF6 async) register a wait task at `thread+0x5C`
  through FUN_0044C3F0 and suspend; completion is signalled by the task, not by a pushed value.

---

## Grp0 closure 2026-10-11 — the remaining 111 slots (contracts from decompile, this session)

Subtable `0x004FBF68`, 187/256 populated. Prior census 61 cited; contract-level recount finds **76
contracted** (46 `Sys0_Grp0.md` headers + 30 contract-grade mentions outside them: `0x00/04/05` RPC+capture
contracts, `0x10/12/16/17` BGI §5 bitmap block, `0x29` TE factory row, `0x32` opacity cascade, `0x37` X/Y
scale pair, `0x3F/50` class slot map, `0x1D` blend-0 convention note, `0x80-83/86/88` window lifecycle,
`0x98-9D` TE transition ops, `0xBC/0xBF` IEM, `0xC4/0xC5` GDI+ codecs, `0xDE/E4/E5` group containers;
`0xD2/0xD3` are unpopulated slots inside the documented knob range and do not count). Open = **111**, all
decompiled (`/tmp/grp0_open_stubs.txt`), all contracts below. Primitives: pop FUN_0044C2E0, push
FUN_0044C300, resolve FUN_00498DC0 (one stack word each), throw FUN_0046EFD0, sprintf FUN_00401F00,
cookie DAT_005252F8. Argument validators (throw nothing; mark the popped word's type):
FUN_004A3A50 = bitmap no, FUN_004A3AB0 = effect handle, FUN_004A3B40 = effect enum, FUN_004A3CC0 =
level/priority, FUN_004A3970 = window handle, FUN_004A3D10/FUN_004A3D60 = vector-map family
(0x5D/0x5B), FUN_004A1CB0/FUN_004A1C50 = sprite handle, FUN_004A1C20/FUN_004A1D00/FUN_004A1D90 =
draw-target family. Fatal-throw strings quoted from `/tmp/grp0_errstrings.json` (SJIS→UTF-8).

### Present / presentation config

| Op | Handler | Contract |
|----|---------|----------|
| 0x01 | `0x00484BE0` | pop → FUN_0046BD50; ret 0. (Display enable) |
| 0x03 | `0x00484C60` | pop v; v < 0x20000001 → FUN_00440C90(v), ret 0; else throw 無効なキャッシュサイズ [%d] (`0x00510544`). |
| 0x06 | `0x00484D30` | pop×2 → FUN_0046BEE0(v2,v1); ret 0. |
| 0x07 | `0x00484D60` | pop → FUN_004024D0; ret 0. |
| 0x08 | `0x00484D80` | pop (value unused by decompiler) → FUN_0046BF20(); ret 0. |
| 0x0A | `0x00484DD0` | pop×2 → FUN_00436B10(v2,v1); ret 0. |
| 0x0B | `0x00484E00` | pop → FUN_00401F30; ret 0. |
| 0x0C | `0x00484E20` | pop×2, first word FUN_004A3CC0 → FUN_0046C9B0(v2,v1); ret 0. |
| 0x0D | `0x00484E50` | pop v; FUN_004325E0(v) ok → thunk_FUN_00409D10, ret 0; else throw 無効なアンチエイリアスレベル [%d] (`0x0051050C`). |
| 0x0F | `0x00484FA0` | pop → thunk_FUN_00408840; ret 0. |

### Bitmap create / put / get

| Op | Handler | Contract |
|----|---------|----------|
| 0x11 | `0x00485150` | pop×4 (last popped = dst bitmap no, FUN_004A3A50) → FUN_00402B40(dst,w,h,mode); 0x80000006 → throw 無効なビットマップサイズ [%d×%d] (`0x00510700`); 0x80000005 → throw 無効なビットマップ番号 [%d] (`0x0051073C`); 0x80000011 → throw 無効なピクセルモード [%d]…メモリの確保に失敗 (`0x005106B0`); else ret 0. |
| 0x14 | `0x00485290` | resolve src ptr, pop×3 (last popped bitmap no, FUN_004A3A50) → FUN_00402880(dst,dy,dx,srcPtr,src,…,0); ret 0. |
| 0x15 | `0x004852F0` | pop dstNo(FUN_004A3A50), pop size; resolve srcPtr, resolve dstPtr → FUN_00402B20(dst,src,size,dstNo); 9 → throw 指定されたビットマップ [%d] は存在しません (`0x0050FB24`); 10 → throw 格納先のサイズ [%d] ではイメージを取得できません (`0x00510668`); else ret 0. |

### Bitmap composite ops (all fatal-throw on validation codes, else ret 0)

| Op | Handler | Contract |
|----|---------|----------|
| 0x18 | `0x00485420` | pop×6; validators on 1st (FUN_004A3CC0), on 4th/6th (FUN_004A3A50), 5th (FUN_004A3B40) → FUN_00402BE0; 1 → throw 出力先ビットマップ [%d] は存在しません (`0x0051083C`); 2 → throw 出力元ビットマップ [%d] は存在しません (`0x00510808`); 3 → throw ピクセルモードには互換性がありません (`0x005107A8`). |
| 0x1A | `0x004856B0` | pop×6 → FUN_00402E40; codes: 1 → 格納先として指定されたビットマップ [%d] は無効 (`0x005108A8`); 2 → 参照元…無効 (`0x00510870`); 3 → ピクセルモードが一致していません (`0x00510A80`); 4 → 第一ベクトルマップ…無効 (`0x00510A38`); 5 → 第一ベクトルマップ…ベクトルマップではない (`0x005109A8`); 6 → 第二ベクトルマップ…無効 (`0x00510960`); 7 → 第二ベクトルマップ…ベクトルマップではない (`0x00510BA8`); 8 → 無効なエフェクトレベル [%d] (`0x00510B74`). |
| 0x1B | `0x00485820` | pop×4 → FUN_00402F90; 1/2 as 0x1A; 3 → サイズ又はピクセルモードが一致していません (`0x00510B10`); 4 → 無効なグラデーションタイプ [%d] (`0x00510ADC`); 5 → 無効なエフェクトレベル (`0x00510B74`). |
| 0x1C | `0x00485910` | pop×10 → FUN_00403150; 1/2 as 0x1A; 5 → 無効な出力範囲 [%d,%d] (`0x00510CD0`); 6 → 無効な参照範囲 [%d,%d] (`0x00510CA4`); 8 → ピクセルモード不一致 (`0x00510A80`). |
| 0x1E | `0x00485B80` | pop×8 → FUN_00403750; 1 → 転送先ビットマップ [%d] は無効 (`0x00510D8C`); 2 → 転送元ビットマップ [%d] は無効 (`0x00510D5C`). |
| 0x1F | `0x00485C70` | pop×6 → FUN_00403820; 1 → 出力先ビットマップ [%d] は無効 (`0x00510D2C`); 2 → 複写元ビットマップ [%d] は無効 (`0x00510CFC`); 3 → 無効な複写範囲 [%d,%d] (`0x00510E70`). |

### Object motion (FUN_0049C6B0 / FUN_0049C7A0 — return 2, async wait)

All five pop the effect handle last-pushed…first-popped order with FUN_004A3AB0 on the effect handle and
FUN_004A3CC0 on the priority word; shared errors: FUN_0049C6B0 → −0x7FFFFFFF throw 無効なフレームレート
[%d] (`0x00510030` — string shared with 0x02; the fade/move path reuses it), −1 throw 無効なオブジェクト
ハンドル (`0x00510E44`); FUN_0049C7A0 → 0x80000001 → `0x00510030`, 0x80000002 → `0x00510DE8`, 0xFFFFFFFF
→ `0x00510E44`. Success returns **2** (async wait), matching TE §5 async model.

| Op | Handler | Pops |
|----|---------|------|
| 0x20 | `0x00485D70` | 5 words + effect; FUN_0049C6B0(th, obj,0,0,0,0, prio,fade,…,0, dur, eff) |
| 0x21 | `0x00485F80` | 8 words + effect; same, mode 1 |
| 0x22 | `0x00485E70` | 6 words + effect; FUN_0049C6B0 mode 0 with extra slot |
| 0x23 | `0x004860B0` | 9 words + effect; FUN_0049C6B0 mode 1 with extra slot |
| 0x24 | `0x004861F0` | 11 words + effect; FUN_0049C7A0 |

### Object state

| Op | Handler | Contract |
|----|---------|----------|
| 0x30 | `0x004867A0` | pop×2 → FUN_0046BFA0; 0 → throw 無効なオブジェクトハンドル (`0x00510E44`). |
| 0x31 | `0x004867E0` | pop×2 → FUN_0046BFB0; 0 → throw `0x00510E44`. |
| 0x33 | `0x00486870` | pop×3 → FUN_0046BFE0; 0 → throw `0x00510E44`. |
| 0x36 | `0x00486960` | pop×3 → FUN_0046C050; 0 → throw `0x00510E44`. |
| 0x38 | `0x00486A00` | pop×4 → FUN_0046C0A0; 5 → throw サポートされていないパラメータ番号 [0x%.8X] (`0x00510F30`); 0xFE → throw 設定対象パラメータ [0x%.8X] の引数… (`0x00510ED8`); 0xFF → throw `0x00510E44`. |
| 0x3A | `0x00486B20` | pop prio, pop eff(FUN_004A3AB0) → FUN_0046C0D0; 0xFF → throw `0x00510E44`. |
| 0x3C | `0x00486B70` | pop×2 → FUN_0046C0E0; 1 → throw 指定されたディスプレイオブジェクトは仮想オブジェクトです (`0x00510E9C`); 2 → throw 指定されたビットマップ [%d] は無効です (`0x005110C0`); 0xFF → throw `0x00510E44`. |
| 0x3D | `0x00486C00` | pop → FUN_0046C100(&out, v); ok → push out, ret 0; else throw `0x00510E44`. |

### Background engine

| Op | Handler | Contract |
|----|---------|----------|
| 0x40 | `0x00486C90` | pop → FUN_0046C1C0; 0 → throw 指定されたビットマップ [%d] は存在しないか、背景には使用できません (`0x00510FD8`). |
| 0x41 | `0x00486D00` | pop×3 (1st popped FUN_004A3CC0) → FUN_0046C1D0; 0 → throw 指定されたビットマップ [%d,%d] のいずれかは存在しないか… (`0x005111E0`). |
| 0x42 | `0x00486D90` | pop×6 → FUN_0046C1E0; 1 → throw 背景（Sモード）に対して無効な表示座標 [%d,%d] (`0x00511198`); 2 → throw 指定されたビットマップ [%d,%d,%d,%d] のいずれか… (`0x00511138`). |
| 0x44 | `0x00487000` | pop count, resolve arr, pop v → copy min(count,32) dwords → FUN_0046C230(v,arr,count); 1 → throw 無効なビットマップ数 [%d] (`0x0050FDB4`); 2 → throw 指定されたビットマップ [ … ] の中に無効もしくは背景として表示できないものが含まれています (`0x005112CC` + `%s%d , ` list build). |
| 0x45 | `0x00487130` | pop×5 (2nd popped FUN_004A3CC0) → FUN_0046C240; 1/3/5 → throw ビットマップ [%d] は存在しません (`0x0050FB24`); 2/6 → throw スクリーンサイズと一致していません (`0x00511238`); 4 → throw ベクトルマップではない、或いはスクリーンサイズと一致していません (`0x005113D8`). |
| 0x46 | `0x00487230` | pop×3 (1st FUN_004A3CC0) → FUN_0046C260; 1 → `0x0050FB24`; 2 → `0x00511238`; 3 → 無効なグラデーションタイプ (`0x00510ADC`). |
| 0x47 | `0x004872E0` | pop×4 (1st FUN_004A3CC0) → FUN_0046C270; 1 → `0x0050FB24`; 2 → `0x00511238`; 3 → ベクトル＆ディスタンスマップ [%d] は存在しません (`0x00511394`); 4 → …ではない、或いはスクリーンサイズとピクセル数が一致し… (`0x00511318`); 5 → `0x00510ADC`; 6 → 指定された波紋 [%d] は登録されていません (`0x005112E8`); 7 → 波紋 [%d] はベクトル＆ディスタンスマップ [%d] に適合しません (`0x00511508`). |
| 0x48 | `0x00487400` | pop×5 → FUN_0046C290; 1 → `0x0050FB24`; 2 → 無効な参照範囲 [%d,%d] (`0x005114DC`). |
| 0x49 | `0x004874E0` | pop×3 → FUN_0046C2B0; 1 → `0x0050FB24`; 2 → 無効な伸縮倍率 [%d] (`0x00510C38`). |
| 0x4A | `0x00487570` | pop×5 → FUN_0046C2C0; 1 → 表側ビットマップ [%d] は存在しないか… (`0x00511490`); 2 → 裏側… (`0x00511440`); 3 → 無効なスタイル [%d] (`0x005115F8`); 4 → 無効な連動状態 [%d] (`0x005115D0`). |
| 0x4C | `0x00487650` | pop×2 → FUN_0046C3E0; ret 0. |
| 0x4D | `0x00487680` | push thunk_FUN_00445720(); ret 0. |

### Sprites

| Op | Handler | Contract |
|----|---------|----------|
| 0x51 | `0x004876E0` | pop h → FUN_004A1CB0(h); FUN_00477460(h)≠0 → throw 指定されたスプライトには協調しているプロシージャが存在します (`0x00511554`); FUN_0046C0F0(h)==0 → {FUN_0046F200(1); FUN_0046C410(h); FUN_0046F220(1); 0 → throw 無効なスプライトハンドル (`0x0051016C`)}; ≠0 → throw 指定されたスプライトにはオーナーが存在します (`0x005116B8`). (op-bracket around delete) |
| 0x55 | `0x00487810` | pop×2 → FUN_0046C5A0; 1 → 無効なビットマップ [%d] (`0x00511668`); 2 → スクリーンサイズのグレイスケールではありません (`0x00511620`); 0xFF → throw `0x0051016C`. |
| 0x59 | `0x00487BD0` | pop×12; FUN_004A3AB0/FUN_004A3CC0/FUN_004A3B40 on 1st/2nd/3rd → FUN_0046C470(13 args); 1 → `0x00511668`; 8 → 無効な伸縮倍率 [%d,%d] (`0x00511724`); 0xFF → throw `0x0051016C`. (transform, 1.66+) |
| 0x5A | `0x00487D80` | pop×10; FUN_004A3AB0/FUN_004A3CC0/FUN_004A3B40/FUN_004A3CC0 → FUN_0046C4A0; 1 → ビットマップ [%d,%d] のいずれかが無効です (`0x00511780`); 2 → フィルタリング用ビットマップ [%d] は不適切です (`0x005116E8`); 0xFF → `0x0051016C`. (wipe, 1.66+) |
| 0x5B | `0x00487F10` | pop×10; FUN_004A3A50×2/FUN_004A3D60/FUN_004A3AB0 → FUN_0046C4D0; 1 → `0x00511668`; 2 → ビットマップ [%d] はスプライトとしては表示できません (`0x005118BC`); 3 → ベクトル＆ディスタンスマップ…無効 (`0x00511870`); 4 → …ではない、或いはビットマップ [%d] とサ… (`0x005117F0`); 5 → 無効なディスタンスの最大値 [%d] (`0x005117B8`); 6 → `0x005112E8`; 7 → `0x00511508`; 0xFF → `0x0051016C`. (ripple, 1.66+) |
| 0x5D | `0x00488550` | pop×20; FUN_004A3A50/FUN_004A3D10/FUN_004A3B40/FUN_004A3CC0/FUN_004A3AB0 → FUN_0046C540; 1 → `0x00511780`; 2 → サイズ／ピクセルモードが一致しません (`0x00511988`); 8 → 無効な投射スケール [%d] (`0x0051195C`); 0xFF → `0x0051016C`. **Vendor-only (no port registration).** |

### Filters

| Op | Handler | Contract |
|----|---------|----------|
| 0x66 | `0x004889C0` | pop×7; FUN_004A3AB0 on 1st, FUN_004A3CC0 on 2nd → FUN_0046C610; 1 → 無効なビットマップ番号 [%d] (`0x00511A74`); 2 → グレイスケールではありません (`0x0051091C`); 3 → スクリーンサイズではありません (`0x00511A34`); 0xFF → throw 無効なフィルターハンドル (`0x005118F4`). |

### Map engine

| Op | Handler | Contract |
|----|---------|----------|
| 0x74 | `0x00488C60` | pop×2 → FUN_0046C730; 0 → throw 無効なマップハンドル (`0x005119D4`). |
| 0x75 | `0x00488CA0` | pop×7; FUN_004A3AB0/FUN_004A3CC0/FUN_004A3B40/FUN_004A3A50 → FUN_0046C740; 1 → ビットマップ [%d] は指定されたマップオブジェクトに適合しません (`0x00511B38`); 0xFF → `0x005119D4`. |
| 0x76 | `0x00488DC0` | pop×5 → FUN_0046C760; 2 → 無効なビューサイズ [%d,%d] (`0x00511B04`); 3 → 無効なチップサイズ [%d,%d] (`0x00511AD4`); 0xFF → `0x005119D4`. |
| 0x78 | `0x00488E90` | resolve arr, pop×3 → FUN_0046C780(v3,v2,v1,arr); 4 → 無効な地形情報幅 [%d,%d] (`0x00511AA4`); 0xFF → `0x005119D4`. |
| 0x79 | `0x00488F30` | pop×6 → FUN_0046C7A0; 5 → 無効なマップ表示座標…マップ座標 [%d,%d], チップ座標 [%d,%d] (`0x00511C20`); 0xFF → `0x005119D4`. |
| 0x7A | `0x00489000` | pop×2 → FUN_0046C7C0; 6 → 指定されたオブジェクトは初期化が完了していません (`0x00511BE8`); 0xFF → `0x005119D4`. |

### Windows

| Op | Handler | Contract |
|----|---------|----------|
| 0x84 | `0x00489220` | pop×2 → FUN_0046CD00; 0 → throw 無効なウィンドウハンドル (`0x00511CA0`). |
| 0x85 | `0x00489260` | pop×7; FUN_004A3AB0/FUN_004A3CC0×2/FUN_004A3B40 → FUN_0046CB80; 0 → throw `0x00511CA0`. |
| 0x89 | `0x004894E0` | pop v, resolve dst → FUN_0046CBE0(dst,v); 0xFFFFFFFF → throw `0x00511CA0`; else push (result==0), ret 0. |

### Text

| Op | Handler | Contract |
|----|---------|----------|
| 0x90 | `0x00489530` | pop×4, resolve s, pop v → FUN_0049BE40(…, s, …, 1, 0, 0, −1); −0x7FFFFFFF → throw 指定されたウィンドウにはフォントが設定されていません (`0x00511F38`); −1 → `0x00511CA0`; else **ret 2** (async text wait). |
| 0x91 | `0x004895C0` | pop×2 → FUN_00437EE0; −0x7FFFFFFC → 無効なモード [%d] (`0x00511F10`); −0x7FFFFFFB → 無効なプライオリティ [%d] (`0x00511EE0`). |
| 0x94 | `0x00489660` | pop → thunk_FUN_00438660; ret 0. |
| 0x95 | `0x00489680` | pop, pop w(FUN_004A3970) → thunk_FUN_00438670(w,v); ret 0. |
| 0x96 | `0x004896B0` | pop, pop w(FUN_004A3970) → thunk_FUN_00438690(w,v); ret 0. |
| 0x97 | `0x004896E0` | pop×2 → thunk_FUN_004386B0; ret 0. |
| 0x9E | `0x004898E0` | pop×2 → FUN_00438090; 0x80000001 → 無効な文字数 [%d] (`0x00511FA0`); 0x80000002 → `0x00511668`; 0x80000003 → ビットマップ [%d] は適合しません (`0x00511F70`). |
| 0x9F | `0x00489970` | pop → thunk_FUN_00437ED0; ret 0. |

### Menu

| Op | Handler | Contract |
|----|---------|----------|
| 0xA0 | `0x00489990` | pop×7 (resolve s in slot 6) → FUN_0049C070; 0xFFFFFFFF → `0x00511CA0`; 0x80000001 → 無効な項目数 [%d] (`0x005120AC`); 0x80000002 → 無効な初期選択項目番号 [%d] (`0x0051207C`); 0x80000003 → 無効な縦列数 [%d] (`0x00512054`); 0x80000004 → `0x00511F38`; else **ret 2**. |
| 0xA1 | `0x00489AB0` | pop×6 (resolve s) → FUN_0049C170; 0x80000001 → `0x005120AC`; 0x80000003 → `0x00512054`; 0xFFFFFFFF → `0x00511CA0`; else ret 0. |
| 0xA2 | `0x00489D60` | FUN_00489B90(th, 1); ret 0. (select-with-bitmaps, variant 1) |
| 0xA3 | `0x00489D80` | FUN_00489B90(th, 0); ret 0. (variant 0) |
| 0xA4 | `0x00489D90` | pop×2 → thunk_FUN_004427C0; ret 0. |
| 0xA5 | `0x00489DC0` | pop → thunk_FUN_004427B0; ret 0. |
| 0xA6 | `0x00489DE0` | pop×4 → FUN_0046D440; ret 0. |
| 0xA7 | `0x00489E20` | resolve s, pop v → FUN_0046D450(v,s); 0 → throw `0x00511CA0`; else ret 0. |

### Select require / icon / panel / sub-object

| Op | Handler | Contract |
|----|---------|----------|
| 0xAF | `0x00489E60` | pop → FUN_0046D460; ret 0. |
| 0xB0 | `0x00489E80` | pop×7 (resolve ×2) → FUN_0049C3E0; 0x80000001 → 無効なアイコン数 [%d] (`0x00512174`); 0x80000002 → 無効なフォーカスモード [%d] (`0x00512144`); 0x80000003 → 指定されたビットマップの中に無効なものが含まれています (`0x0051210C`); 0xFFFFFFFF → `0x00511CA0`; **else ret 2**. |
| 0xB1 | `0x00489F80` | pop×7 (resolve ×2) → FUN_0049C510; same code table as 0xB0 (incl. `0x0051210C` at 0x80000003). |
| 0xB4 | `0x0048A080` | resolve s, pop×2 → FUN_0049C640(v2,v1,s); −0x7FFFFFFF → `0x00512174`; −1 → `0x00511CA0`; else ret 0. |
| 0xB5 | `0x0048A110` | resolve s, pop n; n−1 < 0x40 (1..64) else `0x00512174`; alloc n×0x10 (FUN_004C8E7B), fill {a,b,c,−1} nodes from resolve dest → FUN_0049C640(v2,n,arr) → free; −1 → `0x00511CA0`; ret 0. |
| 0xB6 | `0x0048A220` | resolve s, pop v → push FUN_00477C40(v,s,th); ret 0. |
| 0xB7 | `0x0048A260` | resolve s, pop v → push FUN_00477CE0(v,s,th); ret 0. |
| 0xB8 | `0x0048A2A0` | pop → push FUN_004774B0(v,0); ret 0. |
| 0xB9 | `0x0048A2D0` | pop → push thunk_FUN_00477370(v); ret 0. |
| 0xBA | `0x0048A2F0` | resolve s, pop v → push FUN_00477790(v,s,th); ret 0. |
| 0xBD | `0x0048A360` | pop v, resolve s → push FUN_00477B30(s,v); ret 0. |
| 0xBE | `0x0048A390` | pop v, resolve s → push FUN_00477B60(s,v); ret 0. |

### Vendor-only image / tone-curve / encode block (0xC0-0xCF; ported: 0xC1-0xC3 2026-10-11, 0xC6/0xC7 2026-10-15, 0xC8/0xCE/0xCF 2026-11-28 — 0xC0/0xCA/0xCC/0xCD served by unaudited upstream handlers)

Bitmap-manager image ops sharing `0x0050F048` (指定されたファイル [%s:%s] は存在しません) and the
0x8000000X error family. All ret 0 on success. 2026-10-11: `0xC1`/`0xC2`/`0xC3` ported as
`Opcode_Gfx0_BmpNameFree`/`Opcode_Gfx0_BmpMirrorCopy`/`Opcode_Gfx0_BmpHalve` (GEN_1_669) —
contracts pinned below; `ArcMgr_EntryNameFor` added to `arc.c` for `0xC1`; `MSG_REF_BMP_TOO_SMALL`
and `MSG_BAD_DIRECTION` added to `msg.h`.

| Op | Handler | Contract |
|----|---------|----------|
| 0xC0 | `0x0048A3F0` | resolve ×2, pop bmpNo(FUN_004A3A50) → FUN_004022D0(bmp,s2,s1); −0x7FFFFFF3 (0x8000000D) → 指定されたファイル…はBG形式ではありません (`0x005120D4`); −1 → `0x0050F048`. (BG-format file load: a 0x30-byte entry header, w/h nonzero, bpp ∈ {8, 0x18, 0x20}, planes ≤ 1, `FUN_004024b0` probe, `FUN_00402bc0` body decode — undecoded) |
| 0xC1 | `0x0048A4A0` | resolve ×3 (push order out, name, arc) → push FUN_00402410(out, name, arc): walk the archive's entries comparing the name (loose compare); a match copies the **stored entry name** to out and pushes 0 (taken); no match pushes 1 (free); the archive failing to open formats `"#%03d"` into out from an unpinned register and pushes 0 (port: buffer untouched, push 1-free — documented divergence). NOT a BG-format check (the census gloss was wrong). Port `BmpNameFree` ✓ |
| 0xC2 | `0x0048A4E0` | push dst, src, dir (pop dir, src, dst) → FUN_00406110(dst,src,dir): recreate dst with src's (w, h, mode) then dir 0 = horizontal mirror (per-pixel backwards walk within each row), dir 1 = vertical flip (whole rows bottom-up) — pinned from disassembly; dir ∉ {0,1} → 無効な方向 [%d] (`0x005121D8`); src missing → `0x005121FC`; dst create fail → `0x00512230`. Port `BmpMirrorCopy` ✓ |
| 0xC3 | `0x0048A5A0` | push dst, src (pop src, dst) → FUN_00405C30: src must exist and have w, h > 1 (else 参照元に指定されたビットマップ [%d] は小さすぎます `0x005121A0`); recreate dst at ((w+1)/2, (h+1)/2, src mode); copy only when the mode is 1 or 2 (other modes leave the copy out silently), as the 2x2 box average `pavgb(pavgb(tl, bl), pavgb(tr, br))` per byte (`FUN_0041dd60`); an odd width reads the next row's first byte (packed rows). Port `BmpHalve` ✓ |
| 0xC6 | `0x0048A7A0` | pop size, resolve name2, resolve name1, resolve desc (push order desc, name1, name2, size) → `FUN_00402090` (regcall: ECX=name1, EDX=name2; stack desc, size): the desc word must be a raw-image header whose bpp `u16@+4` ∈ {8,16,24,32,48} (`FUN_00401fd0`, 32 further switching on `u16@+8` — always valid); invalid → push 0. Valid → `FUN_00458300` (DCPrlddDtMngr, head `DAT_0058d8a0`, list `DAT_0058d8b4`): if (name1,name2) — case-folded via `FUN_004a04a0`+`FUN_004a05c0` — is already pending → push 1; else LIFO-push node {strdup(name1), strdup(name2), memcpy(desc, size), size, next} → push 0. NOT a decode-worker request (earlier gloss); it is a producer end of a named raw-blob channel. (Push polarity corrected 2026-11-28: the wave's test pins created→0, already-pending→1 — this row had them inverted.) Port `Opcode_Gfx0_DataRegister` / `Loader_DataRegister` ✓ (ops_gfx0.c:3710) |
| 0xC7 | `0x0048A7F0` | pop v(remove), resolve name2, resolve name1, pop bmpNo(FUN_004A3A50) (push order bmp, name1, name2, remove) → `FUN_004020C0(bmp, name2arg, name1arg, v)`: look (name1, name2) up in the pending channel (`FUN_004583e0`, no remove) → else in the loader file cache (`FUN_00440d20`→`FUN_0044d360`, MRU refresh) → miss = −1; hit → copy blob out and parse into the slot (`FUN_00402790`: bpp switch, `u16@+6`==1 → RLE plane-delta decode `FUN_004064b0` first, `u16@+0xA`==1 → palette at +0xC/+0xE, then `FUN_00402880` create; 1 = bad header, 2 = create fail → −0x7FFFFFFC / −0x7FFFFFF8); on success with `remove` and a channel hit → insert into the file cache (`FUN_00440d00`→`FUN_0044d250`, budget `+0xC`, LRU evict) and drop the node. Stub pushes (result==0). Port `Opcode_Gfx0_DataLoad` via `Loader_DataLookup`/`Loader_CacheLookup`/`BmpOp_PutRaw`/`Loader_CacheAdd` ✓ (2026-10-15) |
| 0xC8 | `0x0048A850` | pop×18 → FUN_00405B90; −0x7FFFFFF7 (0x80000009) → 生成先に指定されたビットマップ [%d] は無効です (`0x00512338`); −0x7FFFFFF6 (0x8000000A) → `0x005121FC`. (Codes corrected 2026-11-28 — the row had −0x7FFFFFF9/−0x7FFFFFFA.) Port `Opcode_Gfx0_MeshBlit` ✓ (ops_gfx0.c:3712 — faithful stub: the mesh subsystem is not ported; the two fatals pin) |
| 0xCA | `0x0048A9F0` | pop×2 → FUN_00405CC0; −0x7FFFFFF9 → `0x00512230`; −0x7FFFFFFA → `0x005121FC`. |
| 0xCC | `0x0048AA70` | resolve s, pop v → FUN_00405FB0(v,s); 0x8000000F → 登録先に指定されたトーンカーブの識別番号 [%d] は無効です (`0x005122FC`); 0x80000010 → …経由座標の中に無効なものが含まれています (`0x005122A0`). |
| 0xCD | `0x0048AAF0` | pop×8 → FUN_00405FE0; 0x80000009 → `0x00512230`; 0x8000000A → `0x005121FC`; 0x8000000F → 無効なトーンカーブの識別番号 [%d] (`0x00512264`); 0x80000011 → ピクセルモードはサポートされていません (`0x00512420`); 0x80000013 → エフェクトモード [%d] はサポートされていません (`0x005123E4`); 0x80000014 → 無効なカラーフィルムの混合レベル [%d] (`0x005123A8`); 0x80000015 → 無効なモノクロイメージの混合レベル [%d] (`0x0051236C`). |
| 0xCE | `0x0048AC50` | pop×3, resolve ×2 → FUN_00406260(s2,s1,v3,v2,v1); 0x80000017 → 無効な形式 [%d] (`0x005124B8`); 0x80000006 → ピクセル数が多過ぎます (`0x005124DC`); 0x80000008 → 必要なメモリが確保できませんでした (`0x00512468`); 0x8000000A → `0x005110C0`; 0x80000011 → `0x00512420`; 0x80000018 → 無効なパラメータ [%d] (`0x0051248C`); 0xFFFFFFFE → エンコードに失敗しました (`0x00512598`); 0xFFFFFFFF → 想定外のエラー (`0x00512578`). (encode/save) |
| 0xCF | `0x0048AD80` | pop×2, resolve ×2 → FUN_00406440(s2,s1,v2,v1); ret 0. The parallax pack — NOT a tone-curve apply (corrected 2026-11-28): push order `dest, desc, x, y` (the flat tree's operand math was wrong; the wave's test pins the order); no push. Port `Opcode_Gfx0_PackParallax` ✓ (ops_gfx0.c:3717) |

### Knobs / groups

| Op | Handler | Contract |
|----|---------|----------|
| 0xDF | `0x0048B1F0` | pop → FUN_0046DDA0; 0 → throw 無効なノブハンドル (`0x005125E0`); else ret 0. |
| 0xE0 | `0x0048B220` | push thunk_FUN_00449660(); 0 → throw これ以上、グループオブジェクトを生成する事は出来ません (`0x005126B8`); ret 0. |
| 0xE1 | `0x0048B250` | pop → FUN_0046D5C0; 0 → throw 無効なグループハンドル (`0x00512690`); else ret 0. |
| 0xE8 | `0x0048B320` | pop×4 → FUN_0046D600; 4 → 指定されたオブジェクトにはオーナーが存在します (`0x00512548`); 1 → `0x00510E44`; 3 → 自分自身をグループに登録することはできません (`0x00512660`); 0xFFFFFFFF → `0x00512690`. |
| 0xE9 | `0x0048B3B0` | pop×2 → FUN_0046D670; 1 → `0x00510E44`; 2 → 指定されたオブジェクトはグループに登録されていません (`0x005127CC`); 0xFFFFFFFF → `0x00512690`. |

### Movie / draw targets

| Op | Handler | Contract |
|----|---------|----------|
| 0xF0 | `0x0048B410` | pop×4 (two ignored), resolve s; guard count>0 && v1>0 else throw 無効な動画ウィンドウサイズ [%d,%d] (`0x00512794`); FUN_004710F0(0,s) retry loop — each miss sprintf 指定された動画ファイル [%s] は存在しません (`0x00512764`) + FUN_00470590; FUN_0049A060(&out,0,s) → push (ok ? out : 0); ret 0. |
| 0xF8 | `0x0048B7A0` | No Ghidra function (mid-function entry); disasm: `CALL FUN_004A1C20; XOR EAX,EAX; RET` — clear target, ret 0. |
| 0xFA | `0x0048B7B0` | pop → FUN_004A1C50; 0 → throw 指定されたハンドルは無効、若しくはスプライトハンドルではありません (`0x00512720`); ret 0. |
| 0xFB | `0x0048B7E0` | pop → FUN_004A1CB0; 0 → throw 指定されたハンドルが示すオブジェクトは登録されていません (`0x00512860`); ret 0. |
| 0xFC | `0x0048B810` | push FUN_004A1D00(); ret 0. |
| 0xFD | `0x0048B830` | pop → FUN_004A1D90(&out,v); ok → push out; else throw 無効なターゲット番号 (`0x00512838`). |

### Port cross-check (`src/vm/ops_gfx0.c` table, `Vm_FillTable(vm_optable_90, …)`)

- Every port-registered open op matches a vendor slot; zero operand-order deltas
  (re-measured 2026-11-28: the wave's family test drives `0x92 0xC1 0xC2 0xC6-0xC8 0xCE 0xCF`).
- **0 vendor-only after the 2026-11-28 wave.** `0xC8`/`0xCE`/`0xCF` landed with the wave
  (`MeshBlit`/`EncodePicture`/`PackParallax`, contracts above); `0xC6`/`0xC7` were ported
  2026-10-15 as the named raw-blob channel — `Loader_DataRegister`/`Loader_DataLookup` in
  `src/core/loader.c` — after the decode-worker gloss was disproven: `FUN_00458450` is the
  atexit destructor's drain, not a frame pump; `0x5D`/`0xC0`/`0xCA`/`0xCC`/`0xCD` are served by
  upstream handlers this tree never audited (`SpriteSetProjected3D`, `BmpCreateLikeFile`,
  `FitBicubic`, `ToneCurveRegister`, `ToneCurveApply`, ops_gfx0.c:3620/3704/3713-3715) — the
  vendor contracts of those five remain to be checked. (`0x92`, `0xC4`, `0xC5` were registered
  earlier, gated GEN_1_669 — `Transition_Engine.md` §12a.)
- Port gen splits confirmed in vendor slots: `0x17` (1.494+ BmpSetMode), `0x59/0x5A/0x5B` triple
  renumber 1.58→1.64→1.66, `0x87` SetFont(≤1.64)/SetPunch(1.66+), `0x8A-0x8D` moved to Grp1/Grp2 at
  1.66, `0xF4` SeqLoadSync(1.69.451)/SeqLoad(1.69.472+). Vendor subtable has a single body per slot per
  build; the 1.58/1.64 bodies are gone in 1.669 (consistent with the settled renumbering).
- Return-code legend additions: **ret 2** = async wait at 0x20-0x24 (FUN_0049C6B0/C7A0 motion arming),
  0x90 TextOut, and the 0xB0/0xB1 icon-select happy paths; all other handlers here ret 0 or fatal-throw.

Census: Grp0 61/187 → **187/187** (76 contracted + 111 closed this leg). Totals → **879/879**.
