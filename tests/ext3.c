/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * tests/ext3.c - unit test of the "E0 xx" family of the script VM
 *                (src/vm/ops_ext3.c, declared in bgi/vm.h); built as
 *                test_ext3 by `make test`
 *
 * The handlers run exactly as the dispatcher calls them, through
 * o->vm.optableE0 of the 1.669 profile first - all nine sub-opcodes
 * are defined there - then of 1.678 and 1.685 (each switch re-fills
 * the tables; "E0 94"/"E0 96" die with 1.685), on a thread of their
 * own.  Their contracts are pinned by the vendor decompiles cited in
 * src/vm/ops_ext3.c: the stack order of every operand, the status
 * codes 0/1/2/3/4, the selector arithmetic of the flag stores
 * (code>>8 group, code&0xFF slot) with their store into the group's
 * flags[] array, the 8-byte collection rows of the collects and the
 * memset-all of the clears.
 *
 * The groups of tests, in the order they run:
 *
 *   profile     - the nine sub-opcodes are served, the empty ones are not
 *   empty       - the answers an empty registry gives (count 0, status 3,
 *                 the kind-not-0/1 status 1)
 *   registry    - through the debugger registration (which happens
 *                 outside the VM in the original): the collection rows
 *                 and their group order, the "E0 92" store into flags[]
 *                 (values[] untouched) with its statuses 0/3/4, the file
 *                 dumps' statuses 0/2 and their contents, the memset of
 *                 "E0 96" leaving the flags alone, the flag store's
 *                 balanced stack, and the registry after unregistering
 *   census      - the three dialogs pop and push nothing (the thread
 *                 census walks a live thread list)
 *   new slots   - the 1.678 line: "E0 20" and "E0 3F" beside the
 *                 moved watch slots - the collect "E0 91" with its
 *                 null-out guard, the flag store "E0 93", the file
 *                 dump "E0 92" in its new line format and the clear
 *                 "E0 90" - the old "E0 94"/"E0 96" retiring with the
 *                 line, the dialog answering for the missing gfx, and
 *                 the unit table formatted byte-exactly
 *   later line  - 1.685 keeps the moved slots exactly as 1.678 left
 *                 them, and the census dialogs retire with it
 *
 * A failure means an instruction computes, pushes or pops differently
 * from the original, which every script of the family would notice.
 */
#include "bgi/vm.h"
#include "bgi/core.h"
#include "bgi/fs.h"
#include "bgi/host.h"
#include "bgi/version.h"

#include "testhost.h"

#include <stdio.h>
#include <string.h>

#include "check.h"

// the debugger support of the watch registry (registration happens
// outside the VM in the original; the symbols live in src/vm/ops_ext3.c,
// no public header declares them yet)
void Ext3_RegisterWatchGroup(int id, int count, int* values, int* flags);
void Ext3_UnregisterWatchGroup(int id);

static OpenBGI_t* o;
static Thread_t* t;

// the scratch directory the file dumps write into (with trailing '/')
static char s_base[0x100];

// a pointer to byte `off` of the thread's data area, with the selected profile's tag
static uint32_t Data(uint32_t off)
{
	return off | VM_TAG_DATA(o);
}

// the dword at byte `off` of the data area
static uint32_t DWord(uint32_t off)
{
	uint32_t v;
	memcpy(&v, t->data + off, 4);
	return v;
}

// put a NUL-terminated string into the data area and answer its pointer
static uint32_t StageString(uint32_t off, const char* s)
{
	strcpy((char*)t->data + off, s);
	return Data(off);
}

// read the whole file `name` of the scratch directory into buf (NUL after
// the data); the number of bytes, or (uint32_t)-1 when there is none
static uint32_t ReadBack(const char* name, char* buf, uint32_t n)
{
	char path[0x208];
	FsFile_t* f;
	uint32_t size;
	snprintf(path, sizeof path, "%s%s", s_base, name);
	f = Fs_FileOpenRead(o, path);
	if(!f)
		return 0xFFFFFFFFu;
	size = Fs_FileSize(f);
	if(size < n)
	{
		Fs_FileRead(f, buf, size);
		buf[size] = 0;
	}
	else
		size = 0xFFFFFFFFu;
	Fs_FileClose(f);
	return size;
}

