/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * ops_sys7f.c - the "7F xx" instruction family of the later engines
 *
 * "7F" is a dispatcher from 1.665 on (jeweha; its sub-table holds slot 00
 * only, and koiniha 1.668.4 still has that one slot).  The twelve block
 * and string slots are born in (1.668.4, 1.678] and stay through 1.687;
 * their handlers and workers were decoded from jewena 1.684 and Triple
 * 1.687, which agree, and 1.678, 1.685.3 and 1.686.2 carry the same
 * slot pattern (docs/dev/conflicts.md has the record).  Slot 87 is
 * empty in every build surveyed.
 *
 * The conventions are those of ops_sys81.c: the trailing comment of a
 * handler gives its stack effect, the inputs in the order the script
 * pushed them (the last one on top), then the outputs; every handler
 * returns scheduler code 0.  The interface (o->vm.optable7F,
 * Vm_Optable7FInit, the registries o->vm.sys7fBlocks / sys7fStrings) is
 * declared in vm.h.
 *
 * The blocks and strings live in two registries of 256 slots.  A handle
 * a script holds is 0x0FFF0000 | slot for a block and 0x0FFF1000 | slot
 * for a string; the registries are part of OpenBGI_t (zeroed with it)
 * and dropped by Sys7f_FreeAll at every reset and shutdown.
 *
 * Divergences from the original, all in corners a sound script cannot
 * reach:
 *  * the original formats into fixed 64 KB buffers and copies a spec of
 *    more than 255 characters off the stack; here the text grows as it
 *    needs and an overlong spec is cut, as "6F" does it.
 *  * the size caps are checked without the original's 32-bit wrap-around
 *    (which allocates a short buffer and then copies past its end).
 *  * a %c whose argument list runs dry leaves its 0x1A placeholder; the
 *    original reads past the end of its list.  A NULL format of "7F 8A"
 *    formats as the empty string; the original crashes on it.
 *  * the width and precision of %s count bytes here, characters there.
 *  * "7F 00" with a NULL array is a script error; the original crashes.
 *    The sort is a quicksort written here, so the order of elements
 *    with equal keys can differ from the original's CRT qsort.
 *  * BGI_Alloc aborts where the original's operator new throws.
 */
#include "bgi/vm.h"
#include "bgi/error.h"
#include "bgi/sys.h"
#include "bgi/msg.h"
#include "bgi/strutil.h"
#include "bgi/sjis.h"
#include "bgi/core.h"

// the result codes of the workers, before the handlers translate them
#define SYS7F_FULL  0x80000005u // no free slot in the registry
#define SYS7F_CAP   0x80000008u // a size above 0x40000000
#define SYS7F_BAD   0x80000009u // not a handle of the expected kind
#define SYS7F_RANGE 0x80000011u // an offset outside the data (1.684: 0x80000010)

// ---- the registries ----------------------------------------------------------

/* one free-slot probe: the cursor steps by 31 (31 and 256 being coprime
 * it visits every slot) and stays at the slot found, as in the original.
 * -1 when every slot is in use. */
static int Sys7fProbe(Sys7fReg_t* reg)
{
	int n = 256;
	do
	{
		reg->cursor = (reg->cursor + 31) & 0xff;
		if(!reg->slots[reg->cursor].used)
			return (int)reg->cursor;
	}
	while(--n);
	return -1;
}

/* the entry a handle names, of `kind` (0 a block, 1 a string); NULL when
 * the handle is none of the registry's */
static Sys7fEntry_t* Sys7fLookup(Sys7fReg_t* reg, uint32_t handle, int kind)
{
	if(handle < 0x10000000 && (handle & 0x0fff0000) == 0x0fff0000
		&& (int)((handle >> 12) & 0xf) == kind)
	{
		Sys7fEntry_t* e = &reg->slots[handle & 0xff];
		if(e->used)
			return e;
	}
	return NULL;
}

/* a fresh block of `size` bytes in the entry (size 0 keeps the pointer
 * NULL, as in the original); the caller frees the old block */
static void Sys7fEntryReplace(Sys7fEntry_t* e, uint32_t size)
{
	e->data = size ? BGI_Alloc(size) : NULL;
	e->size = size;
	e->used = 1;
}

// ---- the blocks ----------------------------------------------------------------

/* a handle for a new block of `size` bytes into *out ("7F 80"); size 0
 * gives a live block with no data */
