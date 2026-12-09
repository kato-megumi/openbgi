/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * sys1ops.c - the "81 xx" instructions 01 06 07 08 09 1D 27 2C 2D 32 34 36 37 39
 * 3D 3E 48 61 8C-8F B0 B7 B8 B9 D0-D5 E0 EA EC ED F2, driven directly through
 * o->vm.optable81 under the 1.685 profile (the 1.678 wave needs one that
 * carries GEN_1_678).  The stack effects are the contracts of
 * docs/amachoco/specs/Sys1_Ops.md as the vendor's stubs (FUN_00495da0 and the
 * like; the 1.678 wave: aokana_1685.exe 0x1400ec870 and the like) pin them.
 */
#include "bgi/vm.h"
#include "bgi/core.h"
#include "bgi/host.h"
#include "bgi/sys.h"
#include "bgi/file.h"
#include "bgi/fs.h"
#include "bgi/strutil.h"
#include "host/os.h"
#include "bgi/version.h"

#include "testhost.h"

#include <stdio.h>
#include <string.h>

#include "check.h"

static OpenBGI_t* o;
static Thread_t* t;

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

static void Str(uint32_t off, const char* s)
{
	strcpy((char*)t->data + off, s);
}

static void Push(uint32_t v)
{
	Thread_Push(t, v);
}

#define NONE 0x5a5a5a5au
// run an instruction of the 81 family; the value it pushed, or NONE when it
// pushed nothing.  Every check below starts from an empty stack and pushes
// exactly the operands the stub pops, so a well-formed instruction leaves
// one answer on the stack or none at all.
static uint32_t Call(uint32_t sub)
{
	if(!o->vm.optable81[sub])
		return 0xdeadbeefu;
	o->vm.optable81[sub](o, t);
	if(t->sp == 1)
		return Thread_Pop(t);
	if(t->sp == 0)
		return NONE;
	CHECK(!"the operands and the answer do not balance");
	t->sp = 0;
	return NONE;
}

static void SpanCheck(void)
{
	static const struct
	{
		uint8_t sub;
		int gen;
	} spans[] = {
		{0x06, GEN_1_678}, {0x07, GEN_1_614}, {0x08, GEN_1_573}, {0x09, GEN_1_573}, {0x1D, GEN_1_535}, {0x27, GEN_1_651},
		{0x2C, GEN_1_573}, {0x2D, GEN_1_573}, {0x32, GEN_1_573}, {0x36, GEN_1_610}, {0x37, GEN_1_610},
		{0x39, GEN_1_588}, {0x3D, GEN_1_573}, {0x3E, GEN_1_573}, {0x48, GEN_1_647}, {0x61, GEN_1_547},
		{0xB0, GEN_1_573}, {0xB7, GEN_1_573}, {0xB8, GEN_1_636}, {0xB9, GEN_1_640}, {0xD0, GEN_1_622},
		{0xD1, GEN_1_622}, {0xD2, GEN_1_622}, {0xD3, GEN_1_622}, {0xD4, GEN_1_622}, {0xD5, GEN_1_622},
		{0xE0, GEN_1_573}, {0xEA, GEN_1_573}, {0xEC, GEN_1_547}, {0xED, GEN_1_547}, {0xF2, GEN_1_521},
	};
	size_t i;
	printf("spans\n");
	for(i = 0; i < sizeof spans / sizeof spans[0]; i++)
	{
		CHECK(OpSet_Has(OPFAM_81, spans[i].sub, (EngineGen_t)spans[i].gen));
		CHECK(!OpSet_Has(OPFAM_81, spans[i].sub, (EngineGen_t)(spans[i].gen - 1)));
		CHECK(o->vm.optable81[spans[i].sub] != NULL);
	}
	// 01 34 8C-8F: re-filled at 1.678 - the slots carried other instructions
	// before (the survey has them from 1.659 / 1.662 / 1.665), so only the
	// fill-version presence is asserted, not the birth
	{
		static const uint8_t refilled[] = {0x01, 0x34, 0x8C, 0x8D, 0x8E, 0x8F};
		printf("spans refilled\n");
		for(i = 0; i < sizeof refilled / sizeof refilled[0]; i++)
		{
			CHECK(OpSet_Has(OPFAM_81, refilled[i], GEN_1_678));
			CHECK(OpSet_Has(OPFAM_81, refilled[i], GEN_1_685));
			CHECK(o->vm.optable81[refilled[i]] != NULL);
		}
	}
}

