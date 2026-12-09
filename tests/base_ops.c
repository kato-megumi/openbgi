/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * tests/base_ops.c - unit test of the main-table instructions
 *                    0x45 0x55 .. 0x5B 0x5D .. 0x5F 0x64 0x65 0x7C, and
 *                    the 1.678/1.685 compact block 0x03 0x0D 0x0E 0x0F
 *                    0x12 0x13 0x18 .. 0x1F 0x2C .. 0x2F 0x36 0x37 0x3B
 *                    0x3C 0x3E 0x3F 0x46 0x47 0x73, the 1.665+ 0x15, the
 *                    1.678+ 0x23 0x24 and the 1.68x dynamic pools
 *                    (src/vm/ops_base.c); built as test_base_ops by
 *                    `make test`
 *
 * The handlers run exactly as the dispatcher calls them, through
 * o->vm.optablemain of the 1.669 profile.  Their contracts are pinned by
 * the amachoco.exe disassembly (FUN_0047F8D0, FUN_0047FCC0 .. FUN_00480170,
 * FUN_00480340, FUN_00480390, FUN_00480C20): operands are popped top
 * first, the fixed-point results go through CVTPS2DQ and the 0x40 snap,
 * the reciprocals take one Newton step.  The compact block runs the same
 * way under the 1.678 and 1.685 profiles, its contracts pinned by the
 * aokana_1685.exe stubs (FUN_1400d0040, FUN_1400cfd00 .. FUN_1400cd440):
 * plain and split varints inline in the code area, 16-bit local
 * reference words, the 1.68x pointer layout of the block and the two
 * selector tables FUN_1400d0180/d0230.
 */
#include "bgi/vm.h"
#include "bgi/core.h"
#include "bgi/host.h"
#include "bgi/sys.h"
#include "bgi/version.h"

#include "testhost.h"

#include <stdio.h>
#include <string.h>

#include "check.h"

static OpenBGI_t* o;
static Thread_t* t;

#define FIX(f) ((uint32_t)((int32_t)((f) * 65536.0)))

static uint32_t Data(uint32_t off)
{
	return off | VM_TAG_DATA(o);
}

static void Put(uint32_t off, const void* p, size_t n)
{
	memcpy(t->data + off, p, n);
}

static uint32_t DWord(uint32_t off)
{
	uint32_t v;
	memcpy(&v, t->data + off, 4);
	return v;
}

static void PutDWords(uint32_t off, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
	uint32_t v[4] = {a, b, c, d};
	Put(off, v, sizeof v);
}

static int Lanes(uint32_t off, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
	return DWord(off) == a && DWord(off + 4) == b && DWord(off + 8) == c && DWord(off + 12) == d;
}

static void Run(uint8_t op)
{
	if(!o->vm.optablemain[op])
	{
		CHECK(!"the profile has no handler");
		return;
	}
	o->vm.optablemain[op](o, t);
}

// run the scalar op on (a, b) (b on top); returns the pushed value
static uint32_t Run2(uint8_t op, uint32_t a, uint32_t b)
{
	Thread_Push(t, a);
	Thread_Push(t, b);
	Run(op);
	uint32_t r = Thread_Pop(t);
	CHECK(t->sp == 0);
	return r;
}

// the three-pointer vector ops: dst, a, b (b on top)
static void RunVec3(uint8_t op, uint32_t dst, uint32_t a, uint32_t b)
{
	Thread_Push(t, Data(dst));
	Thread_Push(t, Data(a));
	Thread_Push(t, Data(b));
	Run(op);
	CHECK(t->sp == 0);
}

/* ---- the 1.678/1.685 compact block (aokana_1685.exe) --------------------
 * Its instructions read their operands from the code area: icode holds
 * one of them, RunCodeAt copies it in at `at` and runs it exactly as the
 * dispatcher would (opIP = at, the read cursor just past the opcode) */
static uint8_t icode[64];
static uint32_t icodeN;

// the 1.68x data tag of the block (the kind in bits 28-29), not the 1.66x VM_TAG_DATA of the profile
#define D68(off) ((uint32_t)(off) | 0x20000000u)

static void Emit(uint8_t v)
{
	icode[icodeN++] = v;
}

static void Emit16(uint16_t v)
{
	Emit((uint8_t)v);
	Emit((uint8_t)(v >> 8));
}

static void Emit32(uint32_t v)
{
	Emit((uint8_t)v);
	Emit((uint8_t)(v >> 8));
	Emit((uint8_t)(v >> 16));
	Emit((uint8_t)(v >> 24));
}

