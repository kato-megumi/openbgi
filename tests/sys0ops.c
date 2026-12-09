/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * tests/sys0ops.c - unit test of the re-ported "80 xx" instructions
 *                   (src/vm/ops_sys.c; the frame-time diagnostics they
 *                   read live in src/sys/present.c); built as
 *                   test_sys0ops by `make test`
 *
 * The handlers run exactly as the dispatcher calls them, through
 * o->vm.optable80 of the 1.669 profile (all six sub-opcodes are in it),
 * on a thread of their own.  Covered:
 *
 *   frame time  - "80 03": the count bounds (0 and 601 refused without
 *                 writing), newest first, the copy stops at `count` and
 *                 wraps at the ring's end; "80 09" 0 before the first
 *                 present and the stamped tick after one
 *   list dirs   - "80 26": the packed NUL-terminated names of the
 *                 matching directories (files, "." and ".." left out),
 *                 count-only without a buffer, the `max` cap, -1 at the
 *                 first name that does not fit, 0 without a match
 *   queue flag  - "80 9F": the vendor's unknown-queue answer for every
 *                 id and value
 *   decode work - "80 CF": dst, src, param -> the decoded size (DSC, SDC,
 *                 raw copy of `param` bytes, 0 for data that does not decode)
 *   uninstaller - "80 EA": the formatted notice, nothing pushed
 *
 * A failure means an instruction pops, pushes or answers differently
 * from the original.
 */
#include "bgi/vm.h"
#include "bgi/codec.h"
#include "bgi/core.h"
#include "bgi/display.h"
#include "bgi/fs.h"
#include "bgi/sys.h"
#include "bgi/version.h"
#include "bgi/gfx.h"

#include "testhost.h"

#include <stdio.h>
#include <string.h>

#include "check.h"

static OpenBGI_t* o;
static Thread_t* t;

// a pointer to byte `off` of the thread's data area, with the selected profile's tag
static uint32_t Data(uint32_t off)
{
	return off | VM_TAG_DATA(o);
}

// run family instruction "80 `sub`"; the scheduler code it returns
static int Run(uint32_t sub)
{
	if(!o->vm.optable80[sub])
	{
		CHECK(!"the profile has no handler for the sub-opcode");
		return -1;
	}
	return o->vm.optable80[sub](o, t);
}

// the same, for an instruction that pushes exactly one value: what it pushed
static uint32_t RunV(uint32_t sub)
{
	CHECK(Run(sub) == 0);
	return Thread_Pop(t);
}

// drain the evaluation stack between the calls (a failed check must not
// spill into the next one)
static void Reset(void)
{
	t->sp = 0;
}

static void TestFrameTime(void)
{
	uint32_t* dst = (uint32_t*)(t->data + 0x200);
	uint32_t a, i;

	// the ring starts zeroed: a copy of 2 reads two zero entries
	Reset();
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 2);
	CHECK(RunV(0x03) == 1);
	CHECK(dst[0] == 0 && dst[1] == 0);

	// a count outside 1 .. 600 is refused without writing
	for(i = 0; i < 602; i++)
		dst[i] = 0xDEADBEEFu;
	Reset();
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 0);
	CHECK(RunV(0x03) == 0);
	Reset();
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 601);
	CHECK(RunV(0x03) == 0);
	CHECK(dst[0] == 0xDEADBEEFu && dst[601] == 0xDEADBEEFu);

	// three passes: the first entry is the ring's 0 for a pass without a
	// predecessor, then one 2 ms after it and one 1 ms after that; the
	// copy starts at the newest wherever the ring's index is
	a = GetTicks(o);
	Display_FrameTick(o);         // lands on the same ms: its delta is not read
	while(GetTicks(o) < a + 2) {} // two ms forward
	Display_FrameTick(o);
	while(GetTicks(o) < a + 3) {} // one ms forward
	Display_FrameTick(o);

	for(i = 0; i < 602; i++)
		dst[i] = 0xDEADBEEFu;
	Reset();
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 2);
	CHECK(RunV(0x03) == 1);
	CHECK(dst[0] == 1 && dst[1] == 2); // newest first
	CHECK(dst[2] == 0xDEADBEEFu);      // exactly `count` entries

	// the whole ring: the index sits near the ring's end (three passes so
	// far), so the copy takes the entries after the index first and then
	// wraps to the ring's start
	Reset();
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 600);
	CHECK(RunV(0x03) == 1);
	CHECK(dst[0] == 1 && dst[1] == 2);
	CHECK(dst[600] == 0xDEADBEEFu); // nothing past the count
}

