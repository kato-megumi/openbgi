/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * ops_sys81.c - the "81 xx" second system-control instruction family
 *
 * The dispatcher appeared in 1.69 build 472 (TayutamaHD) with six opcodes;
 * the family filled up from 1.529 on (docs/dev/versions.md).  The conventions
 * are those of ops_sys.c: the trailing comment of a handler gives its stack
 * effect, the inputs in the order the script pushed them (the last one on
 * top), then the outputs; every handler returns scheduler code 0.  The
 * interface (o->vm.optable81, Vm_Optable81Init) is declared in vm.h.
 *
 * Several instructions of this family drove Windows-only features of the
 * original (WinInet, Direct3D shaders, touch input, the window border and
 * placement).  Where the host has no counterpart the handler only
 * stores the setting or answers "not available", as noted on each.
 */
#include "bgi/vm.h"
#include "bgi/error.h"
#include "bgi/waitobj.h"
#include "bgi/request.h"
#include "bgi/sys.h"
#include "bgi/msg.h"
#include "bgi/input.h"
#include "bgi/display.h"
#include "bgi/file.h"
#include "bgi/install.h"
#include "bgi/strutil.h"
#include "bgi/sysobj.h"
#include "bgi/sysobj/database.h"
#include "bgi/sjis.h"
#include "bgi/host.h"
#include "bgi/fs.h"
#include "bgi/core.h"
#include <math.h>

// whether the auto-repeat of virtual key vk counts as presses; pushes the previous setting
static int Opcode_Sys81_KeyRepeatNew(OpenBGI_t* o, Thread_t* t) // 81 10: vk, on → old
{
	int on = (int)Thread_Pop(t);
	int vk = (int)Thread_Pop(t);
	Thread_Push(t, (uint32_t)Key_SetRepeatNew(o, vk, on));
	return 0;
}

// the state of all 256 virtual keys into buf (GetKeyboardState: bit 7 of a byte = down)
static int Opcode_Sys81_KeyboardState(OpenBGI_t* o, Thread_t* t) // 81 11: buf →
{
	Input_KeyboardState(o, (uint8_t*)PopPtr(o, t));
	return 0;
}

// the standard keys (bits of the "80 1A" mask) that break a tween
static int Opcode_Sys81_SetTweenKeyMask(OpenBGI_t* o, Thread_t* t) // 81 1F: mask →
{
	Input_SetTweenKeyMask(o, Thread_Pop(t));
	return 0;
}

/* the folder browser (SHBrowseForFolder returning file-system folders
 * only and not descending below the domain level, `initial` selected at
 * the start); the chosen path into out (0x104 bytes), ok 1 when one was
 * chosen.  A NULL title shows the default prompt MSG_SELECT_FOLDER
 * ("フォルダを選択してください", "Please select a folder"). */
static int Opcode_Sys81_BrowseFolder(OpenBGI_t* o, Thread_t* t) // 81 3A: out, title, initial → ok
{
	OpenBGI_Request_t q;
	const char* initial = (const char*)PopPtr(o, t);
	const char* title = (const char*)PopPtr(o, t);
	char* out = (char*)PopPtr(o, t);
	memset(&q, 0, sizeof q);
	q.kind = OPENBGI_ASK_FOLDER;
	q.u.folder.path = out;
	q.u.folder.pathSize = 0x104;
	q.u.folder.title = title ? title : MSG_SELECT_FOLDER;
	q.u.folder.initial = initial;
	return WaitAsk_Begin(o, WaitAsk_New(o, t, sizeof(WaitAsk_t), "WaitFolder", NULL, NULL), Request_Post(o, &q, REQUEST_TREAT_NONE));
}

/* keep the window at its computed position: in the original the
 * WM_WINDOWPOSCHANGING handler re-imposes it while the flag is set.  Only
 * stored here, window placement being the host's. */
static int Opcode_Sys81_LockWindowPos(OpenBGI_t* o, Thread_t* t) // 81 65: on →
{
	o->ops.windowPosLock = (int)Thread_Pop(t);
	return 0;
}

// ---- the 1.529 family -----------------------------------------------------------------

// the processor brand string (0x40 bytes, runs of spaces collapsed) into out; ok 1 when the CPUID leaves exist
static int Opcode_Sys81_CpuBrand(OpenBGI_t* o, Thread_t* t) // 81 0A: out → ok
{
	char* out = (char*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)Cpu_BrandString(o, out));
	return 0;
}

/* the display adapter's description (runs of spaces collapsed, the ends
 * trimmed) into desc and its driver version as four words, most
 * significant first, into ver[0 .. 3]; the top operand is popped and
 * ignored */
static int Opcode_Sys81_DisplayAdapter(OpenBGI_t* o, Thread_t* t) // 81 0B: desc, ver, x →
{
	uint32_t* ver;
	char* desc;
	char raw[0x200];
	const char* p;
	char* d;
	PopPtr(o, t);
	ver = (uint32_t*)PopPtr(o, t);
	desc = (char*)PopPtr(o, t);
	Host_DisplayAdapter(o, raw, sizeof raw, ver);
	for(p = raw; *p == ' '; p++)
		;
	for(d = desc; *p; p++)
		if(*p != ' ' || p[1] != ' ')
			*d++ = *p;
	if(d > desc && d[-1] == ' ')
		d--;
	*d = 0;
	return 0;
}

/* the OS version (GetVersionEx): major, minor, build and platform into
 * ver[0 .. 3], the service pack string (up to 0x80 bytes) into csd */
static int Opcode_Sys81_OsVersion(OpenBGI_t* o, Thread_t* t) // 81 0C: ver, csd →
{
	char* csd = (char*)PopPtr(o, t);
	uint32_t* ver = (uint32_t*)PopPtr(o, t);
	Host_Version(o, ver, csd, 0x80);
	return 0;
}

// the physical memory in MB (from the 64-bit figures of GlobalMemoryStatusEx) into *total and *avail
static int Opcode_Sys81_MemoryMB(OpenBGI_t* o, Thread_t* t) // 81 0D: total, avail →
{
	uint32_t* avail = (uint32_t*)PopPtr(o, t);
	uint32_t* total = (uint32_t*)PopPtr(o, t);
	uint64_t tp, ap;
	Host_MemoryStatusEx(o, &tp, &ap);
	*total = (uint32_t)(tp >> 20);
	*avail = (uint32_t)(ap >> 20);
	return 0;
}

// the desktop size into out[0 .. 1], adjusted for multi-monitor layouts (Display_GetDesktopSize)
static int Opcode_Sys81_DesktopSize(OpenBGI_t* o, Thread_t* t) // 81 0E: out →
{
	int32_t* out = (int32_t*)PopPtr(o, t);
	int v[2];
	Display_GetDesktopSize(o, v, 1);
	out[0] = v[0];
	out[1] = v[1];
	return 0;
}

// whether the window is minimised (IsIconic)
static int Opcode_Sys81_IsIconic(OpenBGI_t* o, Thread_t* t) // 81 0F: → f
{
	Thread_Push(t, (uint32_t)MainWin_Minimized(o));
	return 0;
}

// whether key states are read while the window is inactive
static int Opcode_Sys81_KeysWhenInactive(OpenBGI_t* o, Thread_t* t) // 81 14: on →
{
	Input_SetKeysWhenInactive(o, (int)Thread_Pop(t));
	return 0;
}

// a click of a mouse button at the cursor: kind 1 left, 2 right, 4 middle, 5 / 6 the X buttons; ok 1 when sent
static int Opcode_Sys81_SimulateClick(OpenBGI_t* o, Thread_t* t) // 81 1E: kind → ok
{
	Thread_Push(t, (uint32_t)Window_SimulateClick(o, (int)Thread_Pop(t)));
	return 0;
}

/* Can a file be created in the directory `dir`?  The original makes a
 * temporary file there (GetTempFileName with the prefix "BGI"), writes
 * to it and deletes it again, impersonating the logged-on user first
 * when it runs with another token; 1 when all of that worked, 0 when
 * not.  The scripts ask it about their user-data folder. */
static int Opcode_Sys81_DirWritable(OpenBGI_t* o, Thread_t* t) // 81 2F (1.616 on): dir → ok
{
	const char* dir = (const char*)PopPtr(o, t);
	char path[0x210];
	char name[32];
	size_t n = strlen(dir);
	FsFile_t* f;
	int ok = 0;
	snprintf(name, sizeof name, "BGI%04X.tmp", (unsigned)(Clock_HostMs(o) & 0xffffu));
	if(n + 1 + strlen(name) >= sizeof path)
	{
		Thread_Push(t, 0);
		return 0;
	}
	snprintf(path, sizeof path, "%s%s%s", dir, n && (dir[n - 1] == '\\' || dir[n - 1] == '/') ? "" : "\\", name);
	f = Fs_FileCreate(o, path);
	if(f)
	{
		ok = Fs_FileWrite(f, "BGI", 3) == 3;
		Fs_FileClose(f);
		Fs_FileDelete(o, path);
	}
	Thread_Push(t, (uint32_t)ok);
	return 0;
}

/* `size` bytes from offset `off` of the raw (stored) file into buf - what
 * "80 31" did before 1.69 build 472 made it the decoded range; 0 ok, 1
 * not found, 2 / 3 range errors, -1 short read */
static int Opcode_Sys81_LoadFileRangeRaw(OpenBGI_t* o, Thread_t* t) // 81 30: buf, arc, name, off, size → code
{
	uint32_t size = Thread_Pop(t), off = Thread_Pop(t);
	const char* name = (const char*)PopPtr(o, t);
	const char* arc = (const char*)PopPtr(o, t);
	void* buf = PopPtr(o, t);
	int r = LoadFileRange(o, buf, arc, name, off, size);
	Vm_FollowRange(o, buf, arc, name, off, size, r);
	Thread_Push(t, (uint32_t)r);
	return 0;
}

/* a range of a web resource, fetched through WinInet in the original (0
 * ok, 1 no connection or open failure, 2 read failure, 3 short read).
 * There is no network access here: the operands are dropped and 1 is
 * pushed. */