static uint32_t Sys7fBlockAlloc(Sys7fReg_t* reg, uint32_t* out, uint32_t size)
{
	int slot;
	if(size > 0x40000000)
		return SYS7F_CAP;
	slot = Sys7fProbe(reg);
	if(slot < 0)
		return SYS7F_FULL;
	Sys7fEntryReplace(&reg->slots[slot], size);
	*out = 0x0fff0000 | (uint32_t)slot;
	return 0;
}

/* the block or string `handle` names dropped ("7F 81" / "7F 89"); its
 * slot goes free for the next probe */
static uint32_t Sys7fFree(Sys7fReg_t* reg, uint32_t handle, int kind)
{
	Sys7fEntry_t* e = Sys7fLookup(reg, handle, kind);
	if(!e)
		return SYS7F_BAD;
	BGI_Free(e->data);
	e->data = NULL;
	e->size = 0;
	e->used = 0;
	return 0;
}

/* the block resized to `size` ("7F 82"); the bytes both sizes share are
 * kept, the rest of a grown block is uninitialised */
static uint32_t Sys7fBlockResize(Sys7fReg_t* reg, uint32_t handle, uint32_t size)
{
	Sys7fEntry_t* e;
	uint8_t* old;
	uint32_t oldSize;
	if(size > 0x40000000)
		return SYS7F_CAP;
	e = Sys7fLookup(reg, handle, 0);
	if(!e)
		return SYS7F_BAD;
	old = e->data;
	oldSize = e->size;
	Sys7fEntryReplace(e, size);
	if(size != 0 && oldSize != 0)
		memcpy(e->data, old, BGI_MIN(size, oldSize));
	BGI_Free(old);
	return 0;
}

/* `len` bytes of `src` into the block at `offset` ("7F 84"); an offset
 * at or past the end is a range error even for len 0 */
static uint32_t Sys7fBlockWrite(Sys7fReg_t* reg, uint32_t handle, uint32_t offset, const uint8_t* src, uint32_t len)
{
	Sys7fEntry_t* e = Sys7fLookup(reg, handle, 0);
	if(!e)
		return SYS7F_BAD;
	if(offset >= e->size)
		return SYS7F_RANGE;
	if(e->size - offset < len)
		return SYS7F_CAP;
	if(len)
		memcpy(e->data + offset, src, len);
	return 0;
}

/* `len` bytes of the block at `offset` into `dst` ("7F 85") */
static uint32_t Sys7fBlockRead(Sys7fReg_t* reg, uint8_t* dst, uint32_t handle, uint32_t offset, uint32_t len)
{
	Sys7fEntry_t* e = Sys7fLookup(reg, handle, 0);
	if(!e)
		return SYS7F_BAD;
	if(offset >= e->size)
		return SYS7F_RANGE;
	if(e->size - offset < len)
		return SYS7F_CAP;
	if(len)
		memcpy(dst, e->data + offset, len);
	return 0;
}

/* `len` bytes of `src` into the block at `pos` ("7F 86"); a negative pos
 * appends (at the end of the data), the data between grows */
static uint32_t Sys7fBlockInsert(Sys7fReg_t* reg, uint32_t handle, int32_t pos, const uint8_t* src, uint32_t len)
{
	Sys7fEntry_t* e = Sys7fLookup(reg, handle, 0);
	uint32_t oldSize, at;
	uint8_t* old;
	if(!e)
		return SYS7F_BAD;
	oldSize = e->size;
	at = pos >= 0 ? (uint32_t)pos : oldSize;
	if(at > oldSize)
		return SYS7F_RANGE;
	if((uint64_t)oldSize + len > 0x40000000ull)
		return SYS7F_CAP;
	old = e->data;
	Sys7fEntryReplace(e, oldSize + len);
	if(at != 0 && oldSize != 0)
		memcpy(e->data, old, at);
	if(len != 0)
		memcpy(e->data + at, src, len);
	if(oldSize - at != 0)
		memcpy(e->data + at + len, old + at, oldSize - at);
	BGI_Free(old);
	return 0;
}

/* the block's size into *out ("7F 83") */
static uint32_t Sys7fBlockSize(Sys7fReg_t* reg, uint32_t handle, uint32_t* out)
{
	Sys7fEntry_t* e = Sys7fLookup(reg, handle, 0);
	if(!e)
		return SYS7F_BAD;
	*out = e->size;
	return 0;
}