static void TestSmall(void)
{
	int i;
	char* buf = (char*)t->data + 0x100;
	printf("07 08 09 1D 27 61\n");
	// 07: out, slot -> 1 and two -1; a slot past 4 pushes 0 and leaves out alone
	for(i = 0; i < 5; i++)
	{
		SetDWord(0x40, 7), SetDWord(0x44, 7);
		Push(Data(0x40)), Push((uint32_t)i);
		CHECK(Call(0x07) == 1 && DWord(0x40) == 0xffffffffu && DWord(0x44) == 0xffffffffu);
	}
	SetDWord(0x40, 7), SetDWord(0x44, 7);
	Push(Data(0x40)), Push(5);
	CHECK(Call(0x07) == 0 && DWord(0x40) == 7 && DWord(0x44) == 7);
	Push(0), Push(0);
	CHECK(Call(0x07) == 0);

	// 08 / 09: a terminated name into the buffer, nothing pushed, NULL taken quietly
	memset(buf, 0xaa, 0x120);
	Push(Data(0x100));
	CHECK(Call(0x08) == NONE && memchr(buf, 0, 0x101) != NULL && (uint8_t)buf[0x101] == 0xaa);
	memset(buf, 0xaa, 0x120);
	Push(Data(0x100));
	CHECK(Call(0x09) == NONE && memchr(buf, 0, 0x10) != NULL && (uint8_t)buf[0x10] == 0xaa);
	Push(0);
	CHECK(Call(0x08) == NONE);
	Push(0);
	CHECK(Call(0x09) == NONE);

	// 1D: kind, ptr -> failure 0, buffer untouched
	SetDWord(0x40, 0x1234);
	Push(Data(0x40)), Push(3);
	CHECK(Call(0x1D) == 0 && DWord(0x40) == 0x1234);

	// 27: SJIS 0, UTF-8 1, plain ASCII 0x80000000, NULL 0
	Str(0x100, "abc");
	Push(Data(0x100));
	CHECK(Call(0x27) == TEXT_RAW);
	Str(0x100, "a\xc3\xa9");
	Push(Data(0x100));
	CHECK(Call(0x27) == TEXT_UTF8);
	Str(0x100, "\x82\xa0");
	Push(Data(0x100));
	CHECK(Call(0x27) == TEXT_SJIS);
	Push(0);
	CHECK(Call(0x27) == 0);

	// 20 / 21: Shift-JIS -> UTF-8 even while 81 00 (textUtf8 = 1) is active,
	// including byte runs that happen to form valid UTF-8 sequences (e.g. e4 95 89 d8 = 苺華)
	Push(1);
	CHECK(Call(0x00) == 1 && o->enc.textUtf8 == 1);
	Str(0x100, "\xe4\x95\x89\xd8");
	Push(Data(0x140)), Push(Data(0x100)), Push(1);
	CHECK(Call(0x20) == 6 && strcmp((char*)t->data + 0x140, "\xe8\x8b\xba\xe8\x8f\xaf") == 0);
	memset(t->data + 0x140, 0, 16);
	Push(Data(0x140)), Push(Data(0x100));
	CHECK(Call(0x21) == NONE && strcmp((char*)t->data + 0x140, "\xe8\x8b\xba\xe8\x8f\xaf") == 0);
	Push(0);
	CHECK(Call(0x00) == 1 && o->enc.textUtf8 == 0);

	// 61: the "81 63" setting
	o->display.fullscreenFit = 0;
	CHECK(Call(0x61) == 0);
	o->display.fullscreenFit = 1;
	CHECK(Call(0x61) == 1);
}

