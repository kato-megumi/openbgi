/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * tests/eval0.c - unit test of the "D0 xx" family of the script VM
 *                 (src/vm/ops_eval0.c, declared in bgi/vm.h); built as
 *                 test_eval0 by `make test`
 *
 * The handlers run exactly as the dispatcher calls them, through
 * o->vm.optableD0 of the 1.669 profile (the family is complete there),
 * on a thread of their own.  Their contracts are pinned by the vendor
 * decompiles cited in src/vm/ops_eval0.c: the stack order of every
 * operand, the vendor translation table 0x004A1FA0 the error codes go
 * through, and the fields the store keeps.
 *
 * The groups of tests, in the order they run:
 *
 *   space        - "D0 40" makes a space (its push is the plain 0; the
 *                  id goes to the out pointer) and "D0 41" drops it
 *                  (0 once it is gone, 1 when it is not there)
 *   elements     - "D0 60": the slot table grows, the field mapping of
 *                  its thirteen words, its three errors; every slot of
 *                  "D0 62" / "D0 63" round-trips, the fixed ones
 *                  through the FUN_0045D770 quantizer; the position
 *                  and the normal of "D0 64" .. "D0 67", the snap of
 *                  the position; "D0 61" and the links of "D0 68" ..
 *                  "D0 6A"
 *   field        - "D0 00" / "D0 01" and the direction classes that
 *                  "D0 2D" gives the whole-degree bearings
 *   jobs         - "D0 80" answers the id in the out pointer and
 *                  pushes nothing, "D0 84" its parameter rule,
 *                  "D0 87" the result and its idle sentinel, the
 *                  field stream of "D0 88" (the sync count rule) and
 *                  the block copy of "D0 8E"
 *
 *   world map    - the "D0 C0..C8" block of 1.685: the create,
 *                  delete, clear and re-shape of the id-keyed maps,
 *                  the node slots, the mode-tabled edges and the
 *                  SPFA route walk with its error ladder (the group
 *                  runs on the 1.685 profile, which has the rows)
 *
 * A failure means an instruction computes, pushes or pops differently
 * from the original, which every script of the family would notice.
 */
#include "bgi/vm.h"
#include "bgi/core.h"
#include "bgi/host.h"
#include "bgi/sys.h"
#include "bgi/version.h"

#include "testhost.h"

#include <stdio.h>
#include <math.h>
#include <string.h>

#include "check.h"

static OpenBGI_t* o;
static Thread_t* t;

// fixed 16.16
#define FIX(f) ((uint32_t)((int32_t)((f) * 65536.0)))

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

static uint32_t Bits(float f)
{
	uint32_t u;
	memcpy(&u, &f, 4);
	return u;
}

static float BitsF(uint32_t u)
{
	float f;
	memcpy(&f, &u, 4);
	return f;
}

// run family instruction "D0 `sub`" and return what it pushed
static uint32_t Run(uint32_t sub)
{
	if(!o->vm.optableD0[sub])
	{
		CHECK(!"the profile has no handler for the sub-opcode");
		return 0xFFFFFFFF;
	}
	o->vm.optableD0[sub](o, t);
	return Thread_Pop(t);
}

// drain the evaluation stack between the calls (every handler leaves it
// balanced; this keeps a failed check from spilling into the next one)
static void Reset(void)
{
	t->sp = 0;
}

// make a space; its id lands in the dword at `outOff`
static uint32_t SpcCreate(uint32_t outOff)
{
	Thread_Push(t, Data(outOff));
	CHECK(Run(0x40) == 0); // the push is the plain success 0
	return DWord(outOff);
}

// the thirteen words of "D0 60", in the order the stack holds them
// (the last is the top, which the handler pops first)
static void ElemArgs(uint32_t spcId, uint32_t idx, float x, float y, float z,
	float nx, float ny, float radius, float prmC, float prmD,
	uint32_t attr, int32_t priority)
{
	Thread_Push(t, spcId);
	Thread_Push(t, idx);
	Thread_Push(t, FIX(x));
	Thread_Push(t, FIX(y));
	Thread_Push(t, FIX(z));
	Thread_Push(t, 0); // the word the layer does not read
	Thread_Push(t, FIX(nx));
	Thread_Push(t, FIX(ny));
	Thread_Push(t, FIX(radius));
	Thread_Push(t, FIX(prmC));
	Thread_Push(t, FIX(prmD));
	Thread_Push(t, attr);
	Thread_Push(t, (uint32_t)priority);
}

