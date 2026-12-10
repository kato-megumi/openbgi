/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * tests/extsnd.c - unit test of the 1.529 .. 1.685 instructions this tree
 *                  gained for the amachoco campaign: the message box
 *                  caption ("B0 83") and the absent dialogs ("B0 86",
 *                  "B0 8C"), the modeless message windows ("B0 A0" ..
 *                  "B0 A3"), the pattern-frame table ("C0 06"), the
 *                  keyframe splines ("C0 C0" .. "C0 C3"), the
 *                  fixed-rate SE load ("A0 23") and the aokana wave of
 *                  1.678 (the child window with scroll bars, the
 *                  configuration dialogs, the font aliases); built as
 *                  test_extsnd by `make test`.
 *
 * The handlers run exactly as the dispatcher calls them, through
 * o->vm.optableB0 / optableC0 / optableA0 of the 1.685 profile (every
 * instruction under test is in it), on a thread of their own.  Their
 * contracts are pinned by the vendor decompiles cited in the ops
 * modules: the stack order of every operand, the status codes of the
 * registry-style instructions and the spline evaluation of FUN_0044AED0
 * / FUN_0044B130 / FUN_0044B4E0 (a natural cubic spline through the
 * points, its per-segment coefficients, the fraction truncated toward
 * zero).
 *
 * The groups of tests, in the order they run:
 *
 *   boxcaption    - "B0 83" stores the caption (no push) and clears it
 *                   again on a NULL
 *   absentdialogs - "B0 86" pops two scalars and three strings and
 *                   answers IDOK, "B0 8C" four strings
 *   msgwindows    - "B0 A0" refuses a mode and hands out counting ids,
 *                   "B0 A1" destroys, "B0 A2" only answers 1 on a state
 *                   change, "B0 A3" queues stay empty (1 live, -1
 *                   unknown, buffer untouched)
 *   ptcllayers    - "C0 06" throws on an unknown handle and a layer
 *                   count outside 1 .. 16, passes the edges
 *   splines       - "C0 C0" ids count up from 0, the status codes of
 *                   "C0 C1" / "C0 C2" (count before extent before
 *                   lookup), the hand-computed spline values, the
 *                   extent clamp of "C0 C3", the two-point lerp, the
 *                   100-point cap and the deletion
 *   senewload     - "A0 23" waits the thread (scheduler code 2) with a
 *                   balanced stack and throws on a slot out of range
 *   childscroll    - "B0 12" makes a window with scroll bars (the flags
 *                   gate "B0 1E"), the ranges cache and reset, the live
 *                   positions answer 0, both creates start a slot anew
 *   childblitrect  - "B0 1B" copies a part of a bitmap raw into the
 *                   client area and raises each of its seven errors;
 *                   the ninth window of the eight slots raises too
 *   cfgdialogs     - "B0 60" .. "B0 6F" build, ask, refresh and close
 *                   the registry's configuration dialogs (the vendor's
 *                   id collision, the live items re-read on "B0 66",
 *                   the empty queue of "B0 67" answering 6)
 *   fontalias      - "B0 C8" stores its pair (nothing is pushed), "B0
 *                   CF" registers the two default faces once
 *
 * A failure means an instruction computes, pushes or pops differently
 * from the original, which every script of the family would notice.
 */
#include "bgi/vm.h"
#include "bgi/core.h"
#include "bgi/host.h"
#include "bgi/sys.h"
#include "bgi/error.h"
#include "bgi/file.h"
#include "bgi/version.h"
#include "bgi/gfx/gfxmgr.h"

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

static void SetDWord(uint32_t off, uint32_t v)
{
	memcpy(t->data + off, &v, 4);
}

static void SetStr(uint32_t off, const char* s)
{
	memcpy(t->data + off, s, strlen(s) + 1);
}

// run family instruction "FAM sub" and return what it pushed
static uint32_t RunB0(uint32_t sub)
{
	if(!o->vm.optableB0[sub])
	{
		CHECK(!"the profile has no handler for the sub-opcode");
		return 0xFFFFFFFF;
	}
	o->vm.optableB0[sub](o, t);
	return Thread_Pop(t);
}

static uint32_t RunC0(uint32_t sub)
{
	if(!o->vm.optableC0[sub])
	{
		CHECK(!"the profile has no handler for the sub-opcode");
		return 0xFFFFFFFF;
	}
	o->vm.optableC0[sub](o, t);
	return Thread_Pop(t);
}

// drain the evaluation stack between the calls (every handler leaves it
// balanced; this keeps a failed check from spilling into the next one)
static void Reset(void)
{
	t->sp = 0;
}

// run "FAM sub" with the stack already prepared; 1 when it threw the script error
static int ThrowsC0(uint32_t sub)
{
	BgiTryFrame_t f;
	if(BGI_TRY(o, f))
	{
		o->vm.optableC0[sub](o, t);
		BGI_END_TRY(o, f);
		return 0;
	}
	CHECK(f.value == BGI_SCRIPT_ERROR_VALUE);
	return 1;
}

static int ThrowsA0(uint32_t sub)
{
	BgiTryFrame_t f;
	if(BGI_TRY(o, f))
	{
		o->vm.optableA0[sub](o, t);
		BGI_END_TRY(o, f);
		return 0;
	}
	CHECK(f.value == BGI_SCRIPT_ERROR_VALUE);
	return 1;
}

static int ThrowsB0(uint32_t sub)
{
	BgiTryFrame_t f;
	if(BGI_TRY(o, f))
	{
		o->vm.optableB0[sub](o, t);
		BGI_END_TRY(o, f);
		return 0;
	}
	CHECK(f.value == BGI_SCRIPT_ERROR_VALUE);
	return 1;
}

