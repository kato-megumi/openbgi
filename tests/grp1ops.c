/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * tests/grp1ops.c - unit test of the "91 xx" instructions the amachoco-era
 *                   builds added (src/vm/ops_gfx1.c): 03 04 05 0A 0B 0C 17
 *                   3D 69, the landscape block 70 .. 7F, BB BC BD and the
 *                   .mf movie block F8 .. FB; built as test_grp1ops by
 *                   `make test`
 *
 * The handlers run through o->vm.optable91 of the 1.669 profile for the
 * pre-1.678 instructions, of 1.678 for 04 05 F8 .. FB and of 1.685 for
 * BC / BD.  Operands are pushed bottom first, so the last one pushed is
 * the one the handler pops first.  The groups of tests:
 *
 *   switches   - 0A (the two magic keys answer 1, any other 0), 0B (pops
 *                one word, pushes nothing), 0C (below 2 answers 1, else 0),
 *                03 (pops four operands, answers 0)
 *   lens       - 17 fills a vector map with the lens formula (the strength
 *                counts as an unsigned number), the empty slot and the
 *                non-vector bitmap raise
 *   object     - 3D pops the handle first, then the out pointer; an unknown
 *                handle raises.  69 sets an effector's level and priority;
 *                its validators and an unknown handle raise
 *   landscape  - 70 .. 7F: four slots with handles 0xA1000000 | slot, the
 *                fifth create raises, a freed slot is reused, every
 *                handle-taking instruction raises on a stale handle, the
 *                map queries need 79 first, the validators of 75 / 7B
 *   grid       - BB answers 1 for an id with no panel
 *   register   - 04 decodes the buffer at the data pointer into a bitmap
 *                slot and the loader cache: a raw picture, a DSC cover, a
 *                non-picture (1) and an empty size (0xFFFFFFFF)
 *   capture    - 05 recomposes an RGB32 slot from the scene: no bitmap 2,
 *                a non-RGB32 bitmap 1; the camera of the original is
 *                dropped here
 *   moviemf    - F8 F9 FA FB: idle answers FA 0, F9 / FB -2; F8 with no
 *                name -3, started 0 and over at once; the volume clamps
 *   iconpanel  - BC mints the EEx panel ids of a window (an unknown handle
 *                raises), BD answers 1 / 2 / 4 for an unknown id, a
 *                cell-less EEx and a wrong-kind panel
 */
#include "bgi/vm.h"
#include "bgi/core.h"
#include "bgi/host.h"
#include "bgi/sys.h"
#include "bgi/error.h"
#include "bgi/request.h"
#include "bgi/gfx.h"
#include "bgi/gfx/bmpmgr.h"
#include "bgi/gfx/dispobj.h"
#include "bgi/gfx/gfxmgr.h"
#include "bgi/version.h"
#include "bgi/codec.h"
#include "bgi/file.h"
#include "bgi/gfx/gfxcall.h"

#include "testhost.h"

#include <stdio.h>
#include <math.h>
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

// run "91 sub" (no result taken)
static void Exec(uint32_t sub)
{
	if(!o->vm.optable91[sub])
	{
		CHECK(!"the profile has no handler for the sub-opcode");
		return;
	}
	o->vm.optable91[sub](o, t);
}

// run "91 sub" and return what it pushed
static uint32_t Run(uint32_t sub)
{
	Exec(sub);
	return Thread_Pop(t);
}

// 1 when "91 sub" raised a script error (the stack is drained then)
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
	Request_Clear(o); // the caught error box went: the host is not there to answer it
	return f.value == BGI_SCRIPT_ERROR_VALUE;
}