// run family instruction "E0 `sub`" and return what it pushed
static uint32_t Run(uint32_t sub)
{
	if(!o->vm.optableE0[sub])
	{
		CHECK(!"the profile has no handler for the sub-opcode");
		return 0xFFFFFFFF;
	}
	o->vm.optableE0[sub](o, t);
	return Thread_Pop(t);
}

// run a handler that pops its operands and pushes nothing; the stack
// must come out balanced
static void RunVoid(uint32_t sub)
{
	uint32_t spBefore = t->sp;
	CHECK(o->vm.optableE0[sub] != NULL);
	o->vm.optableE0[sub](o, t);
	CHECK(t->sp == spBefore);
}

// drain the evaluation stack between the calls (every handler leaves it
// balanced; this keeps a failed check from spilling into the next one)
static void Reset(void)
{
	t->sp = 0;
}

static void TestProfile(void)
{
	static const uint32_t served[] = {0x00, 0x40, 0x80, 0x90, 0x92, 0x94, 0x96, 0xC0, 0xC2};
	uint32_t i;
	for(i = 0; i < sizeof served / sizeof served[0]; i++)
		CHECK(o->vm.optableE0[served[i]] != NULL);
	// the empty slots stay empty: the "undefined instruction" error
	CHECK(o->vm.optableE0[0x01] == NULL && o->vm.optableE0[0xC1] == NULL);
}

static void TestEmptyRegistry(void)
{
	// "E0 90" of nothing collects nothing
	Reset();
	Thread_Push(t, Data(0x300));
	CHECK(Run(0x90) == 0);

	// "E0 92" of a group nobody registered answers 3 (the code's high
	// byte is the group id, the low byte the slot)
	Reset();
	Thread_Push(t, 0x0105); // code (below)
	Thread_Push(t, 7);      // value (on top)
	CHECK(Run(0x92) == 3);

	// "E0 96" of nothing clears nothing and pushes nothing
	Reset();
	RunVoid(0x96);

	// kind 2 is neither 0 nor 1: status 1, no file ("E0 94", "E0 C2")
	Reset();
	Thread_Push(t, StageString(0x400, "denied.txt"));
	Thread_Push(t, 2); // kind (on top)
	CHECK(Run(0x94) == 1);
	Reset();
	Thread_Push(t, StageString(0x400, "denied.txt"));
	Thread_Push(t, 2);
	CHECK(Run(0xC2) == 1);
}