static int Opcode_Sys81_HttpGet(OpenBGI_t* o, Thread_t* t) // 81 31: buf, url, off, size → code
{
	Thread_Pop(t);
	Thread_Pop(t);
	PopPtr(o, t);
	PopPtr(o, t);
	Thread_Push(t, 1);
	return 0;
}

/* 1.662 on: the UI language the scripts ask the engine about, a Windows
 * LANGID (the primary language in the low 10 bits): "81 02" sets it - 0
 * takes the user's own from the OS - and returns it, "81 03" returns it
 * (0 until "81 02" ran, as in the original).  The boot programs of the
 * builds with other languages (Haruka Ao no Hanayome ni) pick their text
 * by it. */
static int Opcode_Sys81_SetUiLanguage(OpenBGI_t* o, Thread_t* t) // 81 02 (1.662 on): lang → lang
{
	int32_t lang = (int32_t)Thread_Pop(t);
	o->ops.uiLanguage = lang ? lang : Host_UiLanguage(o);
	Thread_Push(t, (uint32_t)o->ops.uiLanguage);
	return 0;
}

static int Opcode_Sys81_GetUiLanguage(OpenBGI_t* o, Thread_t* t) // 81 03 (1.662 on): → lang
{
	Thread_Push(t, (uint32_t)o->ops.uiLanguage);
	return 0;
}

/* the "choose an entry of an archive" dialog of the development builds (a
 * resource dialog listing the archive's names, the chosen one copied
 * out).  Not provided: the four pointer operands are dropped and r is -1
 * (cancelled). */
static int Opcode_Sys81_ArcEntryDialog(OpenBGI_t* o, Thread_t* t) // 81 3B: p1, p2, p3, p4 → r
{
	PopPtr(o, t);
	PopPtr(o, t);
	PopPtr(o, t);
	PopPtr(o, t);
	Thread_Push(t, 0xffffffffu);
	return 0;
}

// how the picture fits the full screen: mode 0 stretched, 1 keeping the aspect, 2 centred; ok 1 for 0 .. 2 (stored only)
static int Opcode_Sys81_SetFullscreenFit(OpenBGI_t* o, Thread_t* t) // 81 63: mode → ok
{
	Thread_Push(t, (uint32_t)Display_SetFullscreenFit(o, (int)Thread_Pop(t)));
	return 0;
}

// 1.669 on: the size the renderer scales the picture to; ok 1 when its aspect is the desktop's (stored only)
static int Opcode_Sys81_SetRenderSize(OpenBGI_t* o, Thread_t* t) // 81 6C (1.669 on): w, h → ok
{
	int h = (int)Thread_Pop(t);
	int w = (int)Thread_Pop(t);
	Thread_Push(t, (uint32_t)Display_SetRenderSize(o, w, h));
	return 0;
}

// the window's client size in pixels (0, 0: the picture size); "81 67" reads it back
static int Opcode_Sys81_SetWindowSize(OpenBGI_t* o, Thread_t* t) // 81 64: w, h →
{
	int h = (int)Thread_Pop(t);
	int w = (int)Thread_Pop(t);
	Display_SetWindowSize(o, w, h);
	return 0;
}

/* convert the text at src into dst: mode 0 to Shift-JIS, 1 to UTF-8,
 * anything else to the current script text encoding ("81 00").  The
 * source's encoding is judged from its bytes (TextSniff, strutil.h):
 * plain ASCII and text already in the target encoding are copied as they
 * are, a conversion is bounded to 0x10000 bytes of dst.  Pushes 1 up to
 * 1.655, and the length of the text in dst from 1.656 on. */
static int Opcode_Sys81_ConvertText(OpenBGI_t* o, Thread_t* t) // 81 20 (1.653 on): dst, src, mode → 1, or the length
{
	uint32_t mode = Thread_Pop(t);
	const char* src = (const char*)PopPtr(o, t);
	char* dst = (char*)PopPtr(o, t);
	uint32_t target = mode == 0 ? TEXT_SJIS : mode == 1 ? TEXT_UTF8
														: (uint32_t)o->enc.textUtf8;
	uint32_t have = TextSniff(src);
	if(have == TEXT_RAW || have == target)
	{
		if(dst != src) // a script may convert in place
			memmove(dst, src, strlen(src) + 1);
	}
	else if(target == TEXT_UTF8)
		Sjis_ToUtf8(src, dst, 0x10000, 0);
	else
		Sjis_FromUtf8(src, dst, 0x10000);
	Thread_Push(t, o->engine.profile->gen >= GEN_1_656 ? (uint32_t)strlen(dst) : 1u);
	return 0;
}

// Shift-JIS at src to UTF-8 at dst (0x10000 bytes), without sniffing
static int Opcode_Sys81_SjisToUtf8(OpenBGI_t* o, Thread_t* t) // 81 21 (1.653 on): dst, src →
{
	const char* src = (const char*)PopPtr(o, t);
	char* dst = (char*)PopPtr(o, t);
	Sjis_ToUtf8(src, dst, 0x10000, 0);
	return 0;
}

// the size of a file without reading it (GetFileSizeFast), unlike "80 35"
static int Opcode_Sys81_FileSizeFast(OpenBGI_t* o, Thread_t* t) // 81 35 (1.588 on): arc, name → size
{
	const char* name = (const char*)PopPtr(o, t);
	const char* arc = (const char*)PopPtr(o, t);
	Thread_PushMarked(t, GetFileSizeFast(o, arc, name), (uint8_t)Program_Is(o, arc, name));
	return 0;
}

/* load a block of named string groups (strgroups.h; `size` bytes at data)
 * on top of those already known; data NULL drops them all.  ok 1 when the
 * block was consumed exactly. */
static int Opcode_Sys81_StrGroupsLoad(OpenBGI_t* o, Thread_t* t) // 81 D8 (1.653 on): data, size → ok
{
	uint32_t size = Thread_Pop(t);
	const uint8_t* data = (const uint8_t*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)StrGroups_Load(o, data, size));
	return 0;
}

/* the string stored under `key` in `group` into out (when out is not
 * NULL) and its length; 0 when there is none */
static int Opcode_Sys81_StrGroupsLookup(OpenBGI_t* o, Thread_t* t) // 81 DA (1.653 on): out, group, key → len
{
	const char* key = (const char*)PopPtr(o, t);
	const char* group = (const char*)PopPtr(o, t);
	char* out = (char*)PopPtr(o, t);
	const char* v = StrGroups_Lookup(o, group, key);
	if(v && out)
		strcpy(out, v);
	Thread_Push(t, v ? (uint32_t)strlen(v) : 0u);
	return 0;
}

/* whether the main window gets a sizing border (WS_THICKFRAME in the
 * original, which picks the window style by this flag): the host's
 * window gets one where it has windows of that kind */
static int Opcode_Sys81_SetResizable(OpenBGI_t* o, Thread_t* t) // 81 66 (1.669 on): on →
{
	Display_SetResizable(o, (int)Thread_Pop(t));
	return 0;
}

/* the window's client size - what the player made it with the sizing
 * border, or "81 64" set, else the picture size - into out[0 .. 1] */
static int Opcode_Sys81_GetWindowSize(OpenBGI_t* o, Thread_t* t) // 81 67 (1.669 on): out →
{
	int32_t* out = (int32_t*)PopPtr(o, t);
	int w = 0, h = 0;
	Display_GetWindowSize(o, &w, &h);
	out[0] = w;
	out[1] = h;
	return 0;
}

/* Pixel shaders: from 1.616 on the original's Direct3D presentation can
 * run a shader effect (its "SHADER" resource, compiled through d3dx9_43):
 * a bicubic scaler for a picture stretched into a window of another size.
 * "81 6D" tells whether shader support was found at start-up, "81 6E"
 * whether d3dx9 could be loaded, "81 6F" loads (on 1) or releases (on 0)
 * the effect and pushes 1 when that worked.  Here the host scales the
 * picture: with one that scales by the rule it is told the answers are
 * yes and the effect is its bicubic rule (Display_SetShader); with any
 * other there is no support, no library, and only switching the effect
 * off succeeds. */
static int Opcode_Sys81_ShaderSupport(OpenBGI_t* o, Thread_t* t) // 81 6D (1.616 on): → f
{
	Thread_Push(t, (uint32_t)Display_ShaderSupport(o));
	return 0;
}

static int Opcode_Sys81_ShaderLibrary(OpenBGI_t* o, Thread_t* t) // 81 6E (1.616 on): → f
{
	Thread_Push(t, (uint32_t)Display_ShaderSupport(o));
	return 0;
}

static int Opcode_Sys81_ShaderEnable(OpenBGI_t* o, Thread_t* t) // 81 6F (1.616 on): on → ok
{
	uint32_t on = Thread_Pop(t);
	Thread_Push(t, (uint32_t)Display_SetShader(o, on != 0));
	return 0;
}

/* Touch input: from 1.599 on the original registers its window for touch
 * messages through user32's RegisterTouchWindow / GetTouchInputInfo,
 * loaded at run time.  "81 18" registers (on 1, palm touches included) or
 * unregisters the window and pushes the API's result, 0 without the API;
 * "81 19" copies the touch points the window procedure collected (six
 * values each) into buf and pushes their number.  There is no touch input
 * here: 0 and no points. */
static int Opcode_Sys81_TouchEnable(OpenBGI_t* o, Thread_t* t) // 81 18 (1.599 on): on → ok
{
	Thread_Pop(t);
	Thread_Push(t, 0);
	return 0;
}

static int Opcode_Sys81_TouchPoints(OpenBGI_t* o, Thread_t* t) // 81 19 (1.599 on): buf → n
{
	PopPtr(o, t);
	Thread_Push(t, 0);
	return 0;
}

/* The tracking of the touch points "81 19" reports: the window procedure
 * keeps up to `count` (at most 0x200) points and starts a new one when a
 * touch moved farther than `distance` pixels from where it was; "81 17"
 * copies the tracked points from index `first` on: their positions (two
 * values each) into xy, the distance to the previous one (-1 for the
 * first) into dist, at most `count`, and pushes how many it copied.  ok 1,
 * 0 for a count above 0x200.  Stored only: there is no touch input here,
 * so nothing is ever tracked. */