static void TestSwitches(void)
{
	// 0A: key, value → matched
	Thread_Push(t, 0x01220000u);
	Thread_Push(t, 5);
	CHECK(Run(0x0A) == 1);
	Thread_Push(t, 0x80111600u);
	Thread_Push(t, 6);
	CHECK(Run(0x0A) == 1);
	Thread_Push(t, 0x80011600u); // the flat line's key is not the vendor's
	Thread_Push(t, 7);
	CHECK(Run(0x0A) == 0);
	Thread_Push(t, 5); // the value is on top, the key below it
	Thread_Push(t, 0x01220000u);
	CHECK(Run(0x0A) == 0);
	CHECK(t->sp == 0);

	// 0B: one word, no push
	Thread_Push(t, 9);
	Exec(0x0B);
	CHECK(t->sp == 0);

	// 0C: unsigned below 2
	Thread_Push(t, 0);
	CHECK(Run(0x0C) == 1);
	Thread_Push(t, 1);
	CHECK(Run(0x0C) == 1);
	Thread_Push(t, 2);
	CHECK(Run(0x0C) == 0);
	Thread_Push(t, 0xFFFFFFFFu); // -1 is not below 2 as an unsigned number
	CHECK(Run(0x0C) == 0);
	CHECK(t->sp == 0);

	// 03: name1, name2, data, size → status (the stream is absent: log, 0)
	strcpy((char*)t->data + 0x10, "tag1");
	strcpy((char*)t->data + 0x20, "tag2");
	strcpy((char*)t->data + 0x30, "payload");
	Thread_Push(t, Data(0x10));
	Thread_Push(t, Data(0x20));
	Thread_Push(t, Data(0x30));
	Thread_Push(t, 7);
	CHECK(Run(0x03) == 0);
	CHECK(t->sp == 0);
}

static void MakeVecMap(int slot, int w, int h, int mode)
{
	CHECK(BmpMgr_Create(o->gfx.bmpMgr, slot, w, h, mode));
}

// 17: slot, ax, ay, cx, cy, strength
static void LensArgs(int slot, int ax, int ay, int cx, int cy, uint32_t strength)
{
	Thread_Push(t, (uint32_t)slot);
	Thread_Push(t, (uint32_t)ax);
	Thread_Push(t, (uint32_t)ay);
	Thread_Push(t, (uint32_t)cx);
	Thread_Push(t, (uint32_t)cy);
	Thread_Push(t, strength);
}

static void CheckLens(int slot, int ax, int ay, int cx, int cy, uint32_t strength)
{
	Bmp_t b;
	int row, col;
	double denom = sqrt((double)((cy - ay) * (cy - ay) + (cx - ax) * (cx - ax))) + (double)strength;
	CHECK(BmpMgr_GetInfo(o->gfx.bmpMgr, &b, slot));
	for(row = 0; row < b.h; row++)
	{
		const int16_t* p = (const int16_t*)(b.pixels + (size_t)row * (size_t)b.pitch);
		for(col = 0; col < b.w; col++)
		{
			double dx = col - cx, dy = row - cy;
			double k = sin(sqrt(dx * dx + dy * dy) * 1.5707963267948966 / denom);
			int ex = (int)(k * dx + (double)(ax - col));
			CHECK(p[2 * col] == (int16_t)(ex * 16));
			CHECK(p[2 * col + 1] == (int16_t)((ay - cy) * 16));
		}
	}
}

static void TestLens(void)
{
	Bmp_t b;
	MakeVecMap(0, 6, 4, PM_VECTOR);
	LensArgs(0, 1, 2, 3, 5, 0x10);
	Exec(0x17);
	CHECK(t->sp == 0);
	CheckLens(0, 1, 2, 3, 5, 0x10);
	CHECK(BmpMgr_GetInfo(o->gfx.bmpMgr, &b, 0));
	CHECK(((int16_t*)b.pixels)[1] == (int16_t)(-3 * 16)); // dy = (ay - cy) << 4

	// the strength is an unsigned number: -16 makes the denominator about 2^32
	LensArgs(0, 1, 2, 3, 5, 0xFFFFFFF0u);
	Exec(0x17);
	CheckLens(0, 1, 2, 3, 5, 0xFFFFFFF0u);

	// the errors: an empty slot, a bitmap that is not a vector map
	LensArgs(3, 0, 0, 1, 1, 1);
	CHECK(Raises(0x17));
	MakeVecMap(1, 4, 4, PM_ARGB32);
	LensArgs(1, 0, 0, 1, 1, 1);
	CHECK(Raises(0x17));
}