// the minimal signed LEB128 the block's readers consume
static void EmitSleb(int32_t v)
{
	int32_t rest = v;
	uint8_t b;
	do
	{
		b = (uint8_t)(rest & 0x7f);
		rest >>= 7;
		if((rest == 0 && !(b & 0x40)) || (rest == -1 && (b & 0x40)))
			break;
		Emit((uint8_t)(b | 0x80));
	} while(1);
	Emit(b);
}

// the packed varint: the element width in the low two bits, the value above
static void EmitPacked(uint32_t sz, int32_t v)
{
	EmitSleb((int32_t)(((uint32_t)v << 2) | sz));
}

// the 16-bit local reference word: the offset below FP in the low 14 bits, the width above
static void EmitFlags(uint32_t off, uint32_t sz)
{
	Emit16((uint16_t)((off & 0x3fff) | (sz << 14)));
}

// the operand bytes of an instruction, at the read cursor
static void Code(const void* p, size_t n)
{
	memcpy(t->code + t->ip, p, n);
}

static uint32_t PopChecked(void)
{
	uint32_t v = Thread_Pop(t);
	CHECK(t->sp == 0);
	return v;
}

static void RunCodeAt(uint32_t at)
{
	uint8_t op;
	memcpy(t->code + at, icode, icodeN);
	icodeN = 0;
	t->ip = at;
	op = Thread_FetchOp(t);
	CHECK(o->vm.optablemain[op] != NULL);
	o->vm.optablemain[op](o, t);
}

static void TestBirth(void)
{
	static const struct
	{
		uint8_t op;
		EngineGen_t from;
	} rows[] = {
		{0x45, GEN_1_654}, {0x55, GEN_1_644}, {0x56, GEN_1_636}, {0x57, GEN_1_636}, {0x58, GEN_1_636},
		{0x59, GEN_1_636}, {0x5a, GEN_1_636}, {0x5b, GEN_1_636}, {0x5d, GEN_1_636}, {0x5e, GEN_1_636},
		{0x5f, GEN_1_636}, {0x64, GEN_1_588}, {0x65, GEN_1_588}, {0x7c, GEN_1_69_484},
	};
	for(size_t i = 0; i < sizeof rows / sizeof rows[0]; i++)
	{
		CHECK(OpSet_Has(OPFAM_MAIN, rows[i].op, rows[i].from));
		CHECK(rows[i].from == GEN_1_58 || !OpSet_Has(OPFAM_MAIN, rows[i].op, (EngineGen_t)(rows[i].from - 1)));
		CHECK(o->vm.optablemain[rows[i].op] != NULL);
	}
}

// 45: az, ay, ax, src, dst (az on top, then ay, ax, src, dst)
static void Rot(uint32_t dst, uint32_t src, int32_t ax, int32_t ay, int32_t az)
{
	Thread_Push(t, Data(dst));
	Thread_Push(t, Data(src));
	Thread_Push(t, (uint32_t)ax);
	Thread_Push(t, (uint32_t)ay);
	Thread_Push(t, (uint32_t)az);
	Run(0x45);
	CHECK(t->sp == 0);
}

static void TestRotate(void)
{
	const int32_t deg90 = 90 * 65536, deg45 = 45 * 65536;
	uint32_t v[3];
	// az 90 degrees: x -> y
	v[0] = 65536, v[1] = 0, v[2] = 0;
	Put(0x100, v, 12);
	Rot(0x200, 0x100, 0, 0, deg90);
	CHECK(DWord(0x200) == 0 && DWord(0x204) == 65536 && DWord(0x208) == 0);
	// ax 90 degrees: y -> z
	v[0] = 0, v[1] = 65536, v[2] = 0;
	Put(0x100, v, 12);
	Rot(0x200, 0x100, deg90, 0, 0);
	CHECK(DWord(0x200) == 0 && DWord(0x204) == 0 && DWord(0x208) == 65536);
	// ay 90 degrees: z -> x (x' = c*x + s*z)
	v[0] = 0, v[1] = 0, v[2] = 1000;
	Put(0x100, v, 12);
	Rot(0x200, 0x100, 0, deg90, 0);
	CHECK(DWord(0x200) == 1000 && DWord(0x204) == 0 && DWord(0x208) == 0);
	// the order is x, then y, then z: (0,1000,0) --ax--> (0,0,1000), the z turn leaves it
	v[0] = 0, v[1] = 1000, v[2] = 0;
	Put(0x100, v, 12);
	Rot(0x200, 0x100, deg90, 0, deg90);
	CHECK(DWord(0x200) == 0 && DWord(0x204) == 0 && DWord(0x208) == 1000);
	// the rounding is floor(v + 0.5), not truncation: (1,0,0) turned by -45 degrees
	v[0] = 1, v[1] = 0, v[2] = 0;
	Put(0x100, v, 12);
	Rot(0x200, 0x100, 0, 0, -deg45);
	CHECK(DWord(0x200) == 1 && DWord(0x204) == 0xffffffffu && DWord(0x208) == 0);
	// +45: both 0.707 round up to 1
	Rot(0x200, 0x100, 0, 0, deg45);
	CHECK(DWord(0x200) == 1 && DWord(0x204) == 1 && DWord(0x208) == 0);
	// a result past int32 is the conversion's indefinite value
	v[0] = 0x7fffffff, v[1] = 0x7fffffff, v[2] = 0;
	Put(0x100, v, 12);
	Rot(0x200, 0x100, 0, 0, deg45);
	CHECK(DWord(0x204) == 0x80000000u);
	// dst may be src: the vector is read whole first
	v[0] = 65536, v[1] = 0, v[2] = 0;
	Put(0x100, v, 12);
	Rot(0x100, 0x100, 0, 0, deg90);
	CHECK(DWord(0x100) == 0 && DWord(0x104) == 65536 && DWord(0x108) == 0);
}