static void TestMemFind(void)
{
	static const uint8_t u8[4] = {0x00, 0x05, 0x80, 0xff};
	static const uint8_t u16[6] = {0x01, 0x00, 0x00, 0x80, 0xff, 0xff};
	static const uint8_t st[6] = {1, 9, 2, 9, 3, 9};
	static const uint8_t flags[4] = {1, 0, 1, 1};
	uint32_t i;
	printf("B8 B9\n");
#define FIND(start, count, stride, thr, sm, op) \
	(Push(start), Push(count), Push(stride), Push(thr), Push(sm), Push(op), Call(0xB8))
	memcpy(t->data + 0x200, u8, 4);
	memcpy(t->data + 0x210, u16, 6);
	memcpy(t->data + 0x220, st, 6);
	memcpy(t->data + 0x230, flags, 4);
	// equality / inequality / mask tests
	CHECK(FIND(Data(0x200), 4, 1, 5, 0, 0) == 1);
	CHECK(FIND(Data(0x200), 4, 1, 0, 0, 1) == 1);
	CHECK(FIND(Data(0x200), 4, 1, 0x0f, 0, 2) == 0);
	CHECK(FIND(Data(0x200), 4, 1, 0x80, 0, 3) == 2);
	// unsigned order: element against threshold
	CHECK(FIND(Data(0x200), 4, 1, 1, 0, 4) == 0);
	CHECK(FIND(Data(0x200), 4, 1, 0, 0, 5) == 0);
	CHECK(FIND(Data(0x200), 4, 1, 5, 0, 6) == 2);
	CHECK(FIND(Data(0x200), 4, 1, 0xff, 0, 7) == 3);
	// signed order from sizeMode 4: 0x80 is -128
	CHECK(FIND(Data(0x200), 4, 1, 0, 4, 4) == 2);
	CHECK(FIND(Data(0x200), 4, 1, 0, 4, 6) == 1);
	CHECK(FIND(Data(0x200), 4, 1, 0xffffffffu, 4, 7) == 0); // 0 >= -1
	CHECK(FIND(Data(0x200), 4, 1, 0xffffffffu, 4, 5) == 2); // -128 <= -1
	// 16-bit elements, signed and unsigned
	CHECK(FIND(Data(0x210), 3, 2, 0, 5, 4) == 1);
	CHECK(FIND(Data(0x210), 3, 2, 0x7fff, 1, 6) == 1);
	// bit 16: a zero element never matches
	CHECK(FIND(Data(0x200), 4, 1, 0, 0, 0x10000) == 0xffffffffu);
	CHECK(FIND(Data(0x200), 4, 1, 0, 0, 0) == 0);
	// op past 7: no match
	CHECK(FIND(Data(0x200), 4, 1, 0, 0, 8) == 0xffffffffu);
	// the stride steps over the gaps
	CHECK(FIND(Data(0x220), 3, 2, 3, 0, 0) == 2);
	// elements wider than the stride or than 4 bytes, no count, no start
	CHECK(FIND(Data(0x200), 4, 1, 0, 1, 0) == 0xffffffffu);
	CHECK(FIND(Data(0x200), 4, 8, 0, 3, 0) == 0xffffffffu);
	CHECK(FIND(Data(0x200), 0, 1, 0, 0, 0) == 0xffffffffu);
	CHECK(FIND(0, 4, 1, 0, 0, 0) == 0xffffffffu);

	// B9: out, start, count, stride, threshold, sizeMode, opFlags -> n
#define FINDALL(out, start, count, stride, thr, sm, op) \
	(Push(out), Push(start), Push(count), Push(stride), Push(thr), Push(sm), Push(op), Call(0xB9))
	for(i = 0; i < 4; i++)
		SetDWord(0x240 + i * 4, 0x77777777);
	CHECK(FINDALL(Data(0x240), Data(0x230), 4, 1, 1, 0, 3) == 3);
	CHECK(DWord(0x240) == 0 && DWord(0x244) == 2 && DWord(0x248) == 3 && DWord(0x24c) == 0x77777777);
	CHECK(FINDALL(Data(0x240), Data(0x230), 4, 1, 0, 0, 0x10000) == 0); // zero never matches
	CHECK(FINDALL(Data(0x240), Data(0x230), 4, 1, 1, 0, 0) == 3);
	CHECK(FINDALL(0, Data(0x230), 4, 1, 1, 0, 3) == 0);
	CHECK(FINDALL(Data(0x240), 0, 4, 1, 1, 0, 3) == 0);
	CHECK(FINDALL(Data(0x240), Data(0x230), 4, 1, 1, 3, 3) == 0);
	CHECK(FINDALL(Data(0x240), Data(0x230), 0, 1, 1, 0, 3) == 0);
}

static void TestString(void)
{
	static const uint16_t A[] = {'A', 'B', 'C', 'B', 'D', 'A', 'B', 0};
	static const uint16_t B[] = {'B', 'D', 'C', 'A', 'B', 'A', 0};
	static const uint16_t E[] = {0};
	uint16_t* out = (uint16_t*)(t->data + 0x400);
	printf("B0 B7\n");
	memcpy(t->data + 0x300, A, sizeof A);
	memcpy(t->data + 0x320, B, sizeof B);
	memcpy(t->data + 0x340, E, sizeof E);
	// B0: a, b -> longest common subsequence
	Push(Data(0x300)), Push(Data(0x320));
	CHECK(Call(0xB0) == 4);
	Push(Data(0x320)), Push(Data(0x300));
	CHECK(Call(0xB0) == 4);
	Push(Data(0x300)), Push(Data(0x300));
	CHECK(Call(0xB0) == 7);
	Push(Data(0x340)), Push(Data(0x320));
	CHECK(Call(0xB0) == 0);
	Push(Data(0x300)), Push(Data(0x340));
	CHECK(Call(0xB0) == 0);
	Push(0), Push(Data(0x320));
	CHECK(Call(0xB0) == 0xffffffffu);
	Push(Data(0x300)), Push(0);
	CHECK(Call(0xB0) == 0xffffffffu);

	// B7: out, str -> units, a NUL unit after them
	memset(out, 0x55, 16);
	Str(0x100, "abc");
	Push(Data(0x400)), Push(Data(0x100));
	CHECK(Call(0xB7) == 3 && out[0] == 'a' && out[1] == 'b' && out[2] == 'c' && out[3] == 0 && out[4] == 0x5555);
	Str(0x100, "a\xc3\xa9");
	Push(Data(0x400)), Push(Data(0x100));
	CHECK(Call(0xB7) == 2 && out[0] == 'a' && out[1] == 0xe9 && out[2] == 0);
	Str(0x100, "\x82\xa0z");
	Push(Data(0x400)), Push(Data(0x100));
	CHECK(Call(0xB7) == 2 && out[2] == 0);
	Push(Data(0x400)), Push(0);
	CHECK(Call(0xB7) == 0xffffffffu);
}