static void TestWatchRegistry(void)
{
	static int values1[3]; // group 1: {0, 5, 7}
	static int flags1[3];  //         {0, 0, 1}: slot 2 is flagged out
	static int values2[1]; // group 2: {3}
	static int flags2[1];
	char buf[0x100];

	values1[0] = 0; values1[1] = 5; values1[2] = 7;
	flags1[0] = 0; flags1[1] = 0; flags1[2] = 1;
	values2[0] = 3;
	flags2[0] = 0;
	Ext3_RegisterWatchGroup(1, 3, values1, flags1);
	Ext3_RegisterWatchGroup(2, 1, values2, flags2); // newer: the list head

	// "E0 90": the rows of the slots with a value and no flag bit 0, the
	// newer group first, then the count
	Reset();
	Thread_Push(t, Data(0x300));
	CHECK(Run(0x90) == 2);
	CHECK(DWord(0x300) == 0x200u && DWord(0x304) == 3u); // (2 << 8) | 0, 3
	CHECK(DWord(0x308) == 0x101u && DWord(0x30C) == 5u); // (1 << 8) | 1, 5

	// "E0 92": the store goes into the group's flags[] (values[] stays);
	// the stack holds code below, value on top
	Reset();
	Thread_Push(t, 0x0100);
	Thread_Push(t, 9);
	CHECK(Run(0x92) == 0);
	CHECK(flags1[0] == 9 && values1[0] == 0);
	Reset();
	Thread_Push(t, 0x0200);
	Thread_Push(t, 4);
	CHECK(Run(0x92) == 0);
	CHECK(flags2[0] == 4 && values2[0] == 3);

	// the selector arithmetic: a slot past the count answers 4, a group
	// nobody registered 3 - including group 0, which only differs from
	// the slot byte of the codes above
	Reset();
	Thread_Push(t, 0x0103);
	Thread_Push(t, 1);
	CHECK(Run(0x92) == 4);
	Reset();
	Thread_Push(t, 0x0001);
	Thread_Push(t, 1);
	CHECK(Run(0x92) == 3);
	Reset();
	Thread_Push(t, 0x0300);
	Thread_Push(t, 1);
	CHECK(Run(0x92) == 3);

	// "E0 94" kind 0 writes beside the game directory: one line per
	// collected slot (group 2's "0200" then group 1's "0101"; slot 2 of
	// group 1 has a value but is flagged out, slot 0 a flag but no value)
	Reset();
	Thread_Push(t, StageString(0x440, "watch.txt"));
	Thread_Push(t, 0);
	CHECK(Run(0x94) == 0);
	CHECK(ReadBack("watch.txt", buf, sizeof buf - 1) == 30u);
	CHECK(strstr(buf, "0200 = 3 (0x3)") != NULL);
	CHECK(strstr(buf, "0101 = 5 (0x5)") != NULL);

	// an unopenable name answers 2
	Reset();
	Thread_Push(t, StageString(0x480, "missing_dir\\watch.txt"));
	Thread_Push(t, 0);
	CHECK(Run(0x94) == 2);

	// kind 1 asks for the shell folder (the desktop); the dump fails
	// there for a name whose directory is missing, whatever the folder
	// came out as
	Reset();
	Thread_Push(t, StageString(0x480, "missing_dir\\watch.txt"));
	Thread_Push(t, 1);
	CHECK(Run(0x94) == 2);

	// "E0 C2" writes the script log list, which the port never fills:
	// the file exists and is empty
	Reset();
	Thread_Push(t, StageString(0x4C0, "log.txt"));
	Thread_Push(t, 0);
	CHECK(Run(0xC2) == 0);
	CHECK(ReadBack("log.txt", buf, sizeof buf - 1) == 0u);

	// "E0 C0" stores its value and pushes nothing; it pops one operand,
	// so no RunVoid - the stack must come out one lighter
	Reset();
	Thread_Push(t, 0xDEAD);
	CHECK(o->vm.optableE0[0xC0] != NULL);
	o->vm.optableE0[0xC0](o, t);
	CHECK(t->sp == 0);

	// "E0 96" zeroes every group's values[] and leaves the flags alone;
	// nothing is collected any more
	Reset();
	RunVoid(0x96);
	CHECK(values1[0] == 0 && values1[1] == 0 && values1[2] == 0);
	CHECK(flags1[0] == 9 && flags1[1] == 0 && flags1[2] == 1);
	CHECK(values2[0] == 0 && flags2[0] == 4);
	Reset();
	Thread_Push(t, Data(0x300));
	CHECK(Run(0x90) == 0);

	// after the debugger unregisters, the groups are unknown again (and
	// an id that is already gone is no-op)
	Ext3_UnregisterWatchGroup(1);
	Ext3_UnregisterWatchGroup(2);
	Ext3_UnregisterWatchGroup(1);
	Reset();
	Thread_Push(t, 0x0100);
	Thread_Push(t, 1);
	CHECK(Run(0x92) == 3);
	Reset();
	Thread_Push(t, Data(0x300));
	CHECK(Run(0x90) == 0);

	// the dump of nothing still succeeds, as an empty file
	Reset();
	Thread_Push(t, StageString(0x440, "after.txt"));
	Thread_Push(t, 0);
	CHECK(Run(0x94) == 0);
	CHECK(ReadBack("after.txt", buf, sizeof buf - 1) == 0u);
}

static void TestCensusDialogs(void)
{
	// the dialogs pop and push nothing; the thread census walks the
	// live list behind the root thread, which the engine's boot owns -
	// make one the way the other tests do
	Thread_t* child;
	o->vm.rootThread = Thread_New(o, 0, 0, 0);
	CHECK(o->vm.rootThread != NULL);
	child = Thread_SpawnChild(o, o->vm.rootThread, 0x10, 0x100, 0x100);
	CHECK(child != NULL);
	Reset();
	RunVoid(0x00);
	RunVoid(0x40);
	RunVoid(0x80);
	CHECK(Thread_KillChild(o, o->vm.rootThread, child));
	RunVoid(0x80);
	Thread_Delete(o, o->vm.rootThread);
	o->vm.rootThread = NULL;
}