// "D0 62" of element `idx` slot `which` (pops val, which, idx, spcId)
static uint32_t SetParam(uint32_t spcId, uint32_t idx, uint32_t which, uint32_t val)
{
	Thread_Push(t, spcId);
	Thread_Push(t, idx);
	Thread_Push(t, which);
	Thread_Push(t, val);
	return Run(0x62);
}

// "D0 63" of element `idx` slot `which`; the dword lands at `outOff`
// (pops which, idx, out, spcId)
static uint32_t GetParam(uint32_t spcId, uint32_t idx, uint32_t which, uint32_t outOff)
{
	Thread_Push(t, spcId);
	Thread_Push(t, Data(outOff));
	Thread_Push(t, idx);
	Thread_Push(t, which);
	CHECK(Run(0x63) == 0);
	return DWord(outOff);
}

// "D0 65": the position's float bits land at `outOff` (pops idx, spcId, out)
static void GetPos(uint32_t spcId, uint32_t idx, uint32_t outOff)
{
	Thread_Push(t, Data(outOff));
	Thread_Push(t, spcId);
	Thread_Push(t, idx);
	CHECK(Run(0x65) == 0);
}

// the same shape for "D0 67"
static void GetNormal(uint32_t spcId, uint32_t idx, uint32_t outOff)
{
	Thread_Push(t, Data(outOff));
	Thread_Push(t, spcId);
	Thread_Push(t, idx);
	CHECK(Run(0x67) == 0);
}

static void TestSpaceCreateDelete(void)
{
	uint32_t id = SpcCreate(0x100);
	CHECK(id != 0); // the registry hands its ids out from 1

	// "D0 41" of a live space: 0 once it is gone
	Reset();
	Thread_Push(t, id);
	CHECK(Run(0x41) == 0);

	// .. and 1 when it is not there
	Thread_Push(t, id);
	CHECK(Run(0x41) == 1);

	// a missing space in the element read answers the translator's 1
	Thread_Push(t, 0x9999); // spcId
	Thread_Push(t, Data(0x104));
	Thread_Push(t, 2);       // idx
	Thread_Push(t, 4);       // which
	CHECK(Run(0x63) == 1);
}

static void TestElementContract(void)
{
	uint32_t id = SpcCreate(0x100);

	// the full mapping: x 2, y 0.5, z 3; the normal (0, 0, radius),
	// so (0, 0, 1); prmC 2, prmD 1.5, attr 0x41, priority -5
	Reset();
	ElemArgs(id, 1, 2.0f, 0.5f, 3.0f, 0.0f, 0.0f, 1.0f, 2.0f, 1.5f, 0x41, -5);
	CHECK(Run(0x60) == 0);

	// the raw slots
	CHECK(GetParam(id, 1, 4, 0x120) == (uint32_t)-5); // priority
	CHECK(GetParam(id, 1, 3, 0x120) == 0x41);         // attr

	// the fixed slots, back as the fixed encoding they were given
	CHECK(GetParam(id, 1, 0, 0x120) == FIX(1.0f)); // radius
	CHECK(GetParam(id, 1, 1, 0x120) == FIX(2.0f)); // prmC
	CHECK(GetParam(id, 1, 2, 0x120) == FIX(1.5f)); // prmD

	// the position, as float bits
	GetPos(id, 1, 0x130);
	CHECK(DWord(0x130) == Bits(2.0f) && DWord(0x134) == Bits(0.5f) &&
		DWord(0x138) == Bits(3.0f));

	// the normalised (0, 0, 1)
	GetNormal(id, 1, 0x140);
	CHECK(DWord(0x140) == 0 && DWord(0x144) == 0 && DWord(0x148) == Bits(1.0f));

	// both link slots start at -1 ("D0 69" pops slot, idx, out, spcId)
	Thread_Push(t, id);
	Thread_Push(t, Data(0x150));
	Thread_Push(t, 1); // idx
	Thread_Push(t, 0); // slot
	CHECK(Run(0x69) == 0 && DWord(0x150) == 0xFFFFFFFFu);
	Thread_Push(t, id);
	Thread_Push(t, Data(0x154));
	Thread_Push(t, 1);
	Thread_Push(t, 1);
	CHECK(Run(0x69) == 0 && DWord(0x154) == 0xFFFFFFFFu);
}