static void TestWave1678(void)
{
	int i;
	printf("01 06 34 8C-8F\n");
	// 01: the primary language (the low 10 bits) of the stored UI language
	o->ops.uiLanguage = 0;
	CHECK(Call(0x01) == 0);
	o->ops.uiLanguage = 0x0411; // Japanese
	CHECK(Call(0x01) == 1);
	o->ops.uiLanguage = 0x0412; // another primary language
	CHECK(Call(0x01) == 0);
	o->ops.uiLanguage = 0x0c11; // sub-language bits past the mask
	CHECK(Call(0x01) == 1);

	// 06: bounded random; 0 for a max of 0 or 1, the sign of a negative max kept
	Push(0);
	CHECK(Call(0x06) == 0);
	Push(1);
	CHECK(Call(0x06) == 0);
	Push(0xffffffffu); // -1
	CHECK(Call(0x06) == 0);
	for(i = 0; i < 8; i++)
	{
		uint32_t v;
		Push(1000);
		v = Call(0x06);
		CHECK(v < 1000);
		Push(0xffffff9cu); // -100: 0 or 0xffffff9d .. 0xffffffff
		v = Call(0x06);
		CHECK(v == 0 || v > 0xffffff9cu);
	}

	// 34: dir, name -> 9 for a NULL dir (the dir word sits under the name;
	// vendor 0x1400ebad0 pops name first, tests dir second), 1 otherwise
	Push(0), Push(Data(0x100));
	CHECK(Call(0x34) == 9);
	Push(Data(0x100)), Push(0);
	CHECK(Call(0x34) == 1);
	Push(Data(0x100)), Push(Data(0x100));
	CHECK(Call(0x34) == 1);

	// 8C-8F: the vendor's layers are stubs; the operands go, 1 comes
	Push(Data(0x100)), Push(7);
	CHECK(Call(0x8C) == 1);
	Push(Data(0x100)), Push(Data(0x100));
	CHECK(Call(0x8D) == 1);
	Push(Data(0x100)), Push(7);
	CHECK(Call(0x8E) == 1);
	Push(Data(0x100)), Push(Data(0x100));
	CHECK(Call(0x8F) == 1);
}

static void TestMd5(void)
{
	static const struct
	{
		const char* in;
		const char* hex;
	} v[] = {
		{"", "d41d8cd98f00b204e9800998ecf8427e"},
		{"abc", "900150983cd24fb0d6963f7d28e17f72"},
		{"message digest", "f96b697d7cb7938d525a2f31aaf161d0"},
		{"12345678901234567890123456789012345678901234567890123456789012345678901234567890",
			"57edf4a22be3c955ac49da2e2107b67a"},
	};
	size_t i;
	printf("EA\n");
	for(i = 0; i < sizeof v / sizeof v[0]; i++)
	{
		char hex[33];
		int k;
		memset(t->data + 0x600, 0, 16);
		memcpy(t->data + 0x500, v[i].in, strlen(v[i].in));
		Push(Data(0x600)), Push(Data(0x500)), Push((uint32_t)strlen(v[i].in));
		CHECK(Call(0xEA) == NONE);
		for(k = 0; k < 16; k++)
			sprintf(hex + k * 2, "%02x", t->data[0x600 + k]);
		CHECK(strcmp(hex, v[i].hex) == 0);
	}
	Push(0), Push(Data(0x500)), Push(3);
	CHECK(Call(0xEA) == NONE); // no destination: nothing happens
}