static void TestLastPresent(void)
{
	uint32_t v;

	// nothing has been presented yet: 0
	Reset();
	CHECK(RunV(0x09) == 0);

	// a pass that presents a frame stamps the tick, which "80 09" reads
	Present_Allow(o, 1);
	Display_Enable(o, 1);
	Present_RequestFull(o);
	CHECK(PresentFrame(o) == 0);
	Reset();
	v = RunV(0x09);
	CHECK(v != 0 && v == Display_LastPresentMs(o));
}

static void TestListDirs(void)
{
	char* p;
	FsFile_t* f;
	int sawA = 0, sawB = 0;

	// the fixtures: two directories and a file the pattern also matches
	Fs_DirRemove(o, "sys0_dirs_a");
	Fs_DirRemove(o, "sys0_dirs_b");
	Fs_FileDelete(o, "sys0_dirs_c");
	CHECK(Fs_DirCreate(o, "sys0_dirs_a"));
	CHECK(Fs_DirCreate(o, "sys0_dirs_b"));
	f = Fs_FileCreate(o, "sys0_dirs_c");
	CHECK(f != NULL);
	Fs_FileClose(f);

	strcpy(t->data + 0x400, "sys0_none_*");
	strcpy(t->data + 0x420, "sys0_dirs_*");

	// nothing matches: 0
	Reset();
	Thread_Push(t, 0);            // buf: none, count only
	Thread_Push(t, 0x200);        // bufSize
	Thread_Push(t, Data(0x400));  // pattern
	Thread_Push(t, 0);            // max
	CHECK(RunV(0x26) == 0);

	// the matching directories, packed and NUL-terminated; the file and
	// "." / ".." are left out (the order is the file system's)
	memset(t->data + 0x200, 0xEE, 0x200);
	Reset();
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 0x200);
	Thread_Push(t, Data(0x420));
	Thread_Push(t, 0);
	CHECK(RunV(0x26) == 2);
	p = (char*)(t->data + 0x200);
	while(*p)
	{
		if(strcmp(p, "sys0_dirs_a") == 0)
			sawA = 1;
		if(strcmp(p, "sys0_dirs_b") == 0)
			sawB = 1;
		CHECK(strcmp(p, "sys0_dirs_c") != 0 && strcmp(p, ".") != 0 && strcmp(p, "..") != 0);
		p += strlen(p) + 1;
	}
	CHECK(sawA && sawB);

	// at most `max` names: one name packed, nothing behind it
	memset(t->data + 0x200, 0xEE, 0x200);
	Reset();
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 0x200);
	Thread_Push(t, Data(0x420));
	Thread_Push(t, 1);
	CHECK(RunV(0x26) == 1);
	p = (char*)(t->data + 0x200);
	CHECK(*p != (char)0xEE);              // the name is there
	CHECK(p[strlen(p) + 1] == (char)0xEE); // the one name, then untouched

	// the first name that does not fit ends it: -1, nothing written
	memset(t->data + 0x200, 0xEE, 0x200);
	Reset();
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 4);
	Thread_Push(t, Data(0x420));
	Thread_Push(t, 0);
	CHECK(RunV(0x26) == 0xFFFFFFFFu);
	CHECK(*(uint32_t*)(t->data + 0x200) == 0xEEEEEEEEu);

	// the fixtures go
	CHECK(Fs_DirRemove(o, "sys0_dirs_a"));
	CHECK(Fs_DirRemove(o, "sys0_dirs_b"));
	CHECK(Fs_FileDelete(o, "sys0_dirs_c"));
}

static void TestQueueFlag(void)
{
	// the decode-request queue registry has no counterpart here, so every
	// id is unknown: the vendor's answer for one, whatever the value
	Reset();
	Thread_Push(t, 1); // value
	Thread_Push(t, 3); // id
	CHECK(RunV(0x9F) == 1);
	Reset();
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(RunV(0x9F) == 1);
	Reset();
	Thread_Push(t, 5); // a value the vendor would reject with its 2
	Thread_Push(t, 1);
	CHECK(RunV(0x9F) == 1);
}

