/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * tests/grp0ops.c - unit test of the clock gate and the vendor-only image
 *                   block of the "90 xx" family (src/vm/ops_gfx0.c); built
 *                   as test_grp0ops by `make test`
 *
 * The handlers run exactly as the dispatcher calls them, through
 * o->vm.optable90 of the 1.678 profile (amachoco's generation, where the
 * whole block is present), on a thread of their own.  Their contracts are
 * pinned by the vendor decompiles cited in src/vm/ops_gfx0.c: the stack
 * order of every operand, the push of `result == 0` where the vendor
 * translates its service result, the status-code dialogs of the fatals,
 * and the pack / factor arithmetic of 90 CF.
 *
 * The groups of tests, in the order they run:
 *
 *   clockgate    - "90 92" pops its flag and pushes nothing
 *   namefree     - "90 C1" against a real two-entry archive: the stored
 *                  (lower-cased) name is copied out on a loose match and
 *                  0 pushed, a miss leaves the buffer and pushes 1, an
 *                  unopenable archive behaves like a miss
 *   mirrorcopy   - "90 C2" direction 0 mirrors every row, direction 1
 *                  flips the rows, the slot is recreated with the
 *                  source's geometry; wrong direction, missing source
 *                  and a destination that cannot be made are fatals
 *   datachannel  - "90 C6" registers by the case-folded pair (bad depth
 *                  and duplicates push 0/1 as the vendor's `result == 0`
 *                  does), "90 C7" loads from the channel, moves it into
 *                  the loader cache on `remove` and then finds it there;
 *                  a bad bitmap number fatals before any lookup
 *   meshblit     - "90 C8" validates destination then source (the
 *                  vendor's two dialogs) and leaves the stack balanced
 *   encode       - "90 CE" checks the slot, the pixel budget, the format
 *                  and the JPEG quality in the vendor's order and then,
 *                  there being no encoder, writes a 0 size
 *   packparallax - "90 CF" turns the coordinates into the 16.16
 *                  parallax factors and packs them
 *
 * A failure means an instruction computes, pushes or pops differently
 * from the original, which every script of the block would notice.
 */
#include "bgi/vm.h"
#include "bgi/core.h"
#include "bgi/host.h"
#include "bgi/sys.h"
#include "bgi/file.h"
#include "bgi/gfx.h"
#include "bgi/gfx/bmpops.h"
#include "bgi/gfx/bitmap.h"
#include "bgi/version.h"
#include "bgi/error.h"
#include "bgi/request.h"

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

// the dword at byte `off` of the data area
static uint32_t DWord(uint32_t off)
{
	uint32_t v;
	memcpy(&v, t->data + off, 4);
	return v;
}

static void SetDWord(uint32_t off, uint32_t v)
{
	memcpy(t->data + off, &v, 4);
}

// a NUL-terminated string into the data area
static void Str(uint32_t off, const char* s)
{
	strcpy((char*)t->data + off, s);
}

// run family instruction "90 `sub`" and return what it pushed
static uint32_t Run(uint32_t sub)
{
	if(!o->vm.optable90[sub])
	{
		CHECK(!"the profile has no handler for the sub-opcode");
		return 0xFFFFFFFF;
	}
	o->vm.optable90[sub](o, t);
	return Thread_Pop(t);
}

// the same for an instruction that pushes nothing: only the balance is checked
static void RunNP(uint32_t sub)
{
	CHECK(o->vm.optable90[sub] != NULL);
	o->vm.optable90[sub](o, t);
	CHECK(t->sp == 0);
}

// drain the evaluation stack between the calls
static void Reset(void)
{
	t->sp = 0;
}

// a fatal ends in the innermost try frame with the script error value
static int Fatals(uint32_t sub)
{
	BgiTryFrame_t f;
	int fatal = 0;
	if(BGI_TRY(o, f))
		o->vm.optable90[sub](o, t);
	else
		fatal = 1;
	BGI_END_TRY(o, f);
	if(!fatal)
		CHECK(!"the instruction did not fatal");
	Request_Clear(o); // the caught fatal's box went: the host is not there to answer it
	return fatal && f.value == BGI_SCRIPT_ERROR_VALUE;
}

static void TestClockGate(void)
{
	printf("clockgate\n");
	Thread_Push(t, 1);
	RunNP(0x92);
	Thread_Push(t, 0);
	RunNP(0x92);
}

// an ARC20 archive of two entries: "Bg_A" with 16 bytes of data, "Title" empty;
// the index is read lower-cased, so the stored names are "bg_a" and "title"
static void WriteTestArc(void)
{
	uint8_t arc[16 + 2 * 0x80 + 16];
	FILE* f;
	memset(arc, 0, sizeof arc);
	memcpy(arc, "BURIKO ARC20", 12);
	arc[12] = 2;
	strcpy((char*)arc + 16, "Bg_A");
	{
		uint32_t off0 = 16 + 2 * 0x80, off1 = off0, size0 = 16, size1 = 0;
		memcpy(arc + 16 + 0x60, &off0, 4);
		memcpy(arc + 16 + 0x64, &size0, 4);
		strcpy((char*)arc + 16 + 0x80, "Title");
		memcpy(arc + 16 + 0x80 + 0x60, &off1, 4);
		memcpy(arc + 16 + 0x80 + 0x64, &size1, 4);
		memcpy(arc + off0, "0123456789abcdef", 16);
	}
	f = fopen("grp0t.arc", "wb");
	CHECK(f != NULL);
	fwrite(arc, 1, sizeof arc, f);
	fclose(f);
}

static void TestNameFree(void)
{
	printf("namefree\n");
	WriteTestArc();
	o->files.arcMgr = FileSet_New();

	// a match: 0 taken, the STORED (lower-cased) name copied out
	Str(0x100, "grp0t.arc");
	Str(0x200, "bg_a");
	Str(0x300, "JUNKJUNK");
	Thread_Push(t, Data(0x300));
	Thread_Push(t, Data(0x200));
	Thread_Push(t, Data(0x100));
	CHECK(Run(0xC1) == 0 && strcmp((char*)t->data + 0x300, "bg_a") == 0);

	// the same with the query's case flipped: the stored form still comes out
	Str(0x200, "BG_A");
	Str(0x300, "JUNKJUNK");
	Thread_Push(t, Data(0x300));
	Thread_Push(t, Data(0x200));
	Thread_Push(t, Data(0x100));
	CHECK(Run(0xC1) == 0 && strcmp((char*)t->data + 0x300, "bg_a") == 0);

	// a miss: 1 free, the buffer untouched
	Str(0x200, "nope");
	Str(0x300, "JUNKJUNK");
	Thread_Push(t, Data(0x300));
	Thread_Push(t, Data(0x200));
	Thread_Push(t, Data(0x100));
	CHECK(Run(0xC1) == 1 && strcmp((char*)t->data + 0x300, "JUNKJUNK") == 0);

	// an archive that cannot be opened behaves like a miss (the vendor's
	// "#%03d" write is the documented divergence of the port)
	Str(0x100, "grp0_missing.arc");
	Str(0x200, "bg_a");
	Str(0x300, "JUNKJUNK");
	Thread_Push(t, Data(0x300));
	Thread_Push(t, Data(0x200));
	Thread_Push(t, Data(0x100));
	CHECK(Run(0xC1) == 1 && strcmp((char*)t->data + 0x300, "JUNKJUNK") == 0);

	FileSet_Delete(o, o->files.arcMgr);
	o->files.arcMgr = NULL;
	remove("grp0t.arc");
}

// a 2x3 ARGB32 bitmap of distinct pixels
static void PutSrc(int slot)
{
	uint32_t px[2 * 3];
	int i;
	for(i = 0; i < 2 * 3; i++)
		px[i] = 0x01000000u * (uint32_t)(i + 1) | 0x40u * (uint32_t)(i + 1) | 3;
	CHECK(BmpOp_Put(o, slot, 2, 3, PM_ARGB32, px));
}

static void TestMirrorCopy(void)
{
	Bmp_t b;
	int y;

	printf("mirrorcopy\n");
	PutSrc(10);

	// direction 0: every row mirrored
	Reset();
	Thread_Push(t, 11); // dst (the deepest)
	Thread_Push(t, 10); // src
	Thread_Push(t, 0);  // dir
	RunNP(0xC2);
	CHECK(BmpOp_GetInfo(o, &b, 11) && b.w == 2 && b.h == 3 && b.mode == PM_ARGB32);
	for(y = 0; y < 3; y++)
	{
		CHECK(((uint32_t*)b.pixels)[y * 2] == (0x01000000u * (uint32_t)(2 * y + 2) | 0x40u * (uint32_t)(2 * y + 2) | 3));
		CHECK(((uint32_t*)b.pixels)[y * 2 + 1] == (0x01000000u * (uint32_t)(2 * y + 1) | 0x40u * (uint32_t)(2 * y + 1) | 3));
	}

	// direction 1: the rows flipped
	Reset();
	Thread_Push(t, 11);
	Thread_Push(t, 10);
	Thread_Push(t, 1);
	RunNP(0xC2);
	CHECK(BmpOp_GetInfo(o, &b, 11) && b.w == 2 && b.h == 3 && b.mode == PM_ARGB32);
	for(y = 0; y < 3; y++)
	{
		CHECK(((uint32_t*)b.pixels)[y * 2] == (0x01000000u * (uint32_t)(2 * (2 - y) + 1) | 0x40u * (uint32_t)(2 * (2 - y) + 1) | 3));
		CHECK(((uint32_t*)b.pixels)[y * 2 + 1] == (0x01000000u * (uint32_t)(2 * (2 - y) + 2) | 0x40u * (uint32_t)(2 * (2 - y) + 2) | 3));
	}

	// direction 2: 無効な方向 [ %d ] が指定されました
	Reset();
	Thread_Push(t, 11);
	Thread_Push(t, 10);
	Thread_Push(t, 2);
	CHECK(Fatals(0xC2));

	// a missing source: 参照元に指定されたビットマップ [ %d ] は無効です
	Reset();
	Thread_Push(t, 11);
	Thread_Push(t, 12);
	Thread_Push(t, 0);
	CHECK(Fatals(0xC2));
}

// a 2x2 ARGB32 raw image header with 4 distinct pixels, at 0x200
static void PutRawDesc(uint32_t off, int bpp)
{
	memcpy(t->data + off, (uint16_t[]){2, 2, (uint16_t)bpp, 0, 0, 0, 0, 0}, 16);
	SetDWord(off + 0x10, 0x11223344);
	SetDWord(off + 0x14, 0x55667788);
	SetDWord(off + 0x18, 0x99aabbcc);
	SetDWord(off + 0x1c, 0xddeeff01);
}

static void PushChannelArgs(uint32_t descOff, uint32_t name1Off, uint32_t name2Off, uint32_t size)
{
	Thread_Push(t, Data(descOff));
	Thread_Push(t, Data(name1Off));
	Thread_Push(t, Data(name2Off));
	Thread_Push(t, size);
}

static void TestDataChannel(void)
{
	Bmp_t b;

	printf("datachannel\n");
	PutRawDesc(0x200, 32);
	Str(0x260, "Movie");
	Str(0x2a0, "Frame_0");

	// first registration: created, 0 pushed
	PushChannelArgs(0x200, 0x260, 0x2a0, 16 + 16);
	CHECK(Run(0xC6) == 0);

	// the same pair again: already pending, 1 pushed
	Reset();
	PushChannelArgs(0x200, 0x260, 0x2a0, 16 + 16);
	CHECK(Run(0xC6) == 1);

	// case-folded pair: still pending, 1 pushed
	Reset();
	Str(0x260, "mOVIE");
	PushChannelArgs(0x200, 0x260, 0x2a0, 16 + 16);
	CHECK(Run(0xC6) == 1);

	// a bad depth word (7): not a raw image header, 0 pushed, nothing stored
	Reset();
	PutRawDesc(0x200, 7);
	Str(0x2c0, "Bad");
	PushChannelArgs(0x200, 0x260, 0x2c0, 16 + 16);
	CHECK(Run(0xC6) == 0);

	// the load: the channel hit parses into the slot and 1 is pushed
	Reset();
	PutRawDesc(0x200, 32);
	Str(0x260, "Movie");
	Str(0x2a0, "Frame_0");
	Loader_SetCacheSize(o, 0x100000); // "90 03": the loader file cache on
	Thread_Push(t, 30);    // bmp
	Thread_Push(t, Data(0x260));
	Thread_Push(t, Data(0x2a0));
	Thread_Push(t, 1);     // remove
	CHECK(Run(0xC7) == 1);
	CHECK(BmpOp_GetInfo(o, &b, 30) && b.w == 2 && b.h == 2 && b.mode == PM_ARGB32);
	CHECK(*(uint32_t*)b.pixels == 0x11223344 && ((uint32_t*)b.pixels)[3] == 0xddeeff01);

	// the channel node was dropped and the blob moved into the cache: the
	// same names load again (now from the cache, remove or not)
	Reset();
	Thread_Push(t, 31);
	Thread_Push(t, Data(0x260));
	Thread_Push(t, Data(0x2a0));
	Thread_Push(t, 0);
	CHECK(Run(0xC7) == 1);
	CHECK(BmpOp_GetInfo(o, &b, 31) && b.w == 2 && b.h == 2 && b.mode == PM_ARGB32);

	// unknown names: 0, nothing happens
	Reset();
	Thread_Push(t, 32);
	Thread_Push(t, Data(0x260));
	Thread_Push(t, Data(0x2c0)); // the rejected "Bad" pair
	Thread_Push(t, 0);
	CHECK(Run(0xC7) == 0);
	CHECK(!BmpOp_GetInfo(o, &b, 32));

	// a bitmap number out of range fatals before any lookup
	Reset();
	Thread_Push(t, 0x100000);
	Thread_Push(t, Data(0x260));
	Thread_Push(t, Data(0x2a0));
	Thread_Push(t, 0);
	CHECK(Fatals(0xC7));

	Loader_FreeCache(o);
}

static void TestMeshBlit(void)
{
	Bmp_t b;
	int i;

	printf("meshblit\n");
	PutSrc(40);
	CHECK(BmpOp_Create(o, 41, 2, 3, PM_ARGB32));

	// both slots valid: balanced, nothing pushed, nothing crashes
	Reset();
	Thread_Push(t, 41);      // dst: pop18, the deepest
	Thread_Push(t, 0);       // pop17
	Thread_Push(t, 0);       // pop16
	Thread_Push(t, 40);      // src: pop15
	for(i = 0; i < 14; i++)  // pop14 .. pop1
		Thread_Push(t, 0);
	RunNP(0xC8);
	CHECK(BmpOp_GetInfo(o, &b, 40) && b.w == 2 && b.h == 3);

	// an empty destination: 生成先に指定されたビットマップ [ %d ] は無効です
	Reset();
	Thread_Push(t, 42);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 41);
	for(i = 0; i < 14; i++)
		Thread_Push(t, 0);
	CHECK(Fatals(0xC8));

	// an empty source: 参照元に指定されたビットマップ [ %d ] は無効です
	Reset();
	Thread_Push(t, 40);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 43);
	for(i = 0; i < 14; i++)
		Thread_Push(t, 0);
	CHECK(Fatals(0xC8));
}