// ---- the strings ----------------------------------------------------------------

/* the formatted text is built aside, in UTF-8 first: the format and the
 * %s arguments are read in the encoding their bytes name (TextSniff, as
 * the original converts them with the code page their bytes ask for),
 * and the whole text is converted to the engine's text encoding at the
 * end.  A %c argument is collected aside and its low byte substituted
 * for the 0x1A placeholder after that conversion. */
typedef struct Sys7fFmt
{
	char* p;         // the text, NUL-terminated
	size_t len, cap;
	uint32_t* chars; // the %c arguments, in order
	size_t charCount, charCap;
} Sys7fFmt_t;

static void Sys7fFmtInit(Sys7fFmt_t* f)
{
	f->p = BGI_Alloc(1);
	f->p[0] = 0;
	f->len = 0;
	f->cap = 1;
	f->chars = NULL;
	f->charCount = 0;
	f->charCap = 0;
}

static void Sys7fFmtFree(Sys7fFmt_t* f)
{
	BGI_Free(f->p);
	BGI_Free(f->chars);
}

/* room for n more bytes and the terminator */
static void Sys7fFmtReserve(Sys7fFmt_t* f, size_t n)
{
	if(f->len + n + 1 > f->cap)
	{
		size_t cap = f->cap;
		char* p;
		while(cap < f->len + n + 1)
			cap *= 2;
		p = BGI_Alloc(cap);
		memcpy(p, f->p, f->len + 1);
		BGI_Free(f->p);
		f->p = p;
		f->cap = cap;
	}
}

static void Sys7fFmtText(Sys7fFmt_t* f, const char* s, size_t n)
{
	Sys7fFmtReserve(f, n);
	memcpy(f->p + f->len, s, n);
	f->len += n;
	f->p[f->len] = 0;
}

// one %c argument, for the 0x1A pass at the end
static void Sys7fFmtChar(Sys7fFmt_t* f, uint32_t v)
{
	if(f->charCount == f->charCap)
	{
		size_t cap = f->charCap ? f->charCap * 2 : 16;
		uint32_t* c = BGI_Alloc(cap * sizeof *c);
		if(f->charCount)
			memcpy(c, f->chars, f->charCount * sizeof *c);
		BGI_Free(f->chars);
		f->chars = c;
		f->charCap = cap;
	}
	f->chars[f->charCount++] = v;
}

/* the text of one conversion appended: `spec` with its argument, the
 * count snprintf asks for */
static void Sys7fFmtVsn(Sys7fFmt_t* f, const char* spec, ...)
{
	va_list ap;
	int k;
	va_start(ap, spec);
	k = vsnprintf(NULL, 0, spec, ap);
	va_end(ap);
	if(k > 0)
	{
		Sys7fFmtReserve(f, (size_t)k);
		va_start(ap, spec);
		vsnprintf(f->p + f->len, (size_t)k + 1, spec, ap);
		va_end(ap);
		f->len += (size_t)k;
		f->p[f->len] = 0;
	}
}

/* the characters the original collects between '%' and the type
 * character: the flags ' ', '-', '.' and the digits */
static int Sys7fIsSpecByte(char c)
{
	return c == ' ' || c == '-' || c == '.' || (c >= '0' && c <= '9');
}

/* the format of "7F 8A" / "7F 8B": the text of `fmt` in UTF-8 into f,
 * one argument popped per conversion, in order of appearance (%d %x %X
 * and %c an integer, %s a pointer, %f a 16.16 fixed-point value, %%
 * a literal percent sign); the conversions the original knows besides
 * these are reported, not thrown here: 0 when the whole format was
 * read, -1 an incomplete conversion, else the bad type byte, so the
 * caller can release f before the script error */