static void TestObject(void)
{
	uint32_t h, bad = 0x91000007u;
	DispObj_t* obj;
	DispObj_t* bg = Gfx_FindObject(o->gfx.gfx, 0);
	int32_t pos[2];

	// 3D: out, h (the handle is popped first)
	CHECK(bg != NULL);
	memset(t->data + 0x40, 0x55, 8);
	Thread_Push(t, Data(0x40));
	Thread_Push(t, 0);
	Exec(0x3D);
	CHECK(t->sp == 0);
	DispObj_GetDrawPos(o, bg, pos);
	CHECK((int32_t)DWord(0x40) == pos[0] && (int32_t)DWord(0x44) == pos[1]);
	Thread_Push(t, Data(0x40));
	Thread_Push(t, 0x12345678u);
	CHECK(Raises(0x3D));

	// 69: h, level, prio
	Exec(0x60);
	h = Thread_Pop(t);
	CHECK((h & 0xFF000000u) == 0x91000000u);
	Thread_Push(t, h);
	Thread_Push(t, 100);
	Thread_Push(t, 7);
	Exec(0x69);
	CHECK(t->sp == 0);
	obj = Gfx_FindEffector(o->gfx.gfx, h);
	CHECK(obj != NULL);
	CHECK(obj->level == 100);
	CHECK(DispObj_GetPriority(obj) == 7);
	Thread_Push(t, h);
	Thread_Push(t, 100);
	Thread_Push(t, 0x10000);
	CHECK(Raises(0x69)); // the priority
	Thread_Push(t, h);
	Thread_Push(t, 257);
	Thread_Push(t, 7);
	CHECK(Raises(0x69)); // the level
	Thread_Push(t, h);
	Thread_Push(t, 256);
	Thread_Push(t, 0xFFFF);
	CHECK(!Raises(0x69)); // both limits are inclusive
	Thread_Push(t, bad);
	Thread_Push(t, 1);
	Thread_Push(t, 1);
	CHECK(Raises(0x69)); // no such effector
	Thread_Push(t, h);
	Exec(0x61);
	CHECK(t->sp == 0);
}

// 70: p1 .. p6 → handle (p6 on top)
static uint32_t LandCreate(void)
{
	int i;
	for(i = 1; i <= 6; i++)
		Thread_Push(t, (uint32_t)i);
	return Run(0x70);
}

