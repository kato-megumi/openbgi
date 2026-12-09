/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * tests/grp2ops.c - unit test of the re-ported "92 xx" instructions
 *                   (src/vm/ops_gfx2.c): 13 1B 31 3D 94 95 F6 0E 0F;
 *                   built as test_grp2ops by `make test`
 *
 * The handlers run through o->vm.optable92 of the 1.669 profile for the
 * pre-1.678 instructions, of 1.678 for 0E and of 1.685 for 0F.  Operands
 * are pushed bottom first, so the last one pushed is the one the handler
 * pops first.  The groups of tests:
 *
 *   colour     - 13 (pops dst colour, src colour, slot): the RGB32
 *                replace that zeroes the top byte, the ARGB32 low-24
 *                replace that keeps the pixel's alpha, the whole-word
 *                ARGB32 replace, a 4-byte mode that is scanned
 *                untouched, and the codes 1 / 2
 *   blur       - 1B (pops radius, src, dst): the GRAY8 result of
 *                src + 16, the (2r+1)^2 stamp centred on (x + 8, y + 8)
 *                with the saturating alpha add, the erase of the mask
 *                under the source's own alpha, radius 1 and 3, and the
 *                four script errors (their messages included)
 *   objects    - 31 (pops the handle): 1 deleted, 0 unknown, over the
 *                sprite / effector / window / group classes
 *   answers    - 3D pushes -1 and leaves the buffer alone, 94 pushes 0
 *                and leaves the buffer alone
 *   window     - 95 (pops the handle): 0 for a live window, a raise for
 *                a stale one; F6 (pops volume, slot): 4 without a slot,
 *                1 with one whatever the volume (the movie guard comes
 *                first)
 *   fontext    - 0E registers a face's extended record (name, count, rec):
 *                the count, spacing, scale and coordinate validators raise
 *                with their messages; a count of 4 stores a zero spacing
 *   fontspac   - 0F sets the spacing of a face 0E registered: the range is
 *                checked before the lookup, an unknown face raises, both
 *                bounds are inclusive
 *
 * A failure means an instruction computes, pushes or pops differently
 * from the original, which every script of the family would notice.
 */
#include "bgi/vm.h"
#include "bgi/core.h"
#include "bgi/host.h"
#include "bgi/sys.h"
#include "bgi/error.h"
#include "bgi/gfx.h"
#include "bgi/gfx/bmpmgr.h"
#include "bgi/gfx/gfxmgr.h"
#include "bgi/version.h"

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

static uint32_t DWord(uint32_t off)
{
	uint32_t v;
	memcpy(&v, t->data + off, 4);
	return v;
}

static void Reset(void)
{
	t->sp = 0;
}

// run "92 sub" (no result taken)
static void Exec(uint32_t sub)
{
	if(!o->vm.optable92[sub])
	{
		CHECK(!"the profile has no handler for the sub-opcode");
		return;
	}
	o->vm.optable92[sub](o, t);
}

// run "92 sub" and return what it pushed
static uint32_t Run(uint32_t sub)
{
	Exec(sub);
	return Thread_Pop(t);
}

// 1 when "92 sub" raised a script error (the stack is drained then)
static int Raises(uint32_t sub)
{
	BgiTryFrame_t f;
	if(BGI_TRY(o, f))
	{
		Exec(sub);
		BGI_END_TRY(o, f);
		Reset();
		return 0;
	}
	Reset();
	return f.value == BGI_SCRIPT_ERROR_VALUE;
}

// Raises, and the kept message names `needle` (the first error only is kept)
static int RaisesMsg(uint32_t sub, const char* needle)
{
	BgiTryFrame_t f;
	char buf[0x400];
	int ok;

	Error_SetKeep(o, 1);
	if(BGI_TRY(o, f))
	{
		Exec(sub);
		BGI_END_TRY(o, f);
		Reset();
		Error_FreeKept(o);
		Error_SetKeep(o, 0);
		return 0;
	}
	Reset();
	ok = f.value == BGI_SCRIPT_ERROR_VALUE && Error_KeptMessage(o, buf) > 0 && strstr(buf, needle) != NULL;
	Error_FreeKept(o);
	Error_SetKeep(o, 0);
	return ok;
}