// the generations each instruction was born in (kOpSet, machine-verified)
static void TestBirths(void)
{
	CHECK(OpSet_Has(OPFAM_B0, 0x83, GEN_1_573) && !OpSet_Has(OPFAM_B0, 0x83, GEN_1_553));
	CHECK(OpSet_Has(OPFAM_B0, 0x86, GEN_1_573) && !OpSet_Has(OPFAM_B0, 0x86, GEN_1_553));
	CHECK(OpSet_Has(OPFAM_B0, 0x8C, GEN_1_573) && !OpSet_Has(OPFAM_B0, 0x8C, GEN_1_553));
	CHECK(OpSet_Has(OPFAM_B0, 0xA0, GEN_1_588) && !OpSet_Has(OPFAM_B0, 0xA0, GEN_1_573));
	CHECK(OpSet_Has(OPFAM_B0, 0xA3, GEN_1_588) && !OpSet_Has(OPFAM_B0, 0xA3, GEN_1_573));
	CHECK(OpSet_Has(OPFAM_B0, 0x12, GEN_1_678) && !OpSet_Has(OPFAM_B0, 0x12, GEN_1_669));
	CHECK(OpSet_Has(OPFAM_B0, 0x1B, GEN_1_678) && !OpSet_Has(OPFAM_B0, 0x1B, GEN_1_669));
	CHECK(OpSet_Has(OPFAM_B0, 0x60, GEN_1_678) && !OpSet_Has(OPFAM_B0, 0x60, GEN_1_669));
	CHECK(OpSet_Has(OPFAM_B0, 0x6F, GEN_1_678) && !OpSet_Has(OPFAM_B0, 0x6F, GEN_1_669));
	CHECK(OpSet_Has(OPFAM_C0, 0x06, GEN_1_599) && !OpSet_Has(OPFAM_C0, 0x06, GEN_1_588));
	// the spline quartet: born 1.616 (populated in every staged subtable
	// 1.614-1.687, DeadOps 6) - not the old census's 1.668 renumber reading
	CHECK(OpSet_Has(OPFAM_C0, 0xC0, GEN_1_535) && !OpSet_Has(OPFAM_C0, 0xC0, GEN_1_529));
	CHECK(OpSet_Has(OPFAM_C0, 0xC3, GEN_1_535) && !OpSet_Has(OPFAM_C0, 0xC3, GEN_1_529));
	CHECK(OpSet_Has(OPFAM_A0, 0x23, GEN_1_494) && !OpSet_Has(OPFAM_A0, 0x23, GEN_1_492));
}

static void TestBoxCaption(void)
{
	uint32_t spBefore;
	SetStr(0x300, "Caption");
	Reset();
	spBefore = t->sp;
	// "B0 83" stores the caption and pushes nothing
	Thread_Push(t, Data(0x300));
	o->vm.optableB0[0x83](o, t);
	CHECK(t->sp == spBefore);
	// a NULL clears the store again (still no push)
	Thread_Push(t, 0);
	o->vm.optableB0[0x83](o, t);
	CHECK(t->sp == spBefore);
}

static void TestAbsentDialogs(void)
{
	uint32_t spBefore;
	SetStr(0x300, "title");
	SetStr(0x340, "text");
	SetStr(0x380, "42");
	Reset();
	spBefore = t->sp;
	// "B0 86": the stack holds str1, str2, str3, number, ignored (the
	// vendor pops the ignored scalar, the number, then resolves three
	// strings) and IDOK (1) is answered
	Thread_Push(t, Data(0x380)); // str3
	Thread_Push(t, Data(0x340)); // str2
	Thread_Push(t, Data(0x300)); // str1
	Thread_Push(t, 1234);        // number
	Thread_Push(t, 0);           // ignored
	CHECK(RunB0(0x86) == 1);
	CHECK(t->sp == spBefore);
	// "B0 8C": four resolved strings, IDOK
	Thread_Push(t, Data(0x300));
	Thread_Push(t, Data(0x340));
	Thread_Push(t, Data(0x380));
	Thread_Push(t, Data(0x3C0));
	CHECK(RunB0(0x8C) == 0);
	CHECK(t->sp == spBefore);
}

static void TestMessageWindows(void)
{
	uint32_t id, id2, spBefore;
	SetDWord(0x400, 0xDEADBEEFu);
	Reset();
	spBefore = t->sp;
	// "B0 A0": a non-zero mode is refused, the out slot untouched
	Thread_Push(t, 0x77);        // lParam
	Thread_Push(t, 1);           // mode
	Thread_Push(t, Data(0x400)); // &outId
	CHECK(RunB0(0xA0) == 0);
	CHECK(t->sp == spBefore);
	CHECK(DWord(0x400) == 0xDEADBEEFu);
	// created: the ids count up from 1 and land in the out slot
	Thread_Push(t, 0x77);
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x400));
	CHECK(RunB0(0xA0) == 1);
	id = DWord(0x400);
	CHECK(id == 1);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x404));
	CHECK(RunB0(0xA0) == 1);
	id2 = DWord(0x404);
	CHECK(id2 == id + 1);
	// "B0 A1": 0 unknown, 1 destroyed, 0 the second time
	Thread_Push(t, 0x99);
	CHECK(RunB0(0xA1) == 0);
	Thread_Push(t, id2);
	CHECK(RunB0(0xA1) == 1);
	Thread_Push(t, id2);
	CHECK(RunB0(0xA1) == 0);
	// "B0 A2": only a state change answers 1
	Thread_Push(t, id); // id
	Thread_Push(t, 1);  // show
	CHECK(RunB0(0xA2) == 1);
	Thread_Push(t, id);
	Thread_Push(t, 1);
	CHECK(RunB0(0xA2) == 0);
	Thread_Push(t, id);
	Thread_Push(t, 2); // still shown
	CHECK(RunB0(0xA2) == 0);
	Thread_Push(t, id);
	Thread_Push(t, 0);
	CHECK(RunB0(0xA2) == 1);
	// "B0 A3": the queues stay empty: 1 live (buffer untouched), -1 unknown
	SetDWord(0x408, 0xCAFEBABEu);
	Thread_Push(t, Data(0x408)); // &outMsg
	Thread_Push(t, id);          // id
	CHECK(RunB0(0xA3) == 1);
	CHECK(DWord(0x408) == 0xCAFEBABEu);
	Thread_Push(t, Data(0x408));
	Thread_Push(t, 0x99);
	CHECK(RunB0(0xA3) == 0xFFFFFFFFu);
	CHECK(DWord(0x408) == 0xCAFEBABEu);
	CHECK(t->sp == spBefore);
}