static int Opcode_Sys81_TouchTracking(OpenBGI_t* o, Thread_t* t) // 81 16 (1.616 on): count, distance → ok
{
	uint32_t distance = Thread_Pop(t);
	uint32_t count = Thread_Pop(t);
	if(count > 0x200)
	{
		Thread_Push(t, 0);
		return 0;
	}
	o->ops.touchMaxPoints = count;
	o->ops.touchDistance = distance;
	Thread_Push(t, 1);
	return 0;
}

static int Opcode_Sys81_TouchHistory(OpenBGI_t* o, Thread_t* t) // 81 17 (1.616 on): xy, dist, first, count → n
{
	Thread_Pop(t); // count
	Thread_Pop(t); // first
	PopPtr(o, t);  // dist
	PopPtr(o, t);  // xy
	Thread_Push(t, 0);
	return 0;
}

/* 1.573 on: on 1 the original takes the Print Screen key for itself
 * (RegisterHotKey of VK_SNAPSHOT with each of the 16 modifier
 * combinations), so that the system's screenshot no longer sees it; 0
 * gives it back.  Stored only: the OS
 * layer here registers no global keys. */
static int Opcode_Sys81_TakePrintScreen(OpenBGI_t* o, Thread_t* t) // 81 69 (1.573 on): on →
{
	o->ops.printScreenTaken = Thread_Pop(t) != 0;
	return 0;
}

/* the archive file `name` (base directory, then the alternative one) has
 * its index read again on its next use: 0 found, 1 not (ReloadArchive) */
static int Opcode_Sys81_ReloadArchive(OpenBGI_t* o, Thread_t* t) // 81 3C (1.573 on): name → r
{
	const char* name = (const char*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)ReloadArchive(o, name));
	return 0;
}

/* start a thread that runs at code offset ip in parts of this thread's
 * areas (of its lender's, when it runs in borrowed ones): codeSize bytes
 * cut from the top of the code area for the modules it loads itself,
 * dataSize bytes from the top of the data area for its frames, the heap
 * shared, and a stack of stackEntries values of its own
 * (Thread_SpawnBorrower).  It ends at the latest when the lender does.
 * Parts that do not fit, or an ip at or past the end of the new thread's
 * part of the code area, are script errors (the latter with the thread
 * already started, as in the original). */
static Thread_t* SpawnBorrowerChild(OpenBGI_t* o, Thread_t* t)
{
	uint32_t ip = Thread_Pop(t);
	uint32_t dataSize = Thread_Pop(t);
	uint32_t codeSize = Thread_Pop(t);
	uint32_t stackEntries = Thread_Pop(t);
	char msg[0x104];
	Thread_t* c = NULL;
	switch(Thread_SpawnBorrower(o, t, stackEntries, codeSize, dataSize, ip, &c))
	{
		case 2:
			sprintf(msg, MSG_CHILD_CODE_FULL, (int)codeSize);
			ScriptError(o, msg, t);
			break;
		case 3:
			sprintf(msg, MSG_CHILD_DATA_FULL, (int)dataSize);
			ScriptError(o, msg, t);
			break;
		default: break;
	}
	if(ip >= c->codeSize)
	{
		sprintf(msg, MSG_CHILD_IP_OUT_OF_RANGE, (unsigned)ip);
		ScriptError(o, msg, t);
	}
	return c;
}

static int Opcode_Sys81_SpawnBorrower(OpenBGI_t* o, Thread_t* t) // 81 44 (1.599 on): stackEntries, codeSize, dataSize, ip → id
{
	Thread_Push(t, Thread_GetId(SpawnBorrowerChild(o, t)));
	return 0;
}

// 81 48: the same start without the id
static int Opcode_Sys81_SpawnBorrowerQuiet(OpenBGI_t* o, Thread_t* t) // 81 48 (1.653 on): stackEntries, codeSize, dataSize, ip →
{
	(void)SpawnBorrowerChild(o, t);
	return 0;
}

/* the engine clock's step limit: a reading more than this above the
 * previous one is taken for a stall and not counted (GetTicks).  ok 1 for
 * 50 .. 60000 ms, 0 otherwise. */
static int Opcode_Sys81_ClockMaxStep(OpenBGI_t* o, Thread_t* t) // 81 04 (1.616 on): ms → ok
{
	Thread_Push(t, (uint32_t)Clock_SetMaxStep(o, Thread_Pop(t)));
	return 0;
}

/* stop the engine clock while the window is inactive, and from 1.547 on
 * hold the playing sounds with it (Wnd_Activate); the previous setting */
static int Opcode_Sys81_StopWhenInactive(OpenBGI_t* o, Thread_t* t) // 81 68 (1.535 on): on → previous
{
	Thread_Push(t, (uint32_t)Clock_SetStopWhenInactive(o, (int)Thread_Pop(t)));
	return 0;
}

/* the key a gamepad control stands for: index 0 .. 31 the buttons, 32 ..
 * 35 the directions up, down, left, right (the hat or the stick); 0 none.
 * ok 1, 0 for an index past the table (Pad_SetKey). */
static int Opcode_Sys81_PadKey(OpenBGI_t* o, Thread_t* t) // 81 1B (1.547 on): index, key → ok
{
	uint32_t vk = Thread_Pop(t);
	uint32_t index = Thread_Pop(t);
	Thread_Push(t, Pad_SetKey(o, index, vk) == 0);
	return 0;
}

/* a fatal script error ends only the thread that raised it, the first
 * one's message being kept (ThrowScriptError, the scheduler's catch) */
static int Opcode_Sys81_KeepErrors(OpenBGI_t* o, Thread_t* t) // 81 6A (1.547 on): on →
{
	Error_SetKeep(o, (int)Thread_Pop(t));
	return 0;
}

// the kept error message into buf (may be 0); its length + 1, 0 when none was kept
static int Opcode_Sys81_KeptError(OpenBGI_t* o, Thread_t* t) // 81 6B (1.547 on): buf → n
{
	char* buf = (char*)PopPtr(o, t);
	Thread_Push(t, Error_KeptMessage(o, buf));
	return 0;
}

/* which Direct3D adapter the original presents through: mode 1 the
 * adapter of the monitor the window is on, 0 the default adapter.  ok 1
 * for 0 / 1, 0 otherwise.  Only stored here: the host presents through
 * its window system. */
static int Opcode_Sys81_SetAdapterOfMonitor(OpenBGI_t* o, Thread_t* t) // 81 62 (1.599 on): mode → ok
{
	uint32_t mode = Thread_Pop(t);
	if(mode <= 1)
		o->ops.adapterOfMonitor = (int)mode;
	Thread_Push(t, mode <= 1);
	return 0;
}

// continue the hash-list hash (the BGI.hvl hash, install.h) in `state` over `size` bytes at data
static int Opcode_Sys81_HashBuffer(OpenBGI_t* o, Thread_t* t) // 81 E9: state, data, size →
{
	uint32_t size = Thread_Pop(t);
	const void* data = PopPtr(o, t);
	uint8_t* state = (uint8_t*)PopPtr(o, t);
	HvHash_UpdateBuf(state, data, size);
	return 0;
}

/* the path of the program the engine runs in into buf (0x104 bytes): the
 * engine's own program file (file.h), which a game reads to check the
 * engine */
static int Opcode_Sys81_ProgramPath(OpenBGI_t* o, Thread_t* t) // 81 3F (1.492): buf →
{
	ProgramPath(o, (char*)PopPtr(o, t));
	return 0;
}

// redefine entry idx (0 .. 7) of the picture size table as w x h; r 0 ok, 1 bad index, 2 a size that is not positive
static int Opcode_Sys81_SetSizeEntry(OpenBGI_t* o, Thread_t* t) // 81 60 (1.492 on): idx, w, h → r
{
	int h = (int)Thread_Pop(t);
	int w = (int)Thread_Pop(t);
	int idx = (int)Thread_Pop(t);
	Thread_Push(t, (uint32_t)Display_SetSizeEntry(o, idx, w, h));
	return 0;
}

/* the encoding of the script text: mode 0 Shift-JIS (code page 932), 1
 * UTF-8 (65001); ok 1 when accepted, 0 for any other value (and no
 * change).  arcana and haruyome select UTF-8 first thing in ipl._bp. */
static int Opcode_Sys81_SetTextEncoding(OpenBGI_t* o, Thread_t* t) // 81 00 (1.653 on): mode → ok
{
	uint32_t mode = Thread_Pop(t);
	if(mode > 1)
	{
		Thread_Push(t, 0);
		return 0;
	}
	Text_SetEncoding(o, (int)mode);
	Thread_Push(t, 1);
	return 0;
}

/* a shortcut `name` to `target` with the command line `args`, in the
 * start-menu folder `folder`, or on the desktop when folder is NULL; ok 1
 * when made.  (The user-data window makes a desktop shortcut this way
 * that resumes the game with "autoload.arc".) */
static int Opcode_Sys81_CreateShortcutArgs(OpenBGI_t* o, Thread_t* t) // 81 F7 (1.553 on): args, target, name, folder → ok
{
	const char* folder = (const char*)PopPtr(o, t);
	const char* name = (const char*)PopPtr(o, t);
	const char* target = (const char*)PopPtr(o, t);
	const char* args = (const char*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)CreateShortcutArgs(o, folder, name, target, args));
	return 0;
}

typedef struct WaitFileDialogN
{
	WaitAsk_t a;
	const char** d; // the filters' descriptions and patterns as host pointers
	const char** p;
} WaitFileDialogN_t;

static void WaitFileDialogN_Release(OpenBGI_t* o, WaitStep_t* base)
{
	WaitFileDialogN_t* w = (WaitFileDialogN_t*)base;
	BGI_UNUSED(o);
	BGI_Free(w->d);
	BGI_Free(w->p);
}