static int Sys7fFormat(OpenBGI_t* o, Thread_t* t, Sys7fFmt_t* f, const char* fmt)
{
	char* conv = NULL;
	const char* p = fmt;
	int err = 0;

	// the format is read in the encoding its bytes name
	if(TextSniff(fmt) == TEXT_SJIS)
	{
		size_t n = strlen(fmt) * 3 + 1;
		conv = BGI_Alloc(n);
		Sjis_ToUtf8(fmt, conv, n, 0);
		p = conv;
	}

	while(*p && !err)
	{
		const char* start;
		const char* q;
		char spec[64];
		char type;
		size_t n;
		if(*p != '%')
		{
			Sys7fFmtText(f, p, 1);
			p++;
			continue;
		}
		start = p;
		q = p + 1;
		while(Sys7fIsSpecByte(*q))
			q++;
		type = *q;
		if(type == 0)
		{
			err = -1;
			break;
		}
		if(type == '%')
		{
			// a literal '%'; the collected flags are ignored, as in the original
			Sys7fFmtText(f, "%", 1);
			p = q + 1;
			continue;
		}
		n = (size_t)(q - start) + 1;
		if(n >= sizeof spec)
			n = sizeof spec - 1;
		memcpy(spec, start, n);
		spec[n] = 0;
		switch(type)
		{
			case 'd':
			case 'x':
			case 'X':
				Sys7fFmtVsn(f, spec, (int32_t)Thread_Pop(t));
				break;
			case 'c':
				// the low byte is substituted for the 0x1A below
				Sys7fFmtChar(f, Thread_Pop(t));
				Sys7fFmtVsn(f, spec, 0x1a);
				break;
			case 'f':
				Sys7fFmtVsn(f, spec, (double)(int32_t)Thread_Pop(t) * (1.0 / 65536.0));
				break;
			case 's':
			{
				const char* s = (const char*)PopPtr(o, t);
				char* sconv = NULL;
				if(!s)
					s = "(null)";
				else if(TextSniff(s) == TEXT_SJIS)
				{
					size_t sn = strlen(s) * 3 + 1;
					sconv = BGI_Alloc(sn);
					Sjis_ToUtf8(s, sconv, sn, 0);
					s = sconv;
				}
				Sys7fFmtVsn(f, spec, s);
				BGI_Free(sconv);
				break;
			}
		default:
			err = (int)(unsigned char)type;
			break;
		}
		p = q + 1;
	}
	BGI_Free(conv);
	if(err)
		return err;

	// the whole text in the engine's text encoding (Sjis_FromUtf8 holds a
	// byte back for a two-byte code, so the buffer takes two extra)
	if(!o->enc.textUtf8)
	{
		char* mb = BGI_Alloc(f->len + 2);
		Sjis_FromUtf8(f->p, mb, f->len + 2);
		BGI_Free(f->p);
		f->p = mb;
		f->len = strlen(mb);
	}

	/* every 0x1A of the encoded text, in order: the low byte of the next
	 * %c argument, a character of the encoding at a time (one left when
	 * the arguments run dry) */
	{
		uint32_t mode = o->enc.textUtf8 ? TEXT_UTF8 : TEXT_SJIS;
		char* q = f->p;
		size_t ci = 0;
		while(*q)
		{
			uint32_t code;
			int wide;
			int len = TextGetCharMode(&code, &wide, q, mode);
			if(len < 1)
				len = 1;
			if(len == 1 && (uint8_t)*q == 0x1a && ci < f->charCount)
				*q++ = (char)(f->chars[ci++] & 0xff);
			else
				q += len;
		}
	}
	return 0;
}

/* a handle for a new string holding a copy of `source` (the empty
 * string when NULL) into *out ("7F 88") */
static uint32_t Sys7fStringCreate(Sys7fReg_t* reg, uint32_t* out, const char* source)
{
	int slot = Sys7fProbe(reg);
	Sys7fEntry_t* e;
	if(slot < 0)
		return SYS7F_FULL;
	e = &reg->slots[slot];
	if(source)
	{
		e->data = (uint8_t*)BGI_Strdup(source);
		e->size = (uint32_t)strlen(source) + 1;
	}
	else
	{
		e->data = BGI_Alloc(1);
		e->data[0] = 0;
		e->size = 1;
	}
	e->used = 1;
	*out = 0x0fff1000 | (uint32_t)slot;
	return 0;
}

/* the formatted text of `fmt` into the string at `pos` ("7F 8A"); a
 * negative pos appends.  The position is judged before the format is
 * read (its arguments are not popped when it is bad), the entry is
 * replaced only after, as in the original */