static void TestPools(void)
{
	uint32_t id, idx, i;
	printf("D0-D5\n");
	// D0: out, capacity -> 0 and the id; a capacity below 2 is 0x80000001
	SetDWord(0x40, 0);
	Push(Data(0x40)), Push(1);
	CHECK(Call(0xD0) == 0x80000001u && DWord(0x40) == 0);
	Push(Data(0x40)), Push(0);
	CHECK(Call(0xD0) == 0x80000001u);
	Push(Data(0x40)), Push(2);
	CHECK(Call(0xD0) == 0 && DWord(0x40) != 0);
	id = DWord(0x40);

	// D2: outIndex, id, index, data, size -> status.  With outIndex the first free slot
	Str(0x100, "hello");
	Str(0x120, "world!!");
	Push(Data(0x44)), Push(id), Push(99), Push(Data(0x100)), Push(5);
	CHECK(Call(0xD2) == 0 && DWord(0x44) == 0);
	Push(Data(0x44)), Push(id), Push(99), Push(Data(0x120)), Push(7);
	CHECK(Call(0xD2) == 0 && DWord(0x44) == 1);
	Push(Data(0x44)), Push(id), Push(99), Push(Data(0x100)), Push(5); // full: the pool grows
	CHECK(Call(0xD2) == 0 && DWord(0x44) == 2);
	// an explicit index replaces, and grows the pool for an index far out
	Push(0), Push(id), Push(1), Push(Data(0x100)), Push(5);
	CHECK(Call(0xD2) == 0);
	Push(0), Push(id), Push(40), Push(Data(0x120)), Push(7);
	CHECK(Call(0xD2) == 0);
	// size 0 and an unknown pool
	Push(Data(0x44)), Push(id), Push(0), Push(Data(0x100)), Push(0);
	CHECK(Call(0xD2) == 0x80000003u);
	Push(Data(0x44)), Push(id + 1000), Push(0), Push(Data(0x100)), Push(5);
	CHECK(Call(0xD2) == 0x80000002u);

	// D4: outBuf, outSize, id, index -> status
	memset(t->data + 0x700, 0, 16);
	SetDWord(0x48, 0);
	Push(Data(0x700)), Push(Data(0x48)), Push(id), Push(40);
	CHECK(Call(0xD4) == 0 && DWord(0x48) == 7 && memcmp(t->data + 0x700, "world!!", 7) == 0);
	Push(Data(0x700)), Push(Data(0x48)), Push(id), Push(1);
	CHECK(Call(0xD4) == 0 && DWord(0x48) == 5 && memcmp(t->data + 0x700, "hello", 5) == 0);
	Push(Data(0x700)), Push(Data(0x48)), Push(id), Push(3); // empty
	CHECK(Call(0xD4) == 0x80000004u);
	Push(Data(0x700)), Push(Data(0x48)), Push(id), Push(100000); // out of range
	CHECK(Call(0xD4) == 0x80000004u);
	Push(Data(0x700)), Push(Data(0x48)), Push(id + 1000), Push(0);
	CHECK(Call(0xD4) == 0x80000002u);

	// D5: outArr, outCount, id -> the occupied slots as {index, size}
	for(i = 0; i < 16; i++)
		SetDWord(0x800 + i * 4, 0x77777777);
	Push(Data(0x800)), Push(Data(0x4c)), Push(id);
	CHECK(Call(0xD5) == 0 && DWord(0x4c) == 4);
	CHECK(DWord(0x800) == 0 && DWord(0x804) == 5 && DWord(0x808) == 1 && DWord(0x80c) == 5);
	CHECK(DWord(0x810) == 2 && DWord(0x814) == 5 && DWord(0x818) == 40 && DWord(0x81c) == 7);
	CHECK(DWord(0x820) == 0x77777777);
	Push(0), Push(Data(0x4c)), Push(id + 1000);
	CHECK(Call(0xD5) == 0x80000002u);

	// D3: id, index -> status
	idx = 1;
	Push(id), Push(idx);
	CHECK(Call(0xD3) == 0);
	Push(id), Push(idx);
	CHECK(Call(0xD3) == 0x80000004u);
	Push(id), Push(100000);
	CHECK(Call(0xD3) == 0x80000004u);
	Push(id + 1000), Push(0);
	CHECK(Call(0xD3) == 0x80000002u);
	// the freed slot is the first one the next store takes
	Push(Data(0x44)), Push(id), Push(0), Push(Data(0x100)), Push(5);
	CHECK(Call(0xD2) == 0 && DWord(0x44) == 1);

	// D1: id -> status; the pool is gone
	Push(id);
	CHECK(Call(0xD1) == 0);
	Push(id);
	CHECK(Call(0xD1) == 0x80000002u);
	Push(Data(0x700)), Push(Data(0x48)), Push(id), Push(0);
	CHECK(Call(0xD4) == 0x80000002u);
}

static void TestMutex(void)
{
	uint32_t id;
	printf("EC ED\n");
	Push(0);
	CHECK(Call(0xEC) == 0);
	Str(0x100, "Sys1OpsTestLock");
	Push(Data(0x100));
	id = Call(0xEC);
	if(id)
	{
		Push(Data(0x100)); // the name is taken: no second holder
		CHECK(Call(0xEC) == 0);
		Push(id);
		CHECK(Call(0xED) == 1);
		Push(id);
		CHECK(Call(0xED) == 0);
		Push(Data(0x100)); // free again
		id = Call(0xEC);
		CHECK(id != 0 && id != NONE);
		Push(id);
		CHECK(Call(0xED) == 1);
	}
	else
		printf("  (the host has no instance lock: only the failure answers checked)\n");
	Push(12345);
	CHECK(Call(0xED) == 0);
}