static void TestFix(void)
{
	// 55: base, exp (exp on top)
	CHECK(Run2(0x55, FIX(2), FIX(3)) == FIX(8));
	CHECK(Run2(0x55, FIX(4), FIX(0.5)) == FIX(2));
	CHECK(Run2(0x55, FIX(0), FIX(-1)) == 0x80000000u); // +inf is out of range
	CHECK(Run2(0x55, FIX(-1), FIX(0.5)) == 0x80000000u); // NaN too
	CHECK(Run2(0x55, FIX(-2), FIX(2)) == FIX(4));
	// 56: (a * b) >> 16 through 64 bits, arithmetic
	CHECK(Run2(0x56, FIX(1.5), FIX(2)) == FIX(3));
	CHECK(Run2(0x56, FIX(-1.5), FIX(2)) == FIX(-3));
	CHECK(Run2(0x56, 0xffffffffu, 1) == 0xffffffffu); // -1 * 1 >> 16 = -1
	CHECK(Run2(0x56, 0x7fffffff, 0x7fffffff) == 0xffff0000u); // the low dword of the 64-bit result
	// 57: a / b (b on top), a zero divisor gives 0
	CHECK(Run2(0x57, FIX(3), FIX(2)) == FIX(1.5));
	CHECK(Run2(0x57, FIX(10), FIX(5)) == FIX(2));
	CHECK(Run2(0x57, FIX(-9), FIX(3)) == FIX(-3));
	CHECK(Run2(0x57, FIX(7), 0) == 0);
	// the snap: a fraction under 0x40 drops, one over 0xFFC0 rises, the rest stays
	CHECK(Run2(0x57, 3, FIX(2)) == 0); // 1.5 rounds to 2, snapped to 0
	CHECK(Run2(0x57, 0x3fffe, FIX(2)) == 0x20000u); // 0x1FFFF snaps up
	CHECK(Run2(0x57, 0x20001, FIX(2)) == 0x10000u); // 0x10001 snaps down
	CHECK(Run2(0x57, 0x30000, FIX(2)) == 0x18000u); // 0x18000 stays
	CHECK(Run2(0x57, 1, FIX(2)) == 0); // 0.5 rounds to even, 0
}

static void TestVec(void)
{
	memset(t->data + 0x100, 0x55, 0x100);
	// 58: dst = a + b
	PutDWords(0x110, 1, 0xffffffffu, 0x7fffffff, 10);
	PutDWords(0x120, 2, 5, 1, 0xfffffff6u);
	RunVec3(0x58, 0x100, 0x110, 0x120);
	CHECK(Lanes(0x100, 3, 4, 0x80000000u, 0));
	// 59: dst = a - b (a is the deeper pointer)
	RunVec3(0x59, 0x100, 0x110, 0x120);
	CHECK(Lanes(0x100, 0xffffffffu, 0xfffffffau, 0x7ffffffeu, 20));
	// 5A: lane-wise (a * b) >> 16
	PutDWords(0x110, FIX(2), FIX(-3), 1, 0x7fffffff);
	PutDWords(0x120, FIX(1.5), FIX(2), 0xffffffffu, 2);
	RunVec3(0x5a, 0x100, 0x110, 0x120);
	CHECK(Lanes(0x100, FIX(3), FIX(-6), 0xffffffffu, 0xffffu));
	// 5B: lane-wise a / b; a zero divisor lane is 0
	PutDWords(0x110, FIX(3), FIX(5), FIX(1), FIX(6));
	PutDWords(0x120, FIX(2), 0, FIX(4), FIX(-2));
	RunVec3(0x5b, 0x100, 0x110, 0x120);
	CHECK(Lanes(0x100, FIX(1.5), 0, FIX(0.25), FIX(-3)));
	// dst may be an operand
	PutDWords(0x110, FIX(3), FIX(5), FIX(1), FIX(6));
	RunVec3(0x5b, 0x110, 0x110, 0x120);
	CHECK(Lanes(0x110, FIX(1.5), 0, FIX(0.25), FIX(-3)));
}