static void TestLandscape(void)
{
	uint32_t h[4], h2, i;
	for(i = 0; i < 4; i++)
	{
		h[i] = LandCreate();
		CHECK(h[i] == (0xA1000000u | i));
	}
	for(i = 1; i <= 6; i++)
		Thread_Push(t, i);
	CHECK(Raises(0x70)); // the fifth: no more landscape objects

	// 71: the freed slot is reused
	Thread_Push(t, h[1]);
	Exec(0x71);
	CHECK(t->sp == 0);
	Thread_Push(t, h[1]);
	CHECK(Raises(0x71)); // already gone
	h2 = LandCreate();
	CHECK(h2 == h[1]);

	// 74: h, v → ; a stale handle raises
	Thread_Push(t, h[0]);
	Thread_Push(t, 5);
	Exec(0x74);
	CHECK(t->sp == 0);
	Thread_Push(t, 0xA1000009u);
	Thread_Push(t, 5);
	CHECK(Raises(0x74));
	Thread_Push(t, 0x91000000u); // a handle of another class
	Thread_Push(t, 5);
	CHECK(Raises(0x74));

	// 75: h, p5, p4, mode, level, prio
	Thread_Push(t, h[0]);
	Thread_Push(t, 1);
	Thread_Push(t, 2);
	Thread_Push(t, 0);
	Thread_Push(t, 256);
	Thread_Push(t, 0xFFFF);
	Exec(0x75);
	CHECK(t->sp == 0);
	Thread_Push(t, h[0]);
	Thread_Push(t, 1);
	Thread_Push(t, 2);
	Thread_Push(t, 0);
	Thread_Push(t, 256);
	Thread_Push(t, 0x10000);
	CHECK(Raises(0x75)); // priority
	Thread_Push(t, h[0]);
	Thread_Push(t, 1);
	Thread_Push(t, 2);
	Thread_Push(t, 0);
	Thread_Push(t, 257);
	Thread_Push(t, 1);
	CHECK(Raises(0x75)); // level
	Thread_Push(t, h[0]);
	Thread_Push(t, 1);
	Thread_Push(t, 2);
	Thread_Push(t, 0x7777);
	Thread_Push(t, 1);
	Thread_Push(t, 1);
	CHECK(Raises(0x75)); // effect mode

	// 76: h, five scalars
	for(i = 0; i < 5; i++)
		Thread_Push(t, i);
	Thread_Push(t, 0); // placeholder replaced below
	Reset();
	Thread_Push(t, h[0]);
	for(i = 0; i < 5; i++)
		Thread_Push(t, i);
	Exec(0x76);
	CHECK(t->sp == 0);

	// 73 / 7E / 7F need a map: 79 sets it
	Thread_Push(t, Data(0x60));
	Thread_Push(t, h[0]);
	Thread_Push(t, 3);
	CHECK(Raises(0x73));
	Thread_Push(t, Data(0x60));
	Thread_Push(t, h[0]);
	Thread_Push(t, 2);
	Thread_Push(t, 1);
	CHECK(Raises(0x7E));
	Thread_Push(t, 4);
	Thread_Push(t, h[0]);
	Thread_Push(t, 2);
	Thread_Push(t, 1);
	CHECK(Raises(0x7F));

	// 79: h, v3, v2, map (the blob on top)
	Thread_Push(t, h[0]);
	Thread_Push(t, 3);
	Thread_Push(t, 2);
	Thread_Push(t, Data(0x80));
	Exec(0x79);
	CHECK(t->sp == 0);

	memset(t->data + 0x60, 0x55, 4);
	Thread_Push(t, Data(0x60));
	Thread_Push(t, h[0]);
	Thread_Push(t, 3);
	CHECK(Run(0x73) == 1);
	CHECK(DWord(0x60) == 0);
	memset(t->data + 0x60, 0x55, 4);
	Thread_Push(t, Data(0x60));
	Thread_Push(t, h[0]);
	Thread_Push(t, 2);
	Thread_Push(t, 1);
	CHECK(Run(0x7E) == 1);
	CHECK(DWord(0x60) == 0);
	Thread_Push(t, 4);
	Thread_Push(t, h[0]);
	Thread_Push(t, 2);
	Thread_Push(t, 1);
	CHECK(Run(0x7F) == 1);
	CHECK(t->sp == 0);
	// the map is per landscape: another one still has none
	Thread_Push(t, 4);
	Thread_Push(t, h[2]);
	Thread_Push(t, 2);
	Thread_Push(t, 1);
	CHECK(Raises(0x7F));

	// 78: h, v6, v5, params, v3, v2, config (config on top)
	Thread_Push(t, h[0]);
	Thread_Push(t, 6);
	Thread_Push(t, 5);
	Thread_Push(t, Data(0xA0));
	Thread_Push(t, 3);
	Thread_Push(t, 2);
	Thread_Push(t, Data(0x90));
	Exec(0x78);
	CHECK(t->sp == 0);

	// 7A: h, v3, v2, buffer
	Thread_Push(t, h[0]);
	Thread_Push(t, 3);
	Thread_Push(t, 2);
	Thread_Push(t, Data(0x90));
	Exec(0x7A);
	CHECK(t->sp == 0);

	// 7B: h, count, pairs, v3, v2, level (level on top; validated 0 .. 256)
	Thread_Push(t, h[0]);
	Thread_Push(t, 1);
	Thread_Push(t, Data(0xB0));
	Thread_Push(t, 3);
	Thread_Push(t, 2);
	Thread_Push(t, 256);
	Exec(0x7B);
	CHECK(t->sp == 0);
	Thread_Push(t, h[0]);
	Thread_Push(t, 1);
	Thread_Push(t, Data(0xB0));
	Thread_Push(t, 3);
	Thread_Push(t, 2);
	Thread_Push(t, 257);
	CHECK(Raises(0x7B));
	Thread_Push(t, 0xA1000009u);
	Thread_Push(t, 1);
	Thread_Push(t, Data(0xB0));
	Thread_Push(t, 3);
	Thread_Push(t, 2);
	Thread_Push(t, 1);
	CHECK(Raises(0x7B));

	// 7C: h, src, dst; 7D: h, pillar, line, column
	Thread_Push(t, h[0]);
	Thread_Push(t, 2);
	Thread_Push(t, 1);
	Exec(0x7C);
	CHECK(t->sp == 0);
	Thread_Push(t, 0xA1000009u);
	Thread_Push(t, 2);
	Thread_Push(t, 1);
	CHECK(Raises(0x7C));
	Thread_Push(t, h[0]);
	Thread_Push(t, 3);
	Thread_Push(t, 2);
	Thread_Push(t, 1);
	Exec(0x7D);
	CHECK(t->sp == 0);
	Thread_Push(t, 0xA1000009u);
	Thread_Push(t, 3);
	Thread_Push(t, 2);
	Thread_Push(t, 1);
	CHECK(Raises(0x7D));

	for(i = 0; i < 4; i++)
	{
		Thread_Push(t, h[i]);
		Exec(0x71);
	}
	CHECK(t->sp == 0);
	CHECK(LandCreate() == 0xA1000000u); // all four are free again
	Thread_Push(t, 0xA1000000u);
	Exec(0x71);
}