// the Bmp_t of slot `no` (the caller has just created it)
static Bmp_t Slot(int no)
{
	Bmp_t b;
	CHECK(BmpMgr_GetInfo(o->gfx.bmpMgr, &b, no));
	return b;
}

static void PutPix(int no, int x, int y, uint32_t v)
{
	Bmp_t b = Slot(no);
	memcpy(b.pixels + (size_t)y * (size_t)b.pitch + (size_t)x * 4, &v, 4);
}

static uint32_t Pix(int no, int x, int y)
{
	Bmp_t b = Slot(no);
	uint32_t v;
	memcpy(&v, b.pixels + (size_t)y * (size_t)b.pitch + (size_t)x * 4, 4);
	return v;
}

static uint8_t GrayPix(int no, int x, int y)
{
	Bmp_t b = Slot(no);
	return b.pixels[(size_t)y * (size_t)b.pitch + (size_t)x];
}

static void TestColourReplace(void)
{
	printf("colour replace\n");

	// 13: dst, src, bmp -> code; the ARGB32 branches
	CHECK(BmpMgr_Create(o->gfx.bmpMgr, 5, 4, 2, PM_ARGB32));
	PutPix(5, 0, 0, 0x80112233u); // zero-alpha source: the alpha survives
	PutPix(5, 1, 0, 0xff345678u); // no match: the source's alpha is 0
	PutPix(5, 2, 0, 0x11345678u); // no match either
	PutPix(5, 3, 0, 0xdeadbeefu); // no match at all
	PutPix(5, 0, 1, 0x00112233u); // alpha 0, low 24 equal
	Thread_Push(t, 5);            // bmp
	Thread_Push(t, 0x00112233u);  // src colour
	Thread_Push(t, 0x0012abcdu);  // dst colour
	CHECK(Run(0x13) == 0);
	CHECK(t->sp == 0);
	CHECK(Pix(5, 0, 0) == 0x8012abcdu);
	CHECK(Pix(5, 1, 0) == 0xff345678u);
	CHECK(Pix(5, 2, 0) == 0x11345678u);
	CHECK(Pix(5, 3, 0) == 0xdeadbeefu);
	CHECK(Pix(5, 0, 1) == 0x0012abcdu);

	// the whole-word branch: a source with alpha only matches pixels
	// whose alpha matches too, and the replacement is the whole word
	CHECK(BmpMgr_Create(o->gfx.bmpMgr, 10, 3, 1, PM_ARGB32));
	PutPix(10, 0, 0, 0xff345678u);
	PutPix(10, 1, 0, 0x00345678u); // alpha 0: no match
	PutPix(10, 2, 0, 0x12345678u); // alpha differs: no match
	Thread_Push(t, 10);
	Thread_Push(t, 0xff345678u);
	Thread_Push(t, 0x0098abcdu);
	CHECK(Run(0x13) == 0);
	CHECK(Pix(10, 0, 0) == 0x0098abcdu);
	CHECK(Pix(10, 1, 0) == 0x00345678u);
	CHECK(Pix(10, 2, 0) == 0x12345678u);

	// the RGB32 branch: the replacement zeroes the top byte
	CHECK(BmpMgr_Create(o->gfx.bmpMgr, 6, 2, 1, PM_RGB32));
	PutPix(6, 0, 0, 0x80112233u);
	PutPix(6, 1, 0, 0x40998877u);
	Thread_Push(t, 6);
	Thread_Push(t, 0x80112233u); // the top byte of the source is ignored
	Thread_Push(t, 0xaabbccddu);
	CHECK(Run(0x13) == 0);
	CHECK(Pix(6, 0, 0) == 0x00bbccddu);
	CHECK(Pix(6, 1, 0) == 0x40998877u);

	// a 4-byte mode that is neither RGB32 nor ARGB32 is scanned untouched
	CHECK(BmpMgr_Create(o->gfx.bmpMgr, 7, 2, 1, PM_VECTOR));
	PutPix(7, 0, 0, 0x00112233u);
	Thread_Push(t, 7);
	Thread_Push(t, 0x00112233u);
	Thread_Push(t, 0x00deadbeu);
	CHECK(Run(0x13) == 0);
	CHECK(Pix(7, 0, 0) == 0x00112233u);

	// code 2: fewer than 4 bytes per pixel (GRAY8, RGB16)
	CHECK(BmpMgr_Create(o->gfx.bmpMgr, 8, 2, 1, PM_GRAY8));
	Thread_Push(t, 8);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0x13) == 2);
	CHECK(BmpMgr_Create(o->gfx.bmpMgr, 8, 2, 1, PM_RGB16));
	Thread_Push(t, 8);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0x13) == 2);

	// code 1: no bitmap in the slot
	Thread_Push(t, 9);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0x13) == 1);
	CHECK(t->sp == 0);
}