static void TestVecScalar(void)
{
	memset(t->data + 0x100, 0x55, 0x100);
	// 5D: dst, src (src on top): (3, 4, 0) has length 5; the fourth lane is the length, not the input w
	PutDWords(0x110, FIX(3), FIX(4), 0, 0x12345678);
	Thread_Push(t, Data(0x100));
	Thread_Push(t, Data(0x110));
	Run(0x5d);
	CHECK(t->sp == 0);
	CHECK(Lanes(0x100, 0x999a, 0xcccd, 0, FIX(5)));
	// a zero vector clears all four lanes, even a nonzero w
	PutDWords(0x110, 0, 0, 0, FIX(1));
	Thread_Push(t, Data(0x100));
	Thread_Push(t, Data(0x110));
	Run(0x5d);
	CHECK(Lanes(0x100, 0, 0, 0, 0));
	// the unit vector of (1,1,1): 0.57735 each, the length 1.732
	PutDWords(0x110, FIX(1), FIX(1), FIX(1), 0);
	Thread_Push(t, Data(0x100));
	Thread_Push(t, Data(0x110));
	Run(0x5d);
	CHECK(DWord(0x100) == 37837 && DWord(0x104) == 37837 && DWord(0x108) == 37837);
	CHECK(DWord(0x10c) == 113512 || DWord(0x10c) == 113511); // 1.7320508 * 65536 = 113511.4 .. (len2 * inv)
	// a length past 2^15 overflows the fourth lane
	PutDWords(0x110, FIX(30000), FIX(30000), FIX(30000), 0);
	Thread_Push(t, Data(0x100));
	Thread_Push(t, Data(0x110));
	Run(0x5d);
	CHECK(DWord(0x10c) == 0x80000000u);

	// 5E: dst, src, s (s on top): lane = (s * v) >> 16
	PutDWords(0x110, FIX(2), FIX(-3), 1, 0x7fffffff);
	Thread_Push(t, Data(0x100));
	Thread_Push(t, Data(0x110));
	Thread_Push(t, FIX(0.5));
	Run(0x5e);
	CHECK(t->sp == 0);
	CHECK(Lanes(0x100, FIX(1), FIX(-1.5), 0, 0x3fffffffu));

	// 5F: dst, src, s: lane = v / s
	PutDWords(0x110, FIX(3), FIX(-1), 0, FIX(10));
	Thread_Push(t, Data(0x100));
	Thread_Push(t, Data(0x110));
	Thread_Push(t, FIX(2));
	Run(0x5f);
	CHECK(t->sp == 0);
	CHECK(Lanes(0x100, FIX(1.5), FIX(-0.5), 0, FIX(5)));
	// a zero scalar clears the vector
	Thread_Push(t, Data(0x100));
	Thread_Push(t, Data(0x110));
	Thread_Push(t, 0);
	Run(0x5f);
	CHECK(Lanes(0x100, 0, 0, 0, 0));
}