static void TestEncode(void)
{
	uint32_t px[2 * 2];
	static uint32_t big[2048 * 2049];
	Bmp_t b;
	int i;

	printf("encode\n");
	for(i = 0; i < 2 * 2; i++)
		px[i] = i;
	CHECK(BmpOp_Put(o, 50, 2, 2, PM_ARGB32, px));

	// a good call runs into the absent encoder: the size is written 0
	SetDWord(0x440, 0xdeadbeef);
	Thread_Push(t, Data(0x480)); // dest
	Thread_Push(t, Data(0x440)); // outSize
	Thread_Push(t, 50);
	Thread_Push(t, 0);  // format PNG
	Thread_Push(t, 80); // quality
	RunNP(0xCE);
	CHECK(DWord(0x440) == 0);

	// a slot with no bitmap: 指定されたビットマップ [ %d ] は無効です
	Reset();
	Thread_Push(t, Data(0x480));
	Thread_Push(t, Data(0x440));
	Thread_Push(t, 51);
	Thread_Push(t, 0);
	Thread_Push(t, 80);
	CHECK(Fatals(0xCE));

	// more than 0x400000 pixels: 指定されたビットマップ [ %d ] はピクセル数が多過ぎます
	CHECK(BmpOp_Put(o, 52, 2048, 2049, PM_ARGB32, big));
	Reset();
	Thread_Push(t, Data(0x480));
	Thread_Push(t, Data(0x440));
	Thread_Push(t, 52);
	Thread_Push(t, 0);
	Thread_Push(t, 80);
	CHECK(Fatals(0xCE));
	CHECK(BmpOp_GetInfo(o, &b, 52));

	// a format other than 0 / 1: 無効な形式 [ %d ] が指定されました
	Reset();
	Thread_Push(t, Data(0x480));
	Thread_Push(t, Data(0x440));
	Thread_Push(t, 50);
	Thread_Push(t, 2);
	Thread_Push(t, 80);
	CHECK(Fatals(0xCE));

	// a JPEG quality above 100: 無効なパラメータ [ %d ] が指定されました
	Reset();
	Thread_Push(t, Data(0x480));
	Thread_Push(t, Data(0x440));
	Thread_Push(t, 50);
	Thread_Push(t, 1);
	Thread_Push(t, 101);
	CHECK(Fatals(0xCE));
}