static void TestPtclLayers(void)
{
	uint32_t h = 0, spBefore;
	CHECK(Gfx_ParticleCreate(o, o->gfx.gfx, &h, 64, 64) == 0);
	CHECK(h != 0);
	Reset();
	spBefore = t->sp;
	// an unknown handle raises
	Thread_Push(t, 0x12345678u); // handle
	Thread_Push(t, 4);           // layerCount
	Thread_Push(t, Data(0x500)); // &priorities0
	Thread_Push(t, Data(0x520)); // &priorities1
	CHECK(ThrowsC0(0x06));
	Reset();
	// 0 and 17 layers raise (the vendor's rule: 1 .. 16), the edges pass
	Thread_Push(t, h);
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x500));
	Thread_Push(t, Data(0x520));
	CHECK(ThrowsC0(0x06));
	Reset();
	Thread_Push(t, h);
	Thread_Push(t, 17);
	Thread_Push(t, Data(0x500));
	Thread_Push(t, Data(0x520));
	CHECK(ThrowsC0(0x06));
	Reset();
	Thread_Push(t, h);
	Thread_Push(t, 1);
	Thread_Push(t, Data(0x500));
	Thread_Push(t, Data(0x520));
	o->vm.optableC0[0x06](o, t);
	CHECK(t->sp == spBefore);
	Thread_Push(t, h);
	Thread_Push(t, 16);
	Thread_Push(t, Data(0x500));
	Thread_Push(t, Data(0x520));
	o->vm.optableC0[0x06](o, t);
	CHECK(t->sp == spBefore);
}

/* the spline tests use x = {0, 100, 0}, y = {0, 50, 0}, z = {0, 25, 0}
 * over the extent 1000: a natural cubic spline through three points has
 * m[1] = 3 * (p0 - 2 * p1 + p2) / 4 on the middle axis point, and the
 * values below are the exact (dyadic) arithmetic of FUN_0044AED0 /
 * FUN_0044B130 at t = 0, 500 and 750 */
static void TestSplines(void)
{
	uint32_t id, id2, i, spBefore;
	Reset();
	spBefore = t->sp;
	// the ids count up from 0 (the vendor's DAT_00526B5C)
	id = RunC0(0xC0);
	id2 = RunC0(0xC0);
	CHECK(id == 0 && id2 == 1);
	// "C0 C2" status codes: the count under 2 beats the extent and the lookup
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, Data(0x600));
	Thread_Push(t, 1000);
	CHECK(RunC0(0xC2) == 2);
	Thread_Push(t, 99); // unknown id, still the count first
	Thread_Push(t, 1);
	Thread_Push(t, Data(0x600));
	Thread_Push(t, 1000);
	CHECK(RunC0(0xC2) == 2);
	Thread_Push(t, id);
	Thread_Push(t, 2);
	Thread_Push(t, Data(0x600));
	Thread_Push(t, 1);
	CHECK(RunC0(0xC2) == 3);
	Thread_Push(t, 99);
	Thread_Push(t, 2);
	Thread_Push(t, Data(0x600));
	Thread_Push(t, 1000);
	CHECK(RunC0(0xC2) == 1);
	// the points: three of four-dword stride, the fourth dword ignored
	SetDWord(0x600, 0);
	SetDWord(0x604, 0);
	SetDWord(0x608, 0);
	SetDWord(0x60C, 0xEE);
	SetDWord(0x610, 100);
	SetDWord(0x614, 50);
	SetDWord(0x618, 25);
	SetDWord(0x61C, 0xEE);
	SetDWord(0x620, 0);
	SetDWord(0x624, 0);
	SetDWord(0x628, 0);
	SetDWord(0x62C, 0xEE);
	Thread_Push(t, id);
	Thread_Push(t, 3);
	Thread_Push(t, Data(0x600));
	Thread_Push(t, 1000);
	CHECK(RunC0(0xC2) == 0);
	// "C0 C3": t = 0 answers the first point exactly
	Thread_Push(t, Data(0x640)); // &out
	Thread_Push(t, id);          // id
	Thread_Push(t, 0);           // t
	CHECK(RunC0(0xC3) == 0);
	CHECK(DWord(0x640) == 0 && DWord(0x644) == 0 && DWord(0x648) == 0);
	// t = 500 is the middle point (u 0.5, segment 1, f 0)
	Thread_Push(t, Data(0x640));
	Thread_Push(t, id);
	Thread_Push(t, 500);
	CHECK(RunC0(0xC3) == 0);
	CHECK(DWord(0x640) == 100 && DWord(0x644) == 50 && DWord(0x648) == 25);
	// t = 750: ((d * f + m) * f + b) * f + p with f = 0.5 gives
	// x 68.75, y 34.375, z 17.1875, truncated toward zero
	Thread_Push(t, Data(0x640));
	Thread_Push(t, id);
	Thread_Push(t, 750);
	CHECK(RunC0(0xC3) == 0);
	CHECK(DWord(0x640) == 68 && DWord(0x644) == 34 && DWord(0x648) == 17);
	// at or past the extent answers 4 and leaves the buffer alone
	SetDWord(0x640, 0x1234);
	Thread_Push(t, Data(0x640));
	Thread_Push(t, id);
	Thread_Push(t, 1000);
	CHECK(RunC0(0xC3) == 4);
	CHECK(DWord(0x640) == 0x1234);
	// an unknown id answers 1
	Thread_Push(t, Data(0x640));
	Thread_Push(t, 99);
	Thread_Push(t, 0);
	CHECK(RunC0(0xC3) == 1);
	// the two-point spline lerps with the truncated fraction
	SetDWord(0x660, 0);
	SetDWord(0x664, 0);
	SetDWord(0x668, 0);
	SetDWord(0x670, 100);
	SetDWord(0x674, 200);
	SetDWord(0x678, 300);
	Thread_Push(t, id2);
	Thread_Push(t, 2);
	Thread_Push(t, Data(0x660));
	Thread_Push(t, 100);
	CHECK(RunC0(0xC2) == 0);
	Thread_Push(t, Data(0x690));
	Thread_Push(t, id2);
	Thread_Push(t, 25);
	CHECK(RunC0(0xC3) == 0);
	CHECK(DWord(0x690) == 25 && DWord(0x694) == 50 && DWord(0x698) == 75);
	// 105 points: FUN_0044B430 stores the first 100 only, so the
	// spline runs on (0..99, 0..99, 0..99) - a straight line, the
	// natural cubic spline of collinear points
	for(i = 0; i < 105; i++)
	{
		SetDWord(0x700 + i * 16, i);
		SetDWord(0x704 + i * 16, i);
		SetDWord(0x708 + i * 16, i);
	}
	Thread_Push(t, id2);
	Thread_Push(t, 105);
	Thread_Push(t, Data(0x700));
	Thread_Push(t, 105);
	CHECK(RunC0(0xC2) == 0);
	// "C0 C3" at the extent answers 4 (the bound is unsigned) and
	// leaves the buffer alone
	SetDWord(0x690, 0x1234);
	Thread_Push(t, Data(0x690));
	Thread_Push(t, id2);
	Thread_Push(t, 105);
	CHECK(RunC0(0xC3) == 4);
	CHECK(DWord(0x690) == 0x1234);
	// the cap: t = 104 gives u = 104/105 on the line of the stored
	// hundred - 99 * 104 / 105 = 98.05.., truncated 98 (103 if all 105
	// points had been stored)
	Thread_Push(t, Data(0x690));
	Thread_Push(t, id2);
	Thread_Push(t, 104);
	CHECK(RunC0(0xC3) == 0);
	CHECK(DWord(0x690) == 98 && DWord(0x694) == 98 && DWord(0x698) == 98);
	// "C0 C1": 0 destroyed, 1 gone, and the queries lose it
	Thread_Push(t, id);
	CHECK(RunC0(0xC1) == 0);
	Thread_Push(t, id);
	CHECK(RunC0(0xC1) == 1);
	Thread_Push(t, Data(0x690));
	Thread_Push(t, id);
	Thread_Push(t, 1);
	CHECK(RunC0(0xC3) == 1);
	CHECK(t->sp == spBefore);
}