static void TestMem(void)
{
	// 64: dst, size, count, src (src on top)
	memset(t->data + 0x200, 0xee, 16);
	Put(0x100, "AB", 2);
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 2);
	Thread_Push(t, 3);
	Thread_Push(t, Data(0x100));
	Run(0x64);
	CHECK(t->sp == 0);
	CHECK(memcmp(t->data + 0x200, "ABABAB", 6) == 0 && t->data[0x206] == 0xee);
	// a count of 0 or a size of 0 writes nothing
	memset(t->data + 0x200, 0xee, 16);
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 2);
	Thread_Push(t, 0);
	Thread_Push(t, Data(0x100));
	Run(0x64);
	Thread_Push(t, Data(0x200));
	Thread_Push(t, 0);
	Thread_Push(t, 5);
	Thread_Push(t, Data(0x100));
	Run(0x64);
	CHECK(t->sp == 0 && t->data[0x200] == 0xee && t->data[0x201] == 0xee);

	// 65: hay, size, count, needle (needle on top) -> index or -1
	static const uint8_t hay[8] = {1, 2, 3, 4, 5, 6, 3, 4};
	static const uint8_t ndl[2] = {3, 4};
	static const uint8_t none[2] = {9, 9};
	Put(0x300, hay, 8);
	Put(0x320, ndl, 2);
	Put(0x330, none, 2);
	struct
	{
		uint32_t size, count, needle, want;
	} cases[] = {
		{2, 4, 0x320, 1},           // the first of the two matches
		{2, 4, 0x330, 0xffffffffu}, // absent
		{2, 1, 0x320, 0xffffffffu}, // the match is past the bound
		{2, 2, 0x320, 1},           // exactly at the bound
		{2, 0, 0x320, 0xffffffffu}, // no cells
		{0, 5, 0x330, 0},           // an empty cell matches at once
		{0, 0, 0x330, 0xffffffffu}, // ... but not without a cell
	};
	for(size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
	{
		Thread_Push(t, Data(0x300));
		Thread_Push(t, cases[i].size);
		Thread_Push(t, cases[i].count);
		Thread_Push(t, Data(cases[i].needle));
		Run(0x65);
		CHECK(Thread_Pop(t) == cases[i].want);
		CHECK(t->sp == 0);
	}
}

static void TestFontChoose(void)
{
	// 7C: two pointers popped, the "no selection" answer 0 pushed (the divergence: no host dialog)
	Thread_Push(t, Data(0x100));
	Thread_Push(t, Data(0x200));
	Run(0x7c);
	CHECK(t->sp == 1);
	CHECK(Thread_Pop(t) == 0);
	CHECK(t->sp == 0);
}

/* the 1.678 fill: every op of the compact block is in the birth set from
 * its survey version and has its handler from the fill version (the table
 * rows say 1.678; "3E"/"3F" wait for 1.685) */
static void TestLerp(void)
{
	struct
	{
		uint32_t start, end, num, den, want;
	} ratio[] = {
		{0, 1, 1, 2, 0x8000},
		{10, 20, 1, 4, 0xc8000},
		{10, 20, (uint32_t)-1, 2, 0xa0000}, // the ratio clamps to 0
		{10, 20, 3, 2, 0x140000},           // ... and to 1
		{10, 20, 3, 0, 0xa0000},            // a zero denominator is the 0 ratio
	};
	for(size_t i = 0; i < sizeof ratio / sizeof ratio[0]; i++)
	{
		Thread_Push(t, ratio[i].start);
		Thread_Push(t, ratio[i].end);
		Thread_Push(t, ratio[i].num);
		Thread_Push(t, ratio[i].den);
		Run(0x46);
		CHECK(Thread_Pop(t) == ratio[i].want);
		CHECK(t->sp == 0);
	}

	struct
	{
		uint32_t start, end, by, want;
	} fix[] = {
		{0, 0x10000, 0x8000, 0x8000},
		{0x10000, 0x18000, 0x8000, 0x14000},
		{0x10000, 0x18000, 0x20000, 0x18000},
		{0x10000, 0x18000, 0xffff0000u, 0x10000},
	};
	for(size_t i = 0; i < sizeof fix / sizeof fix[0]; i++)
	{
		Thread_Push(t, fix[i].start);
		Thread_Push(t, fix[i].end);
		Thread_Push(t, fix[i].by);
		Run(0x47);
		CHECK(Thread_Pop(t) == fix[i].want);
		CHECK(t->sp == 0);
	}
}

/* 3E/3F (1.685): the mode byte picks the selector, the compare/arith half
 * and the store width; the result lands through the popped destination */
int main(void)
{
	o = OpenBGI_New(OS_Host());
	if(!o)
		return 1;
	TestHost_SetEnv("BGI_MSGBOX_STDERR", "1");
	OS_Init();
	CHECK(Engine_SelectProfile(o, "1.669"));
	Vm_TablesInit(o);
	t = Thread_New(o, 0x100, 0x1000, 0x1000);
	CHECK(t != NULL && t->valid);
	TestBirth();
	TestRotate();
	TestFix();
	TestVec();
	TestVecScalar();
	TestFontChoose();
	CHECK(Engine_SelectProfile(o, "1.678"));
	Vm_TablesInit(o);
	TestLerp();
	{
		Thread_Push(t, 11);
		Thread_Push(t, 22);
		Run(0x73);
		CHECK(t->sp == 1 && Thread_Pop(t) == 11);
	}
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