static void TestElementErrors(void)
{
	uint32_t id = SpcCreate(0x100);

	// an index past EVAL0_ELEM_MAX
	Reset();
	ElemArgs(id, 0x1000, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0x41, 0);
	CHECK(Run(0x60) == 0x12);

	// a radius under 1
	Reset();
	ElemArgs(id, 1, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.5f, 1.0f, 1.0f, 0x41, 0);
	CHECK(Run(0x60) == 0x13);

	// an attr whose low byte is 0
	Reset();
	ElemArgs(id, 1, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0x100, 0);
	CHECK(Run(0x60) == 0x14);

	// an unknown space answers the translator's 1
	Reset();
	ElemArgs(0x9999, 1, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0x41, 0);
	CHECK(Run(0x60) == 1);
}

static void TestGrow(void)
{
	uint32_t id = SpcCreate(0x100);

	// an element the initial table of 0x40 slots does not hold
	Reset();
	ElemArgs(id, 1, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0x41, 5);
	CHECK(Run(0x60) == 0);
	Reset();
	ElemArgs(id, 0x2FF, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0x41, 3);
	CHECK(Run(0x60) == 0); // the table doubles to reach 0x2FF
	CHECK(GetParam(id, 1, 4, 0x120) == 5); // what was there survives the grow
	Reset();
	ElemArgs(id, 0xFFF, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0x41, 9);
	CHECK(Run(0x60) == 0); // .. and the maximum of 0x1000 holds 0xFFF
}

static void TestParamGetSet(void)
{
	static const struct { uint32_t which; uint32_t raw; } cases[] = {
		{ 0, FIX(2.5f) },    // radius, fixed
		{ 1, FIX(3.5f) },    // prmC, fixed
		{ 2, FIX(0.25f) },   // prmD, fixed
		{ 3, 0x77 },         // attr, raw
		{ 4, 0xFFFFFFF0u },  // priority, raw
		{ 5, FIX(4.0f) },    // inflRadius, fixed
		{ 6, FIX(8.0f) },    // inflPower, fixed
	};
	size_t i;
	uint32_t id = SpcCreate(0x100);

	Reset();
	ElemArgs(id, 2, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0x41, 0);
	CHECK(Run(0x60) == 0);

	// every slot keeps what it was given
	for(i = 0; i < sizeof cases / sizeof cases[0]; i++)
	{
		Reset();
		CHECK(SetParam(id, 2, cases[i].which, cases[i].raw) == 0);
		Reset();
		CHECK(GetParam(id, 2, cases[i].which, 0x210) == cases[i].raw);
	}

	// the quantizer: a radius just above 1 reads back as exactly 1
	Reset();
	CHECK(SetParam(id, 2, 0, 65543) == 0); // 1 + 7/65536
	Reset();
	CHECK(GetParam(id, 2, 0, 0x215) == FIX(1.0f));

	// which >= 7 answers 0x13 on both sides
	Reset();
	CHECK(SetParam(id, 2, 7, 1) == 0x13);
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, Data(0x218));
	Thread_Push(t, 2);
	Thread_Push(t, 7);
	CHECK(Run(0x63) == 0x13);
}