static void TestSeNewLoad(void)
{
	uint32_t spBefore;
	int r;
	SetStr(0x300, "sound.bw");
	SetStr(0x340, "data00000.arc");
	Reset();
	spBefore = t->sp;
	// "A0 23": the thread waits for the load (scheduler code 2), the
	// stack balanced, nothing pushed
	Thread_Push(t, 0);           // slot
	Thread_Push(t, Data(0x340)); // arc
	Thread_Push(t, Data(0x300)); // name
	Thread_Push(t, 250);         // fadeInMs
	Thread_Push(t, 0x8000);      // gain16 (0.5)
	r = o->vm.optableA0[0x23](o, t);
	CHECK(r == 2);
	CHECK(t->sp == spBefore);
	// a slot out of the 0..63 pool raises
	Reset();
	Thread_Push(t, 64);
	Thread_Push(t, Data(0x340));
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(ThrowsA0(0x23));
	Reset();
}

/* ---- the 1.678 wave of aokana --------------------------------------------- */

/* "B0 12" / "B0 1E" / "B0 1F": the child window with scroll bars.  The
 * flags of the create give it its bars, the ranges cache what "B0 1F"
 * answers and both creates start a slot anew. */
static void TestChildScroll(void)
{
	uint32_t handle, handle2, spBefore;
	SetStr(0x300, "win");
	Reset();
	spBefore = t->sp;
	// "B0 12": both bars; the first free slot is slot 0
	Thread_Push(t, Data(0x300)); // title
	Thread_Push(t, 10);          // x
	Thread_Push(t, 20);          // y
	Thread_Push(t, 100);         // w
	Thread_Push(t, 80);          // h
	Thread_Push(t, 3);           // flags: both bars
	handle = RunB0(0x12);
	CHECK(handle == 0xff000000u);
	CHECK(t->sp == spBefore);
	// a fresh window has no cached ranges
	Thread_Push(t, Data(0x400)); // &out
	Thread_Push(t, handle);
	Thread_Push(t, 0);           // mode: the horizontal range
	CHECK(RunB0(0x1F) == 0);
	CHECK(DWord(0x400) == 0);
	// "B0 1E" mode 0: the range in the low half of `value`, the page in
	// the high
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	Thread_Push(t, 0x00050003u);
	CHECK(RunB0(0x1E) == 0);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	CHECK(RunB0(0x1F) == 0);
	CHECK(DWord(0x400) == 3);
	Thread_Push(t, handle);
	Thread_Push(t, 1);
	Thread_Push(t, 0x00020064u);
	CHECK(RunB0(0x1E) == 0);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, handle);
	Thread_Push(t, 1);
	CHECK(RunB0(0x1F) == 0);
	CHECK(DWord(0x400) == 100);
	// a zero value resets the bar and leaves the cached range alone
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(RunB0(0x1E) == 0);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	CHECK(RunB0(0x1F) == 0);
	CHECK(DWord(0x400) == 3);
	// the live positions: within the vertical range passes (and answers
	// 0, as "B0 1F" keeps doing), over it raises -- the vendor checks
	// both positions against the vertical range
	Thread_Push(t, handle);
	Thread_Push(t, 2);
	Thread_Push(t, 50);
	CHECK(RunB0(0x1E) == 0);
	Reset();
	Thread_Push(t, handle);
	Thread_Push(t, 2);
	Thread_Push(t, 101);
	CHECK(ThrowsB0(0x1E));
	Reset();
	// mode 5 takes the wheel step; mode 4 is a bad parameter number
	Thread_Push(t, handle);
	Thread_Push(t, 5);
	Thread_Push(t, 3);
	CHECK(RunB0(0x1E) == 0);
	Reset();
	Thread_Push(t, handle);
	Thread_Push(t, 4);
	Thread_Push(t, 1);
	CHECK(ThrowsB0(0x1E));
	Reset();
	// a window with only the vertical bar: mode 0 raises, mode 1 passes
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0x40);
	Thread_Push(t, 0x40);
	Thread_Push(t, 2);
	handle2 = RunB0(0x12);
	CHECK(handle2 == 0xff000001u);
	Reset();
	Thread_Push(t, handle2);
	Thread_Push(t, 0);
	Thread_Push(t, 0x00010005u);
	CHECK(ThrowsB0(0x1E));
	Reset();
	Thread_Push(t, handle2);
	Thread_Push(t, 1);
	Thread_Push(t, 0x00010005u);
	CHECK(RunB0(0x1E) == 0);
	Reset();
	// a range the page swallows: range 1, page 1
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	Thread_Push(t, 0x00010001u);
	CHECK(ThrowsB0(0x1E));
	Reset();
	// a handle of no slot raises, and so does an unknown get-mode
	Thread_Push(t, 0x01000000u);
	Thread_Push(t, 0);
	Thread_Push(t, 1);
	CHECK(ThrowsB0(0x1E));
	Reset();
	Thread_Push(t, Data(0x400));
	Thread_Push(t, handle);
	Thread_Push(t, 9);
	CHECK(ThrowsB0(0x1F));
	Reset();
	Thread_Push(t, Data(0x400));
	Thread_Push(t, handle);
	Thread_Push(t, 2);
	CHECK(RunB0(0x1F) == 0);
	CHECK(DWord(0x400) == 0);
	// a bad size raises as for "B0 10"
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 8);
	Thread_Push(t, 8);
	Thread_Push(t, 0);
	CHECK(ThrowsB0(0x12));
	Reset();
	// a reused slot starts anew: "B0 10" makes a window without bars
	// and drops the ranges the slot had cached
	Thread_Push(t, handle);
	o->vm.optableB0[0x11](o, t); // "B0 11": destroy
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0x40);
	Thread_Push(t, 0x40);
	CHECK(RunB0(0x10) == handle); // slot 0 again
	Reset();
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	Thread_Push(t, 0x00010005u);
	CHECK(ThrowsB0(0x1E)); // no horizontal bar
	Reset();
	Thread_Push(t, Data(0x400));
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	CHECK(RunB0(0x1F) == 0);
	CHECK(DWord(0x400) == 0); // and no cached range any more
}