static uint32_t Sys7fStringInsert(OpenBGI_t* o, Thread_t* t, Sys7fReg_t* reg, uint32_t handle, int32_t pos, const char* fmt)
{
	Sys7fEntry_t* e = Sys7fLookup(reg, handle, 1);
	Sys7fFmt_t f;
	uint32_t oldLen, at, fmtLen;
	int ferr;
	uint8_t* old;
	if(!e)
		return SYS7F_BAD;
	oldLen = e->size - 1; // without the terminator
	at = pos >= 0 ? (uint32_t)pos : oldLen;
	if(at > oldLen)
		return SYS7F_RANGE;
	Sys7fFmtInit(&f);
	ferr = Sys7fFormat(o, t, &f, fmt);
	if(ferr)
	{
		Sys7fFmtFree(&f);
		if(ferr == -1)
			ScriptError(o, MSG_FMT_INCOMPLETE, t);
		else
		{
			char msg[0x100];
			sprintf(msg, MSG_FMT_BAD_TYPE, (char)ferr);
			ScriptError(o, msg, t);
		}
	}
	fmtLen = (uint32_t)f.len;
	if((uint64_t)fmtLen + e->size > 0x40000000ull)
	{
		Sys7fFmtFree(&f);
		return SYS7F_CAP;
	}
	old = e->data;
	Sys7fEntryReplace(e, fmtLen + e->size);
	if(at != 0 && oldLen != 0)
		memcpy(e->data, old, at);
	if(fmtLen != 0)
		memcpy(e->data + at, f.p, fmtLen);
	if(oldLen - at != 0)
		memcpy(e->data + at + fmtLen, old + at, oldLen - at);
	e->data[fmtLen + oldLen] = 0;
	BGI_Free(old);
	Sys7fFmtFree(&f);
	return 0;
}

/* the string reset to the empty one, then the formatted text of `value`
 * inserted at 0 ("7F 8B"); a NULL value only resets it, no format read */
static uint32_t Sys7fStringSet(OpenBGI_t* o, Thread_t* t, Sys7fReg_t* reg, uint32_t handle, const char* value)
{
	Sys7fEntry_t* e = Sys7fLookup(reg, handle, 1);
	if(!e)
		return SYS7F_BAD;
	{
		uint8_t* n = BGI_Alloc(1);
		uint8_t* old = e->data;
		n[0] = 0;
		e->data = n;
		e->size = 1;
		e->used = 1;
		BGI_Free(old);
	}
	if(!value)
		return 0;
	return Sys7fStringInsert(o, t, reg, handle, 0, value);
}

// ---- the sort of "7F 00" --------------------------------------------------------

/* the six orders: a signed byte, word or dword key at keyOffset of each
 * element, ascending in the even orders and descending in the odd ones;
 * the dword difference keeps the original's wrap-around */
typedef struct Sys7fSortCtx
{
	int32_t keyOffset;
	uint32_t keySize;
	int desc;
} Sys7fSortCtx_t;

static int Sys7fSortCmp(const Sys7fSortCtx_t* c, const uint8_t* a, const uint8_t* b)
{
	const uint8_t* ka = a + c->keyOffset;
	const uint8_t* kb = b + c->keyOffset;
	int32_t d;
	switch(c->keySize)
	{
		case 1:
			d = (int32_t)(int8_t)ka[0] - (int32_t)(int8_t)kb[0];
			break;
		case 2:
			d = (int32_t)(int16_t)((uint16_t)ka[0] | (uint16_t)ka[1] << 8)
				- (int32_t)(int16_t)((uint16_t)kb[0] | (uint16_t)kb[1] << 8);
			break;
		default:
		{
			uint32_t va, vb;
			memcpy(&va, ka, 4);
			memcpy(&vb, kb, 4);
			d = (int32_t)(va - vb);
			break;
		}
	}
	return c->desc ? -d : d;
}

/* a quicksort compared through `c`: the median of three as the pivot,
 * Hoare's partition, insertion sort below nine elements, the smaller
 * side recursed; `scratch` is two elements wide (the swap and the pivot) */