// 04: slot, data, size, arc, name, mode → code
static void TestRegisterBmp(void)
{
	// a 2x2 32-bpp raw image (the format word 0: the pixels verbatim)
	static const uint8_t raw[0x20] = {
		0x02, 0x00, 0x02, 0x00, 0x20, 0x00, 0x00, 0x00,
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
		0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x00,
	};
	Bmp_t b;
	uint8_t buf[0x40];
	uint8_t* dsc;
	uint32_t dscSize = 0, sz = 0;

	printf("register bmp\n");

	// the picture lands in the slot and, by its name, in the loader cache
	Loader_SetCacheSize(o, 0x1000); // the "90 03" cache the name files into
	memcpy(t->data + 0x100, raw, sizeof raw);
	strcpy((char*)t->data + 0x10, "arc0");
	strcpy((char*)t->data + 0x20, "img0");
	Thread_Push(t, 2);
	Thread_Push(t, Data(0x100));
	Thread_Push(t, (uint32_t)sizeof raw);
	Thread_Push(t, Data(0x10));
	Thread_Push(t, Data(0x20));
	Thread_Push(t, 1);
	CHECK(Run(0x04) == 0);
	CHECK(t->sp == 0);
	CHECK(BmpMgr_GetInfo(o->gfx.bmpMgr, &b, 2));
	CHECK(b.w == 2 && b.h == 2 && b.mode == PM_ARGB32);
	CHECK(memcmp(b.pixels, raw + 0x10, 8) == 0);
	CHECK(memcmp(b.pixels + (size_t)b.pitch, raw + 0x18, 8) == 0);
	memset(buf, 0, sizeof buf);
	CHECK(Loader_CacheLookup(o, buf, &sz, "arc0", "img0") == 1);
	CHECK(sz == sizeof raw && memcmp(buf, raw, sizeof raw) == 0);

	// data that is no picture: 1, the slot stays alone
	memset(t->data + 0x200, 0x77, 8);
	Thread_Push(t, 3);
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 8);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0x04) == 1);
	CHECK(!BmpMgr_GetInfo(o->gfx.bmpMgr, &b, 3));

	// a DSC cover: decoded first, the same answers
	dsc = BGI_DscEncode(raw, (uint32_t)sizeof raw, 1, &dscSize);
	CHECK(dsc != NULL && dscSize > 0);
	memcpy(t->data + 0x180, dsc, dscSize);
	BGI_Free(dsc);
	Thread_Push(t, 4);
	Thread_Push(t, Data(0x180));
	Thread_Push(t, dscSize);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0x04) == 0);
	CHECK(BmpMgr_GetInfo(o->gfx.bmpMgr, &b, 4));
	CHECK(memcmp(b.pixels, raw + 0x10, 8) == 0);

	// an empty size: the worker's empty answer, the slot stays alone
	Thread_Push(t, 5);
	Thread_Push(t, Data(0x100));
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0x04) == 0xFFFFFFFFu);
	CHECK(!BmpMgr_GetInfo(o->gfx.bmpMgr, &b, 5));
}

// 05: bmp, x, y, prio → code
static void TestCaptureScene(void)
{
	Bmp_t b;
	int row, col;

	printf("capture scene\n");

	// no bitmap → 2, a bitmap that is not RGB32 → 1
	Thread_Push(t, 7);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 100);
	CHECK(Run(0x05) == 2);
	MakeVecMap(8, 4, 4, PM_ARGB32);
	Thread_Push(t, 8);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 100);
	CHECK(Run(0x05) == 1);

	// RGB32: cleared and recomposed (the empty scene above the priority)
	CHECK(BmpMgr_Create(o->gfx.bmpMgr, 9, 4, 4, PM_RGB32));
	CHECK(BmpMgr_GetInfo(o->gfx.bmpMgr, &b, 9));
	for(row = 0; row < b.h; row++)
		memset(b.pixels + (size_t)row * (size_t)b.pitch, 0xa5, (size_t)b.pitch);
	Thread_Push(t, 9);
	Thread_Push(t, 3); // the camera of the original, dropped here
	Thread_Push(t, 4);
	Thread_Push(t, 100);
	CHECK(Run(0x05) == 0);
	CHECK(t->sp == 0);
	for(row = 0; row < b.h; row++)
		for(col = 0; col < b.w; col++)
			CHECK(b.pixels[(size_t)row * (size_t)b.pitch + (size_t)col * 4] == 0);
}