// the slots the 1.678 line adds beside the old ones: the guarded
// collect and the flag store of "E0 91"/"E0 93", the object dialog
// "E0 20" without gfx, and the unit table "E0 3F" in its exact text
static void TestNewSlots(void)
{
	static int values1[3]; // group 1: {0, 5, 7}, slot 2 flagged out
	static int flags1[3];
	static int values2[1]; // group 2: {3}
	static int flags2[1];
	static const char text[] =
		"- Group [ 0 ] -\n\n"
		"\tUnit [   0 ] / Validity : TRUE  / Visibility : TRUE  / "
		"Position(  100,  200 ) / Origin(   10,   20 ) / "
		"Bitmaps : 4 / ChangeInterval : 30 / BaseBitmaps( 1, 2, 3, 4 ) / BitmapForVPD : 9\n"
		"\tUnit [   1 ] / Validity : FALSE / Visibility : TRUE  / "
		"Position(    0,    1 ) / Origin(    2,    3 ) / "
		"Bitmaps : 0 / ChangeInterval : 0 / BaseBitmaps( 0, 0, 0, 0 ) / BitmapForVPD : 0\n"
		"\n";
	char buf[0x100];
	uint32_t* d;
	uint32_t* unit;

	// the 1.678 move retired the old dump and clear slots (kOpSet
	// turns them off at the line); the census dialogs live on
	CHECK(o->vm.optableE0[0x94] == NULL && o->vm.optableE0[0x96] == NULL);
	CHECK(o->vm.optableE0[0x00] != NULL && o->vm.optableE0[0x40] != NULL
		&& o->vm.optableE0[0x80] != NULL);

	values1[0] = 0; values1[1] = 5; values1[2] = 7;
	flags1[0] = 0; flags1[1] = 0; flags1[2] = 1;
	values2[0] = 3;
	flags2[0] = 0;
	Ext3_RegisterWatchGroup(1, 3, values1, flags1);
	Ext3_RegisterWatchGroup(2, 1, values2, flags2);

	// "E0 91" collects the rows - the newer group first - and a null
	// out pointer only measures the count
	Reset();
	Thread_Push(t, Data(0x300));
	CHECK(Run(0x91) == 2);
	CHECK(DWord(0x300) == 0x200u && DWord(0x304) == 3u);
	CHECK(DWord(0x308) == 0x101u && DWord(0x30C) == 5u);
	Reset();
	Thread_Push(t, 0);
	CHECK(Run(0x91) == 2);

	// "E0 93" stores into the flags; the selector keeps its miss and
	// range statuses
	Reset();
	Thread_Push(t, 0x0100);
	Thread_Push(t, 9);
	CHECK(Run(0x93) == 0);
	CHECK(flags1[0] == 9 && values1[0] == 0);
	Reset();
	Thread_Push(t, 0x0300); // a group nobody registered
	Thread_Push(t, 1);
	CHECK(Run(0x93) == 3);
	Reset();
	Thread_Push(t, 0x0103); // a slot past the count
	Thread_Push(t, 1);
	CHECK(Run(0x93) == 4);

	// "E0 92" is the file dump now, in its new line format: the group
	// id as it is, no hex echo of the value
	Reset();
	Thread_Push(t, StageString(0x440, "watch2.txt"));
	Thread_Push(t, 0);
	CHECK(Run(0x92) == 0);
	CHECK(ReadBack("watch2.txt", buf, sizeof buf - 1) == 22u);
	CHECK(strstr(buf, "0x0200 : 3\n") != NULL);
	CHECK(strstr(buf, "0x0101 : 5\n") != NULL);

	// the kind and open errors keep their statuses
	Reset();
	Thread_Push(t, StageString(0x480, "watch2.txt"));
	Thread_Push(t, 2);
	CHECK(Run(0x92) == 1);
	Reset();
	Thread_Push(t, StageString(0x480, "missing_dir\\watch2.txt"));
	Thread_Push(t, 0);
	CHECK(Run(0x92) == 2);

	// "E0 90" is the clear now: nothing is left to collect, the flags
	// stay as they are
	Reset();
	RunVoid(0x90);
	CHECK(values1[1] == 0 && values2[0] == 0 && flags1[0] == 9);
	Reset();
	Thread_Push(t, 0);
	CHECK(Run(0x91) == 0);

	// "E0 20" (out, dialogId, handle, title): without gfx every handle
	// resolves nowhere - the stub's 7
	Reset();
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0x20) == 7);

	// "E0 3F" (out, desc): the descriptor is dword 0 the group count
	// (1..0x100) and dword 1 the groups, a group is 0x40 bytes (dword 0
	// the unit count of its low word, dword 2 the units) and a unit is
	// 0xC4 bytes, thirteen dwords: valid, visible, position, origin,
	// bitmaps, interval, four base bitmaps, the VPD one
	d = (uint32_t*)(t->data + 0x500);
	d[0] = 1;
	d[1] = Data(0x580);
	d = (uint32_t*)(t->data + 0x580);
	d[0] = 2;
	d[2] = Data(0x600);
	unit = (uint32_t*)(t->data + 0x600);
	unit[0] = 1; unit[1] = 1; unit[2] = 100; unit[3] = 200;
	unit[4] = 10; unit[5] = 20; unit[6] = 4; unit[7] = 30;
	unit[8] = 1; unit[9] = 2; unit[10] = 3; unit[11] = 4; unit[12] = 9;
	unit = (uint32_t*)(t->data + 0x6C4);
	unit[0] = 0; unit[1] = 1; unit[2] = 0; unit[3] = 1;
	unit[4] = 2; unit[5] = 3; unit[6] = 0; unit[7] = 0;
	unit[8] = 0; unit[9] = 0; unit[10] = 0; unit[11] = 0; unit[12] = 0;
	Reset();
	Thread_Push(t, Data(0x800));
	Thread_Push(t, Data(0x500));
	CHECK(Run(0x3F) == (uint32_t)strlen(text));
	CHECK(strcmp((char*)t->data + 0x800, text) == 0);
	Reset();
	Thread_Push(t, 0); // a null out measures the length
	Thread_Push(t, Data(0x500));
	CHECK(Run(0x3F) == (uint32_t)strlen(text));

	// the failures answer 0xFFFFFFFF and write nothing into the out
	// text: a group count of none or past 0x100, a null groups pointer,
	// a unit count of none or past 0x400, a null units pointer, a null
	// descriptor
	d = (uint32_t*)(t->data + 0x500);
	*(uint32_t*)(t->data + 0x800) = 0xEEEEEEEEu;
	d[0] = 0;
	Reset();
	Thread_Push(t, Data(0x800));
	Thread_Push(t, Data(0x500));
	CHECK(Run(0x3F) == 0xFFFFFFFFu);
	CHECK(DWord(0x800) == 0xEEEEEEEEu);
	d[0] = 0x101;
	Reset();
	Thread_Push(t, Data(0x800));
	Thread_Push(t, Data(0x500));
	CHECK(Run(0x3F) == 0xFFFFFFFFu);
	CHECK(DWord(0x800) == 0xEEEEEEEEu);
	d[0] = 1;
	d[1] = 0;
	Reset();
	Thread_Push(t, Data(0x800));
	Thread_Push(t, Data(0x500));
	CHECK(Run(0x3F) == 0xFFFFFFFFu);
	CHECK(DWord(0x800) == 0xEEEEEEEEu);
	d[1] = Data(0x580);
	*(uint32_t*)(t->data + 0x580) = 0;
	Reset();
	Thread_Push(t, Data(0x800));
	Thread_Push(t, Data(0x500));
	CHECK(Run(0x3F) == 0xFFFFFFFFu);
	CHECK(DWord(0x800) == 0xEEEEEEEEu);
	*(uint32_t*)(t->data + 0x580) = 0x401;
	Reset();
	Thread_Push(t, Data(0x800));
	Thread_Push(t, Data(0x500));
	CHECK(Run(0x3F) == 0xFFFFFFFFu);
	CHECK(DWord(0x800) == 0xEEEEEEEEu);
	*(uint32_t*)(t->data + 0x580) = 2;
	*(uint32_t*)(t->data + 0x588) = 0;
	Reset();
	Thread_Push(t, Data(0x800));
	Thread_Push(t, Data(0x500));
	CHECK(Run(0x3F) == 0xFFFFFFFFu);
	CHECK(DWord(0x800) == 0xEEEEEEEEu);
	Reset();
	Thread_Push(t, Data(0x800));
	Thread_Push(t, 0);
	CHECK(Run(0x3F) == 0xFFFFFFFFu);
	CHECK(DWord(0x800) == 0xEEEEEEEEu);
	// the staging intact, the text comes back
	*(uint32_t*)(t->data + 0x588) = Data(0x600);
	Reset();
	Thread_Push(t, Data(0x800));
	Thread_Push(t, Data(0x500));
	CHECK(Run(0x3F) == (uint32_t)strlen(text));
	CHECK(strcmp((char*)t->data + 0x800, text) == 0);

	// the registry is the registrant's to drop
	Ext3_UnregisterWatchGroup(1);
	Ext3_UnregisterWatchGroup(2);
}