static void TestFailurePaths(void)
{
	int i;
	printf("37 3D E0 F2\n");
	SetDWord(0x40, 0x4321);
	Push(Data(0x40)), Push(Data(0x100));
	CHECK(Call(0x37) == 0 && DWord(0x40) == 0x4321 && t->sp == 0);
	Push(Data(0x40)), Push(Data(0x100));
	CHECK(Call(0x3D) == 0 && DWord(0x40) == 0x4321 && t->sp == 0);
	for(i = 0; i < 7; i++)
		Push(i == 6 || i == 4 ? 5 : Data(0x40)); // hideUi and showFlag are values, the rest pointers
	CHECK(Call(0xE0) == 0 && t->sp == 0);
	for(i = 0; i < 13; i++)
		Push(i == 7 || i == 3 ? 1 : Data(0x40)); // the 6th and 10th operands from the top are values
	CHECK(Call(0xF2) == 0xffffffffu && t->sp == 0);
}

static void TestDrives(void)
{
	uint32_t n = 0, expect = 0;
	int i;
	printf("36\n");
	for(i = 0; i < 26; i++)
		SetDWord(0x900 + i * 4, 0x77777777);
	Push(Data(0x900));
	n = Call(0x36);
	for(i = 0; i < 26; i++)
	{
		uint32_t want;
		switch(Drive_TypeOf(o, (char)('a' + i)))
		{
			case 2: want = 2; break;
			case 3: want = 1; break;
			case 4: want = 3; break;
			case 5: want = 4; break;
			case 6: want = 5; break;
			default: want = 0; break;
		}
		if(want)
			expect++;
		CHECK(DWord(0x900 + i * 4) == want);
	}
	CHECK(n == expect);
	Push(0);
	CHECK(Call(0x36) == expect); // no buffer: the count only
}

static void FileTime(uint32_t* lo, uint32_t* hi, uint64_t unixSecs)
{
	uint64_t ft = (unixSecs + 11644473600ull) * 10000000ull;
	*lo = (uint32_t)ft;
	*hi = (uint32_t)(ft >> 32);
}

static void StampFile(const char* name, uint64_t unixSecs)
{
	uint32_t lo, hi;
	FsFile_t* f = Fs_FileCreate(o, name);
	CHECK(f != NULL);
	FileTime(&lo, &hi, unixSecs);
	CHECK(Fs_FileSetTime(f, lo, hi));
	Fs_FileClose(f);
}

static void ExpectTime(uint32_t off, int y, int mo, int dow, int d, int h, int mi, int s)
{
	const uint16_t* st = (const uint16_t*)(t->data + off);
	CHECK(st[0] == y && st[1] == mo && st[2] == dow && st[3] == d && st[4] == h && st[5] == mi && st[6] == s &&
		st[7] == 0);
}