static void TestBlurMask(void)
{
	printf("blur mask\n");

	// 1B: radius, src, dst -> 0; the stamp grid of radius 1
	CHECK(BmpMgr_Create(o->gfx.bmpMgr, 3, 4, 3, PM_ARGB32));
	PutPix(3, 1, 1, 0x40112233u); // alpha 0x40
	PutPix(3, 3, 2, 0xffff0000u); // alpha 0xff
	Thread_Push(t, 7);            // dst
	Thread_Push(t, 3);            // src
	Thread_Push(t, 1);            // radius (popped first)
	CHECK(Run(0x1B) == 0);
	CHECK(t->sp == 0);
	{
		Bmp_t d = Slot(7);
		CHECK(d.w == 20 && d.h == 19 && d.mode == PM_GRAY8);
	}
	CHECK(GrayPix(7, 8, 8) == 0x40);   // the stamp of (1, 1), corner
	CHECK(GrayPix(7, 9, 9) == (0x40 * (255 - 0x40)) >> 8); // erased by its own alpha
	CHECK(GrayPix(7, 10, 9) == 0xff);  // 0x40 + 0xff, saturated
	CHECK(GrayPix(7, 10, 10) == 0xff); // both stamps
	CHECK(GrayPix(7, 12, 11) == 0xff); // the stamp of (3, 2), corner
	CHECK(GrayPix(7, 11, 10) == 0);    // its centre, erased
	CHECK(GrayPix(7, 9, 10) == 0x40);  // only the first stamp
	CHECK(GrayPix(7, 5, 5) == 0);
	CHECK(GrayPix(7, 16, 14) == 0);

	// radius 3: the 7 x 7 stamps of (1, 1) at 6 .. 12 and of (3, 2) at
	// 8 .. 14 / 7 .. 13; the erases land on (9, 9) and (11, 10)
	Thread_Push(t, 7);
	Thread_Push(t, 3);
	Thread_Push(t, 3);
	CHECK(Run(0x1B) == 0);
	CHECK(GrayPix(7, 6, 6) == 0x40);   // (1, 1) alone
	CHECK(GrayPix(7, 12, 6) == 0x40);  // row 6 is above (3, 2)'s stamp
	CHECK(GrayPix(7, 6, 12) == 0x40);  // column 6 is left of it
	CHECK(GrayPix(7, 12, 12) == 0xff); // both stamps meet
	CHECK(GrayPix(7, 9, 9) == (0xff * (255 - 0x40)) >> 8); // both, erased by 0x40
	CHECK(GrayPix(7, 11, 10) == 0);    // (3, 2)'s centre after the erase
	CHECK(GrayPix(7, 5, 5) == 0);
	CHECK(GrayPix(7, 13, 13) == 0xff); // (3, 2) alone
	CHECK(GrayPix(7, 15, 13) == 0);    // past its 8 .. 14

	// the errors: no source bitmap (its message), bad radius (twice),
	// a source that is not ARGB32 (the mode in the message)
	Thread_Push(t, 7);
	Thread_Push(t, 9);
	Thread_Push(t, 1);
	CHECK(RaisesMsg(0x1B, "specified as the reference is invalid"));
	Thread_Push(t, 7);
	Thread_Push(t, 3);
	Thread_Push(t, 0);
	CHECK(RaisesMsg(0x1B, "invalid outline width"));
	Thread_Push(t, 7);
	Thread_Push(t, 3);
	Thread_Push(t, 4);
	CHECK(RaisesMsg(0x1B, "invalid outline width"));
	CHECK(BmpMgr_Create(o->gfx.bmpMgr, 4, 4, 3, PM_RGB32));
	Thread_Push(t, 7);
	Thread_Push(t, 4);
	Thread_Push(t, 1);
	CHECK(RaisesMsg(0x1B, "pixel mode [ 0x"));
	// the slot check runs before the radius check
	Thread_Push(t, 7);
	Thread_Push(t, 9);
	Thread_Push(t, 9);
	CHECK(Raises(0x1B));
	CHECK(t->sp == 0);
}