static void TestPosGetSet(void)
{
	uint32_t id = SpcCreate(0x100);

	Reset();
	ElemArgs(id, 2, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0x41, 0);
	CHECK(Run(0x60) == 0);

	// "D0 64" pops z, y, x, idx, spcId
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 2);
	Thread_Push(t, FIX(-3.0f)); // x
	Thread_Push(t, FIX(5.0f));  // y
	Thread_Push(t, FIX(0.25f)); // z
	CHECK(Run(0x64) == 0);
	GetPos(id, 2, 0x220);
	CHECK(DWord(0x220) == Bits(-3.0f) && DWord(0x224) == Bits(5.0f) &&
		DWord(0x228) == Bits(0.25f));

	// the snap: 8 - 1/2048 is within 1/1024 of 9, and lifts to 8.0
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 2);
	Thread_Push(t, FIX(1.0f));
	Thread_Push(t, FIX(1.0f));
	Thread_Push(t, FIX(8.0f - 1.0f / 2048.0f));
	CHECK(Run(0x64) == 0);
	GetPos(id, 2, 0x230);
	CHECK(DWord(0x238) == Bits(8.0f));
}

static void TestNormal(void)
{
	float inv3 = 1.0f / sqrtf(3.0f);
	uint32_t id = SpcCreate(0x100);

	Reset();
	ElemArgs(id, 2, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0x41, 0);
	CHECK(Run(0x60) == 0);

	// the normalised (1, 1, 1) / sqrt(3); "D0 66" pops z, y, x, idx, spcId
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 2);
	Thread_Push(t, FIX(1.0f));
	Thread_Push(t, FIX(1.0f));
	Thread_Push(t, FIX(1.0f));
	CHECK(Run(0x66) == 0);
	GetNormal(id, 2, 0x240);
	CHECK(fabsf(BitsF(DWord(0x240)) - inv3) < 1e-4f &&
		fabsf(BitsF(DWord(0x244)) - inv3) < 1e-4f &&
		fabsf(BitsF(DWord(0x248)) - inv3) < 1e-4f);

	// a zero length answers 0x13 and leaves the fields
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 2);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0x66) == 0x13);
	GetNormal(id, 2, 0x250);
	CHECK(fabsf(BitsF(DWord(0x250)) - inv3) < 1e-4f);

	// an element that was never made answers 0x12
	Reset();
	Thread_Push(t, Data(0x260));
	Thread_Push(t, id);
	Thread_Push(t, 3);
	CHECK(Run(0x67) == 0x12);
}

static void TestDeleteElement(void)
{
	uint32_t id = SpcCreate(0x100);

	Reset();
	ElemArgs(id, 2, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0x41, 0);
	CHECK(Run(0x60) == 0);

	// "D0 61" pops idx, spcId
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 2);
	CHECK(Run(0x61) == 0);

	// the deleted element answers 0x12 in the reads
	Reset();
	Thread_Push(t, Data(0x270));
	Thread_Push(t, id);
	Thread_Push(t, 2);
	CHECK(Run(0x65) == 0x12);

	// .. and a second delete does too
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 2);
	CHECK(Run(0x61) == 0x12);
}

static void TestParentChildren(void)
{
	uint32_t id = SpcCreate(0x100);
	uint32_t idx;

	for(idx = 0; idx < 3; idx++)
	{
		Reset();
		ElemArgs(id, idx, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0x41, 0);
		CHECK(Run(0x60) == 0);
	}

	// "D0 68" pops parent, slot, idx, spcId: link 1 and 2 to parent 0
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 1); // idx
	Thread_Push(t, 0); // slot
	Thread_Push(t, 0); // parent
	CHECK(Run(0x68) == 0);
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 2);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0x68) == 0);

	// "D0 69" answers the link just made ("D0 68" of 1 answers 0x12 below)
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, Data(0x280));
	Thread_Push(t, 1);
	Thread_Push(t, 0);
	CHECK(Run(0x69) == 0 && DWord(0x280) == 0);

	// "D0 6A" pops slot, idx, outN, buf, spcId: the two children of 0
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, Data(0x290)); // buf
	Thread_Push(t, Data(0x2A0)); // outN
	Thread_Push(t, 0);           // idx
	Thread_Push(t, 0);           // slot
	CHECK(Run(0x6A) == 0);
	CHECK(DWord(0x2A0) == 2);
	CHECK(DWord(0x290) == 1 && DWord(0x294) == 2);

	// a slot past 1 answers 0x15
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 2);
	Thread_Push(t, 0);
	CHECK(Run(0x68) == 0x15);

	// a missing parent answers 0x12 - and detaches the old link first,
	// so element 1 leaves parent 0 without joining anything
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 0);
	Thread_Push(t, 5);
	CHECK(Run(0x68) == 0x12);

	// linking 1 again: the dead slot of the parent's list is skipped
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0x68) == 0);
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, Data(0x2B0));
	Thread_Push(t, Data(0x2C0));
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0x6A) == 0);
	CHECK(DWord(0x2C0) == 2);
	CHECK(DWord(0x2B0) == 2 && DWord(0x2B4) == 1);

	// re-linking to -1 detaches
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 0);
	Thread_Push(t, 0xFFFFFFFFu);
	CHECK(Run(0x68) == 0);
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, Data(0x2D0));
	Thread_Push(t, Data(0x2E0));
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0x6A) == 0);
	CHECK(DWord(0x2E0) == 1); // one child left
	CHECK(DWord(0x2D0) == 2); // .. and it is the second one
}