// the pack of 90 CF, spelled out: the factor rule of FUN_0041fa80 and the
// two-half pack of FUN_00406440's tail
static uint32_t Conv(int32_t v, uint32_t s)
{
	uint64_t denom;
	if(v == 0 || s == 0)
		return 0x10000;
	denom = ((uint64_t)s << 16) + (uint64_t)(int64_t)v;
	return (uint32_t)(((uint64_t)s << 32) / denom);
}

static uint32_t Pack(int32_t dim, uint32_t conv)
{
	uint64_t p = (uint64_t)((int64_t)dim * (int64_t)(uint64_t)(uint32_t)conv);
	return (uint32_t)p >> 16 | (uint32_t)(p >> 32) << 16;
}

static void PackExpect(uint32_t destOff, int32_t w, int32_t h, int32_t v, uint32_t x, uint32_t y)
{
	SetDWord(destOff, Pack(w, Conv(v, x)));
	SetDWord(destOff + 4, Pack(h, Conv(v, y)));
}

static void TestPackParallax(void)
{
	printf("packparallax\n");

	// z 0: both factors are exactly 1.0 in 16.16; the pack carries the
	// product's integer part (bits 16 .. 31), i.e. the dimensions themselves
	SetDWord(0x300, 320);
	SetDWord(0x304, 240);
	SetDWord(0x308, 0);
	Thread_Push(t, Data(0x380)); // dest (the deepest)
	Thread_Push(t, Data(0x300)); // desc
	Thread_Push(t, 640);         // x
	Thread_Push(t, 480);         // y (the top)
	RunNP(0xCF);
	CHECK(DWord(0x380) == 320 && DWord(0x384) == 240);

	// a negative z widens, a positive one narrows; the pack follows the
	// vendor's 64-bit product
	SetDWord(0x308, (uint32_t)-1000);
	Reset();
	Thread_Push(t, Data(0x380));
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 640);
	Thread_Push(t, 480);
	RunNP(0xCF);
	{
		uint32_t want[2];
		PackExpect(0x3c0, 320, 240, -1000, 640, 480);
		want[0] = DWord(0x3c0);
		want[1] = DWord(0x3c4);
		CHECK(DWord(0x380) == want[0] && DWord(0x384) == want[1]);
		CHECK(Conv(-1000, 640) > 0x10000); // a negative z is a bigger factor
	}

	// x 0: the factor is 1.0, the width still scales
	SetDWord(0x308, 100);
	Reset();
	Thread_Push(t, Data(0x380));
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 0); // x: the factor is 1.0, the width still scales
	Thread_Push(t, 480);
	RunNP(0xCF);
	CHECK(DWord(0x380) == 320 && DWord(0x384) == Pack(240, Conv(100, 480)));
}

int main(void)
{
	o = OpenBGI_New(OS_Host());
	if(!o)
		return 1;
	TestHost_SetEnv("BGI_MSGBOX_STDERR", "1"); // error boxes go to stderr instead of a dialog
	OS_Init();
	CHECK(Engine_SelectProfile(o, "1.678")); // amachoco's generation: the whole block is present
	Vm_TablesInit(o);
	t = Thread_New(o, 0x100, 0x1000, 0x1000);
	Gfx_Create(o, 0xffffffffu, 1); // the bitmap manager the "90 C2" mirror reads through
	CHECK(t != NULL && t->valid);

	TestClockGate();
	TestNameFree();
	TestMirrorCopy();
	TestDataChannel();
	TestMeshBlit();
	TestEncode();
	TestPackParallax();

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