/* "B0 1B": copy a part of a managed bitmap into a child window's client
 * area.  The source bitmap is made with "90 11" in the engine's screen
 * mode (a fresh engine's back buffer is RGB16, the mode the client
 * buffer takes). */
static void TestChildBlitRect(void)
{
	uint32_t handle, i, spBefore;
	SetStr(0x300, "win");
	Reset();
	spBefore = t->sp;
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0x80); // w
	Thread_Push(t, 0x60); // h
	Thread_Push(t, 0);    // flags
	handle = RunB0(0x12);
	CHECK(handle == 0xff000002u); // slots 0 and 1 are taken above
	Thread_Push(t, 0x10); // bmp
	Thread_Push(t, 16);   // w
	Thread_Push(t, 16);   // h
	Thread_Push(t, 0);    // mode: the screen's
	o->vm.optable90[0x11](o, t);
	CHECK(t->sp == spBefore);
	// the plain copy: a raw blit, nothing pushed
	Thread_Push(t, handle);
	Thread_Push(t, 4);    // x
	Thread_Push(t, 6);    // y
	Thread_Push(t, 0x10); // bmp
	Thread_Push(t, 2);    // sx
	Thread_Push(t, 3);    // sy
	Thread_Push(t, 4);    // w
	Thread_Push(t, 5);    // h
	o->vm.optableB0[0x1B](o, t);
	CHECK(t->sp == spBefore);
	// a part hanging over the edge of the bitmap: the intersection is
	// copied (16 from sx 8 of a 16-wide bitmap: 8 columns)
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0x10);
	Thread_Push(t, 8);
	Thread_Push(t, 0);
	Thread_Push(t, 16);
	Thread_Push(t, 5);
	o->vm.optableB0[0x1B](o, t);
	CHECK(t->sp == spBefore);
	// a negative source origin, a zero size, a handle of no slot, a
	// bitmap number out of the pool, a slot without a bitmap, a part
	// completely outside and a destination outside the client area all
	// raise, each with its own message
	Reset();
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0x10);
	Thread_Push(t, (uint32_t)-1);
	Thread_Push(t, 3);
	Thread_Push(t, 4);
	Thread_Push(t, 5);
	CHECK(ThrowsB0(0x1B));
	Reset();
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0x10);
	Thread_Push(t, 2);
	Thread_Push(t, 3);
	Thread_Push(t, 0);
	Thread_Push(t, 5);
	CHECK(ThrowsB0(0x1B));
	Reset();
	Thread_Push(t, 0x01000000u);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0x10);
	Thread_Push(t, 2);
	Thread_Push(t, 3);
	Thread_Push(t, 4);
	Thread_Push(t, 5);
	CHECK(ThrowsB0(0x1B));
	Reset();
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0x5000);
	Thread_Push(t, 2);
	Thread_Push(t, 3);
	Thread_Push(t, 4);
	Thread_Push(t, 5);
	CHECK(ThrowsB0(0x1B));
	Reset();
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0x666);
	Thread_Push(t, 2);
	Thread_Push(t, 3);
	Thread_Push(t, 4);
	Thread_Push(t, 5);
	CHECK(ThrowsB0(0x1B));
	Reset();
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0x10);
	Thread_Push(t, 20);
	Thread_Push(t, 0);
	Thread_Push(t, 4);
	Thread_Push(t, 5);
	CHECK(ThrowsB0(0x1B));
	Reset();
	Thread_Push(t, handle);
	Thread_Push(t, 0x200); // x: past the 0x80-wide client area
	Thread_Push(t, 0);
	Thread_Push(t, 0x10);
	Thread_Push(t, 2);
	Thread_Push(t, 3);
	Thread_Push(t, 4);
	Thread_Push(t, 5);
	CHECK(ThrowsB0(0x1B));
	Reset();
	// a source in a mode the client buffer does not take raises the
	// mode message ("90 11" made slot 0x11 an RGB32 bitmap)
	Thread_Push(t, 0x11);
	Thread_Push(t, 16);
	Thread_Push(t, 16);
	Thread_Push(t, 1);
	o->vm.optable90[0x11](o, t);
	Thread_Push(t, handle);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0x11);
	Thread_Push(t, 2);
	Thread_Push(t, 3);
	Thread_Push(t, 4);
	Thread_Push(t, 5);
	CHECK(ThrowsB0(0x1B));
	Reset();
	// eight windows fill the slots: the ninth raises no-more-children
	// (two of the eight are still open from the tests above)
	for(i = 0; i < 5; i++)
	{
		Thread_Push(t, Data(0x300));
		Thread_Push(t, 0);
		Thread_Push(t, 0);
		Thread_Push(t, 0x40);
		Thread_Push(t, 0x40);
		Thread_Push(t, 0);
		CHECK(RunB0(0x12) == 0xff000003u + i);
	}
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0x40);
	Thread_Push(t, 0x40);
	Thread_Push(t, 0);
	CHECK(ThrowsB0(0x12));
	Reset();
}