static void TestField(void)
{
	static const struct { float dx, dy; uint32_t cls; } dirs[] = {
		{  1.0f,  0.0f, 5 }, // 0 degrees
		{  1.0f,  1.0f, 2 }, // 45
		{  0.0f,  1.0f, 2 }, // 90
		{ -1.0f,  1.0f, 4 }, // 135
		{ -1.0f, -1.0f, 3 }, // 225
		{  0.0f, -1.0f, 3 }, // 270
		{  1.0f, -1.0f, 5 }, // 315
	};
	size_t i;
	uint32_t id;

	// "D0 00" pops owner, flag and the out pointer; 1 when it made one
	Reset();
	Thread_Push(t, Data(0x300)); // the out pointer
	Thread_Push(t, 0);           // the flag
	Thread_Push(t, 0);           // the owner, which the port does not read
	CHECK(Run(0x00) == 1);
	id = DWord(0x300);
	CHECK(id != 0);

	// a nonzero flag answers 0
	Reset();
	Thread_Push(t, Data(0x304));
	Thread_Push(t, 1);
	Thread_Push(t, 0);
	CHECK(Run(0x00) == 0);

	// "D0 2D" pops yB, xB, yA, xA, the id and the out pointer
	for(i = 0; i < sizeof dirs / sizeof dirs[0]; i++)
	{
		Reset();
		Thread_Push(t, Data(0x310));
		Thread_Push(t, id);
		Thread_Push(t, 0);              // xA
		Thread_Push(t, 0);              // yA
		Thread_Push(t, FIX(dirs[i].dx)); // xB
		Thread_Push(t, FIX(dirs[i].dy)); // yB
		CHECK(Run(0x2D) == 0);
		CHECK(DWord(0x310) == dirs[i].cls);
	}

	// "D0 01": 1 when it was there, 0 when it is not
	Reset();
	Thread_Push(t, id);
	CHECK(Run(0x01) == 1);
	Thread_Push(t, id);
	CHECK(Run(0x01) == 0);
}