/* the open (kind 0) or save (kind 1) file dialog with `count` filters:
 * descs[] and patterns[] are arrays of `count` string pointers (a name
 * with its patterns, and the patterns ";"-separated), title and initialDir may be 0; code 0
 * when a file was chosen (its path in out, 0x30c bytes), -1 cancelled, 4
 * another kind, 7 count below 1 */
static int Opcode_Sys81_FileDialogMulti(OpenBGI_t* o, Thread_t* t) // 81 38 (1.553 on): out, count, descs, patterns, title, initialDir, kind → code
{
	int kind = (int)Thread_Pop(t);
	const char* initialDir = (const char*)PopPtr(o, t);
	const char* title = (const char*)PopPtr(o, t);
	const uint32_t* pats = (const uint32_t*)PopPtr(o, t);
	const uint32_t* descs = (const uint32_t*)PopPtr(o, t);
	int count = (int)Thread_Pop(t);
	char* out = (char*)PopPtr(o, t);
	WaitFileDialogN_t* w;
	uint32_t req = 0;
	int r;
	if(count < 1)
	{
		Thread_Push(t, 7);
		return 0;
	}
	w = (WaitFileDialogN_t*)WaitAsk_New(o, t, sizeof *w, "WaitFileDialog", WaitAsk_Chosen, WaitFileDialogN_Release);
	w->d = (const char**)BGI_Alloc((size_t)count * sizeof *w->d);
	w->p = (const char**)BGI_Alloc((size_t)count * sizeof *w->p);
	ResolvePtrArray(o, (void**)w->d, t, descs, count);
	ResolvePtrArray(o, (void**)w->p, t, pats, count);
	r = FileDialogN_Ask(o, &req, out, count, w->d, w->p, title, initialDir, kind);
	if(r != 0)
	{
		WaitStep_Discard(o, &w->a.s);
		Thread_Push(t, (uint32_t)r);
		return 0;
	}
	return WaitAsk_Begin(o, &w->a, req);
}

/* merge the SDC-encoded global database image `image` (the bytes of a
 * BGI.gdb in GDB 3.00 layout) into the live names and flag groups, and
 * hand its global memory prefix and system area to the script: 0x400
 * bytes into globals and 0x100000 into sysarea when they are not 0, the
 * sizes into *gSize and *sSize always; ok 1, 0 when the image is not a
 * GDB 3.00 database (the online-storage scripts merge a cloud copy this
 * way) */
static int Opcode_Sys81_GdbMerge(OpenBGI_t* o, Thread_t* t) // 81 80 (1.636 on): globals, gSize, sysarea, sSize, image → ok
{
	const void* image = PopPtr(o, t);
	uint32_t* sSize = (uint32_t*)PopPtr(o, t);
	void* sysarea = PopPtr(o, t);
	uint32_t* gSize = (uint32_t*)PopPtr(o, t);
	void* globals = PopPtr(o, t);
	Thread_Push(t, GlobalDB_MergeImage(o, image, globals, gSize, sysarea, sSize) == 0);
	return 0;
}

// ---- the file accessor (src/sys/fileacc.c) -----------------------------------

/* open `path` (as given, relative to the game directory) for reading (mode
 * 0), writing from scratch (1) or, from 1.573 on, writing into it as it
 * is (2); the handle number goes to *out; 0, 1 bad mode, 2 already open,
 * 3 cannot be opened */
static int Opcode_Sys81_FileOpen(OpenBGI_t* o, Thread_t* t) // 81 28 (1.547 on): out, path, mode → code
{
	int mode = (int)Thread_Pop(t);
	const char* path = (const char*)PopPtr(o, t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)FileAcc_Open(o, out, path, mode));
	return 0;
}

// close a handle; *status becomes 1; 0, 4 when the handle is not open
static int Opcode_Sys81_FileClose(OpenBGI_t* o, Thread_t* t) // 81 29 (1.573 on): status, handle → code
{
	uint32_t handle = Thread_Pop(t);
	int32_t* status = (int32_t*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)FileAcc_Close(o, status, handle));
	return 0;
}

// the same without a status word: 0 closed, -1 when the handle is not open
static int Opcode_Sys81_FileClose547(OpenBGI_t* o, Thread_t* t) // 81 29 (1.547, 1.553): handle → code
{
	uint32_t handle = Thread_Pop(t);
	Thread_Push(t, (uint32_t)FileAcc_Close(o, NULL, handle));
	return 0;
}

/* read `size` bytes into buf, or write them from it, as the handle was
 * opened; *status becomes the number of bytes, or -1 (1.547 / 1.553: -2)
 * when none were; 0, 4 when the handle is not open, 6 for a size of 0
 * (1.547 / 1.553) */
static int Opcode_Sys81_FileTransfer(OpenBGI_t* o, Thread_t* t) // 81 2A (1.547 on): status, handle, buf, size → code
{
	uint32_t size = Thread_Pop(t);
	void* buf = PopPtr(o, t);
	uint32_t handle = Thread_Pop(t);
	int32_t* status = (int32_t*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)FileAcc_Transfer(o, status, handle, buf, size));
	return 0;
}

/* move to byte `pos` from the start, -1 for the end; *status becomes 1,
 * or -1 for a position past the end; 0, 4 when the handle is not open */
static int Opcode_Sys81_FileSeek(OpenBGI_t* o, Thread_t* t) // 81 2B (1.573 on): status, handle, pos → code
{
	uint32_t pos = Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	int32_t* status = (int32_t*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)FileAcc_Seek(o, status, handle, pos));
	return 0;
}

/* ---- the 30 instructions below were re-ported from the flat engine line ---- */

// 81 07: a 5 x 2 dword table whose at-rest image in the original is all 0xFFFFFFFF
static const int32_t s_systemSlots[5][2] = {{-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}};

static int Opcode_Sys81_ReadSystemSlot(OpenBGI_t* o, Thread_t* t) // 81 07 (1.616 on): out, slot → ok
{
	uint32_t slot = Thread_Pop(t);
	int32_t* out = (int32_t*)PopPtr(o, t);
	if(slot < 5 && out)
	{
		out[0] = s_systemSlots[slot][0];
		out[1] = s_systemSlots[slot][1];
		Thread_Push(t, 1);
	}
	else
		Thread_Push(t, 0);
	return 0;
}

static int Opcode_Sys81_UserName(OpenBGI_t* o, Thread_t* t) // 81 08 (1.573 on): buf →
{
	char* buf = (char*)PopPtr(o, t);
	if(buf)
		Host_UserName(o, buf, 0x101);
	return 0;
}

static int Opcode_Sys81_ComputerName(OpenBGI_t* o, Thread_t* t) // 81 09 (1.573 on): buf →
{
	char* buf = (char*)PopPtr(o, t);
	if(buf)
		Host_ComputerName(o, buf, 0x10);
	return 0;
}

/* the game-pad entry set of the original (FUN_0046ADD0) has no counterpart here: the
 * operands are taken and the failure answer 0 pushed, the buffer untouched */
static int Opcode_Sys81_PadEntrySet(OpenBGI_t* o, Thread_t* t) // 81 1D (1.547 on): ptr, kind → ok
{
	(void)Thread_Pop(t);
	(void)PopPtr(o, t);
	Thread_Push(t, 0);
	return 0;
}

static int Opcode_Sys81_TextEncodingOf(OpenBGI_t* o, Thread_t* t) // 81 27 (1.653 on): str → TEXT_SJIS / TEXT_UTF8 / TEXT_RAW
{
	const char* s = (const char*)PopPtr(o, t);
	Thread_Push(t, s ? TextSniff(s) : 0);
	return 0;
}

// FILETIME <-> SYSTEMTIME (eight uint16: year, month, day of week, day, hour, minute, second, ms), UTC
static void FileTimeToSystemTime_(uint32_t lo, uint32_t hi, uint16_t st[8])
{
	uint64_t ft = ((uint64_t)hi << 32) | lo;
	uint64_t ms = ft / 10000, secs = ms / 1000;
	uint64_t days = secs / 86400;
	uint32_t rem = (uint32_t)(secs % 86400);
	int64_t z = (int64_t)days - 134774 + 719468; // days since 0000-03-01
	int64_t era = (z >= 0 ? z : z - 146096) / 146097;
	int64_t doe = z - era * 146097;
	int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	int64_t y = yoe + era * 400;
	int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	int64_t mp = (5 * doy + 2) / 153;
	int64_t d = doy - (153 * mp + 2) / 5 + 1;
	int64_t m = mp < 10 ? mp + 3 : mp - 9;
	if(m <= 2)
		y++;
	st[0] = (uint16_t)y;
	st[1] = (uint16_t)m;
	st[2] = (uint16_t)((days + 1) % 7); // 1601-01-01 was a Monday
	st[3] = (uint16_t)d;
	st[4] = (uint16_t)(rem / 3600);
	st[5] = (uint16_t)(rem % 3600 / 60);
	st[6] = (uint16_t)(rem % 60);
	st[7] = (uint16_t)(ms % 1000);
}

// 0 when the fields are not a time SystemTimeToFileTime accepts
static int SystemTimeToFileTime_(const uint16_t st[8], uint32_t* lo, uint32_t* hi)
{
	static const int dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	int64_t y = st[0], m = st[1], d = st[3];
	int leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
	int64_t era, yoe, doy, doe, days;
	uint64_t ft;
	if(y < 1601 || y > 30827 || m < 1 || m > 12 || d < 1 || d > dim[m - 1] + (m == 2 && leap) || st[4] > 23 ||
		st[5] > 59 || st[6] > 59 || st[7] > 999)
		return 0;
	if(m <= 2)
		y--;
	era = (y >= 0 ? y : y - 399) / 400;
	yoe = y - era * 400;
	doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	days = era * 146097 + doe - 719468 + 134774; // since 1601-01-01
	ft = ((((uint64_t)days * 86400 + st[4] * 3600u + st[5] * 60u + st[6]) * 1000) + st[7]) * 10000;
	*lo = (uint32_t)ft;
	*hi = (uint32_t)(ft >> 32);
	return 1;
}