/* "B0 60" .. "B0 6F": the configuration dialogs.  The host has none, so
 * every window is a node of a registry here: the ids follow the
 * vendor's counting formula (whose OR makes the second and the third
 * dialog share an id), the parts keep their order and the live items
 * re-read their cells on "B0 66". */
static void TestCfgDialogs(void)
{
	uint32_t id, id2, id3, spBefore;
	SetStr(0x300, "Sound");
	SetStr(0x340, "Volume");
	SetStr(0x380, "on");
	Reset();
	spBefore = t->sp;
	// "B0 60": the id lands in the out slot, the status is 0
	SetDWord(0x400, 0xDEADBEEFu);
	Thread_Push(t, Data(0x400)); // &out
	Thread_Push(t, Data(0x300)); // title
	Thread_Push(t, Data(0x340)); // text
	Thread_Push(t, 10);          // a
	Thread_Push(t, 20);          // b
	Thread_Push(t, 30);          // c
	Thread_Push(t, 40);          // d
	CHECK(RunB0(0x60) == 0);
	id = DWord(0x400);
	CHECK(id == 0xF8000001u);
	CHECK(t->sp == spBefore);
	// the vendor's id formula: ++counter | 0xF8000001 makes the second
	// and the third collide
	Thread_Push(t, Data(0x404));
	Thread_Push(t, Data(0x300));
	Thread_Push(t, Data(0x340));
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(RunB0(0x60) == 0);
	id2 = DWord(0x404);
	Thread_Push(t, Data(0x408));
	Thread_Push(t, Data(0x300));
	Thread_Push(t, Data(0x340));
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(RunB0(0x60) == 0);
	id3 = DWord(0x408);
	CHECK(id2 == 0xF8000003u && id3 == 0xF8000003u);
	// "B0 62" / "B0 63": move and ask the position
	Thread_Push(t, id);
	Thread_Push(t, 11);
	Thread_Push(t, 22);
	CHECK(RunB0(0x62) == 0);
	SetDWord(0x400, 0xDEADBEEFu);
	SetDWord(0x404, 0xDEADBEEFu);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	CHECK(RunB0(0x63) == 0);
	CHECK(DWord(0x400) == 11 && DWord(0x404) == 22);
	// "B0 6A": three lines fit, the fourth does not
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, Data(0x340));
	CHECK(RunB0(0x6A) == 0);
	CHECK(DWord(0x400) == 0);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, Data(0x340));
	CHECK(RunB0(0x6A) == 0);
	CHECK(DWord(0x400) == 1);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, Data(0x340));
	CHECK(RunB0(0x6A) == 0);
	CHECK(DWord(0x400) == 2);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, Data(0x340));
	CHECK(RunB0(0x6A) == 5);
	// "B0 68": the buttons get their indexes; an unknown id answers -1
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, Data(0x300));
	CHECK(RunB0(0x68) == 0);
	CHECK(DWord(0x400) == 0);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, Data(0x300));
	CHECK(RunB0(0x68) == 0);
	CHECK(DWord(0x400) == 1);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, 0x11112222u);
	Thread_Push(t, Data(0x300));
	CHECK(RunB0(0x68) == 0xFFFFFFFFu);
	// "B0 6C": a fixed item of each shape; a kind 5 value is the string
	// at the pointer, resolved before the dialog is looked at
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, 0);           // buttonIndex
	Thread_Push(t, Data(0x300)); // label
	Thread_Push(t, 0);           // kind
	Thread_Push(t, 42);          // value
	CHECK(RunB0(0x6C) == 0);
	CHECK(DWord(0x400) == 0);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 5);
	Thread_Push(t, Data(0x380)); // the string "on"
	CHECK(RunB0(0x6C) == 0);
	CHECK(DWord(0x400) == 1);
	// the statuses: 1 an unknown id, 2 an unknown button, 4 an unknown
	// kind (the kind 5 pointer is resolved first: an unknown id with a
	// valid pointer answers 1, it does not raise)
	Thread_Push(t, Data(0x400));
	Thread_Push(t, 0x11112222u);
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 0);
	Thread_Push(t, 1);
	CHECK(RunB0(0x6C) == 1);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, 9);
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 0);
	Thread_Push(t, 1);
	CHECK(RunB0(0x6C) == 2);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 6);
	Thread_Push(t, 1);
	CHECK(RunB0(0x6C) == 4);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, 0x11112222u);
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 5);
	Thread_Push(t, Data(0x380));
	CHECK(RunB0(0x6C) == 1);
	// "B0 6F": the value and the kind of an item, the string copied for
	// a kind 5; 3 an unknown item, 2 an unknown button, 1 an unknown id
	SetDWord(0x400, 0xDEADBEEFu);
	SetDWord(0x404, 0xDEADBEEFu);
	Thread_Push(t, Data(0x400)); // &outVal
	Thread_Push(t, Data(0x404)); // &outKind
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(RunB0(0x6F) == 0);
	CHECK(DWord(0x400) == 42 && DWord(0x404) == 0);
	SetStr(0x480, "?");
	Thread_Push(t, Data(0x480));
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 1);
	CHECK(RunB0(0x6F) == 0);
	CHECK(strcmp((const char*)(t->data + 0x480), "on") == 0);
	CHECK(DWord(0x404) == 5);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 2);
	CHECK(RunB0(0x6F) == 3);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	Thread_Push(t, 9);
	Thread_Push(t, 0);
	CHECK(RunB0(0x6F) == 2);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, Data(0x404));
	Thread_Push(t, 0x11112222u);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(RunB0(0x6F) == 1);
	// "B0 6D": the live items start from their cells' content and
	// re-read it on "B0 66" -- and only then
	SetDWord(0x420, 7);
	SetStr(0x4C0, "yes");
	SetDWord(0x424, 0);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, 1);           // buttonIndex
	Thread_Push(t, Data(0x300)); // label
	Thread_Push(t, 0);           // kind
	Thread_Push(t, Data(0x420)); // &cell
	Thread_Push(t, 77);          // extra
	CHECK(RunB0(0x6D) == 0);
	CHECK(DWord(0x400) == 0);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 5);
	Thread_Push(t, Data(0x4C0)); // the string cell
	Thread_Push(t, 0);
	CHECK(RunB0(0x6D) == 0);
	CHECK(DWord(0x400) == 1);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, Data(0x300));
	Thread_Push(t, 4);           // kind: TRUE / FALSE
	Thread_Push(t, Data(0x424)); // &cell
	Thread_Push(t, 0);
	CHECK(RunB0(0x6D) == 0);
	CHECK(DWord(0x400) == 2);
	// the int cell decides at the add and again after the refresh
	Thread_Push(t, Data(0x400));
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 0);
	CHECK(RunB0(0x6F) == 0);
	CHECK(DWord(0x400) == 7);
	SetDWord(0x420, 9);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 0);
	CHECK(RunB0(0x6F) == 0);
	CHECK(DWord(0x400) == 7); // no refresh in between
	Thread_Push(t, id);
	CHECK(RunB0(0x66) == 0);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 0);
	CHECK(RunB0(0x6F) == 0);
	CHECK(DWord(0x400) == 9);
	// the string cell: the copy follows the cell after the refresh
	SetStr(0x480, "?");
	Thread_Push(t, Data(0x480));
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 1);
	CHECK(RunB0(0x6F) == 0);
	CHECK(strcmp((const char*)(t->data + 0x480), "yes") == 0);
	SetStr(0x4C0, "no");
	Thread_Push(t, id);
	CHECK(RunB0(0x66) == 0);
	Thread_Push(t, Data(0x480));
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 1);
	CHECK(RunB0(0x6F) == 0);
	CHECK(strcmp((const char*)(t->data + 0x480), "no") == 0);
	// the bool item takes its cell's zero-ness
	SetDWord(0x424, 5);
	Thread_Push(t, id);
	CHECK(RunB0(0x66) == 0);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 2);
	CHECK(RunB0(0x6F) == 0);
	CHECK(DWord(0x400) == 5 && DWord(0x404) == 4);
	// "B0 67": nothing posts a message, so an existing dialog answers 6
	// and leaves the buffer alone; an unknown id answers 1
	SetDWord(0x400, 0xCAFEBABEu);
	SetDWord(0x404, 0xCAFEBABEu);
	SetDWord(0x408, 0xCAFEBABEu);
	SetDWord(0x40C, 0xCAFEBABEu);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	CHECK(RunB0(0x67) == 6);
	CHECK(DWord(0x400) == 0xCAFEBABEu && DWord(0x404) == 0xCAFEBABEu);
	CHECK(DWord(0x408) == 0xCAFEBABEu && DWord(0x40C) == 0xCAFEBABEu);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, 0x11112222u);
	CHECK(RunB0(0x67) == 1);
	// id 0 refreshes every dialog
	SetDWord(0x420, 11);
	Thread_Push(t, 0);
	CHECK(RunB0(0x66) == 0);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 0);
	CHECK(RunB0(0x6F) == 0);
	CHECK(DWord(0x400) == 11);
	// the unknown ids: 1 from the close, the move, the position, the
	// text and the receive; the update always answers 0 (the vendor's
	// implementation does, its stub's 1 is dead code)
	Thread_Push(t, 0x11112222u);
	CHECK(RunB0(0x61) == 1);
	Thread_Push(t, 0x11112222u);
	Thread_Push(t, 1);
	Thread_Push(t, 2);
	CHECK(RunB0(0x62) == 1);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, 0x11112222u);
	CHECK(RunB0(0x63) == 1);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, 0x11112222u);
	Thread_Push(t, Data(0x340));
	CHECK(RunB0(0x6A) == 1);
	Thread_Push(t, 0x11112222u);
	CHECK(RunB0(0x66) == 0);
	// "B0 61": 0 once, 1 when gone; the queries lose the dialog
	Thread_Push(t, id);
	CHECK(RunB0(0x61) == 0);
	Thread_Push(t, id);
	CHECK(RunB0(0x61) == 1);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id);
	CHECK(RunB0(0x63) == 1);
	// the other dialog still lives
	SetDWord(0x400, 0xDEADBEEFu);
	SetDWord(0x404, 0xDEADBEEFu);
	Thread_Push(t, Data(0x400));
	Thread_Push(t, id3);
	CHECK(RunB0(0x63) == 0);
	CHECK(DWord(0x400) == 0 && DWord(0x404) == 0);
	CHECK(t->sp == spBefore);
}