// 1.685 keeps the moved slots exactly as 1.678 left them, census dialogs
// included (aokana subtable 0x14015edd0: 00/40/80 populated, 94/96 empty)
static void TestRenumber(void)
{
	static int values3[1]; // group 3: {3}, fresh for this profile
	static int flags3[1];
	char buf[0x100];

	// the 1.678-retired slots stay retired; the census dialogs stay
	CHECK(o->vm.optableE0[0x94] == NULL && o->vm.optableE0[0x96] == NULL);
	CHECK(o->vm.optableE0[0x00] != NULL && o->vm.optableE0[0x40] != NULL
		&& o->vm.optableE0[0x80] != NULL);

	// the registry is the debugger's, not the profile's: a fresh
	// group answers through the moved slots
	values3[0] = 3;
	flags3[0] = 0;
	Ext3_RegisterWatchGroup(3, 1, values3, flags3);
	Reset();
	Thread_Push(t, Data(0x300));
	CHECK(Run(0x91) == 1);
	CHECK(DWord(0x300) == 0x300u && DWord(0x304) == 3u);

	// "E0 92" dumps in the same new line format
	Reset();
	Thread_Push(t, StageString(0x440, "watch3.txt"));
	Thread_Push(t, 0);
	CHECK(Run(0x92) == 0);
	CHECK(ReadBack("watch3.txt", buf, sizeof buf - 1) == 11u);
	CHECK(strcmp(buf, "0x0300 : 3\n") == 0);

	// the kind and open errors keep their statuses
	Reset();
	Thread_Push(t, StageString(0x480, "watch3.txt"));
	Thread_Push(t, 2);
	CHECK(Run(0x92) == 1);
	Reset();
	Thread_Push(t, StageString(0x480, "missing_dir\\watch3.txt"));
	Thread_Push(t, 0);
	CHECK(Run(0x92) == 2);

	// the flag store sits at "E0 93", and an armed slot drops out
	Reset();
	Thread_Push(t, 0x0300);
	Thread_Push(t, 1);
	CHECK(Run(0x93) == 0);
	CHECK(flags3[0] == 1 && values3[0] == 3);
	Reset();
	Thread_Push(t, 0);
	CHECK(Run(0x91) == 0);

	// "E0 90" is still the clear
	Reset();
	RunVoid(0x90);
	CHECK(values3[0] == 0 && flags3[0] == 1);

	// the registry is the registrant's to drop
	Ext3_UnregisterWatchGroup(3);
}