// F8: arc, name, volume → code; F9 → code; FA → playing; FB: volume → code
static void TestMovieMF(void)
{
	printf("movie mf\n");

	// nothing started: FA answers 0, F9 and FB the -2
	CHECK(Run(0xFA) == 0);
	CHECK(Run(0xF9) == 0xFFFFFFFEu);
	Thread_Push(t, 100);
	CHECK(Run(0xFB) == 0xFFFFFFFEu);

	// F8 without a name: the open error -3, and nothing is started
	Thread_Push(t, Data(0x10));
	Thread_Push(t, 0);
	Thread_Push(t, 100);
	CHECK(Run(0xF8) == 0xFFFFFFFDu);
	CHECK(Run(0xFA) == 0);
	CHECK(Run(0xF9) == 0xFFFFFFFEu);

	// F8: started - and without playback, over at once
	Thread_Push(t, Data(0x10));
	Thread_Push(t, Data(0x20));
	Thread_Push(t, 100);
	CHECK(Run(0xF8) == 0);
	CHECK(Run(0xFA) == 0);
	Thread_Push(t, 0x99);
	CHECK(Run(0xFB) == 0); // the volume is clamped inside the op
	Thread_Push(t, 0x200);
	CHECK(Run(0xFB) == 0);
	Thread_Push(t, Data(0x10)); // a start while one runs stops it and starts the new one
	Thread_Push(t, Data(0x20));
	Thread_Push(t, 100);
	CHECK(Run(0xF8) == 0);
	CHECK(Run(0xFA) == 0);
	CHECK(Run(0xF9) == 0);
	CHECK(Run(0xFA) == 0);
	CHECK(Run(0xF9) == 0xFFFFFFFEu);
}

// 91 BD: id, cell, layer, count, points, v6 .. v11 (v11 on top)
static void BdArgs(uint32_t id)
{
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 2);
	Thread_Push(t, Data(0xC0));
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 2);
	Thread_Push(t, 1);
}

// BC: h → id; BD: the eleven operands → code
static void TestIconPanel(void)
{
	uint32_t h, panel;

	printf("icon panel\n");

	CHECK(GfxCall_WindowCreate(o, &h, 32, 24) == 0);

	// BC: the ids of the registry; an unknown window handle raises
	Thread_Push(t, h);
	CHECK(Run(0xBC) == 0x40000000u);
	Thread_Push(t, h);
	CHECK(Run(0xBC) == 0x40000001u);
	Thread_Push(t, 0xb0000005u); // an empty window slot
	CHECK(Raises(0xBC));
	Thread_Push(t, 0x80000001u); // not a window handle at all
	CHECK(Raises(0xBC));

	// BD: the EEx has no cells → 2; a sprite panel is the wrong kind → 4; an unknown id → 1
	BdArgs(0x40000000u);
	CHECK(Run(0xBD) == 2);
	Thread_Push(t, h);
	panel = Run(0xB8);
	CHECK(panel != 0);
	BdArgs(panel);
	CHECK(Run(0xBD) == 4);
	BdArgs(0x7777);
	CHECK(Run(0xBD) == 1);
	CHECK(t->sp == 0);
}

static void TestGrid(void)
{
	// BB: id, col, row, value → status; no panel with that id: 1
	Thread_Push(t, 0x7777);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 1);
	CHECK(Run(0xBB) == 1);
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

	TestSwitches();
	TestLens();
	TestObject();
	TestLandscape();
	TestGrid();
	CHECK(Engine_SelectProfile(o, "1.678")); // 91 04 05 F8..FB are of that line only
	Vm_TablesInit(o);
	TestRegisterBmp();
	TestCaptureScene();
	TestMovieMF();
	CHECK(Engine_SelectProfile(o, "1.685")); // 91 BC / 91 BD are of that line only
	Vm_TablesInit(o);
	TestIconPanel();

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