static void TestTimes(void)
{
	uint16_t* w = (uint16_t*)(t->data + 0xa80);
	uint32_t lo, hi;
	FsFile_t* f;
	printf("2C 2D\n");
	Str(0x100, "sys1t.bin");
	// the epoch itself: 1970-01-01 is a Thursday, FILETIME 0x019DB1DED53E8000
	StampFile("sys1t.bin", 0);
	memset(t->data + 0xa00, 0xee, 0x60);
	Push(Data(0xa00)), Push(Data(0xa20)), Push(Data(0xa40)), Push(Data(0x100)); // creation, access, write, name
	CHECK(Call(0x2C) == 1);
	ExpectTime(0xa00, 1970, 1, 4, 1, 0, 0, 0);
	ExpectTime(0xa20, 1970, 1, 4, 1, 0, 0, 0);
	ExpectTime(0xa40, 1970, 1, 4, 1, 0, 0, 0);
	StampFile("sys1t.bin", 1704067200); // 2024-01-01 00:00:00, a Monday
	Push(Data(0xa00)), Push(Data(0xa20)), Push(Data(0xa40)), Push(Data(0x100));
	CHECK(Call(0x2C) == 1);
	ExpectTime(0xa40, 2024, 1, 1, 1, 0, 0, 0);
	StampFile("sys1t.bin", 951827696); // 2000-02-29 12:34:56, a Tuesday (leap day)
	Push(Data(0xa00)), Push(Data(0xa20)), Push(Data(0xa40)), Push(Data(0x100));
	CHECK(Call(0x2C) == 1);
	ExpectTime(0xa40, 2000, 2, 2, 29, 12, 34, 56);
	StampFile("sys1t.bin", 4102444799ull); // 2099-12-31 23:59:59, a Thursday
	Push(Data(0xa00)), Push(Data(0xa20)), Push(Data(0xa40)), Push(Data(0x100));
	CHECK(Call(0x2C) == 1);
	ExpectTime(0xa40, 2099, 12, 4, 31, 23, 59, 59);
	// a file that is not there: 0, the buffers untouched
	Str(0x180, "sys1_missing.bin");
	memset(t->data + 0xa00, 0xee, 0x60);
	Push(Data(0xa00)), Push(Data(0xa20)), Push(Data(0xa40)), Push(Data(0x180));
	CHECK(Call(0x2C) == 0 && t->data[0xa40] == 0xee);

	// 2D: name, creation, access, write -> the last-write time is set (created when missing)
	w[0] = 2024, w[1] = 7, w[2] = 0, w[3] = 4, w[4] = 5, w[5] = 6, w[6] = 7, w[7] = 0; // 2024-07-04 05:06:07
	Push(Data(0x100)), Push(Data(0xa80)), Push(Data(0xa80)), Push(Data(0xa80));
	CHECK(Call(0x2D) == 1);
	f = Fs_FileOpenRead(o, "sys1t.bin");
	CHECK(f && Fs_FileGetTime(f, &lo, &hi));
	Fs_FileClose(f);
	{
		uint32_t elo, ehi;
		FileTime(&elo, &ehi, 1720069567); // 2024-07-04 05:06:07 UTC
		CHECK(lo == elo && hi == ehi);
	}
	Str(0x1c0, "sys1_made.bin");
	Push(Data(0x1c0)), Push(Data(0xa80)), Push(Data(0xa80)), Push(Data(0xa80));
	CHECK(Call(0x2D) == 1);
	f = Fs_FileOpenRead(o, "sys1_made.bin");
	CHECK(f != NULL);
	Fs_FileClose(f);
	// fields SystemTimeToFileTime refuses
	w[1] = 13;
	Push(Data(0x100)), Push(Data(0xa80)), Push(Data(0xa80)), Push(Data(0xa80));
	CHECK(Call(0x2D) == 0);
	w[1] = 2, w[3] = 30; // February 30th
	Push(Data(0x100)), Push(Data(0xa80)), Push(Data(0xa80)), Push(Data(0xa80));
	CHECK(Call(0x2D) == 0);
	w[1] = 7, w[3] = 4, w[4] = 24;
	Push(Data(0x100)), Push(Data(0xa80)), Push(Data(0xa80)), Push(Data(0xa80));
	CHECK(Call(0x2D) == 0);
}