/* "B0 C8" / "B0 CF": the font aliases (stored; nothing reads them, the
 * "B0 28" precedent) and the two default faces. */
static void TestFontAliasDefaults(void)
{
	uint32_t spBefore;
	SetStr(0x300, "Meiryo");
	SetStr(0x340, "MS Gothic");
	Reset();
	spBefore = t->sp;
	// "B0 C8": both operands are strings, nothing is pushed
	Thread_Push(t, Data(0x300));
	Thread_Push(t, Data(0x340));
	o->vm.optableB0[0xC8](o, t);
	CHECK(t->sp == spBefore);
	// the same name again stays a single entry (the value is replaced)
	SetStr(0x340, "MS Mincho");
	Thread_Push(t, Data(0x300));
	Thread_Push(t, Data(0x340));
	o->vm.optableB0[0xC8](o, t);
	CHECK(t->sp == spBefore);
	// "B0 CF": the two default faces, registered once; nothing is pushed
	CHECK(o->font.fontNameCount == 0);
	o->vm.optableB0[0xCF](o, t);
	CHECK(t->sp == spBefore);
	CHECK(o->font.fontNameCount == 2);
	o->vm.optableB0[0xCF](o, t); // the registry knows both already
	CHECK(o->font.fontNameCount == 2);
}

/* "B0 B0" / "B0 B1" / "B0 B4" / "B0 B8": the watch windows, a debug
 * subsystem that lives only in 1.668-1.669 — the group drops to the
 * 1.669 profile for them and restores the 1.685 one after. */