static void TestObjects(void)
{
	uint32_t h;

	printf("objects\n");

	// 31: h -> ok; 1 deleted, 0 when the handle is gone
	h = GfxCall_SpriteCreate(o);
	CHECK(h != 0);
	Thread_Push(t, h);
	CHECK(Run(0x31) == 1);
	Thread_Push(t, h);
	CHECK(Run(0x31) == 0); // already gone
	CHECK(t->sp == 0);

	h = GfxCall_EffectorCreate(o);
	CHECK(h != 0);
	Thread_Push(t, h);
	CHECK(Run(0x31) == 1);
	CHECK(Gfx_FindObject(o->gfx.gfx, h) == NULL);

	CHECK(GfxCall_WindowCreate(o, &h, 64, 48) == 0);
	Thread_Push(t, h);
	CHECK(Run(0x31) == 1);
	CHECK(Gfx_FindWindow(o->gfx.gfx, h) == NULL);

	h = GfxCall_GroupCreate(o);
	CHECK(h != 0);
	Thread_Push(t, h);
	CHECK(Run(0x31) == 1);

	// 0 is the background and never deletes; a class-less word resolves nowhere
	Thread_Push(t, 0);
	CHECK(Run(0x31) == 0);
	Thread_Push(t, 0x80001234u);
	CHECK(Run(0x31) == 0);
	CHECK(t->sp == 0);
}

static void TestAnswers(void)
{
	printf("pushed answers\n");

	// 3D: out -> type; nothing is picked here, the buffer stays alone
	memset(t->data + 0x200, 0xa5, 8);
	Thread_Push(t, Data(0x200));
	CHECK(Run(0x3D) == 0xFFFFFFFFu);
	CHECK(t->sp == 0);
	CHECK(DWord(0x200) == 0xa5a5a5a5u && DWord(0x204) == 0xa5a5a5a5u);

	// 94: id, out -> count; the store is empty, the buffer stays alone
	memset(t->data + 0x210, 0x5a, 8);
	Thread_Push(t, 7);
	Thread_Push(t, Data(0x210));
	CHECK(Run(0x94) == 0);
	CHECK(t->sp == 0);
	CHECK(DWord(0x210) == 0x5a5a5a5au && DWord(0x214) == 0x5a5a5a5au);
}

static void TestWindowAndMovie(void)
{
	uint32_t h;

	printf("window and movie\n");

	// 95: h -> prop; 0 for every live window, a raise for the rest
	CHECK(GfxCall_WindowCreate(o, &h, 64, 48) == 0);
	Thread_Push(t, h);
	CHECK(Run(0x95) == 0);
	CHECK(t->sp == 0);
	Thread_Push(t, h);
	CHECK(Run(0x31) == 1); // gone again
	Thread_Push(t, h);
	CHECK(Raises(0x95));
	Thread_Push(t, 0xb0000005u); // an empty window slot
	CHECK(Raises(0x95));
	Thread_Push(t, 0x80000001u); // not a window handle at all
	CHECK(Raises(0x95));

	// F6: volume, slot -> code; the slot/movie guard comes first
	Thread_Push(t, 30);          // no such slot
	Thread_Push(t, 100);         // the volume is on top
	CHECK(Run(0xF6) == 4);
	CHECK(BmpMgr_Create(o->gfx.bmpMgr, 8, 8, 8, PM_ARGB32));
	Thread_Push(t, 8);
	Thread_Push(t, 100);
	CHECK(Run(0xF6) == 1);       // no movie can bind here, whatever the volume
	Thread_Push(t, 8);
	Thread_Push(t, 0x99);        // above the 0x80 the vendor checks second
	CHECK(Run(0xF6) == 1);
	CHECK(t->sp == 0);
}

// 0E: name, count, rec → ; the face name at 0x10, the record at 0x40
static void ExtArgs(const char* face, int count, const int32_t* rec, int n)
{
	strcpy((char*)t->data + 0x10, face);
	memcpy(t->data + 0x40, rec, (size_t)n * 4);
	Thread_Push(t, Data(0x10));
	Thread_Push(t, (uint32_t)count);
	Thread_Push(t, Data(0x40));
}