static void TestFiles(const char* game)
{
	char name[0x300];
	printf("32 3E 39\n");
	// 3E: outBool, path -> 1 when the path opens, the out value untouched here
	SetDWord(0x40, 0x5555);
	Str(0x100, "sys1t.bin");
	Push(Data(0x40)), Push(Data(0x100));
	CHECK(Call(0x3E) == 1 && DWord(0x40) == 0x5555);
	Str(0x100, "sys1_missing.bin");
	Push(Data(0x40)), Push(Data(0x100));
	CHECK(Call(0x3E) == 0);
	Push(Data(0x40)), Push(0);
	CHECK(Call(0x3E) == 0);

	// 32: dst, sizeOut, path, size -> status.  Not "x:..." is 8; a drive path that does not open is 1
	SetDWord(0x44, 0x5555);
	Str(0x100, "sys1t.bin");
	Push(Data(0x600)), Push(Data(0x44)), Push(Data(0x100)), Push(0);
	CHECK(Call(0x32) == 8 && DWord(0x44) == 0x5555);
	Str(0x100, "1:\\x");
	Push(Data(0x600)), Push(Data(0x44)), Push(Data(0x100)), Push(0);
	CHECK(Call(0x32) == 8);
	Push(Data(0x600)), Push(Data(0x44)), Push(0), Push(0);
	CHECK(Call(0x32) == 8);
	Str(0x100, "q:\\sys1_nonexistent_dir\\none.bin");
	Push(Data(0x600)), Push(Data(0x44)), Push(Data(0x100)), Push(0);
	CHECK(Call(0x32) == 1);
	// a real file, where the game folder carries a drive letter (the host's native paths do)
	if(game[0] && game[1] == ':')
	{
		FsFile_t* f;
		static const char body[] = "0123456789";
		snprintf(name, sizeof name, "%ssys1_body.bin", game);
		f = Fs_FileCreate(o, name);
		CHECK(f && Fs_FileWrite(f, body, 10) == 10);
		Fs_FileClose(f);
		Str(0x100, name);
		memset(t->data + 0x600, 0, 16);
		Push(Data(0x600)), Push(Data(0x44)), Push(Data(0x100)), Push(0);
		CHECK(Call(0x32) == 0 && DWord(0x44) == 10 && memcmp(t->data + 0x600, body, 10) == 0);
		memset(t->data + 0x600, 0, 16);
		Push(Data(0x600)), Push(Data(0x44)), Push(Data(0x100)), Push(4);
		CHECK(Call(0x32) == 0 && DWord(0x44) == 4 && memcmp(t->data + 0x600, "0123", 4) == 0 &&
			t->data[0x604] == 0);
	}
	else
		printf("  (native paths have no drive letter here: the read itself not exercised)\n");

	// 39: out, countOut, path -> 1 always; the entry names, NUL separated
	{
		uint8_t arc[16 + 2 * 0x80];
		FsFile_t* f;
		char path[0x400];
		memset(arc, 0, sizeof arc);
		memcpy(arc, "PackFile", 8);
		memcpy(arc, "BURIKO ARC20", 12);
		arc[12] = 2;
		strcpy((char*)arc + 16, "A.txt");
		strcpy((char*)arc + 16 + 0x80, "bb");
		PathJoin(path, o->files.baseDir, "sys1t.arc");
		f = Fs_FileCreate(o, path);
		CHECK(f && Fs_FileWrite(f, arc, sizeof arc) == sizeof arc);
		Fs_FileClose(f);
		Str(0x100, "sys1t.arc");
		SetDWord(0x48, 0x5555);
		Push(0), Push(Data(0x48)), Push(Data(0x100)); // size query
		CHECK(Call(0x39) == 1 && DWord(0x48) == 9);
		memset(t->data + 0x700, 0x77, 32);
		Push(Data(0x700)), Push(Data(0x48)), Push(Data(0x100));
		CHECK(Call(0x39) == 1 && DWord(0x48) == 2 && memcmp(t->data + 0x700, "a.txt\0bb\0", 9) == 0 &&
			t->data[0x709] == 0x77);
		Str(0x100, "sys1_no_such.arc"); // still 1, nothing written
		SetDWord(0x48, 0x5555);
		Push(Data(0x700)), Push(Data(0x48)), Push(Data(0x100));
		CHECK(Call(0x39) == 1 && DWord(0x48) == 0x5555);
		Push(0), Push(0), Push(0);
		CHECK(Call(0x39) == 1);
	}
}

static void TestSpawn(void)
{
	Thread_t* root = Thread_New(o, 0, 0, 0);
	Thread_t* l = Thread_SpawnChild(o, root, 0x100, 0x1000, 0x1000);
	Thread_t* saved = t;
	printf("48\n");
	// 44 pushes the id, 48 starts the same thread without it: stackEntries, codeSize, dataSize, ip
	t = l;
	l->sp = 0;
	Push(0x40), Push(0x100), Push(0x100), Push(0);
	CHECK(Call(0x44) != NONE && l->loanCount == 1 && l->next != NULL);
	Push(0x40), Push(0x100), Push(0x100), Push(0);
	CHECK(Call(0x48) == NONE && l->sp == 0); // nothing pushed
	CHECK(l->loanCount == 2);
	t = saved;
	Thread_KillChild(o, root, l);
	Thread_Delete(o, root);
}

int main(void)
{
	char game[0x300];
	static const char* GAME = "bin/test_sys1ops_game";
	o = OpenBGI_New(OS_Host());
	TestHost_SetEnv("BGI_MSGBOX_STDERR", "1");
	OS_Init();
	CHECK(Engine_SelectProfile(o, "1.685")); // the 1.678 wave: "1.669" carries no GEN_1_678
	Vm_TablesInit(o);
	TestHost_Mkdir(GAME);
	Host_NativeAbsolute(o, GAME, game, sizeof game);
	CHECK(OS_SetGameDir(game));
	Drives_Scan(o);
	o->files.arcMgr = FileSet_New(); // what the engine's start-up makes; "81 39" reads the archive index through it
	t = Thread_New(o, 0x100, 0x1000, 0x1000);
	CHECK(t && t->valid);
	SpanCheck();
	TestSmall();
	TestMemFind();
	TestString();
	TestWave1678();
	TestMd5();
	TestPools();
	TestMutex();
	TestFailurePaths();
	TestDrives();
	TestTimes();
	TestFiles(game);
	Thread_Delete(o, t);
	t = Thread_New(o, 0x100, 0x1000, 0x1000);
	TestSpawn();
	Thread_Delete(o, t);
	FileSet_Delete(o, o->files.arcMgr);
	o->files.arcMgr = NULL;
	OS_Shutdown();
	if(gFails)
	{
		printf("%d failure(s)\n", gFails);
		return 1;
	}
	printf("ok\n");
	return 0;
}
