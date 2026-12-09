# Platform Behaviors (Win32 integration surfaces)

Reverse-engineered from `amachoco.exe` (Ethornell BGI / あまいろショコラータ vendor build).
All addresses are static VAs verified in Ghidra 2026-09-22. `[INFERENCE]`/`[UNVERIFIED]` marked where noted.

This spec documents the engine's **non-core Win32 behaviors** that fall outside the opcode/subsystem
specs: process launching + elevation workarounds, drive probing, shell folders, system identity
queries, and the Add/Remove-Programs registry footprint.

---

## 1. Launch / elevation subsystem (`0x0047db60` cluster)

### 1.1 Admin gate — `FUN_0049cc10()` → int

```
FUN_0047a840(&osinfo);                    // OSVERSIONINFO fill (FUN_0047a840)
if (platform == VER_PLATFORM_WIN32_NT(2) && major > 4) {
    p = GetProcAddress(GetModuleHandleA("shell32.dll"), "IsUserAnAdmin");
    if (p) return p();
}
return 0;
```

- Dynamic `GetProcAddress` — no import-table entry (invisible to import census).
- True only when the process itself runs **elevated on NT5+**. [INFERENCE: on Vista+ `IsUserAnAdmin`
  == "has elevated token"; the vendor targets the XP-era meaning]

### 1.2 Token helpers

| Function | Semantics (decompiled) |
|---|---|
| `FUN_0049cc60` | `OpenProcessToken(GetCurrentProcess(), MAXIMUM_ALLOWED(0x02000000), &tok)` → duplicate (calls at `0x0049cc89` `[0x004f0338]`, `0x0049cca4` `[0x004f0024]`) → `CloseHandle(tok)`; returns dup token, 0 on any failure. Used where a token is **passed** to `CreateProcessWithTokenW`. |
| `FUN_0049ccf0` | same token acquisition, then `ImpersonateLoggedOnUser(dup)` (`0x0049ccfd` `[0x004f001c]`); on impersonate failure: `CloseHandle`, return 0. Used where the **current thread** must act as the desktop user. |
| `FUN_0049cd20(on)` | `EnablePrivilege`: `LookupPrivilegeValueA(NULL, "SeDebugPrivilege", &luid)` — name string `0x0050f140` — then `AdjustTokenPrivileges` with a 1-priv `TOKEN_PRIVILEGES` (16 bytes, `0x0049cd73` push 0x10); `on` selects SE_PRIVILEGE_ENABLED via the `NEG/SBB/AND 2` idiom (`0x0049cd64..0x0049cd70`). |
| `FUN_0049cdc0` | Desktop-user account name: `GetShellWindow` → `GetWindowThreadProcessId` → `OpenProcess(MAXIMUM_ALLOWED)` → `GetUserObjectSecurity` ×2 (size query + read) → `GetSecurityDescriptorOwner` → `IsValidSid` → `LookupAccountSidW` ×2 → returns shell user's name (converted to ANSI via `FUN_0049fbe0`). Throws C++ exceptions (`DAT_00522568`) on every failure path. |

### 1.3 Drive/media presence — `FUN_0046f580(wchar *path)` → BOOL

Caller passes a path; the function takes the drive prefix:

1. Lowercase copy (`__wcslwr`), require `[a-z]` + `:` (`0x0046f5f9` range check `0x61..0x7a`).
2. Per-letter cache `DAT_0053e52c['x'*4]` — if a cached entry exists, skip re-probing.
3. `CreateFileW(L"\\\\.\\X:", GENERIC_READ(0x80000000), FILE_SHARE_READ, ...)` then
   `DeviceIoControl(0x002D4800)` = **`IOCTL_STORAGE_CHECK_VERIFY`** → true if the device answers.
4. Fallback: `SetErrorMode(SEM_FAILCRITICALERRORS=1)`; `GetVolumeInformationW(L"X:\\",...)`; restore mode.
5. `\\` UNC prefix → **true** without probing.

This is a **media-presence probe** (removable/DVD drive ready check), not a volume-serial DRM check.
Its only decoded caller is the launcher retry loop (`0x0047dcf8`) — see §1.5.

### 1.4 Open URL/document — `FUN_0047dee0(char *pathA)` → bool