static void TestJobs(void)
{
	uint32_t id;
	uint32_t spBefore;
	uint32_t* block;

	// "D0 80" answers the id in the out pointer and pushes nothing
	Reset();
	spBefore = t->sp;
	Thread_Push(t, Data(0x400));
	o->vm.optableD0[0x80](o, t);
	CHECK(t->sp == spBefore);
	id = DWord(0x400);
	CHECK(id != 0);

	// "D0 84" (pops param, jobId): a bad parameter answers 0x10
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 0);
	CHECK(Run(0x84) == 0x10);
	// a missing job answers 1
	Reset();
	Thread_Push(t, 0x9999);
	Thread_Push(t, 1);
	CHECK(Run(0x84) == 1);
	// a positive one is taken
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 7);
	CHECK(Run(0x84) == 0);

	// "D0 87" (pops jobId, out): the zero result, then the idle sentinel
	Reset();
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	CHECK(Run(0x87) == 0);
	CHECK(DWord(0x404) == 0);
	Reset();
	Thread_Push(t, Data(0x404));
	Thread_Push(t, id);
	CHECK(Run(0x87) == 0);
	CHECK(DWord(0x404) == 0xFFFF0000u);

	// a marker in the block the stream takes
	block = (uint32_t*)(t->data + 0x410);
	block[0x20C] = 0x13579BDFu;

	// "D0 88" (pops async, buf, count, fldId, jobId): the sync count rule
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 1);            // fldId
	Thread_Push(t, 0x40);         // count, past the 0x3F bound
	Thread_Push(t, Data(0x410));
	Thread_Push(t, 0);            // sync
	CHECK(Run(0x88) == 0x10);
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 1);
	Thread_Push(t, Data(0x410));
	Thread_Push(t, 0);
	CHECK(Run(0x88) == 0);

	// "D0 8E" (pops param, jobId, out): a block past the stream answers
	// 0x11; block 0 round-trips with its marker
	Reset();
	Thread_Push(t, Data(0x420));
	Thread_Push(t, id);
	Thread_Push(t, 1);
	CHECK(Run(0x8E) == 0x11);
	Reset();
	Thread_Push(t, Data(0x420));
	Thread_Push(t, id);
	Thread_Push(t, 0);
	CHECK(Run(0x8E) == 0);
	CHECK(DWord(0x420 + 0x20C * 4) == 0x13579BDFu);

	// "D0 81": 0 once it is gone, 1 when it is not
	Reset();
	Thread_Push(t, id);
	CHECK(Run(0x81) == 0);
	Thread_Push(t, id);
	CHECK(Run(0x81) == 1);
}