static void TestFontExt(void)
{
	printf("font ext\n");

	// the count first: anything but 4 or 5 is a script error
	ExtArgs("face0", 3, (const int32_t[]){0x10000, 0x10000, 0, 0, 0}, 5);
	CHECK(RaisesMsg(0x0E, "parameter count"));
	// the spacing (a count of 5): [-1, 1] as 16.16
	ExtArgs("face0", 5, (const int32_t[]){0x10000, 0x10000, 0, 0, 0x10001}, 5);
	CHECK(RaisesMsg(0x0E, "spacing adjustment"));
	// then the scales: [1, 2] as 16.16
	ExtArgs("face0", 4, (const int32_t[]){0x20001, 0x10000, 0, 0, 0}, 4);
	CHECK(RaisesMsg(0x0E, "An invalid scale"));
	// then the coordinates: the offset bound 1 - 1 / s (a scale of 1: none)
	ExtArgs("face0", 4, (const int32_t[]){0x10000, 0x10000, 1, 0, 0}, 4);
	CHECK(RaisesMsg(0x0E, "Invalid coordinates"));
	// valid: the entry is created, a count of 4 stores a zero spacing
	ExtArgs("face0", 4, (const int32_t[]){0x10000, 0x10000, 0, 0, 0}, 4);
	Exec(0x0E);
	CHECK(t->sp == 0);
	// an update with the spacing (x offset 0x4000 at scale 1.5: 1 - 2/3)
	ExtArgs("face0", 5, (const int32_t[]){0x18000, 0x18000, 0x4000, 0, 0x8000}, 5);
	Exec(0x0E);
	CHECK(t->sp == 0);
	// all-zero is the plain default and passes
	ExtArgs("face0", 5, (const int32_t[]){0, 0, 0, 0, 0}, 5);
	Exec(0x0E);
	CHECK(t->sp == 0);
}

// 0F: name, spacing →
static void TestFontExtSpacing(void)
{
	printf("font ext spacing\n");

	// the face must have been registered by an earlier 0E
	strcpy((char*)t->data + 0x10, "face0");
	Thread_Push(t, Data(0x10));
	Thread_Push(t, 0x10000);
	Exec(0x0F);
	CHECK(t->sp == 0);
	// an unknown face is a script error
	strcpy((char*)t->data + 0x10, "nope");
	Thread_Push(t, Data(0x10));
	Thread_Push(t, 0);
	CHECK(RaisesMsg(0x0F, "not registered"));
	// the spacing range is checked before the lookup: [−1, 1] as 16.16
	strcpy((char*)t->data + 0x10, "face0");
	Thread_Push(t, Data(0x10));
	Thread_Push(t, 0x10001);
	CHECK(RaisesMsg(0x0F, "spacing adjustment"));
	strcpy((char*)t->data + 0x10, "nope");
	Thread_Push(t, Data(0x10));
	Thread_Push(t, (uint32_t)-0x10001);
	CHECK(RaisesMsg(0x0F, "spacing adjustment"));
	// and both bounds are inclusive
	strcpy((char*)t->data + 0x10, "face0");
	Thread_Push(t, Data(0x10));
	Thread_Push(t, (uint32_t)-0x10000);
	Exec(0x0F);
	CHECK(t->sp == 0);
	Thread_Push(t, Data(0x10));
	Thread_Push(t, 0x10000);
	Exec(0x0F);
	CHECK(t->sp == 0);
}

int main(void)
{
	o = OpenBGI_New(OS_Host());
	if(!o)
		return 1;
	TestHost_SetEnv("BGI_MSGBOX_STDERR", "1"); // error boxes go to stderr instead of a dialog
	OS_Init();
	CHECK(Engine_SelectProfile(o, "1.669")); // the pre-1.678 instructions
	Vm_TablesInit(o);
	t = Thread_New(o, 0x100, 0x1000, 0x1000);
	CHECK(t != NULL && t->valid);
	Gfx_Create(o, 0xffffffffu, 1);

	TestColourReplace();
	TestBlurMask();
	TestObjects();
	TestAnswers();
	TestWindowAndMovie();
	CHECK(Engine_SelectProfile(o, "1.678")); // 92 0E is of that line only
	Vm_TablesInit(o);
	TestFontExt();
	CHECK(Engine_SelectProfile(o, "1.685")); // 92 0F is of that line only
	Vm_TablesInit(o);
	TestFontExtSpacing();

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