static void TestWatchWindows(void)
{
	uint32_t id, spBefore;
	SetStr(0x300, "watch");
	SetStr(0x340, "label");
	SetStr(0x360, "value");
	CHECK(OpSet_Has(OPFAM_B0, 0xB0, GEN_1_669) && !OpSet_Has(OPFAM_B0, 0xB0, GEN_1_667));
	CHECK(OpSet_Has(OPFAM_B0, 0xB8, GEN_1_669) && !OpSet_Has(OPFAM_B0, 0xB8, GEN_1_678));
	CHECK(Engine_SelectProfile(o, "1.669")); // the only generations that carry the ops
	Vm_TablesInit(o);
	Reset();
	spBefore = t->sp;
	// "B0 B0": the id lands in the out slot, the status is 0
	SetDWord(0x400, 0xDEADBEEFu);
	Thread_Push(t, Data(0x400)); // &outId
	Thread_Push(t, Data(0x300)); // f
	Thread_Push(t, Data(0x340)); // e
	Thread_Push(t, 1);           // d
	Thread_Push(t, 2);           // c
	Thread_Push(t, 3);           // b
	Thread_Push(t, 4);           // a
	CHECK(RunB0(0xB0) == 0);
	id = DWord(0x400);
	CHECK(id == 0xF8000001u);
	CHECK(t->sp == spBefore);
	// "B0 B4": the items count up; an unknown watch answers 1
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	Thread_Push(t, Data(0x340));
	CHECK(RunB0(0xB4) == 0);
	CHECK(DWord(0x404) == 0);
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	Thread_Push(t, Data(0x340));
	CHECK(RunB0(0xB4) == 0);
	CHECK(DWord(0x404) == 1);
	Thread_Push(t, Data(0x404));
	Thread_Push(t, 0x12345678u);
	Thread_Push(t, Data(0x340));
	CHECK(RunB0(0xB4) == 1);
	// "B0 B8": 1 no such watch, 2 an item index past the count, 3 a kind
	// over 5, 0 ok — the kind-5 value is a pointer the stub resolves, and
	// the word below `id' is resolved and dropped (the vendor's quirk)
	Thread_Push(t, Data(0x340)); // the stub's own sixth word
	Thread_Push(t, 0x12345678u); // id: no such watch
	Thread_Push(t, 0);           // itemIndex
	Thread_Push(t, Data(0x340)); // str
	Thread_Push(t, 0);           // kind
	Thread_Push(t, 7);           // value
	CHECK(RunB0(0xB8) == 1);
	Thread_Push(t, Data(0x340));
	Thread_Push(t, id);
	Thread_Push(t, 5);           // itemIndex past the two items
	Thread_Push(t, Data(0x340));
	Thread_Push(t, 0);
	Thread_Push(t, 7);
	CHECK(RunB0(0xB8) == 2);
	Thread_Push(t, Data(0x340));
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x340));
	Thread_Push(t, 6);           // kind over 5
	Thread_Push(t, 7);
	CHECK(RunB0(0xB8) == 3);
	Thread_Push(t, Data(0x340));
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, Data(0x340));
	Thread_Push(t, 5);           // the string kind
	Thread_Push(t, Data(0x360)); // its value resolves
	CHECK(RunB0(0xB8) == 0);
	// "B0 B1": closing answers 0, the second close 1
	Thread_Push(t, id);
	CHECK(RunB0(0xB1) == 0);
	Thread_Push(t, id);
	CHECK(RunB0(0xB1) == 1);
	// and gone again at 1.685
	CHECK(Engine_SelectProfile(o, "1.685"));
	Vm_TablesInit(o);
	CHECK(o->vm.optableB0[0xB0] == NULL);
}

static int PitchExists(void* user, const char* face)
{
	(void)user;
	return strcmp(face, "Missing") != 0;
}

static int PitchVariable(void* user, const char* face)
{
	(void)user;
	return strcmp(face, "Variable") == 0 ? 2 : 1;
}

static void TestFontPitch(void)
{
	const OpenBGI_FontRenderer_t* saved = o->host.fontRenderer;
	OpenBGI_FontRenderer_t renderer = {0};
	const char* faces[] = {"Fixed", "Variable", "Missing"};
	const uint32_t found[] = {1, 1, 0}, pitch[] = {1, 2, 0xdeadbeef};
	int i;
	renderer.size = sizeof renderer;
	renderer.faceExists = PitchExists;
	renderer.pitch = PitchVariable;
	o->host.fontRenderer = &renderer;
	for(i = 0; i < 3; i++)
	{
		SetStr(0x300, faces[i]);
		SetDWord(0x400, 0xdeadbeef);
		Thread_Push(t, Data(0x400));
		Thread_Push(t, Data(0x300));
		CHECK(RunB0(0xC6) == found[i] && DWord(0x400) == pitch[i]);
	}
	renderer.pitch = NULL;
	SetStr(0x300, "Fixed");
	Thread_Push(t, Data(0x400));
	Thread_Push(t, Data(0x300));
	CHECK(RunB0(0xC6) == 1 && DWord(0x400) == 0);
	o->host.fontRenderer = saved;
}

int main(void)
{
	o = OpenBGI_New(OS_Host());
	if(!o)
		return 1;
	TestHost_SetEnv("BGI_MSGBOX_STDERR", "1"); // error boxes go to stderr instead of a dialog
	OS_Init();
	CHECK(Engine_SelectProfile(o, "1.685")); // every instruction under test is in it (the 1.678 wave from 1.685 on)
	Vm_TablesInit(o);
	t = Thread_New(o, 0x100, 0x1000, 0x1000);
	CHECK(t != NULL && t->valid);
	Gfx_Create(o, 0xffffffffu, 1); // "C0 06" looks the particle screens up in the manager
	o->files.arcMgr = FileSet_New(); // what the engine's start-up makes; the load of "A0 23" walks it

	TestBirths();
	TestBoxCaption();
	TestAbsentDialogs();
	TestMessageWindows();
	TestPtclLayers();
	TestSplines();
	TestSeNewLoad();
	TestChildScroll();
	TestChildBlitRect();
	TestCfgDialogs();
	TestFontAliasDefaults();
	TestFontPitch();
	TestWatchWindows();
	FileSet_Delete(o, o->files.arcMgr);
	o->files.arcMgr = NULL;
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