static void Sys7fSortRec(const Sys7fSortCtx_t* c, uint8_t* a, size_t n, size_t width, uint8_t* scratch)
{
	uint8_t* tmp = scratch;
	uint8_t* piv = scratch + width;
	while(n > 8)
	{
		uint8_t* x = a;
		uint8_t* y = a + (n / 2) * width;
		uint8_t* z = a + (n - 1) * width;
		ptrdiff_t i, j;
		size_t left;
		if(Sys7fSortCmp(c, x, y) > 0)
		{
			memcpy(tmp, x, width);
			memcpy(x, y, width);
			memcpy(y, tmp, width);
		}
		if(Sys7fSortCmp(c, x, z) > 0)
		{
			memcpy(tmp, x, width);
			memcpy(x, z, width);
			memcpy(z, tmp, width);
		}
		if(Sys7fSortCmp(c, y, z) > 0)
		{
			memcpy(tmp, y, width);
			memcpy(y, z, width);
			memcpy(z, tmp, width);
		}
		memcpy(piv, y, width);
		i = -1;
		j = (ptrdiff_t)n;
		for(;;)
		{
			do
				i++;
			while(Sys7fSortCmp(c, a + (size_t)i * width, piv) < 0);
			do
				j--;
			while(Sys7fSortCmp(c, piv, a + (size_t)j * width) < 0);
			if(i >= j)
				break;
			memcpy(tmp, a + (size_t)i * width, width);
			memcpy(a + (size_t)i * width, a + (size_t)j * width, width);
			memcpy(a + (size_t)j * width, tmp, width);
		}
		left = (size_t)j + 1;
		if(left < n - left)
		{
			Sys7fSortRec(c, a, left, width, scratch);
			a += left * width;
			n -= left;
		}
		else
		{
			Sys7fSortRec(c, a + left * width, n - left, width, scratch);
			n = left;
		}
	}
	{
		size_t i;
		for(i = 1; i < n; i++)
		{
			size_t j = i;
			memcpy(tmp, a + i * width, width);
			while(j > 0 && Sys7fSortCmp(c, a + (j - 1) * width, tmp) > 0)
			{
				memcpy(a + j * width, a + (j - 1) * width, width);
				j--;
			}
			memcpy(a + j * width, tmp, width);
		}
	}
}

/* `count` elements of `elemSize` bytes at `array` sorted ("7F 00"):
 * order 0 .. 5 name the key of Sys7fSortCmp.  The codes 1 .. 3 go back
 * untranslated, as in the original: a count below two, an unknown order
 * and an element too small for the key */
static int Sys7fSort(OpenBGI_t* o, Thread_t* t, uint8_t* array, uint32_t count, uint32_t elemSize,
	int32_t keyOffset, uint32_t order)
{
	static const uint32_t keySize[6] = {1, 1, 2, 2, 4, 4};
	Sys7fSortCtx_t c;
	uint8_t* scratch;
	if(count < 2)
		return 1;
	if(order > 5)
		return 3;
	if(elemSize < (uint32_t)((int32_t)keySize[order] + keyOffset))
		return 2;
	if(!array)
	{
		// the original hands NULL to its qsort and crashes
		char msg[0x100];
		sprintf(msg, MSG_BAD_POINTER, 0u);
		ScriptError(o, msg, t);
	}
	if(!elemSize)
		return 0;
	c.keyOffset = keyOffset;
	c.keySize = keySize[order];
	c.desc = (int)(order & 1);
	/* one pad byte before the two-element scratch: a negative keyOffset
	 * makes the insertion sort read the key of the saved copy one byte
	 * before it, the address wrap the original does out of its own heap
	 * scratch; the byte is never read for a non-negative keyOffset */
	scratch = BGI_Alloc((size_t)elemSize * 2 + 1);
	Sys7fSortRec(&c, array, count, elemSize, scratch + 1);
	BGI_Free(scratch);
	return 0;
}

// ---- the handlers ----------------------------------------------------------------

static int Opcode_Sys7F_Sort(OpenBGI_t* o, Thread_t* t) // 7F 00: array, count, elemSize, keyOffset, order → code
{
	uint32_t order = Thread_Pop(t);
	int32_t keyOffset = (int32_t)Thread_Pop(t);
	uint32_t elemSize = Thread_Pop(t);
	uint32_t count = Thread_Pop(t);
	uint8_t* array = (uint8_t*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)Sys7fSort(o, t, array, count, elemSize, keyOffset, order));
	return 0;
}