```
if (IsUserAnAdmin())                        // FUN_0049cc10
    tok = FUN_0049ccf0();                   // dup + ImpersonateLoggedOnUser
FUN_0049fb60(pathW, pathA);                 // ANSI→WIDE (SJIS-aware)
h = ShellExecuteW(NULL, L"open", pathW, NULL, NULL, SW_SHOWNORMAL(1));
if (tok) { RevertToSelf(); CloseHandle(tok); }
return h >= 32;
```

Classic "run as the desktop user, not as admin" dance for URL/document opens.

### 1.5 Program launcher — `FUN_0047db60` (10 params, fastcall)

```
FUN_0047db60(outExitCode, exeA, paramsA, cwdA, show, errMsgA, flag7, wait, confirmQuit, waitMutex)
```

1. If `IsUserAnAdmin()`: `tok = FUN_0049cc60()`; if NT major > 5 (`FUN_0047a840`),
   resolve `CreateProcessWithTokenW` dynamically from advapi32.
2. Build command line: `FUN_004730c0(cmd, exe, 1, params)` with exe relative to game root
   `DAT_0053d0e0` when `exe == NULL`; CWD = `cwdA` or game root.
3. **Retry loop**:
   - `FUN_0046f580(cmdline)` — media probe (§1.3).
   - Launch: elevated → `CreateProcessWithTokenW(tok, ...)`; else `CreateProcessW(NULL, cmd, ...,
     CREATE_NO_WINDOW?0, ..., cwd, &si, &pi)`. `STARTUPINFOW.dwFlags = STARTF_USESHOWWINDOW`,
     `wShowWindow = show ? SW_SHOW(5) : 0`.
   - If `wait`: save cursor `FUN_004a6a20` / `FUN_004a6970` (busy cursor), `WaitForInputIdle`,
     pump `FUN_004a6860` (engine message pump) each 8 ms while `WaitForSingleObject(pi.hProcess)
     == WAIT_TIMEOUT`; `GetExitCodeProcess` → `outExitCode`; close handles; then
     **wait until mutex disappears**: `OpenMutexA(MUTANT_ALL_ACCESS(0x1f0001), 0, name@0x00540638)`
     — loop `Sleep(100)` while it still exists. Name buffer is zero at rest → **runtime-filled**
     (`[INFERENCE]`: the engine's own single-instance mutex, released by the child when it exits).
   - If launch failed and `errMsgA`: `FUN_00466530(hwnd, msg, NULL, MB_OKCANCEL|MB_ICONQUESTION(0x41))`
     → retry on OK; CANCEL → `FUN_004a4230("AREYOUSUREYOUWANTTOQUIT")` message-table lookup →
     `MessageBox(0x124)` → IDYES aborts. No `errMsgA`: silent fail. Non-retryable failure (confirmQuit==0):
     `MessageBox(MB_ICONINFORMATION)`.

Callers (`xrefs`): `0x004954d4` (Sys0.0xE2 opcode, §1.6), `0x0049538b`, `0x0049853b`, `0x0049712e`
`[UNVERIFIED containers: additional engine-side launches, e.g. updater/config tool]`.

### 1.6 Opcodes

| Opcode | Slot VA | Handler | Semantics |
|---|---|---|---|
| **Sys0.0xE2 ExecuteProgram** | `0x004FD2F0` | `FUN_004954a0` | pops 3 resolved args: `msg, params, exe` (pop order: msg first, exe last) → `FUN_0047db60(0, exe, params, 0, 1, msg, 1, 1, 0, 1)` — always waits for exit **and** mutex release, shows window, retry dialog on failure; pushes result. |
| **Sys0.0xE3 OpenURL** | `0x004FD2F4` | `FUN_004954f0` | pops 1 resolved path → `FUN_0047dee0(path)` (impersonated ShellExecuteW "open") → pushes bool. |
| **Sys0.0xFB GetSystemDir** | `0x004FD354` | `FUN_00495c50` | pops 1 resolved buf → `FUN_00471c60(buf, 0)` (§1.7, kind 0). |
| **Sys1.0x07 SystemString** | `0x004FD384` | `FUN_00495da0` | pops 1 resolved buf + idx → `FUN_00499430(buf, idx)`: copies 2 dwords from 5-entry table `DAT_00526b1c[idx*8]`; table is **all `0xFFFFFFFF` at rest** (booted empty, runtime-filled writer not decoded); idx ≥ 5 → push 0. |
| **Sys1.0x08 GetUserName** | `0x004FD388` | `FUN_00495dd0` | pops resolved buf → `GetUserNameA(buf, &len=0x101)`; no push (returns 0). **Corrected 2026-09-23**, proven 2026-09-24: raw slot bytes at 0x004FD388 = FUN_00495dd0, and its `CALL [0x004f0030]` resolves to **GetUserNameA** (ADVAPI32; PE import tables parsed from the file — OFT entry 0x00123f2a ↔ IAT 0x004f0030); 0x101 = UNLEN+1, the canonical GetUserNameA init. |
| **Sys1.0x09 GetComputerName** | `0x004FD38C` | `FUN_00495e00` | pops resolved buf → `GetComputerNameA(buf, &len=0x10)`. Same proof: `CALL [0x004f01a4]` = **GetComputerNameA** (KERNEL32, OFT 0x001234b2 ↔ IAT 0x004f01a4). |

### 1.7 Shell folders — `FUN_00471c60(char *outA, int kind)` → bool

`SHGetMalloc` + per-kind `CSIDL`:

| kind | CSIDL | folder |
|---|---|---|
| 0 | 0x24 | System (`SHGetFolderPathW`) |
| 1 | 0x10 | Fonts (`SHGetSpecialFolderLocation` + `SHGetPathFromIDListW`) |
| 2 | 0x02 | Programs |
| 3 | 0x05 | Personal (My Documents) |
| 4 | 0x26 | Windows |
| 5 | — | `FUN_00471bb0(out)` (separate probe, `kind 5`) |

**Elevation workaround** (fonts/programs/personal branches): if `IsUserAnAdmin()` → impersonate
shell user (§1.2); if the resolved path's prefix equals `SHGetSpecialFolderLocation(CSIDL 0x28)`
(Admin Tools) path via `_strncmp` and `EnablePrivilege(SeDebug)` succeeded → fetch desktop user's
account (§1.2 `FUN_0049cdc0`) and rebuild a `%s%s%s%s` composite path (`FUN_004a04a0`,
`FUN_00431cc0`, `FUN_00401f00`); `RevertToSelf` on exit.

Additional engine callsites of `FUN_00471c60`: `0x00465e0e`, `0x0046625e`, `0x0047ca06..0x0047d0b4`
(0x0047c/d region = path helpers), `0x0049369a`.

### 1.8 Registry footprint — Add/Remove Programs

Writer `FUN_0047bcf0` (5 params; callsites `0x0047bffd`/`0x0047c047`/`0x0047c08d`/`0x0047c0cd`):

- `FUN_0046f390(buf, L"%s\\%s" @0x0050f090, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall" @0x0050f488, keyname)` →
  `RegCreateKeyExW(HKEY_LOCAL_MACHINE(0x80000002), buf, ..., samDesired = 0x20006
  (KEY_SET_VALUE|KEY_QUERY_VALUE|KEY_WOW64_32KEY), ...)` — **32-bit view forced** (`IAT 0x004f0038`).
- Values written REG_SZ(1): **`Publisher`** (`0x0050f57c`), **`DisplayName`** (`0x0050f590`) —
  length computed as `(wcslen+1)*2`; ANSI args converted per value (`FUN_0049fb60`).
- Further `RegSetValueExW` callers: `0x0047e040/0x0047e0ca/0x0047e17a/0x0047e28e` (launch region —
  `[UNVERIFIED containers]`), `0x004a562f/0x004a5652` (window/WndProc region `0x004a56a0`), `0x0047d7e2`.

**Census resolution**: the ADVAPI32 cluster (LookupAccountSidW/ImpersonateLoggedOnUser/
AdjustTokenPrivileges/GetVolumeInformation*) is **not a disc/system-id DRM** — it is (a) the
elevation workaround set for ShellExecute/CreateProcess/special-folders, and (b) the
Add/Remove-Programs uninstall-entry writer. No volume-serial comparison was found on any decoded
path of this cluster.

---

## 2. Network (WININET) — HTTP fetch opcode

The engine has **exactly one** network consumer: a generic HTTP(S) GET with optional byte-range.

### 2.1 Core fetch — `FUN_00472c00(out, url, offset, size)` → int

```
InternetAttemptConnect(0)                      // fail → -1
hInet = InternetOpenA("Ethornell - BURIKO General Interpreter",  // agent s @0x00526a10
                      NULL, NULL, NULL, 0)     // fail → -1
hUrl  = InternetOpenUrlA(hInet, url, NULL, 0, INTERNET_FLAG_RELOAD(0x80000000), 0)  // fail → 1
if (size != 0) {                               // bounded/range read
    if (offset) InternetSetFilePointer(hUrl, offset, NULL, FILE_BEGIN, 0);
    ok = InternetReadFile(hUrl, out, size, &got);
    if (!ok || got == 0) return 2;
    return (got == size) ? 0 : 3;              // 3 = short read
}
if (offset) { close; return 3; }               // offset without size = invalid
// size == 0: chunked full download
total = 0;
while (InternetQueryDataAvailable(hUrl, &avail, 0, 0) && avail) {
    p = FUN_004c8e7b(avail);                   // operator new
    InternetReadFile(hUrl, p, avail, &got);
    ... append to output ...                   // decompiler shows thunk_FUN_004da1c4(p)
    total += got;
}
*out = total; return 0;
```

Return codes: `-1` = no connection / InternetOpenA failed; `0` = success; `1` = OpenUrl failed;
`2` = read failed; `3` = short read (or offset-without-size misuse).

### 2.2 Opcode — Sys1.0x31 (slot `0x004FD42C`)

Handler `FUN_004965d0`: pops 4 — `size` (int), `offset` (int), `url` (resolved), `out` (resolved) —
then `push FUN_00472c00(out, url, offset, size)`.

No other WININET import caller exists (`InternetOpenA`/`InternetOpenUrlA` each have exactly one
xref, both inside `FUN_00472c00`). Neighboring `0x00472xxx` functions are the **archive**
read/open dispatch (`FUN_004726f0` = archive-open with error codes 0x80000010/20/30/40 over
archive roots `DAT_0053d0e0`/`DAT_0053dd20`) — not network code. No raw sockets: the import
census has no WS2_32/WSOCK32.

---

## 3. GDI+ image codecs — Grp0.0xC4 load / Grp0.0xC5 save

The engine links the **GDI+ C++ wrapper** (RTTI: `.?AVGdiplusBase@Gdiplus@@`, `.?AVImage@Gdiplus@@`,
`.?AVBitmap@Gdiplus@@` @ `0x005280cc..0x0052812c`) and derives a file-image wrapper class from
`Gdiplus::Bitmap` (vtable `0x0050f220`, COL `0x0051c8fc` → TD `0x00528104`; 16-byte object:
`[0]` vtbl, `[4]` `GpImage*`, `[8]` status).

### 3.1 Load — `FUN_00474e90(out, pathA, fmtHint)` (Grp0.0xC4, slot `0x004FC278`)

- Handler `FUN_0048a640`: pops `fmt` (int), resolves `path` (ANSI), pops `bitmapId` (int) —
  arg mapping to `FUN_004a3a50(bitmapId)` object + wrapper `FUN_00474e90` `[INFERENCE on exact
  pop order]`.
- `FUN_00474e90`: converts path → wide (`FUN_0049fb60`), news the 16-byte wrapper
  (vtbl `0x0050f220`), `GdipCreateBitmapFromFile(pathW, &img)` (`0x00474f1a`, IAT `0x004f057c`),
  stores `img`/status.
- `FUN_00474df0(out, wrapper, fmtHint)`: `fmtHint -1` → `GdipGetImagePixelFormat`; engine ids:
  **1 = 0x0021808 PixelFormat24bppRGB, 2 = 0x0026200A PixelFormat32bppARGB, 3 = 0x0030803
  PixelFormat32bppRGB**, else -1 (unsupported).

### 3.2 Save — `FUN_004751b0(pathA, fmt, quality, bitmapId)` (Grp0.0xC5, slot `0x004FC27C`)

1. `FUN_00408c90(DAT_0053e96c, &info, bitmapId)` — engine **bitmap registry** lookup
   (`DAT_0053e96c` manager, returns bits ptr + dims + bpp).
2. Build `BITMAPINFOHEADER` (40 bytes, biPlanes 1, biBitCount = engine bpp,
   biSizeImage = w·h·bpp) → `GdipCreateBitmapFromGdiDib(&bmi, bits, &img)` → Gdiplus::Bitmap.
3. Encoder CLSID by MIME via `FUN_004750d0(&clsid, mime)` (scans `GdipGetImageEncoders` output;
   MIME strings static):

| fmt | MIME | file |
|---|---|---|
| 0 | `image/bmp` | BMP |
| 1 | `image/jpeg` | JPEG, with `EncoderParameters` {EncoderQuality `1D5BE4B5-FA4A-452D-9CDD-5DB35105E7EB`, ULONG, value = `quality` arg} |
| 2 | `image/gif` | GIF |
| 3 | `image/tiff` | TIFF |
| 4 | `image/png` | PNG |

4. `GdipSaveImageToFile(img, pathW, &clsid, params)`; wrapper dtor; status mapped to small ints
   (0 ok, 3 = engine err 0x80000003, ...).

**Feature identity**: in-engine bitmap objects can be (re)loaded from arbitrary GDI+ source files
and exported as BMP/JPEG/GIF/TIFF/PNG (engine-side screenshot save / image export surface).

---

## 4. MCI — CD-DA (CD audio) playback path

All 7 `mciSendCommandA` callsites live in one family (`0x004985a0..0x00498870`) — **CD digital
audio**, not movie/CD-ROM-file playback (movies run through the statically-linked DirectShow
stack, see §6).

### 4.1 Device open — `FUN_004985a0()` → bool

1. Idempotent: returns true if `mciId_00541408 != 0`.
2. Resolves the game root drive (archive roots `DAT_0053d0e0`, fallback `DAT_0053dd20` via
   `FUN_004a04a0`/`FUN_004a05c0`), then checks `DAT_0053deac[drive] == 5` (**DRIVE_CDROM** from
   `GetDriveType` table). Only a CD-ROM drive root gets `MCI_OPEN_SHAREABLE (0x200)`.
3. `mciSendCommandA(0, MCI_OPEN(0x803), MCI_OPEN_TYPE(0x2000) [ | SHAREABLE], {type="cdaudio"})`.
4. `mciSendCommandA(id, MCI_SET(0x80d), MCI_SET_TIME_FORMAT(0x400), {dwTimeFormat=MCI_FORMAT_MSF(0xA)})`.
5. Device id cached in `mciId_00541408`; failure → `FUN_00498710` (close/cleanup).

### 4.2 Command family

| Function | MCI op | Notes |
|---|---|---|
| `FUN_004987a0(track, wait)` | `MCI_PLAY (0x806)` | flags `MCI_FROM|MCI_TO (0xC)` or `+MCI_NOTIFY (0xD)`; from = `track`, to = `track+1` (MSF minutes); `DAT_0054140c` = last track. |
| `FUN_00498840` | stop/pause | `[INFERENCE: MCI_STOP or MCI_PAUSE — command id not decoded]` |
| `FUN_00498870(arg)` | status/query | called by the resolve-arg handler at `0x00492800` |
| `FUN_00498710` | `MCI_CLOSE` cleanup | also the open-failure path |

### 4.3 Opcodes (Snd0 subtable extends past its documented 30 slots)

| Opcode | Slot VA | Handler | Semantics |
|---|---|---|---|
| **Snd0.0x80** | `0x004FCD68` | `FUN_004927a0` | CD device open (`FUN_004985a0`). |
| **Snd0.0x81** | `0x004FCD6C` | `FUN_004927b0` | CD close (`FUN_00498710`). |
| Snd0.0x82 | `0x004FCD70` | — | slot empty (0). |
| Snd0.0x83 | `0x004FCD74` | — | slot empty (0). |
| **Snd0.0x84** | `0x004FCD78` | `FUN_004927c0` | pops `wait, track` → `FUN_004987a0(track, wait)` → push bool. |
| **Snd0.0x85** | `0x004FCD7C` | `FUN_004927f0` | CD pause/stop (`FUN_00498840`). |
| **Snd0.0x86** | `0x004FCD80` | `FUN_00492800` | pops resolved arg → CD status (`FUN_00498870`) → push. |

Slot VAs re-verified against the raw subtable dump `0x004FCD68..0x004FCD84`
(2026-09-23): `a0 27 49 00, b0 27 49 00, 0, 0, c0 27 49 00, f0 27 49 00,
00 28 49 00, 0` — an earlier revision misplaced `FUN_004927f0` at 0x83 and
left 0x85/0x86 unpinned.

**Feature identity**: legacy CD-DA BGM — `play track N` semantics (MSF from/to = single track).
For a DVD/ download release with no AUDIO_CD in the drive the open fails and the opcodes no-op
(false pushes).

---

## 5. Windows dialogs (resources 125 / 127)

### 5.1 Ext0.0x86 — product-key input modal

Host `FUN_00467330(outBufA, titleA, promptA, maxLen)` (`0x00484680` opcode wrapper → slot
`0x004FBD80`):

- Pops `int` (unused/reserved), `maxLen` (int, clamped ≤ 0x20), resolves `prompt`, `title`,
  `outBuf` `[INFERENCE on exact pop order]`.
- Pauses the engine (`FUN_00469f30(1)` render gate, `FUN_00499b20(1)` input, `FUN_004a5020`/`FUN_004a5070` perf),
  runs `DialogBoxParamW(hInst, MAKEINTRESOURCE(125), parent, proc=0x00466ef0)`, resumes.
- Default strings: title `0x0050e850` = **「プロダクトキーの入力」**, prompt `0x0050e868` =
  **「プロダクトキーを入力してください」** (Shift-JIS).

Dialog proc `0x00466ef0` (template **125**):

- `WM_INITDIALOG`: grabs 4 edit controls **0x419/0x41A/0x41B/0x41C**, subclasses each with
  `0x00466d70`; labels 0x41F/0x42F carry the (multiline `\n`-split) prompt;
  `EM_SETLIMITTEXT (0xC5)` = maxLen on all four edits; title = arg or default.
- `WM_COMMAND` IDOK **0x41D**: reads the four edits (≤ 0x20 chars each), converts W→A, joins with
  `'-'` into `outBufA` → `EndDialog(1)`; IDCANCEL **0x41E** → `EndDialog(0)`.
- `WM_CLOSE` restores the subclassed procs.

Serial shape = `XXXX-XXXX-XXXX-XXXX`; the opcode only collects the string (no validation in the
engine).

### 5.2 Modeless debug tuner (template **127**, proc `0x00467e40`)

`CreateDialogParamA(hInst, MAKEINTRESOURCE(127), 0, 0x00467e40)` at `0x00468290`:

- 5 trackbars **0x426..0x42A** (`TBM_SETRANGE` max `0x800000`, `TBM_SETPOS`, `WM_HSCROLL 0x114` →
  `TBM_GETPOS`), radio pairs **0x42B/0x42C, 0x430/0x431, 0x432/0x433, 0x434/0x435**
  (`BM_SETCHECK 0xF1`), close button **0x42D**.
- Custom message **0x8100** populates all controls from a 9-dword state array.
- Every change queues a `{idx, value}` node via `FUN_00467d90` onto a linked list (head +0x10,
  tail +0x14 of the dialog state object); drained by `FUN_00467de0`
  `[UNVERIFIED: engine-side consumer of the 9 parameter slots]`.

### 5.3 Remaining dialog hosts — RESOLVED 2026-09-22 (all templates decoded from `.rsrc`)

The six `DialogBoxParamA` sites are **launcher/installer UI modals**, not fatal-error boxes. Each
site picks a JP/EN template pair; every template was byte-decoded (DLGTEMPLATE/DLGITEMTEMPLATE,
plain items use WORD ids, EX templates use DWORD ids + full font block) and parsed:

| Site | Callsite | Template selection | Purpose |
|---|---|---|---|
| S1 | `0x0047d6ed` | **119 (0x77)** | Player registration |
| S2 | `0x0047da28` | **121 (0x79)** | List selection |
| S3 | `0x00467a1f` | **113 (0x71)** / **124 (0x7C)** by lang | Single-line text input |
| S4 | `0x00467d1d` | **114 (0x72)** / **126 (0x7E)** by EBX | Two-field input |
| S5 | `0x0046694e` | **109 (0x6D)** EDX==0 / **110 (0x6E)** EDX!=0 | Install-config (0x6E adds the 最小 radio) |
| S6 | `0x00466d17` | **111 (0x6F)** / **123 (0x7B)** EN | Progress (0x7B = Segoe UI EN twin) |

Per-template control inventories (class, title, id, geometry where captured):

- **0x6D** (0x80c000c0, 295×127, cdit=7, title "BURIKO General Interpreter Integrated Installer",
  9pt ＭＳ Ｐゴシック, plain): `Button` Install (default, id 1), `Button` 中止 (0x3F8),
  `Button` 戻る (0x3F2), `GroupBox` インストール構成 (0xFFFF), `Button` radio 標準 (0x3F0),
  `Button` radio 最大 (0x3F1), `Static` 説明文 (0x3EE).
- **0x6E**: same shell + `Button` radio 最小 (0x3EF) — cdit 8, 295×147.
- **0x6F** (JP) / **0x7B** (EN, Segoe UI 9pt w400): progress pair — `msctls_progress32` Progress1
  (0x3F6) / Progress2 (0x3F7), `Button` 中止 (JP) / Stop (EN) (0x3F8), `Static` 説明文 (0x3F5,
  EN twin = file-name line).
- **0x71** (JP) / **0x7C** (EN, Segoe UI): `Button` OK (0x3FA), `Edit` (0x3F9), `Button` Cancel
  (0x3FB).
- **0x72**: `Button` OK (0x3FE), `Button` Cancel (0x3FF), `Edit` (0x3FC), `Edit` (0x3FD),
  `Static` (0x400), `Static` (0x401) — two labeled input fields, 9pt ＭＳ Ｐゴシック.
- **0x7E** (plain, 0x80c800c0, 294×55, cdit=6): same id set as 0x72 (OK 0x3FE, Cancel 0x3FF,
  Edits 0x3FC/0x3FD at (20,25) and (135,25) 50×15, Statics 0x400/0x401 at (10,10)/(125,10)
  105×10) — the two Statics carry style +0x200 (vs 0x72's +0x000).
- **0x77** (plain, 0x80c000c0, 261×61, cdit=14, title 「名前/誕生日を入力して下さい」, 9pt ＭＳ
  Ｐゴシック): `Button` OK (id 1, default) at (210,35) 40×14; `Static` 姓 (0x40C) + `Edit`
  (0x407) at (22,10) 45×12; `Static` 名 (0x40E) + `Edit` (0x410) at (86,10); `Static`
  ニックネーム (0x40F) + `Edit` (0x413) at (182,10); `Static` 一人称 (0x411) + `Edit` (0x412) at
  (154,35); `Static` 誕生日 (0x40D) + `ComboBox` 月 (0x409, 42,35) + `Static` 月 (0x408) +
  `ComboBox` 日 (0x40A, 83,35) + `Static` 日 (0x40B). Edits style 0x50810080, combos
  0x50210003.
- **0x79** (231×103): `ListBox` (0x414), `Static` (0x415), `Button` OK (0x416), `Button`
  ｷｬﾝｾﾙ (0x417).
- **0x7D = resource 125** (§5.1, EX, 226×90, cdit=11, 「プロダクトキーを入力して下さい」):
  `Button` OK (0x41D, default, (65,68) 95×14), `Button` ｷｬﾝｾﾙ (0x41E), Edits **0x419/0x41A/0x41B/
  0x41C** (the four key groups), `Static` プロダクトキーを入力してください (0x41F), `Static`
  (0x42F), hyphen `Static` separators (0xFFFFFFFF). Control ids byte-match §5.1's proc
  `0x00466ef0` ✓.

Unused by these six sites (no `DialogBoxParam*` reference found): 108 (0x6C), 122 (0x7A),
132 (0x84). Format notes: plain templates' font block omits weight/italic/charset (3 fields:
pointsize WORD + nameSZ + face); item tails are zero-padded to WORD alignment (variable run
lengths, several dwords); MS Sans Serif default font is stored as `MS Shell Dlg` charset 1 in EX
blocks.