static void TestWorldMap(void)
{
	uint32_t id, bad, i;
	uint32_t pos[4];

	// "D0 C0" (pops kind, count, out): the id is taken and *out filled
	// before the shape check, so a rejected map exists and is deletable
	Reset();
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 4);
	Thread_Push(t, 2);
	CHECK(Run(0xC0) == 0);
	id = DWord(0x200);
	CHECK(id != 0);
	// a count of 0 / past 0x400 answers 2
	Reset();
	Thread_Push(t, Data(0x204));
	Thread_Push(t, 0);
	Thread_Push(t, 2);
	CHECK(Run(0xC0) == 2);
	bad = DWord(0x204);
	CHECK(bad != id); // the id was consumed before the check
	Reset();
	Thread_Push(t, Data(0x204));
	Thread_Push(t, 0x401);
	Thread_Push(t, 2);
	CHECK(Run(0xC0) == 2);
	// kind 1 and kind past 0x20 answer 5
	Reset();
	Thread_Push(t, Data(0x204));
	Thread_Push(t, 4);
	Thread_Push(t, 1);
	CHECK(Run(0xC0) == 5);
	Reset();
	Thread_Push(t, Data(0x204));
	Thread_Push(t, 4);
	Thread_Push(t, 0x21);
	CHECK(Run(0xC0) == 5);
	// "D0 C2" on a failed create: the stored count 0 fails again
	Reset();
	Thread_Push(t, bad);
	CHECK(Run(0xC2) == 2);
	// and the map is deletable by the id it handed out
	Reset();
	Thread_Push(t, bad);
	CHECK(Run(0xC1) == 0);

	// "D0 C4" (pops pos, idx, id): four words of int32 16.16
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 4);
	Thread_Push(t, Data(0x210));
	CHECK(Run(0xC4) == 2); // past the count
	Reset();
	Thread_Push(t, 0x999);
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x210));
	CHECK(Run(0xC4) == 1); // no such map
	for(i = 0; i < 4; i++)
	{
		pos[0] = FIX(i); // x = 0, 1, 2, 3 on a line
		pos[1] = pos[2] = pos[3] = 0;
		memcpy(t->data + 0x210, pos, sizeof pos);
		Reset();
		Thread_Push(t, id);
		Thread_Push(t, i);
		Thread_Push(t, Data(0x210));
		CHECK(Run(0xC4) == 0);
	}

	// "D0 C5" (pops idx, id): free the slot, then the errors of the
	// empty slot, the range and the id
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 3);
	CHECK(Run(0xC5) == 0);
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 3);
	CHECK(Run(0xC5) == 2); // the slot is empty now
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 4);
	CHECK(Run(0xC5) == 2);
	Reset();
	Thread_Push(t, 0x999);
	Thread_Push(t, 0);
	CHECK(Run(0xC5) == 1);

	// "D0 C6" (pops array, count, baseCost, to, from, id): the check
	// order is from (2), to (3), the base cost (4), then the mode keys
	// (5) and their values (4); the packed word is key | value16 << 8
	Reset();
	Thread_Push(t, 0x999);
	Thread_Push(t, 1);
	Thread_Push(t, 1);
	Thread_Push(t, FIX(1));
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x260));
	CHECK(Run(0xC6) == 1); // no such map
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 3); // the slot is empty
	Thread_Push(t, 1);
	Thread_Push(t, FIX(1));
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x260));
	CHECK(Run(0xC6) == 2);
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 4);
	Thread_Push(t, FIX(1));
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x260));
	CHECK(Run(0xC6) == 3); // to past the count
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 1);
	Thread_Push(t, 0); // a non-positive base cost
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x260));
	CHECK(Run(0xC6) == 4);
	*(uint32_t*)(t->data + 0x260) = 2 | (FIX(1) << 8); // key 2 == kind
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 1);
	Thread_Push(t, FIX(1));
	Thread_Push(t, 1);
	Thread_Push(t, Data(0x260));
	CHECK(Run(0xC6) == 5);
	*(uint32_t*)(t->data + 0x260) = 1; // key 1, value 0
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 1);
	Thread_Push(t, FIX(1));
	Thread_Push(t, 1);
	Thread_Push(t, Data(0x260));
	CHECK(Run(0xC6) == 4);

	// the graph: 0->1 (base 1, mode 1 costs 4), 0->2, 1->3, 2->3
	*(uint32_t*)(t->data + 0x260) = 1 | (FIX(4) << 8); // key 1, value 4
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 1);
	Thread_Push(t, FIX(1));
	Thread_Push(t, 1);
	Thread_Push(t, Data(0x260));
	CHECK(Run(0xC6) == 0);
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 2);
	Thread_Push(t, FIX(1));
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x260));
	CHECK(Run(0xC6) == 0);
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 3);
	Thread_Push(t, FIX(1));
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x260));
	CHECK(Run(0xC6) == 0);
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 2);
	Thread_Push(t, 3);
	Thread_Push(t, FIX(1));
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x260));
	CHECK(Run(0xC6) == 0);

	// node 3 back for the walk (it was emptied above for "D0 C5")
	pos[0] = FIX(3);
	pos[1] = pos[2] = pos[3] = 0;
	memcpy(t->data + 0x210, pos, sizeof pos);
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 3);
	Thread_Push(t, Data(0x210));
	CHECK(Run(0xC4) == 0);

	// "D0 C8" (pops mode, end, start, id, outNodes, outCount): both
	// legs cost 3 at mode 0 and the first relaxation keeps node 1
	Reset();
	Thread_Push(t, Data(0x220));
	Thread_Push(t, Data(0x230));
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 3);
	Thread_Push(t, 0);
	CHECK(Run(0xC8) == 0);
	CHECK(DWord(0x220) == 2);
	CHECK(DWord(0x230) == 1 && DWord(0x234) == 3);
	// at mode 1 the mode entry makes the 0->1 leg cost 4, so 0->2->3 (3) wins
	Reset();
	Thread_Push(t, Data(0x220));
	Thread_Push(t, Data(0x230));
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 3);
	Thread_Push(t, 1);
	CHECK(Run(0xC8) == 0);
	CHECK(DWord(0x220) == 2);
	CHECK(DWord(0x230) == 2 && DWord(0x234) == 3);
	// a start that is its own end, or reaches nothing, answers 6 - and
	// so does an end outside the map, before the walk
	Reset();
	Thread_Push(t, Data(0x220));
	Thread_Push(t, Data(0x230));
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0xC8) == 6);
	Reset();
	Thread_Push(t, Data(0x220));
	Thread_Push(t, Data(0x230));
	Thread_Push(t, id);
	Thread_Push(t, 3); // nothing leads out of node 3
	Thread_Push(t, 1);
	Thread_Push(t, 0);
	CHECK(Run(0xC8) == 6);
	Reset();
	Thread_Push(t, Data(0x220));
	Thread_Push(t, Data(0x230));
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 4);
	Thread_Push(t, 0);
	CHECK(Run(0xC8) == 6);
	// a start outside the map answers 2, a missing map 1, and null out
	// pointers skip the copy
	Reset();
	Thread_Push(t, Data(0x220));
	Thread_Push(t, Data(0x230));
	Thread_Push(t, id);
	Thread_Push(t, 4);
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	CHECK(Run(0xC8) == 2);
	Reset();
	Thread_Push(t, Data(0x220));
	Thread_Push(t, Data(0x230));
	Thread_Push(t, 0x999);
	Thread_Push(t, 0);
	Thread_Push(t, 3);
	Thread_Push(t, 0);
	CHECK(Run(0xC8) == 1);
	Reset();
	Thread_Push(t, 0);
	Thread_Push(t, 0);
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 3);
	Thread_Push(t, 0);
	CHECK(Run(0xC8) == 0);

	// "D0 C7" (pops key, node, id): the 0->1 edge goes, and the
	// mode-0 route takes 0->2->3
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 1);
	CHECK(Run(0xC7) == 0);
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 1);
	CHECK(Run(0xC7) == 3); // already gone
	Reset();
	Thread_Push(t, id);
	Thread_Push(t, 1);
	Thread_Push(t, 3);
	CHECK(Run(0xC7) == 0); // node 1's only edge (1->3) goes
	Reset();
	Thread_Push(t, 0x999);
	Thread_Push(t, 0);
	Thread_Push(t, 1);
	CHECK(Run(0xC7) == 1);
	Reset();
	Thread_Push(t, Data(0x220));
	Thread_Push(t, Data(0x230));
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 3);
	Thread_Push(t, 0);
	CHECK(Run(0xC8) == 0);
	CHECK(DWord(0x230) == 2 && DWord(0x234) == 3);

	// "D0 C2" wipes the nodes and keeps the shape
	Reset();
	Thread_Push(t, id);
	CHECK(Run(0xC2) == 0);
	Reset();
	Thread_Push(t, Data(0x220));
	Thread_Push(t, Data(0x230));
	Thread_Push(t, id);
	Thread_Push(t, 0);
	Thread_Push(t, 3);
	Thread_Push(t, 0);
	CHECK(Run(0xC8) == 2); // the start slot is empty again

	// "D0 C1": 0 once it is gone, 1 when it is not
	Reset();
	Thread_Push(t, id);
	CHECK(Run(0xC1) == 0);
	Reset();
	Thread_Push(t, id);
	CHECK(Run(0xC1) == 1);
	Reset();
	Thread_Push(t, 0x999);
	CHECK(Run(0xC2) == 1); // the clear of a missing map
}

int main(void)
{
	o = OpenBGI_New(OS_Host());
	if(!o)
		return 1;
	TestHost_SetEnv("BGI_MSGBOX_STDERR", "1"); // error boxes go to stderr instead of a dialog
	OS_Init();
	CHECK(Engine_SelectProfile(o, "1.669")); // every sub-opcode of the family is in it
	Vm_TablesInit(o);
	t = Thread_New(o, 0x100, 0x1000, 0x1000);
	CHECK(t != NULL && t->valid);

	TestSpaceCreateDelete();
	TestElementContract();
	TestElementErrors();
	TestGrow();
	TestParamGetSet();
	TestPosGetSet();
	TestNormal();
	TestDeleteElement();
	TestParentChildren();
	TestField();
	TestJobs();

	CHECK(Engine_SelectProfile(o, "1.685")); // the world-map block arrives with it
	Vm_TablesInit(o);
	TestWorldMap();
	Eval0_FreeAll(o);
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