static int Opcode_Sys7F_BlockAlloc(OpenBGI_t* o, Thread_t* t) // 7F 80: out, size → code
{
	uint32_t size = Thread_Pop(t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	uint32_t raw = Sys7fBlockAlloc(&o->vm.sys7fBlocks, out, size);
	// 0 → 0, no slot free → 4, above the cap → 3, anything else → -1
	Thread_Push(t, raw == 0 ? 0 : raw == SYS7F_FULL ? 4 : raw == SYS7F_CAP ? 3 : 0xffffffff);
	return 0;
}

static int Opcode_Sys7F_BlockFree(OpenBGI_t* o, Thread_t* t) // 7F 81: handle → code
{
	uint32_t raw = Sys7fFree(&o->vm.sys7fBlocks, Thread_Pop(t), 0);
	// 0 → 0, an unknown handle → 1, anything else → -1
	Thread_Push(t, raw == 0 ? 0 : raw == SYS7F_BAD ? 1 : 0xffffffff);
	return 0;
}

static int Opcode_Sys7F_BlockResize(OpenBGI_t* o, Thread_t* t) // 7F 82: handle, size → code
{
	uint32_t size = Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	uint32_t raw = Sys7fBlockResize(&o->vm.sys7fBlocks, handle, size);
	// 0 → 0, no slot free → 4, above the cap → 3, an unknown handle → 1, anything else → -1
	Thread_Push(t, raw == 0 ? 0 : raw == SYS7F_FULL ? 4 : raw == SYS7F_CAP ? 3 : raw == SYS7F_BAD ? 1 : 0xffffffff);
	return 0;
}

static int Opcode_Sys7F_BlockSize(OpenBGI_t* o, Thread_t* t) // 7F 83: handle → size | -1
{
	uint32_t size = 0;
	uint32_t raw = Sys7fBlockSize(&o->vm.sys7fBlocks, Thread_Pop(t), &size);
	Thread_Push(t, raw == 0 ? size : 0xffffffff);
	return 0;
}

static int Opcode_Sys7F_BlockWrite(OpenBGI_t* o, Thread_t* t) // 7F 84: handle, offset, src, len → code
{
	uint32_t len = Thread_Pop(t);
	const uint8_t* src = (const uint8_t*)PopPtr(o, t);
	uint32_t offset = Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	uint32_t raw = Sys7fBlockWrite(&o->vm.sys7fBlocks, handle, offset, src, len);
	// 0 → 0, above the cap → 3, an unknown handle → 1, outside the data → 2, anything else → -1
	Thread_Push(t, raw == 0 ? 0 : raw == SYS7F_CAP ? 3 : raw == SYS7F_BAD ? 1 : raw == SYS7F_RANGE ? 2 : 0xffffffff);
	return 0;
}

static int Opcode_Sys7F_BlockRead(OpenBGI_t* o, Thread_t* t) // 7F 85: dst, handle, offset, len → code
{
	uint32_t len = Thread_Pop(t);
	uint32_t offset = Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	uint8_t* dst = (uint8_t*)PopPtr(o, t);
	uint32_t raw = Sys7fBlockRead(&o->vm.sys7fBlocks, dst, handle, offset, len);
	// 0 → 0, above the cap → 3, an unknown handle → 1, outside the data → 2, anything else → -1
	Thread_Push(t, raw == 0 ? 0 : raw == SYS7F_CAP ? 3 : raw == SYS7F_BAD ? 1 : raw == SYS7F_RANGE ? 2 : 0xffffffff);
	return 0;
}

static int Opcode_Sys7F_BlockInsert(OpenBGI_t* o, Thread_t* t) // 7F 86: handle, pos, src, len → code
{
	uint32_t len = Thread_Pop(t);
	const uint8_t* src = (const uint8_t*)PopPtr(o, t);
	int32_t pos = (int32_t)Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	uint32_t raw = Sys7fBlockInsert(&o->vm.sys7fBlocks, handle, pos, src, len);
	// 0 → 0, no slot free → 4, above the cap → 3, an unknown handle → 1, outside the data → 2, anything else → -1
	Thread_Push(t, raw == 0 ? 0 : raw == SYS7F_FULL ? 4 : raw == SYS7F_CAP ? 3 : raw == SYS7F_BAD ? 1 : raw == SYS7F_RANGE ? 2 : 0xffffffff);
	return 0;
}

static int Opcode_Sys7F_StringCreate(OpenBGI_t* o, Thread_t* t) // 7F 88: out, source → code
{
	const char* source = (const char*)PopPtr(o, t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	uint32_t raw = Sys7fStringCreate(&o->vm.sys7fStrings, out, source);
	// 0 → 0, no slot free → 4, anything else → -1
	Thread_Push(t, raw == 0 ? 0 : raw == SYS7F_FULL ? 4 : 0xffffffff);
	return 0;
}

static int Opcode_Sys7F_StringFree(OpenBGI_t* o, Thread_t* t) // 7F 89: handle → code
{
	uint32_t raw = Sys7fFree(&o->vm.sys7fStrings, Thread_Pop(t), 1);
	// 0 → 0, an unknown handle → 1, anything else → -1
	Thread_Push(t, raw == 0 ? 0 : raw == SYS7F_BAD ? 1 : 0xffffffff);
	return 0;
}

static int Opcode_Sys7F_StringInsert(OpenBGI_t* o, Thread_t* t) // 7F 8A: args…, handle, pos, fmt → code
{
	const char* fmt = (const char*)PopPtr(o, t);
	int32_t pos = (int32_t)Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	uint32_t raw;
	if(!fmt)
		fmt = ""; // the original crashes on a NULL format
	raw = Sys7fStringInsert(o, t, &o->vm.sys7fStrings, handle, pos, fmt);
	// 0 → 0, no slot free → 4, an unknown handle → 1, outside the data → 2;
	// a size above the cap stays -1 (the original has no arm for it either)
	Thread_Push(t, raw == 0 ? 0 : raw == SYS7F_FULL ? 4 : raw == SYS7F_BAD ? 1 : raw == SYS7F_RANGE ? 2 : 0xffffffff);
	return 0;
}

static int Opcode_Sys7F_StringSet(OpenBGI_t* o, Thread_t* t) // 7F 8B: args…, handle, value → code
{
	const char* value = (const char*)PopPtr(o, t);
	uint32_t handle = Thread_Pop(t);
	uint32_t raw = Sys7fStringSet(o, t, &o->vm.sys7fStrings, handle, value);
	// 0 → 0, no slot free → 4, an unknown handle → 1; a NULL value only resets the string
	Thread_Push(t, raw == 0 ? 0 : raw == SYS7F_FULL ? 4 : raw == SYS7F_BAD ? 1 : 0xffffffff);
	return 0;
}

/* Fill o->vm.optable7F for the selected engine profile; the entries
 * name an opcode, its handler and the generations it exists in (see
 * Vm_Optable81Init in ops_sys81.c for the rules) */
void Vm_Optable7FInit(OpenBGI_t* o)
{
	static const OpEntry_t ops[] = {
		{0x00, Opcode_Sys7F_Sort, GEN_1_667, GEN_LAST},
		/* the blocks and strings of 1.678 on (born in (1.668.4, 1.678];
		 * slot 87 stays empty, as every surveyed build keeps it
		 * (docs/dev/conflicts.md). */
		{0x80, Opcode_Sys7F_BlockAlloc, GEN_1_678, GEN_LAST},
		{0x81, Opcode_Sys7F_BlockFree, GEN_1_678, GEN_LAST},
		{0x82, Opcode_Sys7F_BlockResize, GEN_1_678, GEN_LAST},
		{0x83, Opcode_Sys7F_BlockSize, GEN_1_678, GEN_LAST},
		{0x84, Opcode_Sys7F_BlockWrite, GEN_1_678, GEN_LAST},
		{0x85, Opcode_Sys7F_BlockRead, GEN_1_678, GEN_LAST},
		{0x86, Opcode_Sys7F_BlockInsert, GEN_1_678, GEN_LAST},
		{0x88, Opcode_Sys7F_StringCreate, GEN_1_678, GEN_LAST},
		{0x89, Opcode_Sys7F_StringFree, GEN_1_678, GEN_LAST},
		{0x8A, Opcode_Sys7F_StringInsert, GEN_1_678, GEN_LAST},
		{0x8B, Opcode_Sys7F_StringSet, GEN_1_678, GEN_LAST},
	};
	Vm_FillTable(o, o->vm.optable7F, OPFAM_7F, ops, BGI_COUNTOF(ops));
}

/* every block and string dropped, their slots back to zero; the reset
 * (Vm_ResetSubsystems) and the shutdown call this.  The registries are
 * zeroed with the engine, so there is no init counterpart. */
void Sys7f_FreeAll(OpenBGI_t* o)
{
	int i, s;
	for(i = 0; i < 2; i++)
	{
		Sys7fReg_t* reg = i ? &o->vm.sys7fStrings : &o->vm.sys7fBlocks;
		for(s = 0; s < 256; s++)
			BGI_Free(reg->slots[s].data);
	}
	memset(&o->vm.sys7fBlocks, 0, sizeof o->vm.sys7fBlocks);
	memset(&o->vm.sys7fStrings, 0, sizeof o->vm.sys7fStrings);
}