/* the times of a file as SYSTEMTIMEs.  The host knows the last-write time only, so the
 * creation and access SYSTEMTIMEs get it too (the original reads GetFileTime's three) */
static int Opcode_Sys81_FileGetTimes(OpenBGI_t* o, Thread_t* t) // 81 2C (1.573 on): creation, access, write, name → ok
{
	const char* name = (const char*)PopPtr(o, t);
	uint16_t* write = (uint16_t*)PopPtr(o, t);
	uint16_t* access = (uint16_t*)PopPtr(o, t);
	uint16_t* creation = (uint16_t*)PopPtr(o, t);
	uint32_t lo = 0, hi = 0;
	int ok = 0;
	FsFile_t* f = name ? Fs_FileOpenRead(o, name) : NULL;
	if(f)
	{
		ok = Fs_FileGetTime(f, &lo, &hi) != 0;
		Fs_FileClose(f);
	}
	if(ok)
	{
		if(creation)
			FileTimeToSystemTime_(lo, hi, creation);
		if(access)
			FileTimeToSystemTime_(lo, hi, access);
		if(write)
			FileTimeToSystemTime_(lo, hi, write);
	}
	Thread_Push(t, (uint32_t)ok);
	return 0;
}

/* the original opens the file for writing (created when missing) and SetFileTimes the
 * three; the host sets the last-write time only, so only `write` is applied */
static int Opcode_Sys81_FileSetTimes(OpenBGI_t* o, Thread_t* t) // 81 2D (1.573 on): name, creation, access, write → ok
{
	const uint16_t* write = (const uint16_t*)PopPtr(o, t);
	const uint16_t* access = (const uint16_t*)PopPtr(o, t);
	const uint16_t* creation = (const uint16_t*)PopPtr(o, t);
	const char* name = (const char*)PopPtr(o, t);
	uint32_t lo, hi;
	int ok = 0;
	(void)access;
	(void)creation;
	if(name && write && SystemTimeToFileTime_(write, &lo, &hi))
	{
		FsFile_t* f = Fs_FileOpenWrite(o, name);
		if(!f)
			f = Fs_FileCreate(o, name);
		if(f)
		{
			ok = Fs_FileSetTime(f, lo, hi) != 0;
			Fs_FileClose(f);
		}
	}
	Thread_Push(t, (uint32_t)ok);
	return 0;
}

/* a local file read (FUN_004728D0): 8 when the path is not "x:..." with x a letter, 1 when
 * it does not open, 0 on success (n = min(size, file size) bytes into dst, n into sizeOut).
 * Not done: the original's sector-size query of the drive (GetDiskFreeSpace, its failure
 * answers -1) */
static int Opcode_Sys81_ReadLocalFile(OpenBGI_t* o, Thread_t* t) // 81 32 (1.573 on): dst, sizeOut, path, size → status
{
	uint32_t size = Thread_Pop(t);
	const char* path = (const char*)PopPtr(o, t);
	uint32_t* sizeOut = (uint32_t*)PopPtr(o, t);
	uint8_t* dst = (uint8_t*)PopPtr(o, t);
	uint32_t rc = 8;
	if(path && path[0] && path[1] == ':' && ((path[0] | 0x20) >= 'a' && (path[0] | 0x20) <= 'z'))
	{
		FsFile_t* f = Fs_FileOpenRead(o, path);
		if(!f)
			rc = 1;
		else
		{
			uint32_t fsz = Fs_FileSize(f);
			uint32_t n = size && size < fsz ? size : fsz;
			uint8_t* buf = (uint8_t*)BGI_Alloc(n);
			n = Fs_FileRead(f, buf, n);
			if(sizeOut)
				*sizeOut = n;
			if(dst)
				memcpy(dst, buf, n);
			BGI_Free(buf);
			Fs_FileClose(f);
			rc = 0;
		}
	}
	Thread_Push(t, rc);
	return 0;
}

/* the 26 drive types, A to Z, as the script's own codes (FUN_0046F500: removable 2, fixed 1,
 * remote 3, CD-ROM 4, RAM disk 5, anything else 0) from a fresh scan; the count of
 * entries that are not 0 is pushed */
static int Opcode_Sys81_DriveTypes(OpenBGI_t* o, Thread_t* t) // 81 36 (1.616 on): out → n
{
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	uint32_t n = 0;
	int i;
	Drives_Scan(o);
	for(i = 0; i < 26; i++)
	{
		uint32_t v;
		switch(Drive_TypeOf(o, (char)('a' + i)))
		{
			case OPENBGI_DRIVE_REMOVABLE: v = 2; break;
			case OPENBGI_DRIVE_FIXED: v = 1; break;
			case OPENBGI_DRIVE_REMOTE: v = 3; break;
			case OPENBGI_DRIVE_CDROM: v = 4; break;
			case OPENBGI_DRIVE_RAMDISK: v = 5; break;
			default: v = 0; break;
		}
		if(v)
			n++;
		if(out)
			out[i] = v;
	}
	Thread_Push(t, n);
	return 0;
}

/* free space of a drive in MB (GetDiskFreeSpaceEx): the host has no such service, so the
 * original's failure answer 0 is pushed and out stays untouched */
static int Opcode_Sys81_DiskFreeMB(OpenBGI_t* o, Thread_t* t) // 81 37 (1.616 on): out, path → ok
{
	(void)PopPtr(o, t);
	(void)PopPtr(o, t);
	Thread_Push(t, 0);
	return 0;
}

/* the entry names of an archive, each followed by a NUL.  out NULL: *countOut gets the bytes
 * they take, else out gets them and *countOut their number.  Always pushes 1.  A list
 * archive (not a plain index) lists nothing */
static int Opcode_Sys81_ListArchive(OpenBGI_t* o, Thread_t* t) // 81 39 (1.588 on): out, countOut, path → 1
{
	const char* name = (const char*)PopPtr(o, t);
	uint32_t* countOut = (uint32_t*)PopPtr(o, t);
	char* out = (char*)PopPtr(o, t);
	char path[0x400];
	FileSet_t* s;
	if(name && countOut)
	{
		if(name[0] == '\\' || (name[0] && name[1] == ':'))
			snprintf(path, sizeof path, "%s", name);
		else
			PathJoin(path, o->files.baseDir, name);
		(void)ArcMgr_SizeOf(o, o->files.arcMgr, path, ""); // reads the index when it is not loaded yet
		for(s = o->files.arcMgr; s; s = s->next)
			if(s->loaded && s->vt->matches(o, s, path))
				break;
		if(s && s->entries)
		{
			uint32_t bytes = 0;
			char* w = out;
			int i;
			for(i = 0; i < s->count; i++)
			{
				size_t n = strlen(s->entries[i].name) + 1;
				if(w)
				{
					memcpy(w, s->entries[i].name, n);
					w += n;
				}
				bytes += (uint32_t)n;
			}
			*countOut = out ? (uint32_t)s->count : bytes;
		}
	}
	Thread_Push(t, 1);
	return 0;
}

/* the volume label of a drive (GetVolumeInformation): no host service, so the original's
 * failure answer 0 is pushed and buf stays untouched */
static int Opcode_Sys81_VolumeLabel(OpenBGI_t* o, Thread_t* t) // 81 3D (1.573 on): buf, drive → ok
{
	(void)PopPtr(o, t);
	(void)PopPtr(o, t);
	Thread_Push(t, 0);
	return 0;
}

/* 1 when the path opens; the power state (GetDevicePowerState) cannot be read here, so
 * outBool is left alone, which is that call failing in the original (it still answers 1) */
static int Opcode_Sys81_DevicePowerState(OpenBGI_t* o, Thread_t* t) // 81 3E (1.573 on): outBool, path → ok
{
	const char* path = (const char*)PopPtr(o, t);
	FsFile_t* f;
	(void)PopPtr(o, t);
	f = path ? Fs_FileOpenRead(o, path) : NULL;
	Fs_FileClose(f);
	Thread_Push(t, f ? 1 : 0);
	return 0;
}

// 81 61: the "81 63" setting
static int Opcode_Sys81_GetFullscreenFit(OpenBGI_t* o, Thread_t* t) // 81 61 (1.547 on): → fit
{
	Thread_Push(t, (uint32_t)o->display.fullscreenFit);
	return 0;
}

/* the longest common subsequence (FUN_004A0A60: the original's step-count DP gives
 * len1 + len2 - steps = LCS) of two UTF-16 strings; -1 for a NULL string, 0 for an empty a */
static int Opcode_Sys81_StringSimilarity(OpenBGI_t* o, Thread_t* t) // 81 B0 (1.573 on): a, b → lcs
{
	const uint16_t* b = (const uint16_t*)PopPtr(o, t);
	const uint16_t* a = (const uint16_t*)PopPtr(o, t);
	int32_t result = -1;
	if(a && b)
	{
		uint32_t la = 0, lb = 0, i, j;
		while(a[la])
			la++;
		while(b[lb])
			lb++;
		result = 0;
		if(la)
		{
			uint32_t* row = (uint32_t*)BGI_Calloc((size_t)(la + 1) * sizeof(uint32_t));
			for(j = 0; j < lb; j++)
			{
				uint32_t diag = 0;
				for(i = 1; i <= la; i++)
				{
					uint32_t up = row[i], v = row[i - 1] > up ? row[i - 1] : up;
					if(a[i - 1] == b[j] && diag + 1 > v)
						v = diag + 1;
					diag = up;
					row[i] = v;
				}
			}
			result = (int32_t)row[la];
			BGI_Free(row);
		}
	}
	Thread_Push(t, (uint32_t)result);
	return 0;
}