static void TestDecodeThread(void)
{
	uint8_t plain[100];
	uint8_t* enc;
	uint32_t encSize, i;

	for(i = 0; i < sizeof plain; i++)
		plain[i] = (uint8_t)(i * 7 + (i >> 3));

	// DSC FORMAT 1.00: the decoded bytes land in dst, the size is pushed
	enc = BGI_DscEncode(plain, sizeof plain, 0x1234, &encSize);
	CHECK(enc != NULL && encSize < 0x400);
	if(enc)
	{
		memset(t->data + 0x200, 0xcc, 0x100);
		memcpy(t->data + 0x400, enc, encSize);
		Reset();
		Thread_Push(t, Data(0x200)); // dst
		Thread_Push(t, Data(0x400)); // src
		Thread_Push(t, encSize);     // param (not read for DSC)
		CHECK(RunV(0xCF) == sizeof plain);
		CHECK(memcmp(t->data + 0x200, plain, sizeof plain) == 0 && (uint8_t)t->data[0x200 + sizeof plain] == 0xcc);
		CHECK(t->sp == 0);

		// a header announcing more than the stream holds fails and leaves dst alone
		((uint32_t*)(t->data + 0x400))[5] = sizeof plain + 1; // outSize at +0x14
		memset(t->data + 0x200, 0xcc, 0x100);
		Reset();
		Thread_Push(t, Data(0x200));
		Thread_Push(t, Data(0x400));
		Thread_Push(t, encSize);
		CHECK(RunV(0xCF) == 0);
		CHECK((uint8_t)t->data[0x200] == 0xcc);
		BGI_Free(enc);
	}

	// SDC FORMAT 1.00 goes through the SDC decoder
	enc = (uint8_t*)BGI_Alloc(sizeof plain * 2 + 0x40);
	encSize = SdcEncode(o, enc, plain, sizeof plain);
	CHECK(encSize != 0 && encSize < 0x400);
	if(encSize)
	{
		memset(t->data + 0x200, 0xcc, 0x100);
		memcpy(t->data + 0x400, enc, encSize);
		Reset();
		Thread_Push(t, Data(0x200));
		Thread_Push(t, Data(0x400));
		Thread_Push(t, encSize);
		CHECK(RunV(0xCF) == sizeof plain);
		CHECK(memcmp(t->data + 0x200, plain, sizeof plain) == 0);
	}
	BGI_Free(enc);

	// anything else is copied, `param` bytes
	memcpy(t->data + 0xa00, plain, sizeof plain);
	memset(t->data + 0x200, 0xcc, 0x100);
	Reset();
	Thread_Push(t, Data(0x200));
	Thread_Push(t, Data(0xa00));
	Thread_Push(t, 40);
	CHECK(RunV(0xCF) == 40);
	CHECK(memcmp(t->data + 0x200, plain, 40) == 0 && (uint8_t)t->data[0x200 + 40] == 0xcc);

	// and nothing to copy is a failure
	Reset();
	Thread_Push(t, Data(0x200));
	Thread_Push(t, Data(0xa00));
	Thread_Push(t, 0);
	CHECK(RunV(0xCF) == 0);
}

static void TestUninstMessage(void)
{
	char expect[0x104];
	uint32_t sp = t->sp;

	sprintf(expect, "Uninstaller for %s is executing.", Engine_ProductName(o));
	Reset();
	Thread_Push(t, Data(0x200));
	CHECK(Run(0xEA) == 0);
	CHECK(strcmp((char*)(t->data + 0x200), expect) == 0);
	CHECK(t->sp == sp); // nothing pushed
}

int main(void)
{
	o = OpenBGI_New(OS_Host());
	if(!o)
		return 1;
	TestHost_SetEnv("BGI_MSGBOX_STDERR", "1"); // error boxes go to stderr instead of a dialog
	OS_Init();
	CHECK(Engine_SelectProfile(o, "1.669")); // all six sub-opcodes are in it
	Vm_TablesInit(o);
	t = Thread_New(o, 0x100, 0x1000, 0x1000);
	CHECK(t != NULL && t->valid);
	Gfx_Create(o, 0xffffffffu, 1); // "80 09" reads the stamp a presenting pass writes, so the frame path needs its gfx

	TestFrameTime();
	TestLastPresent();
	TestListDirs();
	TestQueueFlag();
	TestDecodeThread();
	TestUninstMessage();

	Thread_Delete(o, t);
	OS_Shutdown();
	if(gFails)
	{
		printf("%d failure(s)\n", gFails);
		return 1;
	}
	printf("ok\n");
	return 0;
}