int main(void)
{
	char dir[0x100];
	char path[0x208];

	o = OpenBGI_New(OS_Host());
	if(!o)
		return 1;
	TestHost_SetEnv("BGI_MSGBOX_STDERR", "1"); // error boxes go to stderr instead of a dialog
	OS_Init();
	CHECK(Engine_SelectProfile(o, "1.669")); // all nine sub-opcodes are defined there
	Vm_TablesInit(o);
	t = Thread_New(o, 0x100, 0x1000, 0x1000);
	CHECK(t != NULL && t->valid);

	// the dumps' kind 0 prefixes the game directory (the vendor's root
	// path getter); point it at a scratch directory of this run
	TestHost_ScratchName(dir, sizeof dir, "ext3");
	TestHost_Mkdir(dir);
	snprintf(s_base, sizeof s_base, "%s/", dir);
	strcpy(o->files.baseDir, s_base);

	TestProfile();
	TestEmptyRegistry();
	TestWatchRegistry();
	TestCensusDialogs();
	CHECK(Engine_SelectProfile(o, "1.678")); // the watch slots move
	Vm_TablesInit(o);
	TestNewSlots();
	CHECK(Engine_SelectProfile(o, "1.685")); // the later line keeps them
	Vm_TablesInit(o);
	TestRenumber();

	// the files the dumps made (a failed run keeps the directory)
	snprintf(path, sizeof path, "%swatch.txt", s_base);
	remove(path);
	snprintf(path, sizeof path, "%swatch2.txt", s_base);
	remove(path);
	snprintf(path, sizeof path, "%swatch3.txt", s_base);
	remove(path);
	snprintf(path, sizeof path, "%slog.txt", s_base);
	remove(path);
	snprintf(path, sizeof path, "%safter.txt", s_base);
	remove(path);
	TestHost_RemoveTree(dir);

	Ext3_UnregisterWatchGroup(1);
	Ext3_UnregisterWatchGroup(2);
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