// the text as UTF-16 units (the low 16 bits of each code), a NUL unit after; the unit count, -1 for no text
static int Opcode_Sys81_ToUtf16(OpenBGI_t* o, Thread_t* t) // 81 B7 (1.573 on): out, str → n
{
	const char* s = (const char*)PopPtr(o, t);
	uint16_t* out = (uint16_t*)PopPtr(o, t);
	uint32_t n = 0;
	if(!s)
	{
		Thread_Push(t, (uint32_t)-1);
		return 0;
	}
	{
		uint32_t mode = TextSniff(s);
		while(*s)
		{
			uint32_t code = 0;
			int len = TextGetCharMode(&code, NULL, s, mode);
			if(len < 1)
				len = 1;
			if(out)
				out[n] = (uint16_t)code;
			n++;
			s += len;
		}
		if(out)
			out[n] = 0;
	}
	Thread_Push(t, n);
	return 0;
}

// does the element at p match (FUN_004A16D0)?  opFlags: op in the low 16 bits, bit 16 = a zero never matches
static int MemElementMatches(const uint8_t* p, uint32_t elem, uint32_t sizeMode, uint32_t threshold, uint32_t opFlags)
{
	uint32_t v = 0, op = opFlags & 0xffff;
	memcpy(&v, p, elem);
	if((opFlags & 0x10000) && v == 0)
		return 0;
	switch(op)
	{
		case 0:
		case 1:
		{
			int eq = memcmp(&threshold, &v, elem) == 0;
			return op == 0 ? eq : !eq;
		}
		case 2: return (threshold & v) == 0;
		case 3: return (threshold & v) != 0;
		case 4:
		case 5:
		case 6:
		case 7:
			if(sizeMode > 3)
			{
				int32_t sv = elem == 1 ? (int32_t)(int8_t)v : elem == 2 ? (int32_t)(int16_t)v : (int32_t)v;
				int32_t st = (int32_t)threshold;
				return op == 4 ? sv < st : op == 5 ? sv <= st : op == 6 ? sv > st : sv >= st;
			}
			return op == 4 ? v < threshold : op == 5 ? v <= threshold : op == 6 ? v > threshold : v >= threshold;
		default: return 0;
	}
}

// the first matching element's index of count elements at start, stride apart; -1 for none or bad sizes
static int Opcode_Sys81_MemFind(OpenBGI_t* o, Thread_t* t) // 81 B8 (1.636 on): start, count, stride, threshold, sizeMode, opFlags → index
{
	uint32_t opFlags = Thread_Pop(t);
	uint32_t sizeMode = Thread_Pop(t);
	uint32_t threshold = Thread_Pop(t);
	uint32_t stride = Thread_Pop(t);
	uint32_t count = Thread_Pop(t);
	const uint8_t* start = (const uint8_t*)PopPtr(o, t);
	uint32_t elem = 1u << (sizeMode & 3), i;
	uint32_t result = 0xffffffffu;
	if(start && elem <= stride && elem <= 4)
		for(i = 0; i < count; i++)
			if(MemElementMatches(start + (size_t)i * stride, elem, sizeMode, threshold, opFlags))
			{
				result = i;
				break;
			}
	Thread_Push(t, result);
	return 0;
}

// the indices of all matching elements into out (dwords); their number, 0 for bad sizes
static int Opcode_Sys81_MemFindAll(OpenBGI_t* o, Thread_t* t) // 81 B9 (1.640 on): out, start, count, stride, threshold, sizeMode, opFlags → n
{
	uint32_t opFlags = Thread_Pop(t);
	uint32_t sizeMode = Thread_Pop(t);
	uint32_t threshold = Thread_Pop(t);
	uint32_t stride = Thread_Pop(t);
	uint32_t count = Thread_Pop(t);
	const uint8_t* start = (const uint8_t*)PopPtr(o, t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	uint32_t elem = 1u << (sizeMode & 3), i, n = 0;
	if(start && out && elem <= stride && elem <= 4)
		for(i = 0; i < count; i++)
			if(MemElementMatches(start + (size_t)i * stride, elem, sizeMode, threshold, opFlags))
				out[n++] = i;
	Thread_Push(t, n);
	return 0;
}

/* ---- 81 D0 .. D5: pools of byte blocks ---- */
typedef struct Sys1Slot
{
	uint8_t* data;
	uint32_t size;
} Sys1Slot_t;
typedef struct Sys1Pool
{
	uint32_t id, capacity;
	Sys1Slot_t* slots;
	struct Sys1Pool* next;
} Sys1Pool_t;
static Sys1Pool_t* s_pools;
static uint32_t s_poolCounter;

static Sys1Pool_t* Sys1Pool_Find(uint32_t id)
{
	Sys1Pool_t* p = s_pools;
	while(p && p->id != id)
		p = p->next;
	return p;
}

static void Sys1Pool_Grow(Sys1Pool_t* p, uint32_t minCap)
{
	uint32_t cap = p->capacity ? p->capacity : 1;
	Sys1Slot_t* s;
	while(cap < minCap)
		cap *= 2;
	s = (Sys1Slot_t*)BGI_Calloc((size_t)cap * sizeof(Sys1Slot_t));
	if(p->slots)
		memcpy(s, p->slots, (size_t)p->capacity * sizeof(Sys1Slot_t));
	BGI_Free(p->slots);
	p->slots = s;
	p->capacity = cap;
}

static int Opcode_Sys81_PoolCreate(OpenBGI_t* o, Thread_t* t) // 81 D0 (1.636 on): out, capacity → status (0, 0x80000001 for a capacity below 2)
{
	uint32_t kind = Thread_Pop(t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	if(kind < 2)
	{
		Thread_Push(t, 0x80000001u);
		return 0;
	}
	{
		Sys1Pool_t* p = (Sys1Pool_t*)BGI_Calloc(sizeof *p);
		p->id = ++s_poolCounter;
		p->capacity = kind;
		p->slots = (Sys1Slot_t*)BGI_Calloc((size_t)kind * sizeof(Sys1Slot_t));
		p->next = s_pools;
		s_pools = p;
		if(out)
			*out = p->id;
	}
	Thread_Push(t, 0);
	return 0;
}

static int Opcode_Sys81_PoolDestroy(OpenBGI_t* o, Thread_t* t) // 81 D1 (1.636 on): id → status (0, 0x80000002 unknown)
{
	uint32_t id = Thread_Pop(t);
	Sys1Pool_t **link = &s_pools, *p;
	BGI_UNUSED(o);
	while(*link && (*link)->id != id)
		link = &(*link)->next;
	p = *link;
	if(!p)
	{
		Thread_Push(t, 0x80000002u);
		return 0;
	}
	*link = p->next;
	{
		uint32_t i;
		for(i = 0; i < p->capacity; i++)
			BGI_Free(p->slots[i].data);
	}
	BGI_Free(p->slots);
	BGI_Free(p);
	Thread_Push(t, 0);
	return 0;
}

/* store a copy of size bytes: with outIndex the first free slot (the capacity doubles when
 * none is), else the given index (replacing its block).  0x80000002 unknown pool, 0x80000003
 * any other failure (size 0) */
static int Opcode_Sys81_PoolStore(OpenBGI_t* o, Thread_t* t) // 81 D2 (1.636 on): outIndex, id, index, data, size → status
{
	uint32_t size = Thread_Pop(t);
	const uint8_t* data = (const uint8_t*)PopPtr(o, t);
	uint32_t index = Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	uint32_t* outIndex = (uint32_t*)PopPtr(o, t);
	Sys1Pool_t* p = Sys1Pool_Find(id);
	uint32_t slot;
	if(!p)
	{
		Thread_Push(t, 0x80000002u);
		return 0;
	}
	if(!size || !data)
	{
		Thread_Push(t, 0x80000003u);
		return 0;
	}
	if(outIndex)
	{
		for(slot = 0; slot < p->capacity && p->slots[slot].data; slot++)
			;
		if(slot >= p->capacity)
			Sys1Pool_Grow(p, p->capacity + 1);
	}
	else
	{
		slot = index;
		if(slot >= p->capacity)
			Sys1Pool_Grow(p, slot + 1);
	}
	BGI_Free(p->slots[slot].data);
	p->slots[slot].data = (uint8_t*)BGI_Alloc(size);
	memcpy(p->slots[slot].data, data, size);
	p->slots[slot].size = size;
	if(outIndex)
		*outIndex = slot;
	Thread_Push(t, 0);
	return 0;
}

static int Opcode_Sys81_PoolFree(OpenBGI_t* o, Thread_t* t) // 81 D3 (1.636 on): id, index → status (0x80000002 pool, 0x80000004 slot)
{
	uint32_t index = Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	Sys1Pool_t* p = Sys1Pool_Find(id);
	BGI_UNUSED(o);
	if(!p)
		Thread_Push(t, 0x80000002u);
	else if(index >= p->capacity || !p->slots[index].data)
		Thread_Push(t, 0x80000004u);
	else
	{
		BGI_Free(p->slots[index].data);
		p->slots[index].data = NULL;
		p->slots[index].size = 0;
		Thread_Push(t, 0);
	}
	return 0;
}

static int Opcode_Sys81_PoolGet(OpenBGI_t* o, Thread_t* t) // 81 D4 (1.636 on): outBuf, outSize, id, index → status
{
	uint32_t index = Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	uint32_t* outSize = (uint32_t*)PopPtr(o, t);
	uint8_t* outBuf = (uint8_t*)PopPtr(o, t);
	Sys1Pool_t* p = Sys1Pool_Find(id);
	if(!p)
		Thread_Push(t, 0x80000002u);
	else if(index >= p->capacity || !p->slots[index].data)
		Thread_Push(t, 0x80000004u);
	else
	{
		if(outBuf)
			memcpy(outBuf, p->slots[index].data, p->slots[index].size);
		if(outSize)
			*outSize = p->slots[index].size;
		Thread_Push(t, 0);
	}
	return 0;
}

// the occupied slots as {index, size} dword pairs into outArr, their number into outCount
static int Opcode_Sys81_PoolList(OpenBGI_t* o, Thread_t* t) // 81 D5 (1.636 on): outArr, outCount, id → status
{
	uint32_t id = Thread_Pop(t);
	uint32_t* outCount = (uint32_t*)PopPtr(o, t);
	uint32_t* outArr = (uint32_t*)PopPtr(o, t);
	Sys1Pool_t* p = Sys1Pool_Find(id);
	uint32_t i, n = 0;
	if(!p)
	{
		Thread_Push(t, 0x80000002u);
		return 0;
	}
	for(i = 0; i < p->capacity; i++)
		if(p->slots[i].data)
		{
			if(outArr)
			{
				outArr[n * 2] = i;
				outArr[n * 2 + 1] = p->slots[i].size;
			}
			n++;
		}
	if(outCount)
		*outCount = n;
	Thread_Push(t, 0);
	return 0;
}

/* the elevated launcher of the original (CreateProcess / token launch) has no counterpart:
 * its seven operands are taken and 0 pushed, nothing started */
static int Opcode_Sys81_RunElevated(OpenBGI_t* o, Thread_t* t) // 81 E0 (1.573 on): outExit, prefix, cmd, workdir, show, retryMsg, hideUi → 0
{
	(void)Thread_Pop(t);
	(void)PopPtr(o, t);
	(void)Thread_Pop(t);
	(void)PopPtr(o, t);
	(void)PopPtr(o, t);
	(void)PopPtr(o, t);
	(void)PopPtr(o, t);
	Thread_Push(t, 0);
	return 0;
}

// 81 F2: the process launcher with thirteen operands; nothing is started, -1 pushed
static int Opcode_Sys81_RunProcess(OpenBGI_t* o, Thread_t* t) // 81 F2 (1.529 on): 13 operands → -1
{
	int i;
	for(i = 0; i < 13; i++)
	{
		if(i == 5 || i == 9)
			(void)Thread_Pop(t);
		else
			(void)PopPtr(o, t);
	}
	Thread_Push(t, 0xffffffffu);
	return 0;
}

// MD5 (FUN_004ACEC0): the 16-byte digest of size bytes at src into dst
static void Md5Block(uint32_t st[4], const uint8_t* p)
{
	static const uint8_t sh[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9,
		14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 6, 10, 15,
		21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
	uint32_t w[16], a = st[0], b = st[1], c = st[2], d = st[3], i;
	for(i = 0; i < 16; i++)
		w[i] = p[i * 4] | p[i * 4 + 1] << 8 | p[i * 4 + 2] << 16 | (uint32_t)p[i * 4 + 3] << 24;
	for(i = 0; i < 64; i++)
	{
		uint32_t f, g, k = (uint32_t)(fabs(sin((double)(i + 1))) * 4294967296.0), tmp;
		if(i < 16)
			f = (b & c) | (~b & d), g = i;
		else if(i < 32)
			f = (d & b) | (~d & c), g = (5 * i + 1) & 15;
		else if(i < 48)
			f = b ^ c ^ d, g = (3 * i + 5) & 15;
		else
			f = c ^ (b | ~d), g = (7 * i) & 15;
		tmp = d;
		d = c;
		c = b;
		f = f + a + k + w[g];
		b = b + ((f << sh[i]) | (f >> (32 - sh[i])));
		a = tmp;
	}
	st[0] += a;
	st[1] += b;
	st[2] += c;
	st[3] += d;
}

static int Opcode_Sys81_Md5(OpenBGI_t* o, Thread_t* t) // 81 EA (1.573 on): dst, src, size →
{
	uint32_t size = Thread_Pop(t);
	const uint8_t* src = (const uint8_t*)PopPtr(o, t);
	uint8_t* dst = (uint8_t*)PopPtr(o, t);
	uint32_t st[4] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u};
	uint8_t tail[128];
	uint32_t full = size / 64, rem = size % 64, i, padLen;
	uint64_t bits = (uint64_t)size * 8;
	if(!dst)
		return 0;
	for(i = 0; i < full; i++)
		Md5Block(st, src + (size_t)i * 64);
	memset(tail, 0, sizeof tail);
	if(rem)
		memcpy(tail, src + (size_t)full * 64, rem);
	tail[rem] = 0x80;
	padLen = rem < 56 ? 64 : 128;
	for(i = 0; i < 8; i++)
		tail[padLen - 8 + i] = (uint8_t)(bits >> (8 * i));
	for(i = 0; i < padLen; i += 64)
		Md5Block(st, tail + i);
	for(i = 0; i < 16; i++)
		dst[i] = (uint8_t)(st[i / 4] >> (8 * (i % 4)));
	return 0;
}

/* ---- 81 EC / ED: named instance locks the script holds by id ---- */
typedef struct Sys1Lock
{
	uint32_t id;
	void* lock;
	struct Sys1Lock* next;
} Sys1Lock_t;
static Sys1Lock_t* s_locks;
static uint32_t s_lockCounter;

// take the named lock: its id, 0 when it cannot be made or exists already
static int Opcode_Sys81_MutexCreate(OpenBGI_t* o, Thread_t* t) // 81 EC (1.547 on): name → id
{
	const char* name = (const char*)PopPtr(o, t);
	int exists = 0;
	void* lock = name ? Host_InstanceLock(o, name, &exists) : NULL;
	if(!lock)
	{
		Thread_Push(t, 0);
		return 0;
	}
	if(exists)
	{
		Host_InstanceUnlock(o, lock);
		Thread_Push(t, 0);
		return 0;
	}
	{
		Sys1Lock_t* n = (Sys1Lock_t*)BGI_Calloc(sizeof *n);
		n->id = ++s_lockCounter;
		n->lock = lock;
		n->next = s_locks;
		s_locks = n;
		Thread_Push(t, n->id);
	}
	return 0;
}

static int Opcode_Sys81_MutexRelease(OpenBGI_t* o, Thread_t* t) // 81 ED (1.547 on): id → ok
{
	uint32_t id = Thread_Pop(t);
	Sys1Lock_t **link = &s_locks, *n;
	while(*link && (*link)->id != id)
		link = &(*link)->next;
	n = *link;
	if(!n)
	{
		Thread_Push(t, 0);
		return 0;
	}
	*link = n->next;
	Host_InstanceUnlock(o, n->lock);
	BGI_Free(n);
	Thread_Push(t, 1);
	return 0;
}

// ---- the 1.678 family (decoded against aokana_1685.exe) -------------------------------

/* the primary language of the stored UI language ("81 02" / "81 03"): 1
 * when it is Japanese (the low 10 bits of the LANGID are 0x11), 0 while
 * none was set */
static int Opcode_Sys81_IsUiLanguageJapanese(OpenBGI_t* o, Thread_t* t) // 81 01 (1.678 on): → f
{
	Thread_Push(t, ((uint32_t)o->ops.uiLanguage & 0x3ff) == 0x11);
	return 0;
}

/* a random value below `max`: 0 for a max of 0, the draw modulo max for a
 * positive max and -(draw modulo -max) for a negative one, keeping the
 * sign of max (the original's DIV / NEG EDX pair over a rand_s draw).  The
 * original draws a full 32-bit value; here two BGI_Rand draws make a
 * 30-bit one. */
static int Opcode_Sys81_RandModulo(OpenBGI_t* o, Thread_t* t) // 81 06 (1.678 on): max → v
{
	uint32_t max = Thread_Pop(t);
	uint32_t v = 0;
	if(max != 0)
	{
		uint32_t draw = ((uint32_t)BGI_Rand(o) << 15) | (uint32_t)BGI_Rand(o);
		if((int32_t)max < 0)
		{
			v = draw % (0u - max);
			v = 0u - v;
		}
		else
			v = draw % max;
	}
	Thread_Push(t, v);
	return 0;
}

/* the original's file examination (its class DCProcExamineHealthOfFile):
 * the `name` pointer (top) and the `dir` word under it are popped; a NULL
 * dir (the deeper word) answers 9, any other dir hands both to a probe of
 * the game's folders and, when the file turns up, queues the examiner and
 * lets the thread wait for its answer (the vendor stub returns 2, no push);
 * when it does not, 1 is pushed.  The examiner has no counterpart here, so
 * the nothing-found answer 1 is what gets pushed. */
static int Opcode_Sys81_FileExamine(OpenBGI_t* o, Thread_t* t) // 81 34 (1.678 on): dir, name → code
{
	Thread_Pop(t); // the name: only the queued examiner reads it
	uint32_t dir = Thread_Pop(t);
	Thread_Push(t, dir ? 1 : 9);
	return 0;
}

/* ---- 81 8C .. 8F: four script services whose vendor layers are stubs ----
 *
 * Each pops its operands, hands the resolved pointer - the deeper word;
 * for "81 8C" / "81 8E" the top word is a plain value, for "81 8D" /
 * "81 8F" a second pointer - to its service together with -1, and
 * translates the status: 0 -> 0, 0x80000004 -> 1, 0x80000014 -> 2, any
 * other through.  In aokana_1685 the four services are stubs that answer
 * 0x80000004 (FUN_1400f6710 / f6700 / f66f0 / f66e0), so every call pops
 * its operands and pushes 1; what they do in an engine that implements
 * them is not decodable from that binary. */
static int Opcode_Sys81_ServiceProbe1(OpenBGI_t* o, Thread_t* t) // 81 8C (1.678 on): ptr, value → 1
{
	Thread_Pop(t);
	Thread_Pop(t);
	Thread_Push(t, 1);
	return 0;
}

static int Opcode_Sys81_ServiceProbe2(OpenBGI_t* o, Thread_t* t) // 81 8D (1.678 on): ptr, ptr → 1
{
	Thread_Pop(t);
	Thread_Pop(t);
	Thread_Push(t, 1);
	return 0;
}

static int Opcode_Sys81_ServiceProbe3(OpenBGI_t* o, Thread_t* t) // 81 8E (1.678 on): ptr, value → 1
{
	Thread_Pop(t);
	Thread_Pop(t);
	Thread_Push(t, 1);
	return 0;
}

static int Opcode_Sys81_ServiceProbe4(OpenBGI_t* o, Thread_t* t) // 81 8F (1.678 on): ptr, ptr → 1
{
	Thread_Pop(t);
	Thread_Pop(t);
	Thread_Push(t, 1);
	return 0;
}

/* Fill o->vm.optable81 for the selected engine profile; the entries
 * name an opcode, its handler and the generations it exists in (see
 * Vm_Optable80Init in ops_sys.c for the rules) */
void Vm_Optable81Init(OpenBGI_t* o)
{
	static const OpEntry_t ops[] = {
		{0x00, Opcode_Sys81_SetTextEncoding, GEN_1_647_2, GEN_LAST},
		{0x10, Opcode_Sys81_KeyRepeatNew, GEN_1_69_451, GEN_LAST},
		{0x11, Opcode_Sys81_KeyboardState, GEN_1_69_451, GEN_LAST},
		{0x1F, Opcode_Sys81_SetTweenKeyMask, GEN_1_69_451, GEN_LAST},
		{0x3A, Opcode_Sys81_BrowseFolder, GEN_1_69_461, GEN_LAST},
		{0x02, Opcode_Sys81_SetUiLanguage, GEN_1_662, GEN_LAST},
		{0x03, Opcode_Sys81_GetUiLanguage, GEN_1_662, GEN_LAST},
		{0x0A, Opcode_Sys81_CpuBrand, GEN_1_494, GEN_LAST},
		{0x0B, Opcode_Sys81_DisplayAdapter, GEN_1_521, GEN_LAST},
		{0x0C, Opcode_Sys81_OsVersion, GEN_1_521, GEN_LAST},
		{0x0D, Opcode_Sys81_MemoryMB, GEN_1_521, GEN_LAST},
		{0x0E, Opcode_Sys81_DesktopSize, GEN_1_521, GEN_LAST},
		{0x0F, Opcode_Sys81_IsIconic, GEN_1_521, GEN_LAST},
		{0x14, Opcode_Sys81_KeysWhenInactive, GEN_1_521, GEN_LAST},
		{0x1E, Opcode_Sys81_SimulateClick, GEN_1_521, GEN_LAST},
		{0x2F, Opcode_Sys81_DirWritable, GEN_1_610, GEN_LAST},
		{0x28, Opcode_Sys81_FileOpen, GEN_1_535, GEN_LAST},
		{0x29, Opcode_Sys81_FileClose547, GEN_1_535, GEN_1_553},
		{0x29, Opcode_Sys81_FileClose, GEN_1_573, GEN_LAST},
		{0x2A, Opcode_Sys81_FileTransfer, GEN_1_535, GEN_LAST},
		{0x2B, Opcode_Sys81_FileSeek, GEN_1_573, GEN_LAST},
		{0x30, Opcode_Sys81_LoadFileRangeRaw, GEN_1_521, GEN_LAST},
		{0x31, Opcode_Sys81_HttpGet, GEN_1_521, GEN_LAST},
		{0x3B, Opcode_Sys81_ArcEntryDialog, GEN_1_69_451, GEN_LAST},
		{0x38, Opcode_Sys81_FileDialogMulti, GEN_1_553, GEN_LAST},
		{0x3F, Opcode_Sys81_ProgramPath, GEN_1_69_476, GEN_LAST},
		{0x60, Opcode_Sys81_SetSizeEntry, GEN_1_69_476, GEN_LAST},
		{0x63, Opcode_Sys81_SetFullscreenFit, GEN_1_521, GEN_LAST},
		{0x64, Opcode_Sys81_SetWindowSize, GEN_1_521, GEN_LAST},
		{0x6C, Opcode_Sys81_SetRenderSize, GEN_1_669, GEN_LAST},
		{0x62, Opcode_Sys81_SetAdapterOfMonitor, GEN_1_599, GEN_LAST},
		{0x18, Opcode_Sys81_TouchEnable, GEN_1_599, GEN_LAST},
		{0x35, Opcode_Sys81_FileSizeFast, GEN_1_588, GEN_LAST},
		{0xD8, Opcode_Sys81_StrGroupsLoad, GEN_1_651, GEN_LAST},
		{0xDA, Opcode_Sys81_StrGroupsLookup, GEN_1_651, GEN_LAST},
		{0x66, Opcode_Sys81_SetResizable, GEN_1_669, GEN_LAST},
		{0x67, Opcode_Sys81_GetWindowSize, GEN_1_669, GEN_LAST},
		{0x6D, Opcode_Sys81_ShaderSupport, GEN_1_610, GEN_LAST},
		{0x6E, Opcode_Sys81_ShaderLibrary, GEN_1_610, GEN_LAST},
		{0x6F, Opcode_Sys81_ShaderEnable, GEN_1_610, GEN_LAST},
		{0x20, Opcode_Sys81_ConvertText, GEN_1_651, GEN_LAST},
		{0xF7, Opcode_Sys81_CreateShortcutArgs, GEN_1_553, GEN_LAST},
		{0x21, Opcode_Sys81_SjisToUtf8, GEN_1_651, GEN_LAST},
		{0x19, Opcode_Sys81_TouchPoints, GEN_1_599, GEN_LAST},
		{0x16, Opcode_Sys81_TouchTracking, GEN_1_610, GEN_LAST},
		{0x17, Opcode_Sys81_TouchHistory, GEN_1_610, GEN_LAST},
		{0x69, Opcode_Sys81_TakePrintScreen, GEN_1_573, GEN_LAST},
		{0x04, Opcode_Sys81_ClockMaxStep, GEN_1_610, GEN_LAST},
		{0x3C, Opcode_Sys81_ReloadArchive, GEN_1_573, GEN_LAST},
		{0x44, Opcode_Sys81_SpawnBorrower, GEN_1_599, GEN_LAST},
		{0x80, Opcode_Sys81_GdbMerge, GEN_1_636, GEN_LAST},
		{0x68, Opcode_Sys81_StopWhenInactive, GEN_1_535, GEN_LAST},
		{0x1B, Opcode_Sys81_PadKey, GEN_1_535, GEN_LAST},
		{0x6A, Opcode_Sys81_KeepErrors, GEN_1_547, GEN_LAST},
		{0x6B, Opcode_Sys81_KeptError, GEN_1_547, GEN_LAST},
		{0xE9, Opcode_Sys81_HashBuffer, GEN_1_521, GEN_LAST},
		{0x65, Opcode_Sys81_LockWindowPos, GEN_1_69_461, GEN_LAST},
		{0x07, Opcode_Sys81_ReadSystemSlot, GEN_1_614, GEN_LAST},
		{0x08, Opcode_Sys81_UserName, GEN_1_573, GEN_LAST},
		{0x09, Opcode_Sys81_ComputerName, GEN_1_573, GEN_LAST},
		{0x1D, Opcode_Sys81_PadEntrySet, GEN_1_535, GEN_LAST},
		{0x27, Opcode_Sys81_TextEncodingOf, GEN_1_651, GEN_LAST},
		{0x2C, Opcode_Sys81_FileGetTimes, GEN_1_573, GEN_LAST},
		{0x2D, Opcode_Sys81_FileSetTimes, GEN_1_573, GEN_LAST},
		{0x32, Opcode_Sys81_ReadLocalFile, GEN_1_573, GEN_LAST},
		{0x36, Opcode_Sys81_DriveTypes, GEN_1_610, GEN_LAST},
		{0x37, Opcode_Sys81_DiskFreeMB, GEN_1_610, GEN_LAST},
		{0x39, Opcode_Sys81_ListArchive, GEN_1_588, GEN_LAST},
		{0x3D, Opcode_Sys81_VolumeLabel, GEN_1_573, GEN_LAST},
		{0x3E, Opcode_Sys81_DevicePowerState, GEN_1_573, GEN_LAST},
		{0x48, Opcode_Sys81_SpawnBorrowerQuiet, GEN_1_647, GEN_LAST},
		{0x61, Opcode_Sys81_GetFullscreenFit, GEN_1_547, GEN_LAST},
		{0xB0, Opcode_Sys81_StringSimilarity, GEN_1_573, GEN_LAST},
		{0xB7, Opcode_Sys81_ToUtf16, GEN_1_573, GEN_LAST},
		{0xB8, Opcode_Sys81_MemFind, GEN_1_636, GEN_LAST},
		{0xB9, Opcode_Sys81_MemFindAll, GEN_1_640, GEN_LAST},
		{0xD0, Opcode_Sys81_PoolCreate, GEN_1_622, GEN_LAST},
		{0xD1, Opcode_Sys81_PoolDestroy, GEN_1_622, GEN_LAST},
		{0xD2, Opcode_Sys81_PoolStore, GEN_1_622, GEN_LAST},
		{0xD3, Opcode_Sys81_PoolFree, GEN_1_622, GEN_LAST},
		{0xD4, Opcode_Sys81_PoolGet, GEN_1_622, GEN_LAST},
		{0xD5, Opcode_Sys81_PoolList, GEN_1_622, GEN_LAST},
		{0xE0, Opcode_Sys81_RunElevated, GEN_1_573, GEN_LAST},
		{0xEA, Opcode_Sys81_Md5, GEN_1_573, GEN_LAST},
		{0xEC, Opcode_Sys81_MutexCreate, GEN_1_547, GEN_LAST},
		{0xED, Opcode_Sys81_MutexRelease, GEN_1_547, GEN_LAST},
		{0xF2, Opcode_Sys81_RunProcess, GEN_1_521, GEN_LAST},
		{0x01, Opcode_Sys81_IsUiLanguageJapanese, GEN_1_678, GEN_LAST},
		{0x06, Opcode_Sys81_RandModulo, GEN_1_678, GEN_LAST},
		{0x34, Opcode_Sys81_FileExamine, GEN_1_678, GEN_LAST},
		{0x8C, Opcode_Sys81_ServiceProbe1, GEN_1_678, GEN_LAST},
		{0x8D, Opcode_Sys81_ServiceProbe2, GEN_1_678, GEN_LAST},
		{0x8E, Opcode_Sys81_ServiceProbe3, GEN_1_678, GEN_LAST},
		{0x8F, Opcode_Sys81_ServiceProbe4, GEN_1_678, GEN_LAST},
	};
	Vm_FillTable(o, o->vm.optable81, OPFAM_81, ops, BGI_COUNTOF(ops));
}
