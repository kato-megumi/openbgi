/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * ops_eval0.c - the "D0 xx" evaluation family of 1.535 on
 *
 * The family is the script surface of the 3-D evaluation engine the
 * later Ethornell builds carry ("DCTELgclGrdFldMngr" height fields,
 * "DCTELgclSpcMngr" element spaces and "DCTESLGEvaluator" render
 * workers; the vendor's addresses are in the handler comments, the
 * object layouts in docs/amachoco/specs/Eval0_Ops.md of the reverse
 * engineering tree).  Fifty sub-opcodes are born between 1.535 and
 * 1.653 and stay through 1.685; "D0 C0..C8" (1.685) is beyond the
 * x86 evidence and stays without a handler.  The conventions are
 * those of ops_sys7f.c: the trailing comment of a handler gives its
 * stack effect - the inputs in the order the script pushed them, the
 * last one on top - then the outputs; every handler returns scheduler
 * code 0.  The interface (o->vm.optableD0, Vm_OptableD0Init, the six
 * registry fields o->vm.eval0*) is declared in vm.h and core.h.
 *
 * The three registries are part of OpenBGI_t (zeroed with it); their
 * ids are monotone counters, as in the original.  Eval0_FreeAll
 * drops them at every reset and shutdown.  There is no reference
 * counting and no critical section: the scheduler is single
 * threaded, so the worker registry's "busy" answer of "D0 41"
 * (0x17) cannot occur.
 *
 * Errors are the delegates' HRESULT-style codes through the
 * original's translation table (FUN_004A1FA0), so a script sees the
 * same small ints the original pushes.  Float arguments arrive as
 * int32 fixed 16.16; the conversions follow the original's
 * instruction pairs (CVTDQ2PS * 2^-16, the FUN_0045D770 quantizer,
 * the FUN_00401200 near-integer snap).
 *
 * Divergences from the original, all in corners no game of the
 * library reaches (the surveyed programs never execute a "D0"):
 *  * the render workers of "D0 80..8E" are synchronous structures
 *    here: the original hands each job to a worker thread
 *    (_beginthreadex); here the job completes inline, so its state is
 *    never "busy" and "D0 8A"'s entry walk, which needs the 3-D
 *    field renderer, answers an empty result.
 *  * the draw hooks behind "D0 20" (attach and draw), "D0 21" (the
 *    per-cell entry fill), "D0 28" (the visibility sweep) and
 *    "D0 2C" (the blit submit) exist without a renderer: the attach
 *    snapshots the cell grid the queries read, the sweep reports an
 *    empty visible set and the blit submit succeeds.
 *  * "D0 72" runs the direct two-point path; the original's A* over
 *    the octile grid needs the renderer's obstacle view.
 *  * the normal normalisation seeds its one Newton refinement with
 *    a correctly rounded 1/sqrt where the original seeds with
 *    RSQRTSS; the last bit of a component can differ.
 *  * the bearing of "D0 2D" is libm's atan2 where the original runs
 *    its SSE2 polynomial; they agree at the 45-degree boundaries.
 *  * "D0 78" sorts with the CRT qsort; the original inserts into a
 *    list, so elements of equal distance can swap.
 *  * the world-map ops of "D0 C0..C8" guard the pointers the
 *    original dereferences blind: a null position array reads as
 *    zeros ("D0 C4"), a null mode array as an empty mode table
 *    ("D0 C6") and null out pointers skip the copy / count
 *    ("D0 C8"); the original crashes in the first two and writes
 *    through the third.
 *  * BGI_Alloc aborts where the original's operator new throws.
 */
#include "bgi/vm.h"
#include "bgi/core.h"
#include "bgi/sys.h"
#include "bgi/common.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// ---- the original's result translator (FUN_004A1FA0) --------------------------

/* The delegates answer HRESULT-style codes; the handlers push this
 * table's word, which is what a script sees.  FUN_0044C300 pushes
 * exactly this one dword, never a pair. */
static uint32_t Eval0_Translate(uint32_t hr)
{
	switch(hr)
	{
	case 0:          return 0;
	case 1:          return 0x1D;
	case 0x80000000: return 1;
	case 0x80000001: return 2;
	case 0x80000002: return 3;
	case 0x80000003: return 4;
	case 0x80000004: return 5;
	case 0x80000005: return 6;
	case 0x80000006: return 7;
	case 0x80000007: return 8;
	case 0x80000008: return 9;
	case 0x80000009: return 10;
	case 0x8000000A: return 11;
	case 0x8000000B: return 12;
	case 0x90000002: return 0x10;
	case 0x90000003: return 0x11;
	case 0xA0000000: return 1;
	case 0xA0000001: return 0x12;
	case 0xA0000002: return 0x13;
	case 0xA0000003: return 0x14;
	case 0xA0000004: return 8;
	case 0xA0000005: return 0x15;
	case 0xA0000006: return 0x16;
	case 0xA0000007: return 0x18;
	case 0xA0000008: return 0x19;
	case 0xA0000009: return 0x1A;
	case 0xA000000A: return 0x1B;
	case 0xA000000B: return 0x1C;
	case 0xFFFFFFFE: return 0xFFFFFFFE;
	default:         return 0xFFFFFFFF;
	}
}

// ---- fixed point and float conversions ---------------------------------------

static uint32_t Eval0_FloatBits(float f)
{
	uint32_t u;
	memcpy(&u, &f, 4);
	return u;
}

static float Eval0_BitsToFloat(uint32_t u)
{
	float f;
	memcpy(&f, &u, 4);
	return f;
}

// int32 fixed 16.16 -> float (the original's CVTDQ2PS * 2^-16)
static float Eval0_FixedToFloat(uint32_t v)
{
	return (float)(int32_t)v * (1.0f / 65536.0f);
}

/* float -> int32 fixed 16.16 (FUN_0045D770, the parameter readers):
 * scaled and rounded to the nearest whole, then quantised to whole
 * 65536 steps with a 64-wide dead zone at each boundary. */
static int32_t Eval0_FloatToFixed(float f)
{
	int32_t n = (int32_t)nearbyint((double)f * 65536.0);
	int32_t lo = n - (n & ~0xFFFF);
	if(lo < 64)
		return n & ~0xFFFF;
	if(lo > 65472)
		return (n & ~0xFFFF) + 0x10000;
	return n;
}

/* FUN_00401200: lift a value whose fraction reaches within 1/1024 of
 * the next integer up to it; the snap the position and normal
 * setters apply to every converted component. */
static double Eval0_SnapNearInt(double v)
{
	double f = floor(v);
	if(v - f >= 1.0 - (1.0 / 1024.0))
		return ceil(v);
	return v;
}

static float Eval0_SnapFixed(uint32_t v)
{
	return (float)Eval0_SnapNearInt((double)Eval0_FixedToFloat(v));
}

/* 1/sqrt with the original's one Newton refinement (FUN_0045DE20;
 * constants 1.5 and -0.5); the seed is correctly rounded here where
 * the original's is RSQRTSS. */
static float Eval0_Rsqrt(float len2)
{
	float r = 1.0f / sqrtf(len2);
	float t = len2 * r;
	t = t * r;
	t = t * r;
	t = t * -0.5f;
	return r * 1.5f + t;
}

// ---- registry A: the gradation fields (ops "D0 00..2D") ----------------------

/* one registered buffer of a field ("D0 05"): the cells the script
 * filled, id from the field's own counter (0x10000000 up) */
typedef struct Eval0FldBuf
{
	uint32_t id;
	uint8_t* data;             // w * h * 4 bytes
	struct Eval0FldBuf* next;
} Eval0FldBuf_t;

/* one object placed on a field ("D0 10"): the sub-object the
 * renderer attaches at "D0 20" is the cell snapshot subGrid holds */
typedef struct Eval0FldObj
{
	uint32_t id;               // from the field's own counter (0x20000000 up)
	int32_t posX, posY;        // the cell it sits on ("D0 14")
	int32_t paramC;            // "D0 18"
	int32_t offA, offB;        // "D0 15"
	int32_t dblA, dblB;        // "D0 16"
	uint32_t bufId;            // "D0 17"
	int32_t flag1;
	int hasObj;                // a "D0 20" attach happened
	uint32_t* subGrid;         // attach-time cell snapshot: {height, marker} pairs
	int32_t subW, subH;
	struct Eval0FldObj* next;
} Eval0FldObj_t;

/* one field (DCTELgclGrdFldMngr without the renderer): the height
 * bitmap of "D0 04" is kept as the original's 16-byte cells */
typedef struct Eval0Fld
{
	int32_t bitmapW, bitmapH;
	uint8_t* bitmap16;         // w * h * 16 bytes, the "D0 04" pixels
	uint32_t bufIdCounter;
	Eval0FldBuf_t* bufList;
	uint32_t objIdCounter;
	Eval0FldObj_t* objList;
} Eval0Fld_t;

typedef struct Eval0FldNode                 // the registry node
{
	uint32_t id;
	Eval0Fld_t* fld;
	struct Eval0FldNode* next;
} Eval0FldNode_t;

static Eval0Fld_t* Eval0_FindFld(OpenBGI_t* o, uint32_t id)
{
	Eval0FldNode_t* n = o->vm.eval0FldList;
	while(n && n->id != id)
		n = n->next;
	return n ? n->fld : NULL;
}

static Eval0FldObj_t* Eval0_FldFindNode(Eval0Fld_t* fld, uint32_t id)
{
	Eval0FldObj_t* n = fld->objList;
	while(n && n->id != id)
		n = n->next;
	return n;
}

static uint8_t* Eval0_FldFindBuffer(Eval0Fld_t* fld, uint32_t id)
{
	Eval0FldBuf_t* n = fld->bufList;
	while(n && n->id != id)
		n = n->next;
	return n ? n->data : NULL;
}

// drop every buffer, object and the bitmap of `fld`
static void Eval0_FldClear(Eval0Fld_t* fld)
{
	while(fld->objList)
	{
		Eval0FldObj_t* dead = fld->objList;
		fld->objList = dead->next;
		BGI_Free(dead->subGrid);
		BGI_Free(dead);
	}
	while(fld->bufList)
	{
		Eval0FldBuf_t* dead = fld->bufList;
		fld->bufList = dead->next;
		BGI_Free(dead->data);
		BGI_Free(dead);
	}
	BGI_Free(fld->bitmap16);
	fld->bitmap16 = NULL;
}

// ---- registry B: the element spaces (ops "D0 40..7B") -----------------------

#define EVAL0_ELEM_MAX 0x1000 // the element slots the original grows to

/* one element, the original's 0x70-byte layout (DCTELgclSpcMngr's
 * slot array); prmC..inflPower hold float bits as noted */
typedef struct Eval0Elem
{
	int32_t active;         // +0x00
	float radius;           // +0x04 (a converted fixed argument)
	uint32_t prmC;          // +0x08 float bits ("D0 63" converts back)
	uint32_t prmD;          // +0x0C float bits (the near-query radius)
	uint32_t attr;          // +0x10 the class byte and the 0x100/0x200 bits
	int32_t priority;       // +0x14
	uint32_t inflRadius;    // +0x18 float bits ("D0 7B"'s falloff)
	uint32_t inflPower;     // +0x1C float bits ("D0 7B"'s strength)
	int32_t parent[2];     // +0x20 the two link slots, -1 = none
	struct
	{
		int32_t count, cap;
		int32_t* ids;       // -1 marks a detached child
	} child[2];            // +0x28
	float pos[4];           // +0x40 the snapped, converted position
	float normal[4];        // +0x50 the unit normal
	float normalScaled[4];  // +0x60 the normal scaled by prmC
} Eval0Elem_t;

typedef struct Eval0Spc
{
	uint32_t capacity;
	Eval0Elem_t* elems;     // capacity slots, zeroed
} Eval0Spc_t;

typedef struct Eval0SpcNode
{
	uint32_t id;
	Eval0Spc_t* spc;
	struct Eval0SpcNode* next;
} Eval0SpcNode_t;

static Eval0SpcNode_t* Eval0_FindSpc(OpenBGI_t* o, uint32_t id)
{
	Eval0SpcNode_t* n = o->vm.eval0SpcList;
	while(n && n->id != id)
		n = n->next;
	return n;
}

static Eval0Elem_t* Eval0_SpcElem(Eval0Spc_t* spc, uint32_t idx)
{
	if(idx >= spc->capacity)
		return NULL;
	return &spc->elems[idx];
}

/* FUN_0045DD40: the snapped position store of "D0 64" */
static void Eval0_SpcSetPos(Eval0Elem_t* e, uint32_t x, uint32_t y, uint32_t z)
{
	e->pos[0] = Eval0_SnapFixed(x);
	e->pos[1] = Eval0_SnapFixed(y);
	e->pos[2] = Eval0_SnapFixed(z);
	e->pos[3] = 0.0f;
}

/* FUN_0045DE20: snap the components, reject zero length (0xA0000002)
 * and store the unit normal plus the prmC-scaled one; returns 0 on
 * the zero length. */
static int Eval0_SpcSetNormal(Eval0Elem_t* e, uint32_t x, uint32_t y, uint32_t z)
{
	float nx = Eval0_SnapFixed(x);
	float ny = Eval0_SnapFixed(y);
	float nz = Eval0_SnapFixed(z);
	float len2 = nx * nx + ny * ny + nz * nz;
	float r, scale;
	if(!(len2 > 0.0f))
		return 0;
	r = Eval0_Rsqrt(len2);
	e->normal[0] = r * nx;
	e->normal[1] = r * ny;
	e->normal[2] = r * nz;
	e->normal[3] = 0.0f;
	scale = Eval0_BitsToFloat(e->prmC);
	e->normalScaled[0] = e->normal[0] * scale;
	e->normalScaled[1] = e->normal[1] * scale;
	e->normalScaled[2] = e->normal[2] * scale;
	e->normalScaled[3] = 0.0f;
	return 1;
}

// drop the slot `idx`'s link of the one side `slot`, if it has one
static void Eval0_DetachParent(Eval0Spc_t* spc, uint32_t idx, int slot)
{
	Eval0Elem_t* e = &spc->elems[idx];
	int32_t p = e->parent[slot];
	if(p >= 0 && (uint32_t)p < spc->capacity)
	{
		Eval0Elem_t* pe = &spc->elems[p];
		int32_t i;
		for(i = 0; i < pe->child[slot].count; i++)
		{
			if(pe->child[slot].ids[i] == (int32_t)idx)
			{
				pe->child[slot].ids[i] = -1;
				break;
			}
		}
	}
	e->parent[slot] = -1;
}

/* FUN_0045DAA0: unlink an element of both sides and zero its slot */
static void Eval0_DestroyElement(Eval0Spc_t* spc, uint32_t idx)
{
	Eval0Elem_t* e = &spc->elems[idx];
	int slot;
	for(slot = 0; slot < 2; slot++)
	{
		Eval0_DetachParent(spc, idx, slot);
		{
			int32_t i;
			for(i = 0; i < e->child[slot].count; i++)
			{
				int32_t c = e->child[slot].ids[i];
				if(c >= 0 && (uint32_t)c < spc->capacity && spc->elems[c].parent[slot] == (int32_t)idx)
					spc->elems[c].parent[slot] = -1;
			}
		}
		BGI_Free(e->child[slot].ids);
	}
	memset(e, 0, sizeof *e);
}

/* the class/attr agreement rule the queries share (FUN_0045FEA0):
 * the low byte must match, and a class bit set in the mask must be
 * set in the element's attr too */
static int Eval0_ElemMatches(const Eval0Elem_t* e, uint32_t mask)
{
	if(!e->active)
		return 0;
	if(((e->attr & mask) & 0xFF) == 0)
		return 0;
	if((mask & 0x100) && !(e->attr & 0x100))
		return 0;
	if((mask & 0x200) && !(e->attr & 0x200))
		return 0;
	return 1;
}

static float Eval0_Dist2(const float* a, const float* b)
{
	float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
	return dx * dx + dy * dy + dz * dz;
}

// ---- registry C: the render jobs (ops "D0 80..8E") ---------------------------

#define EVAL0_JOB_BLOCK_DWORDS 0x20D // one 0x834-byte field-stream block

/* one job: the original's DCTESLGEvaluator worker, synchronous here
 * (the state never leaves idle, so the busy answers never occur) */
typedef struct Eval0Job
{
	uint32_t id;
	int state;               // 0 idle; the inline job completes at once
	int result;              // the translated status, 0xFFFF0000 once read
	uint32_t fldId;          // the field the last submit bound
	int execParam;           // the renderer's "D0 84" parameter
	uint32_t blockCount;     // the "D0 88" stream: blockCount blocks..
	uint32_t* blocks;        // ..of EVAL0_JOB_BLOCK_DWORDS dwords
	struct Eval0Job* next;
} Eval0Job_t;

static Eval0Job_t* Eval0_FindJob(OpenBGI_t* o, uint32_t id)
{
	Eval0Job_t* n = o->vm.eval0JobList;
	while(n && n->id != id)
		n = n->next;
	return n;
}

// ---- the maths the queries below run ----------------------------------------

/* The bearing of (dx, dy) in degrees << 16, wrapped into [0, 360)
 * (FUN_00401150: the original's SSE2 atan2 polynomial scaled by
 * 11796480 / PI; the branch tree equals atan2 so wrapped). */
static int32_t Eval0_AngleDeg16(int32_t dx, int32_t dy)
{
	int32_t r;
	if(dx == 0 && dy == 0)
		return 0;
	r = (int32_t)(atan2((double)dy, (double)dx) * 11796480.0 / 3.141592653589793);
	if(r < 0)
		r += 0x1680000;
	return r;
}

/* the 16.16 output quantizer of the focus position (the FUN_0045E2A0
 * tail): truncate, then snap to a whole 0x10000 step unless within
 * 0x40 of it */
static uint32_t Eval0_Fixed16Snap(double v)
{
	uint32_t u = (uint32_t)(int32_t)v;
	uint32_t base = u & 0xFFFF0000u;
	int32_t frac = (int32_t)(u - base);
	if(frac < 0x40)
		return base;
	if(frac > (int32_t)0xFFC0)
		return base + 0x10000;
	return u;
}

/* the clamped grid sample of the peak searches (FUN_0045EC30:
 * out-of-range cells read as 0) */
static double Eval0_GridNeighbor(const double* grid, uint32_t cols, uint32_t rows,
	uint32_t x, uint32_t y)
{
	if(x >= cols || y >= rows)
		return 0.0;
	return grid[(size_t)y * cols + x];
}

/* FUN_0045F7F0's stage/class filter: the low-byte stage bits must
 * agree, and the 0x100/0x200 class bits must agree (either side
 * carries them, or neither does) */
static int Eval0_LosClassOk(uint32_t mask2, uint32_t mask200, uint32_t attr)
{
	if(((mask2 & attr) & 0xFF) == 0)
		return 0;
	if((mask2 & attr) & 0x100)
		return 1;
	if(mask200 & attr & 0x200)
		return 1;
	return !(mask2 & 0x100) && !(attr & 0x100) && !mask200 && !(attr & 0x200);
}

/* FUN_0045F7F0's fine test, one radius-offset capsule edge: the
 * element blocks the edge when its radius reaches the segment */
static int Eval0_LosEdgeBlocked(const float* a, const float* b, const Eval0Elem_t* o)
{
	float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
	float len2 = dx * dx + dy * dy + dz * dz;
	float px, py, pz, proj, d2;
	if(len2 <= 0.0f)
		return 0;
	px = o->pos[0] - a[0], py = o->pos[1] - a[1], pz = o->pos[2] - a[2];
	proj = px * dx + py * dy + pz * dz;
	if(proj <= 0.0f || proj >= len2)
		return 0;
	d2 = px * px + py * py + pz * pz - proj * proj / len2;
	return !(o->radius * o->radius <= d2);
}

// ---- the field handlers ("D0 00..2D") ----------------------------------------

/* "D0 00" (FUN_00482630 -> FUN_004A2130): flag 0 makes a field,
 * writes its id to *ptr and answers 1; anything else answers 0.
 * The owner word the original logs beside it is not read. */
static int Opcode_Eval_FldCreate(OpenBGI_t* o, Thread_t* t) // D0 00: ptr, flag, owner → ok
{
	uint32_t owner = Thread_Pop(t);
	uint32_t flag = Thread_Pop(t);
	uint32_t* dst = PopPtr(o, t);
	Eval0Fld_t* fld;
	Eval0FldNode_t* node;
	(void)owner;
	if(flag != 0 || dst == NULL)
	{
		Thread_Push(t, 0);
		return 0;
	}
	fld = BGI_Alloc(sizeof *fld);
	node = BGI_Alloc(sizeof *node);
	memset(fld, 0, sizeof *fld);
	memset(node, 0, sizeof *node);
	fld->bufIdCounter = 0x10000000;
	fld->objIdCounter = 0x20000000;
	o->vm.eval0FldCounter++;
	node->id = o->vm.eval0FldCounter;
	node->fld = fld;
	node->next = o->vm.eval0FldList;
	o->vm.eval0FldList = node;
	*dst = node->id;
	Thread_Push(t, 1);
	return 0;
}

/* "D0 01" (FUN_00482670 -> FUN_004A2210): unregister the field and
 * drop it; 1 when it was there, 0 when it was not */
static int Opcode_Eval_FldDelete(OpenBGI_t* o, Thread_t* t) // D0 01: id → gone
{
	uint32_t id = Thread_Pop(t);
	Eval0FldNode_t** link = &o->vm.eval0FldList;
	Eval0FldNode_t* dead;
	while(*link && (*link)->id != id)
		link = &(*link)->next;
	if(!*link)
	{
		Thread_Push(t, 0);
		return 0;
	}
	dead = *link;
	*link = dead->next;
	Eval0_FldClear(dead->fld);
	BGI_Free(dead->fld);
	BGI_Free(dead);
	Thread_Push(t, 1);
	return 0;
}

/* "D0 04" (FUN_00482690 -> FUN_004A2290 -> FUN_0045B2C0): the height
 * bitmap, w * h cells of 16 bytes, replaces what the field held */
static int Opcode_Eval_FldSetBitmap(OpenBGI_t* o, Thread_t* t) // D0 04: pixels, h, w, id → code
{
	uint32_t fldId = Thread_Pop(t);
	uint32_t w = Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	uint8_t* pixels = PopPtr(o, t);
	Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
	if(!fld)
	{
		Thread_Push(t, Eval0_Translate(0x80000000));
		return 0;
	}
	if(w == 0 || h == 0 || pixels == NULL)
	{
		Thread_Push(t, Eval0_Translate(0x80000001));
		return 0;
	}
	Eval0_FldClear(fld);
	fld->bitmapW = (int32_t)w;
	fld->bitmapH = (int32_t)h;
	fld->bitmap16 = BGI_Alloc((size_t)w * h * 16);
	memcpy(fld->bitmap16, pixels, (size_t)w * h * 16);
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 05" (FUN_004826E0 -> FUN_004A22D0 -> FUN_0045B370): copy the
 * script's w * h * 4 bytes into a new buffer and answer its id in
 * *out; the original's u64 method result is cut to its low dword */
static int Opcode_Eval_FldRegisterBuffer(OpenBGI_t* o, Thread_t* t) // D0 05: out, id, pixels → code
{
	uint8_t* pixels = PopPtr(o, t);
	uint32_t fldId = Thread_Pop(t);
	uint32_t* out = PopPtr(o, t);
	Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
	Eval0FldBuf_t* node;
	if(!fld)
	{
		Thread_Push(t, Eval0_Translate(0x80000000));
		return 0;
	}
	if(!fld->bitmap16 || !pixels || !out)
	{
		Thread_Push(t, Eval0_Translate(0x80000002));
		return 0;
	}
	node = BGI_Alloc(sizeof *node);
	memset(node, 0, sizeof *node);
	node->id = fld->bufIdCounter++;
	node->data = BGI_Alloc((size_t)fld->bitmapW * fld->bitmapH * 4);
	memcpy(node->data, pixels, (size_t)fld->bitmapW * fld->bitmapH * 4);
	node->next = fld->bufList;
	fld->bufList = node;
	*out = node->id;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 10" (FUN_00482720 -> FUN_004A2310 -> FUN_0045B3F0): make an
 * object on the field; *out answers its id */
static int Opcode_Eval_FldCreateObject(OpenBGI_t* o, Thread_t* t) // D0 10: out, id → code
{
	uint32_t fldId = Thread_Pop(t);
	uint32_t* out = PopPtr(o, t);
	Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
	Eval0FldObj_t* node;
	if(!fld)
	{
		Thread_Push(t, Eval0_Translate(0x80000000));
		return 0;
	}
	if(!fld->bitmap16 || !out)
	{
		Thread_Push(t, Eval0_Translate(0x80000002));
		return 0;
	}
	node = BGI_Alloc(sizeof *node);
	memset(node, 0, sizeof *node);
	node->id = fld->objIdCounter++;
	node->posX = -1;
	node->posY = -1;
	node->offA = 3;
	node->offB = 0x80;
	node->flag1 = 1;
	node->next = fld->objList;
	fld->objList = node;
	*out = node->id;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 11" (FUN_00482750 -> FUN_004A2340 -> FUN_0045B460) */
static int Opcode_Eval_FldRemoveObject(OpenBGI_t* o, Thread_t* t) // D0 11: id, obj → code
{
	uint32_t objId = Thread_Pop(t);
	uint32_t fldId = Thread_Pop(t);
	Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
	Eval0FldObj_t** link;
	Eval0FldObj_t* dead;
	if(!fld)
	{
		Thread_Push(t, Eval0_Translate(0x80000000));
		return 0;
	}
	link = &fld->objList;
	while(*link && (*link)->id != objId)
		link = &(*link)->next;
	if(!*link)
	{
		Thread_Push(t, Eval0_Translate(0x80000003));
		return 0;
	}
	dead = *link;
	*link = dead->next;
	BGI_Free(dead->subGrid);
	BGI_Free(dead);
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 12" (FUN_00482780 -> FUN_004A2370 -> FUN_0045B4D0): release
 * the object's renderer sub-object; the object itself stays */
static int Opcode_Eval_FldClearObject(OpenBGI_t* o, Thread_t* t) // D0 12: id, obj → code
{
	uint32_t objId = Thread_Pop(t);
	uint32_t fldId = Thread_Pop(t);
	Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
	Eval0FldObj_t* node = fld ? Eval0_FldFindNode(fld, objId) : NULL;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(fld ? 0x80000003 : 0x80000000));
		return 0;
	}
	node->hasObj = 0;
	BGI_Free(node->subGrid); // the original releases the sub-object
	node->subGrid = NULL;
	node->subW = 0;
	node->subH = 0;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 14" (FUN_004827B0 -> FUN_004A23A0 -> FUN_0045B510): the cell
 * the object sits on; outside the bitmap answers 5 */
static int Opcode_Eval_FldSetObjPos(OpenBGI_t* o, Thread_t* t) // D0 14: id, obj, a, b → code
{
	uint32_t b = Thread_Pop(t);
	uint32_t a = Thread_Pop(t);
	uint32_t objId = Thread_Pop(t);
	uint32_t fldId = Thread_Pop(t);
	Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
	Eval0FldObj_t* node = fld ? Eval0_FldFindNode(fld, objId) : NULL;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(fld ? 0x80000003 : 0x80000000));
		return 0;
	}
	if((int32_t)a < 0 || (int32_t)a >= fld->bitmapW || (int32_t)b < 0 || (int32_t)b >= fld->bitmapH)
	{
		Thread_Push(t, Eval0_Translate(0x80000004));
		return 0;
	}
	node->posX = (int32_t)a;
	node->posY = (int32_t)b;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 15" (FUN_00482800 -> FUN_004A2420 -> FUN_0045B610): the two
 * offsets; a negative one answers 10, a negative other 11 */
static int Opcode_Eval_FldSetObjOffsets(OpenBGI_t* o, Thread_t* t) // D0 15: id, obj, a, b → code
{
	uint32_t b = Thread_Pop(t);
	uint32_t a = Thread_Pop(t);
	uint32_t objId = Thread_Pop(t);
	uint32_t fldId = Thread_Pop(t);
	Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
	Eval0FldObj_t* node = fld ? Eval0_FldFindNode(fld, objId) : NULL;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(fld ? 0x80000003 : 0x80000000));
		return 0;
	}
	if((int32_t)a < 0)
	{
		Thread_Push(t, Eval0_Translate(0x80000009));
		return 0;
	}
	if((int32_t)b < 0)
	{
		Thread_Push(t, Eval0_Translate(0x8000000A));
		return 0;
	}
	node->offA = (int32_t)a;
	node->offB = (int32_t)b;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 16" (FUN_00482850 -> FUN_004A2460 -> FUN_0045B660): the two
 * dwords at *pair (a missing pair is accepted, as the original's
 * resolved NULL is) */
static int Opcode_Eval_FldSetObjPair(OpenBGI_t* o, Thread_t* t) // D0 16: pair, obj, id → code
{
	uint32_t fldId = Thread_Pop(t);
	uint32_t objId = Thread_Pop(t);
	uint32_t* pair = PopPtr(o, t);
	Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
	Eval0FldObj_t* node = fld ? Eval0_FldFindNode(fld, objId) : NULL;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(fld ? 0x80000003 : 0x80000000));
		return 0;
	}
	if(pair)
	{
		node->dblA = (int32_t)pair[0];
		node->dblB = (int32_t)pair[1];
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 17" (FUN_00482890 -> FUN_004A24A0 -> FUN_0045B690): the buffer
 * the object renders from; an unknown id answers 6 */
static int Opcode_Eval_FldSetObjBuffer(OpenBGI_t* o, Thread_t* t) // D0 17: id, obj, buf → code
{
	uint32_t bufId = Thread_Pop(t);
	uint32_t objId = Thread_Pop(t);
	uint32_t fldId = Thread_Pop(t);
	Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
	Eval0FldObj_t* node = fld ? Eval0_FldFindNode(fld, objId) : NULL;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(fld ? 0x80000003 : 0x80000000));
		return 0;
	}
	if(!Eval0_FldFindBuffer(fld, bufId))
	{
		Thread_Push(t, Eval0_Translate(0x80000005));
		return 0;
	}
	node->bufId = bufId;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 18" (FUN_004828D0 -> FUN_004A23E0 -> FUN_0045B590): the
 * validator of the original's vtable+0x18 accepts the value here */
static int Opcode_Eval_FldSetObjParam(OpenBGI_t* o, Thread_t* t) // D0 18: id, obj, c → code
{
	uint32_t c = Thread_Pop(t);
	uint32_t objId = Thread_Pop(t);
	uint32_t fldId = Thread_Pop(t);
	Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
	Eval0FldObj_t* node = fld ? Eval0_FldFindNode(fld, objId) : NULL;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(fld ? 0x80000003 : 0x80000000));
		return 0;
	}
	node->paramC = (int32_t)c;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 20" (FUN_00482910 -> FUN_004A24E0 -> FUN_0045B6E0): release
 * and re-make the sub-object, then draw.  FUN_0045C210's upload -
 * the height dwords, the object markers and the buffer add - is the
 * snapshot the cell queries read; the draw hook itself needs the
 * renderer and succeeds without it. */
static int Opcode_Eval_FldObjAttach(OpenBGI_t* o, Thread_t* t) // D0 20: id, obj, a, b, c, d → code
{
	uint32_t draw[4];
	int i;
	uint32_t objId, fldId;
	Eval0Fld_t* fld;
	Eval0FldObj_t* node;
	for(i = 0; i < 4; i++)
		draw[i] = Thread_Pop(t); // the draw hook's arguments
	objId = Thread_Pop(t);
	fldId = Thread_Pop(t);
	(void)draw;
	fld = Eval0_FindFld(o, fldId);
	node = fld ? Eval0_FldFindNode(fld, objId) : NULL;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(fld ? 0x80000003 : 0x80000000));
		return 0;
	}
	node->hasObj = 1;
	BGI_Free(node->subGrid);
	node->subGrid = NULL;
	node->subW = 0;
	node->subH = 0;
	if(fld->bitmap16 && fld->bitmapW > 0 && fld->bitmapH > 0)
	{
		uint8_t* buf = node->bufId ? Eval0_FldFindBuffer(fld, node->bufId) : NULL;
		if(buf)
		{
			size_t cells = (size_t)fld->bitmapW * (size_t)fld->bitmapH;
			uint32_t* grid = BGI_Alloc(cells * 8);
			Eval0FldObj_t* n;
			int32_t* sbuf = (int32_t*)buf;
			for(i = 0; (size_t)i < cells; i++)
			{
				memcpy(&grid[i * 2], fld->bitmap16 + i * 16 + 4, 4); // the cell's height
				grid[i * 2 + 1] = 0;
			}
			for(n = fld->objList; n; n = n->next)
			{
				if(n->posX < 0 || n->posX >= fld->bitmapW ||
					n->posY < 0 || n->posY >= fld->bitmapH)
					continue;
				grid[((size_t)n->posY * fld->bitmapW + n->posX) * 2 + 1] |= 1;
			}
			for(i = 0; (size_t)i < cells; i++)
				grid[i * 2] = (uint32_t)((int32_t)grid[i * 2] + sbuf[i]);
			node->subGrid = grid;
			node->subW = fld->bitmapW;
			node->subH = fld->bitmapH;
		}
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 21" (FUN_00482970 -> FUN_004A2520 -> FUN_0045B7C0 ->
 * FUN_00460870): the cell at (c, d) of the attached snapshot; *b
 * answers its marker dword.  FUN_0045B7C0's errors are remapped
 * first (no grid 4 -> 7, outside or a zero height 5 -> 8), the
 * per-marker entry fill of *a needs the renderer and is skipped. */
static int Opcode_Eval_FldObjCellQuery(OpenBGI_t* o, Thread_t* t) // D0 21: a, b, id, obj, c, d → code
{
	int32_t d = (int32_t)Thread_Pop(t);
	int32_t c = (int32_t)Thread_Pop(t);
	uint32_t objId = Thread_Pop(t);
	uint32_t fldId = Thread_Pop(t);
	uint32_t* b = PopPtr(o, t);
	PopPtr(o, t); // a: the entry fill, skipped without the renderer
	Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
	Eval0FldObj_t* node = fld ? Eval0_FldFindNode(fld, objId) : NULL;
	uint32_t* cell;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(fld ? 0x80000003 : 0x80000000));
		return 0;
	}
	if(!node->hasObj || !node->subGrid)
	{
		Thread_Push(t, Eval0_Translate(0x80000006));
		return 0;
	}
	if(c < 0 || c >= node->subW || d < 0 || d >= node->subH)
	{
		Thread_Push(t, Eval0_Translate(0x80000007));
		return 0;
	}
	cell = &node->subGrid[((size_t)d * node->subW + c) * 2];
	if(cell[0] == 0)
	{
		Thread_Push(t, Eval0_Translate(0x80000007));
		return 0;
	}
	if(b)
		*b = cell[1];
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 22" (FUN_004829D0 -> FUN_004A2560 -> FUN_0045B9A0): the
 * object's state; the two dwords *out answers are the renderer's
 * (0, 0) without one */
static int Opcode_Eval_FldObjQuery(OpenBGI_t* o, Thread_t* t) // D0 22: out, id, obj → code
{
	uint32_t objId = Thread_Pop(t);
	uint32_t fldId = Thread_Pop(t);
	uint32_t* out = PopPtr(o, t);
	Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
	Eval0FldObj_t* node = fld ? Eval0_FldFindNode(fld, objId) : NULL;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(fld ? 0x80000003 : 0x80000000));
		return 0;
	}
	if(!node->hasObj)
	{
		Thread_Push(t, Eval0_Translate(0x80000006));
		return 0;
	}
	if(out)
	{
		out[0] = 0;
		out[1] = 0;
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 23" (FUN_00482A10 -> FUN_004A25A0 -> FUN_0045B9F0): read the
 * object back; the detail buffers need the renderer and stay */
static int Opcode_Eval_FldObjRead(OpenBGI_t* o, Thread_t* t) // D0 23: out, buf, id, obj → code
{
	uint32_t objId = Thread_Pop(t);
	uint32_t fldId = Thread_Pop(t);
	PopPtr(o, t);
	PopPtr(o, t);
	{
		Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
		Eval0FldObj_t* node = fld ? Eval0_FldFindNode(fld, objId) : NULL;
		if(!node)
		{
			Thread_Push(t, Eval0_Translate(fld ? 0x80000003 : 0x80000000));
			return 0;
		}
		if(!node->hasObj)
		{
			Thread_Push(t, Eval0_Translate(0x80000006));
			return 0;
		}
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 28" (FUN_00482A60 -> FUN_004A25E0 -> the sub-object's
 * vtable+4): the visibility sweep over the field's cells.  The three
 * pointer words go to the child raw in the original; without the
 * renderer the sweep reports an empty visible set (the missing-object
 * answer 1 stands in for the child's result), a missing field answers
 * 1 without writing anything. */
static int Opcode_Eval_FldQueryVisibility(OpenBGI_t* o, Thread_t* t) // D0 28: count, values, pairs, id, w1..w7 → code
{
	uint32_t id;
	uint32_t i;
	uint32_t* pairs;
	uint32_t* values;
	uint32_t* count;
	for(i = 0; i < 7; i++)
		Thread_Pop(t); // the walk parameters
	id = Thread_Pop(t);
	pairs = PopPtr(o, t);
	values = PopPtr(o, t);
	count = PopPtr(o, t);
	(void)pairs;
	(void)values;
	if(!Eval0_FindFld(o, id))
	{
		Thread_Push(t, Eval0_Translate(0x80000000));
		return 0;
	}
	if(count)
		*count = 0;
	Thread_Push(t, Eval0_Translate(0x80000000));
	return 0;
}

/* "D0 2C" (FUN_00482B00 -> FUN_004A2640 -> FUN_0045BA40): submit the
 * blit of the field's node; the manager is keyed by the fourth word,
 * the node is the fifth.  The blit hook itself needs the renderer
 * and succeeds without it. */
static int Opcode_Eval_FldSubmitBlit(OpenBGI_t* o, Thread_t* t) // D0 2C: a, b, c, id, obj → code
{
	uint32_t objId = Thread_Pop(t);
	uint32_t fldId = Thread_Pop(t);
	Thread_Pop(t);
	Thread_Pop(t);
	PopPtr(o, t);
	{
		Eval0Fld_t* fld = Eval0_FindFld(o, fldId);
		Eval0FldObj_t* node = fld ? Eval0_FldFindNode(fld, objId) : NULL;
		if(!node)
		{
			Thread_Push(t, Eval0_Translate(fld ? 0x80000003 : 0x80000000));
			return 0;
		}
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 2D" (FUN_00482B50 -> FUN_004A2680 -> FUN_0045CC90): the
 * direction class of (xA, yA) -> (xB, yB), the sectors of the
 * bearing table FUN_0045CA30 / FUN_00401150: 2 = [45, 135), 4 =
 * [135, 225), 3 = [225, 315), 5 = the rest; *out answers it, the
 * push is the plain success 0 (a missing field answers 1 without
 * writing). */
static int Opcode_Eval_FldDirClass(OpenBGI_t* o, Thread_t* t) // D0 2D: out, id, xA, yA, xB, yB → code
{
	uint32_t yB = Thread_Pop(t);
	uint32_t xB = Thread_Pop(t);
	uint32_t yA = Thread_Pop(t);
	uint32_t xA = Thread_Pop(t);
	uint32_t fldId = Thread_Pop(t);
	uint32_t* out = PopPtr(o, t);
	int32_t deg;
	uint32_t cls;
	if(!Eval0_FindFld(o, fldId))
	{
		Thread_Push(t, Eval0_Translate(0x80000000));
		return 0;
	}
	deg = Eval0_AngleDeg16((int32_t)xB - (int32_t)xA, (int32_t)yB - (int32_t)yA);
	if(deg < 0x2D0000)          // < 45
		cls = 5;
	else if(deg < 0x870000)     // < 135
		cls = 2;
	else if(deg < 0xE10000)     // < 225
		cls = 4;
	else if(deg < 0x13B0000)    // < 315
		cls = 3;
	else
		cls = 5;
	if(out)
		*out = cls;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

// ---- the space handlers ("D0 40..7B") ----------------------------------------

/* "D0 40" (FUN_00482BB0 -> FUN_004A2730): make an element space -
 * 0x40 slots, zeroed - and answer its id in *ptr; the push is the
 * plain success 0 (the stub pushes the layer's zero return). */
static int Opcode_Eval_SpcCreate(OpenBGI_t* o, Thread_t* t) // D0 40: ptr → 0
{
	uint32_t* out = PopPtr(o, t);
	Eval0Spc_t* spc = BGI_Alloc(sizeof *spc);
	Eval0SpcNode_t* node = BGI_Alloc(sizeof *node);
	spc->capacity = 0x40;
	spc->elems = BGI_Alloc((size_t)spc->capacity * sizeof(Eval0Elem_t));
	memset(spc->elems, 0, (size_t)spc->capacity * sizeof(Eval0Elem_t));
	memset(node, 0, sizeof *node);
	o->vm.eval0SpcCounter++;
	node->id = o->vm.eval0SpcCounter;
	node->spc = spc;
	node->next = o->vm.eval0SpcList;
	o->vm.eval0SpcList = node;
	if(out)
		*out = node->id;
	Thread_Push(t, 0);
	return 0;
}

/* "D0 41" (FUN_00482BD0 -> FUN_004A27E0): drop the space; 1 when it
 * was not there, 0x17 while a method holds it (never here: the
 * scheduler is single threaded), 0 once it is gone */
static int Opcode_Eval_SpcDelete(OpenBGI_t* o, Thread_t* t) // D0 41: id → gone
{
	uint32_t id = Thread_Pop(t);
	Eval0SpcNode_t** link = &o->vm.eval0SpcList;
	Eval0SpcNode_t* dead;
	uint32_t i;
	while(*link && (*link)->id != id)
		link = &(*link)->next;
	if(!*link)
	{
		Thread_Push(t, 1);
		return 0;
	}
	dead = *link;
	*link = dead->next;
	for(i = 0; i < dead->spc->capacity; i++)
	{
		BGI_Free(dead->spc->elems[i].child[0].ids);
		BGI_Free(dead->spc->elems[i].child[1].ids);
	}
	BGI_Free(dead->spc->elems);
	BGI_Free(dead->spc);
	BGI_Free(dead);
	Thread_Push(t, 0);
	return 0;
}

/* "D0 60" (FUN_00482BF0 -> FUN_004A2900 -> FUN_0045D8A0): make the
 * element `idx` of the space: the slot table grows (doubling, to
 * EVAL0_ELEM_MAX) while idx is past its end, then radius (a fixed
 * argument, >= 1) and attr (its low byte nonzero) are checked.  The
 * position is the snapped (x, y, z), the normal the normalised
 * (nx, ny, radius); its zero-length answer is dropped, so the fields
 * stay zeroed in that case.  inflRadius / inflPower start
 * 0xFFFFFFFF (a negative float), both links at -1. */
static int Opcode_Eval_SpcCreateElem(OpenBGI_t* o, Thread_t* t) // D0 60: id, idx, x, y, z, dead, nx, ny, radius, prmC, prmD, attr, prio → code
{
	uint32_t p[12];
	int i;
	uint32_t spcId;
	Eval0SpcNode_t* node;
	uint32_t idx;
	Eval0Spc_t* spc;
	Eval0Elem_t* e;
	float radius;
	for(i = 0; i < 12; i++)
		p[i] = Thread_Pop(t);
	spcId = Thread_Pop(t);
	node = Eval0_FindSpc(o, spcId);
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(0xA0000000));
		return 0;
	}
	idx = p[11];
	if(idx > 0xFFF)
	{
		Thread_Push(t, Eval0_Translate(0xA0000001));
		return 0;
	}
	spc = node->spc;
	while(idx >= spc->capacity && spc->capacity < EVAL0_ELEM_MAX)
	{
		uint32_t newCap = spc->capacity * 2;
		Eval0Elem_t* grown = BGI_Alloc((size_t)newCap * sizeof(Eval0Elem_t));
		memcpy(grown, spc->elems, (size_t)spc->capacity * sizeof(Eval0Elem_t));
		memset(grown + spc->capacity, 0, (size_t)(newCap - spc->capacity) * sizeof(Eval0Elem_t));
		BGI_Free(spc->elems);
		spc->elems = grown;
		spc->capacity = newCap;
	}
	e = Eval0_SpcElem(spc, idx);
	if(!e)
	{
		Thread_Push(t, Eval0_Translate(0xA0000001));
		return 0;
	}
	radius = Eval0_FixedToFloat(p[4]);
	if(radius < 1.0f)
	{
		Thread_Push(t, Eval0_Translate(0xA0000002));
		return 0;
	}
	if((p[1] & 0xFF) == 0)
	{
		Thread_Push(t, Eval0_Translate(0xA0000003));
		return 0;
	}
	memset(e, 0, sizeof *e);
	e->active = 1;
	e->radius = radius;
	e->prmC = Eval0_FloatBits(Eval0_FixedToFloat(p[3]));
	e->prmD = Eval0_FloatBits(Eval0_FixedToFloat(p[2]));
	e->attr = p[1];
	e->priority = (int32_t)p[0];
	e->inflRadius = 0xFFFFFFFF;
	e->inflPower = 0xFFFFFFFF;
	e->parent[0] = e->parent[1] = -1;
	Eval0_SpcSetPos(e, p[10], p[9], p[8]);
	Eval0_SpcSetNormal(e, p[6], p[5], p[4]); // (nx, ny, radius): its answer is dropped
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 61" (FUN_00482D20 -> FUN_004A29B0 -> FUN_0045DAA0) */
static int Opcode_Eval_SpcDeleteElem(OpenBGI_t* o, Thread_t* t) // D0 61: id, idx → code
{
	uint32_t idx = Thread_Pop(t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e = node ? Eval0_SpcElem(node->spc, idx) : NULL;
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(node ? 0xA0000001 : 0xA0000000));
		return 0;
	}
	Eval0_DestroyElement(node->spc, idx);
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 62" (FUN_00482D50 -> FUN_004A29F0 -> FUN_0045DB40): the slots
 * 0 radius, 1 prmC, 2 prmD, 5 inflRadius, 6 inflPower take the
 * operand as fixed 16.16 and keep the float bits; 3 attr and 4
 * priority copy the raw dword; which >= 7 answers 0x13. */
static int Opcode_Eval_SpcSetElemParam(OpenBGI_t* o, Thread_t* t) // D0 62: id, idx, which, val → code
{
	uint32_t val = Thread_Pop(t);
	uint32_t which = Thread_Pop(t);
	uint32_t idx = Thread_Pop(t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e = node ? Eval0_SpcElem(node->spc, idx) : NULL;
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(node ? 0xA0000001 : 0xA0000000));
		return 0;
	}
	switch(which)
	{
	case 0: e->radius = Eval0_FixedToFloat(val); break;
	case 1: e->prmC = Eval0_FloatBits(Eval0_FixedToFloat(val)); break;
	case 2: e->prmD = Eval0_FloatBits(Eval0_FixedToFloat(val)); break;
	case 3: e->attr = val; break;
	case 4: e->priority = (int32_t)val; break;
	case 5: e->inflRadius = Eval0_FloatBits(Eval0_FixedToFloat(val)); break;
	case 6: e->inflPower = Eval0_FloatBits(Eval0_FixedToFloat(val)); break;
	default:
		Thread_Push(t, Eval0_Translate(0xA0000002));
		return 0;
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 63" (FUN_00482DA0 -> FUN_004A2A30 -> FUN_0045DC50): the reader
 * of "D0 62"'s slots, the fixed ones through the FUN_0045D770
 * quantizer */
static int Opcode_Eval_SpcGetElemParam(OpenBGI_t* o, Thread_t* t) // D0 63: id, out, idx, which → code
{
	uint32_t which = Thread_Pop(t);
	uint32_t idx = Thread_Pop(t);
	uint32_t* out = PopPtr(o, t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e = node ? Eval0_SpcElem(node->spc, idx) : NULL;
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(node ? 0xA0000001 : 0xA0000000));
		return 0;
	}
	if(out)
	{
		switch(which)
		{
		case 0: *out = (uint32_t)Eval0_FloatToFixed(e->radius); break;
		case 1: *out = (uint32_t)Eval0_FloatToFixed(Eval0_BitsToFloat(e->prmC)); break;
		case 2: *out = (uint32_t)Eval0_FloatToFixed(Eval0_BitsToFloat(e->prmD)); break;
		case 3: *out = e->attr; break;
		case 4: *out = (uint32_t)e->priority; break;
		case 5: *out = (uint32_t)Eval0_FloatToFixed(Eval0_BitsToFloat(e->inflRadius)); break;
		case 6: *out = (uint32_t)Eval0_FloatToFixed(Eval0_BitsToFloat(e->inflPower)); break;
		default:
			Thread_Push(t, Eval0_Translate(0xA0000002));
			return 0;
		}
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 64" (FUN_00482DF0 -> FUN_004A2A70 -> FUN_0045DD40) */
static int Opcode_Eval_SpcSetElemPos(OpenBGI_t* o, Thread_t* t) // D0 64: id, idx, x, y, z → code
{
	uint32_t z = Thread_Pop(t);
	uint32_t y = Thread_Pop(t);
	uint32_t x = Thread_Pop(t);
	uint32_t idx = Thread_Pop(t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e = node ? Eval0_SpcElem(node->spc, idx) : NULL;
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(node ? 0xA0000001 : 0xA0000000));
		return 0;
	}
	Eval0_SpcSetPos(e, x, y, z);
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 65" (FUN_00482E70 -> FUN_004A2AD0 -> FUN_0045DDF0): *out
 * answers the position's x, y, z as float bits */
static int Opcode_Eval_SpcGetElemPos(OpenBGI_t* o, Thread_t* t) // D0 65: out, id, idx → code
{
	uint32_t idx = Thread_Pop(t);
	uint32_t spcId = Thread_Pop(t);
	uint32_t* out = PopPtr(o, t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e = node ? Eval0_SpcElem(node->spc, idx) : NULL;
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(node ? 0xA0000001 : 0xA0000000));
		return 0;
	}
	if(out)
	{
		out[0] = Eval0_FloatBits(e->pos[0]);
		out[1] = Eval0_FloatBits(e->pos[1]);
		out[2] = Eval0_FloatBits(e->pos[2]);
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 66" (FUN_00482F20 -> FUN_004A2B10 -> FUN_0045DE20): the
 * normalised (x, y, z); a zero length answers 0x13 and leaves the
 * fields, a missing element 0x12 */
static int Opcode_Eval_SpcSetElemNormal(OpenBGI_t* o, Thread_t* t) // D0 66: id, idx, x, y, z → code
{
	uint32_t z = Thread_Pop(t);
	uint32_t y = Thread_Pop(t);
	uint32_t x = Thread_Pop(t);
	uint32_t idx = Thread_Pop(t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e = node ? Eval0_SpcElem(node->spc, idx) : NULL;
	uint32_t hr;
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(node ? 0xA0000001 : 0xA0000000));
		return 0;
	}
	hr = Eval0_SpcSetNormal(e, x, y, z) ? 0 : 0xA0000002;
	Thread_Push(t, Eval0_Translate(hr));
	return 0;
}

/* "D0 67" (FUN_00482FA0 -> FUN_004A2B70 -> FUN_0045DF60): *out
 * answers the normal's x, y, z as float bits */
static int Opcode_Eval_SpcGetElemNormal(OpenBGI_t* o, Thread_t* t) // D0 67: out, id, idx → code
{
	uint32_t idx = Thread_Pop(t);
	uint32_t spcId = Thread_Pop(t);
	uint32_t* out = PopPtr(o, t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e = node ? Eval0_SpcElem(node->spc, idx) : NULL;
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(node ? 0xA0000001 : 0xA0000000));
		return 0;
	}
	if(out)
	{
		out[0] = Eval0_FloatBits(e->normal[0]);
		out[1] = Eval0_FloatBits(e->normal[1]);
		out[2] = Eval0_FloatBits(e->normal[2]);
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 68" (FUN_00483050 -> FUN_004A2BB0 -> FUN_0045DF90): link the
 * element to the parent of the link slot `slot` (0 or 1); parent -1
 * detaches it.  A missing parent answers 0x12. */
static int Opcode_Eval_SpcLinkParent(OpenBGI_t* o, Thread_t* t) // D0 68: id, idx, slot, parent → code
{
	uint32_t parent = Thread_Pop(t);
	uint32_t slot = Thread_Pop(t);
	uint32_t idx = Thread_Pop(t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e;
	Eval0Elem_t* pe;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(0xA0000000));
		return 0;
	}
	if(slot >= 2)
	{
		Thread_Push(t, Eval0_Translate(0xA0000005));
		return 0;
	}
	e = Eval0_SpcElem(node->spc, idx);
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(0xA0000001));
		return 0;
	}
	Eval0_DetachParent(node->spc, idx, (int)slot);
	if((int32_t)parent != -1)
	{
		pe = Eval0_SpcElem(node->spc, parent);
		if(!pe || !pe->active)
		{
			Thread_Push(t, Eval0_Translate(0xA0000001));
			return 0;
		}
		if(pe->child[slot].count >= pe->child[slot].cap)
		{
			int32_t newCap = pe->child[slot].cap ? pe->child[slot].cap * 2 : 0x40;
			int32_t* grown = BGI_Alloc((size_t)newCap * sizeof(int32_t));
			memcpy(grown, pe->child[slot].ids, (size_t)pe->child[slot].count * sizeof(int32_t));
			memset(grown + pe->child[slot].count, 0,
				(size_t)(newCap - pe->child[slot].count) * sizeof(int32_t));
			BGI_Free(pe->child[slot].ids);
			pe->child[slot].ids = grown;
			pe->child[slot].cap = newCap;
		}
		pe->child[slot].ids[pe->child[slot].count++] = (int32_t)idx;
		e->parent[slot] = (int32_t)parent;
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 69" (FUN_004830A0 -> FUN_004A2BF0 -> FUN_0045E160): *out
 * answers the parent of the link slot, -1 when there is none */
static int Opcode_Eval_SpcGetParent(OpenBGI_t* o, Thread_t* t) // D0 69: id, out, idx, slot → code
{
	uint32_t slot = Thread_Pop(t);
	uint32_t idx = Thread_Pop(t);
	uint32_t* out = PopPtr(o, t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(0xA0000000));
		return 0;
	}
	if(slot >= 2)
	{
		Thread_Push(t, Eval0_Translate(0xA0000005));
		return 0;
	}
	e = Eval0_SpcElem(node->spc, idx);
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(0xA0000001));
		return 0;
	}
	if(out)
		*out = (uint32_t)e->parent[slot];
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 6A" (FUN_004830F0 -> FUN_004A2C30 -> FUN_0045E1B0): *buf
 * answers the live child ids of the link slot, *outN their count */
static int Opcode_Eval_SpcGetChildren(OpenBGI_t* o, Thread_t* t) // D0 6A: id, buf, outN, idx, slot → code
{
	uint32_t slot = Thread_Pop(t);
	uint32_t idx = Thread_Pop(t);
	uint32_t* outN = PopPtr(o, t);
	uint32_t* buf = PopPtr(o, t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e;
	uint32_t n;
	int32_t i;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(0xA0000000));
		return 0;
	}
	if(slot >= 2)
	{
		Thread_Push(t, Eval0_Translate(0xA0000005));
		return 0;
	}
	e = Eval0_SpcElem(node->spc, idx);
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(0xA0000001));
		return 0;
	}
	if(buf && outN)
	{
		n = 0;
		for(i = 0; i < e->child[slot].count; i++)
		{
			if(e->child[slot].ids[i] != -1)
				buf[n++] = (uint32_t)e->child[slot].ids[i];
		}
		*outN = n;
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 70" (FUN_00483150 -> FUN_004A2C80 -> FUN_0045EC70): the
 * capsule walk from the element to the point: another element blocks
 * it when the radii sum reaches it and its priority lets it (a
 * lower one does not block); *that* answers 8 through the
 * translator, a clear walk the plain 0.  The two leading words are
 * the original's mask and flag, which the walk reads through the
 * renderer and are not read here. */
static int Opcode_Eval_SpcCheckPath(OpenBGI_t* o, Thread_t* t) // D0 70: id, idx, fz, fy, fx, b, a → code
{
	uint32_t a = Thread_Pop(t);
	uint32_t b = Thread_Pop(t);
	uint32_t fz = Thread_Pop(t);
	uint32_t fy = Thread_Pop(t);
	uint32_t fx = Thread_Pop(t);
	uint32_t idx = Thread_Pop(t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e = node ? Eval0_SpcElem(node->spc, idx) : NULL;
	float target[4];
	float radius;
	uint32_t i, blocked = 0;
	(void)a;
	(void)b;
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(node ? 0xA0000001 : 0xA0000000));
		return 0;
	}
	target[0] = Eval0_FixedToFloat(fx);
	target[1] = Eval0_FixedToFloat(fy);
	target[2] = Eval0_FixedToFloat(fz);
	target[3] = 0.0f;
	radius = e->radius;
	for(i = 0; i < node->spc->capacity && !blocked; i++)
	{
		Eval0Elem_t* other = &node->spc->elems[i];
		float rr;
		if(!other->active || (int32_t)i == (int32_t)idx)
			continue;
		if((other->attr ^ e->attr) & 0x300)
			continue;
		if((float)other->priority <= radius)
			continue; // a low-priority obstacle does not block
		rr = radius + other->radius;
		if(Eval0_Dist2(target, other->pos) < rr * rr)
			blocked = 1;
	}
	Thread_Push(t, Eval0_Translate(blocked ? 0xA0000004 : 0));
	return 0;
}

/* "D0 71" (FUN_004831F0 -> FUN_004A2CE0 -> FUN_0045ECD0 ->
 * FUN_0045F7F0): the line of sight from the element toward the
 * point, flag-gated between the plain reach test and the two
 * radius-offset capsule edges; *ids answers the blockers' indexes
 * and *count their number.  The push is the translated bool: 0x1D
 * clear, 0 blocked; a missing element answers 0x12, a missing space
 * 1. */
static int Opcode_Eval_SpcCheckLos(OpenBGI_t* o, Thread_t* t) // D0 71: count, ids, id, idx, fx, fy, fz, mask, flag → code
{
	uint32_t flag = Thread_Pop(t);
	uint32_t mask = Thread_Pop(t);
	float to[4];
	uint32_t idx, spcId, i, blocked = 0;
	uint32_t* outIds;
	uint32_t* outCount;
	Eval0SpcNode_t* node;
	Eval0Elem_t* from;
	to[0] = Eval0_FixedToFloat(Thread_Pop(t));
	to[1] = Eval0_FixedToFloat(Thread_Pop(t));
	to[2] = Eval0_FixedToFloat(Thread_Pop(t));
	to[3] = 0.0f;
	idx = Thread_Pop(t);
	spcId = Thread_Pop(t);
	outIds = PopPtr(o, t);
	outCount = PopPtr(o, t);
	node = Eval0_FindSpc(o, spcId);
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(0xA0000000));
		return 0;
	}
	if(idx >= node->spc->capacity || !node->spc->elems[idx].active)
	{
		Thread_Push(t, Eval0_Translate(0xA0000001));
		return 0;
	}
	from = &node->spc->elems[idx];
	if(memcmp(from->pos, to, sizeof to) != 0)
	{
		uint32_t mask2 = ((mask & 0xFF) == 0) ? (mask | 0xFF) : mask;
		uint32_t mask200 = mask & 0x200;
		float dx = to[0] - from->pos[0];
		float dy = to[1] - from->pos[1];
		float plen = sqrtf(dx * dx + dy * dy);
		float ox = 0.0f, oy = 0.0f;
		float e0a[3], e0b[3], e1a[3], e1b[3];
		if(plen > 0.0f)
		{
			ox = -dy / plen * from->radius;
			oy = dx / plen * from->radius;
		}
		e0a[0] = from->pos[0] + ox, e0a[1] = from->pos[1] + oy, e0a[2] = from->pos[2];
		e0b[0] = to[0] + ox, e0b[1] = to[1] + oy, e0b[2] = to[2];
		e1a[0] = from->pos[0] - ox, e1a[1] = from->pos[1] - oy, e1a[2] = from->pos[2];
		e1b[0] = to[0] - ox, e1b[1] = to[1] - oy, e1b[2] = to[2];
		for(i = 0; i < node->spc->capacity; i++)
		{
			Eval0Elem_t* other = &node->spc->elems[i];
			float rsum, rsum2, d2f, d2t;
			int isBlocked;
			if(i == idx || !other->active)
				continue;
			if(!Eval0_LosClassOk(mask2, mask200, other->attr))
				continue;
			rsum = from->radius + other->radius;
			rsum2 = rsum * rsum;
			d2f = Eval0_Dist2(from->pos, other->pos);
			d2t = Eval0_Dist2(to, other->pos);
			if(rsum2 <= d2t && rsum2 <= d2f && flag)
				/* the fine test: blocked only when both offset edges are covered */
				isBlocked = Eval0_LosEdgeBlocked(e0a, e0b, other) &&
					Eval0_LosEdgeBlocked(e1a, e1b, other);
			else
				isBlocked = (rsum2 <= d2f) || (from->priority <= other->priority);
			if(!isBlocked)
				continue;
			if(outIds)
				outIds[blocked] = i;
			blocked++;
		}
	}
	if(outCount)
		*outCount = blocked;
	Thread_Push(t, Eval0_Translate(blocked == 0 ? 1 : 0));
	return 0;
}

/* "D0 72" (FUN_004832B0 -> FUN_004A2D50 -> FUN_0045ED40): the A*
 * over the octile grid; without the renderer's obstacle view the
 * direct two-point path is what *path answers, *outN its length 2 */
static int Opcode_Eval_SpcComputeRoute(OpenBGI_t* o, Thread_t* t) // D0 72: id, path, outN, idxA, idxB, f1, f2, a, b, c, d → code
{
	uint32_t p[7];
	int i;
	uint32_t idxA;
	uint32_t* outN;
	uint32_t* path;
	uint32_t spcId;
	Eval0SpcNode_t* node;
	Eval0Elem_t *ea, *eb;
	for(i = 0; i < 7; i++)
		p[i] = Thread_Pop(t);
	idxA = Thread_Pop(t);
	outN = PopPtr(o, t);
	path = PopPtr(o, t);
	spcId = Thread_Pop(t);
	node = Eval0_FindSpc(o, spcId);
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(0xA0000000));
		return 0;
	}
	ea = Eval0_SpcElem(node->spc, idxA);
	eb = Eval0_SpcElem(node->spc, p[6]);
	if(!ea || !ea->active || !eb || !eb->active)
	{
		Thread_Push(t, Eval0_Translate(0xA0000001));
		return 0;
	}
	if(path && outN)
	{
		path[0] = idxA;
		path[1] = p[6];
		*outN = 2;
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 74" (FUN_00483370 -> FUN_004A2DC0 -> FUN_0045F430): the
 * elements of the class `mask` within elems[idx]'s prmD query
 * radius; *buf answers their indexes, *outN their count */
static int Opcode_Eval_SpcQueryNear(OpenBGI_t* o, Thread_t* t) // D0 74: id, buf, outN, idx, mask → code
{
	uint32_t mask = Thread_Pop(t);
	uint32_t idx = Thread_Pop(t);
	uint32_t* outN = PopPtr(o, t);
	uint32_t* buf = PopPtr(o, t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e = node ? Eval0_SpcElem(node->spc, idx) : NULL;
	float qradius;
	uint32_t i, n = 0;
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(node ? 0xA0000001 : 0xA0000000));
		return 0;
	}
	qradius = Eval0_BitsToFloat(e->prmD);
	for(i = 0; i < node->spc->capacity; i++)
	{
		Eval0Elem_t* other = &node->spc->elems[i];
		float r;
		if((int32_t)i == (int32_t)idx || !Eval0_ElemMatches(other, mask))
			continue;
		r = qradius + other->radius;
		if(Eval0_Dist2(e->pos, other->pos) < r * r)
		{
			if(buf)
				buf[n] = i;
			n++;
		}
	}
	if(outN)
		*outN = n;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 75" (FUN_004833D0 -> FUN_004A2E10 -> FUN_0045F480): the near
 * query at the point (fx, fy); the radius word is read through the
 * renderer there, here the element's prmD stands for it as in
 * "D0 74".  The anchor element itself is optional: an out-of-range
 * index only drops the radius to 0, the sweep runs regardless. */
static int Opcode_Eval_SpcQueryNearAt(OpenBGI_t* o, Thread_t* t) // D0 75: id, buf, outN, radius, fz, fy, fx, idx, mask → code
{
	uint32_t mask = Thread_Pop(t);
	uint32_t idx = Thread_Pop(t);
	uint32_t fx = Thread_Pop(t);
	uint32_t fy = Thread_Pop(t);
	uint32_t fz = Thread_Pop(t);
	uint32_t radiusWord = Thread_Pop(t);
	uint32_t* outN = PopPtr(o, t);
	uint32_t* buf = PopPtr(o, t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e;
	float point[4];
	float radius;
	uint32_t i, n = 0;
	(void)radiusWord;
	(void)fz;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(0xA0000000));
		return 0;
	}
	e = Eval0_SpcElem(node->spc, idx);
	point[0] = Eval0_FixedToFloat(fx);
	point[1] = Eval0_FixedToFloat(fy);
	point[2] = 0.0f;
	point[3] = 0.0f;
	radius = e ? Eval0_BitsToFloat(e->prmD) : 0.0f;
	for(i = 0; i < node->spc->capacity; i++)
	{
		Eval0Elem_t* other = &node->spc->elems[i];
		float r;
		if((int32_t)i == (int32_t)idx || !Eval0_ElemMatches(other, mask))
			continue;
		r = radius + other->radius;
		if(Eval0_Dist2(point, other->pos) < r * r)
		{
			if(buf)
				buf[n] = i;
			n++;
		}
	}
	if(outN)
		*outN = n;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 78" (FUN_004834A0 -> FUN_004A2E90 -> FUN_0045F4D0): the
 * elements of the class `mask` as {id, dx, dy, dz, 0} quintuples,
 * nearest first; *outN answers their count */
typedef struct Eval0SortItem
{
	float dist;
	uint32_t id;
	float delta[4];
} Eval0SortItem_t;

static int Eval0_SortItemCmp(const void* pa, const void* pb)
{
	const Eval0SortItem_t* a = (const Eval0SortItem_t*)pa;
	const Eval0SortItem_t* b = (const Eval0SortItem_t*)pb;
	if(a->dist < b->dist)
		return -1;
	if(a->dist > b->dist)
		return 1;
	return 0;
}

static int Opcode_Eval_SpcSortByDistance(OpenBGI_t* o, Thread_t* t) // D0 78: id, buf, outN, idx, mask → code
{
	uint32_t mask = Thread_Pop(t);
	uint32_t idx = Thread_Pop(t);
	uint32_t* outN = PopPtr(o, t);
	uint32_t* buf = PopPtr(o, t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e = node ? Eval0_SpcElem(node->spc, idx) : NULL;
	Eval0SortItem_t* items;
	uint32_t i, n = 0;
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(node ? 0xA0000001 : 0xA0000000));
		return 0;
	}
	items = BGI_Alloc(sizeof(Eval0SortItem_t) * (node->spc->capacity ? node->spc->capacity : 1));
	for(i = 0; i < node->spc->capacity; i++)
	{
		Eval0Elem_t* other = &node->spc->elems[i];
		if((int32_t)i == (int32_t)idx || !Eval0_ElemMatches(other, mask))
			continue;
		items[n].dist = sqrtf(Eval0_Dist2(e->pos, other->pos));
		items[n].id = i;
		items[n].delta[0] = other->pos[0] - e->pos[0];
		items[n].delta[1] = other->pos[1] - e->pos[1];
		items[n].delta[2] = other->pos[2] - e->pos[2];
		items[n].delta[3] = 0.0f;
		n++;
	}
	qsort(items, n, sizeof(Eval0SortItem_t), Eval0_SortItemCmp);
	if(buf)
	{
		for(i = 0; i < n; i++)
		{
			uint32_t* q = &buf[i * 5];
			q[0] = items[i].id;
			q[1] = Eval0_FloatBits(items[i].delta[0]);
			q[2] = Eval0_FloatBits(items[i].delta[1]);
			q[3] = Eval0_FloatBits(items[i].delta[2]);
			q[4] = Eval0_FloatBits(items[i].delta[3]);
		}
	}
	if(outN)
		*outN = n;
	BGI_Free(items);
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 79" (FUN_00483500 -> FUN_004A2EE0 -> FUN_0045F660): *out
 * answers idxB and the position delta B - A as float bits */
static int Opcode_Eval_SpcGetDelta(OpenBGI_t* o, Thread_t* t) // D0 79: id, out, idxA, idxB → code
{
	uint32_t idxB = Thread_Pop(t);
	uint32_t idxA = Thread_Pop(t);
	uint32_t* out = PopPtr(o, t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t *ea, *eb;
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(0xA0000000));
		return 0;
	}
	ea = Eval0_SpcElem(node->spc, idxA);
	eb = Eval0_SpcElem(node->spc, idxB);
	if(!ea || !ea->active || !eb || !eb->active)
	{
		Thread_Push(t, Eval0_Translate(0xA0000001));
		return 0;
	}
	if(out)
	{
		out[0] = idxB;
		out[1] = Eval0_FloatBits(eb->pos[0] - ea->pos[0]);
		out[2] = Eval0_FloatBits(eb->pos[1] - ea->pos[1]);
		out[3] = Eval0_FloatBits(eb->pos[2] - ea->pos[2]);
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 7A" (FUN_00483550 -> FUN_004A2F20 -> FUN_0045F700): *out
 * answers -1 and the point - position delta as float bits */
static int Opcode_Eval_SpcDirFromPoint(OpenBGI_t* o, Thread_t* t) // D0 7A: id, out, idx, fx, fy, fz → code
{
	uint32_t fz = Thread_Pop(t);
	uint32_t fy = Thread_Pop(t);
	uint32_t fx = Thread_Pop(t);
	uint32_t idx = Thread_Pop(t);
	uint32_t* out = PopPtr(o, t);
	uint32_t spcId = Thread_Pop(t);
	Eval0SpcNode_t* node = Eval0_FindSpc(o, spcId);
	Eval0Elem_t* e = node ? Eval0_SpcElem(node->spc, idx) : NULL;
	if(!e || !e->active)
	{
		Thread_Push(t, Eval0_Translate(node ? 0xA0000001 : 0xA0000000));
		return 0;
	}
	if(out)
	{
		out[0] = 0xFFFFFFFF;
		out[1] = Eval0_FloatBits(Eval0_FixedToFloat(fx) - e->pos[0]);
		out[2] = Eval0_FloatBits(Eval0_FixedToFloat(fy) - e->pos[1]);
		out[3] = Eval0_FloatBits(Eval0_FixedToFloat(fz) - e->pos[2]);
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 7B" (FUN_004835E0 -> FUN_004A2F80 -> FUN_0045E230 ->
 * FUN_0045E2A0): the focus position - the peak of the elements'
 * influence over a cols x rows cell grid, refined over a refine x
 * refine sub-grid of the winning cell (the (radius - dist) / 3 +
 * 2/3 falloff), answering (x, y) snapped to fixed 16.16 in *out.
 * Errors: 1 a missing space, 0x18 sync == 0, 0x19 cellSize == 0,
 * 0x1A an empty grid, 0x1B refine == 0, 0x1C no positive cell. */
static int Opcode_Eval_SpcGetFocusPos(OpenBGI_t* o, Thread_t* t) // D0 7B: out, id, dead, dead, dead, cell, cols, rows, dead, refine, sync, skip, alpha → code
{
	uint32_t alphaRaw = Thread_Pop(t);
	uint32_t skipIdx = Thread_Pop(t);
	uint32_t sync = Thread_Pop(t);
	uint32_t refine = Thread_Pop(t);
	uint32_t cellIn, rows, cols, spcId;
	uint32_t* out;
	uint32_t i;
	Eval0SpcNode_t* node;
	uint32_t alpha;
	float cell, halfX, halfY, invCell;
	double* grid;
	uint32_t* cellIdx;
	uint8_t* hasIdx;
	Thread_Pop(t); // not read by the port
	rows = Thread_Pop(t);
	cols = Thread_Pop(t);
	cellIn = Thread_Pop(t);
	Thread_Pop(t);
	Thread_Pop(t);
	Thread_Pop(t);
	spcId = Thread_Pop(t);
	out = PopPtr(o, t);
	node = Eval0_FindSpc(o, spcId);
	if(!node)
	{
		Thread_Push(t, Eval0_Translate(0xA0000000));
		return 0;
	}
	if(sync == 0)
	{
		Thread_Push(t, Eval0_Translate(0xA0000007));
		return 0;
	}
	if(cellIn == 0)
	{
		Thread_Push(t, Eval0_Translate(0xA0000008));
		return 0;
	}
	if(cols == 0 || rows == 0)
	{
		Thread_Push(t, Eval0_Translate(0xA0000009));
		return 0;
	}
	if(refine == 0)
	{
		Thread_Push(t, Eval0_Translate(0xA000000A));
		return 0;
	}
	alpha = (alphaRaw & 0xFF) ? (alphaRaw & 0xFF) : 0xFF;
	cell = (float)cellIn + 0.5f; // the original's +0.5 rounding table
	halfX = ((float)cols + 0.5f) * cell * 0.5f;
	halfY = ((float)rows + 0.5f) * cell * 0.5f;
	invCell = 1.0f / cell;
	grid = BGI_Alloc((size_t)cols * rows * sizeof(double));
	memset(grid, 0, (size_t)cols * rows * sizeof(double));
	cellIdx = BGI_Alloc(node->spc->capacity * 4);
	memset(cellIdx, 0, node->spc->capacity * 4);
	hasIdx = BGI_Alloc(node->spc->capacity);
	memset(hasIdx, 0, node->spc->capacity);
	for(i = 0; i < node->spc->capacity; i++)
	{
		Eval0Elem_t* e = &node->spc->elems[i];
		int cx, cy;
		uint32_t li;
		if(!e->active || i == skipIdx)
			continue;
		if(!(e->attr & alpha))
			continue;
		cx = (int)((e->pos[0] + halfX) * invCell);
		cy = (int)((e->pos[1] + halfY) * invCell);
		if(cx < 0 || (uint32_t)cx >= cols || cy < 0 || (uint32_t)cy >= rows)
			continue;
		li = (uint32_t)cy * cols + (uint32_t)cx;
		grid[li] += (double)Eval0_BitsToFloat(e->inflPower);
		cellIdx[i] = li;
		hasIdx[i] = 1;
	}
	{
		int winX = -1, winY = -1, found = 1;
		uint32_t x, y;
		double best = 0.0, winScore = 0.0;
		double wx = 0.0, wy = 0.0;
		/* the peak cell; ties go to the better plus-shaped neighbourhood */
		for(y = 0; y < rows; y++)
		{
			for(x = 0; x < cols; x++)
			{
				double v = grid[y * cols + x];
				double score;
				if(v <= 0.0)
					continue;
				score = v
					+ Eval0_GridNeighbor(grid, cols, rows, x, y - 1)
					+ Eval0_GridNeighbor(grid, cols, rows, x, y + 1)
					+ Eval0_GridNeighbor(grid, cols, rows, x - 1, y)
					+ Eval0_GridNeighbor(grid, cols, rows, x + 1, y);
				if(v > best || (v == best && score > winScore))
				{
					best = v;
					winScore = score;
					winX = (int)x;
					winY = (int)y;
				}
			}
		}
		if(winX < 0)
		{
			found = 0;
		}
		else
		{
			/* the anchor: the winning cell's origin plus half the refined
			 * cell, less the half extents (the world origin is the grid
			 * centre) */
			float cellR = cell / ((float)refine + 0.5f);
			wx = (double)((float)winX * cell + cellR * 0.5f) - (double)halfX;
			wy = (double)((float)winY * cell + cellR * 0.5f) - (double)halfY;
			if(refine >= 2)
			{
				double* rgrid = BGI_Alloc((size_t)refine * refine * sizeof(double));
				memset(rgrid, 0, (size_t)refine * refine * sizeof(double));
				{
					uint32_t win = (uint32_t)winY * cols + (uint32_t)winX;
					for(i = 0; i < node->spc->capacity; i++)
					{
						Eval0Elem_t* e;
						float radius, strength;
						uint32_t gx, gy;
						uint32_t li;
						if(!hasIdx[i])
							continue;
						li = cellIdx[i];
						if(!(li == win || li + 1 == win || win + 1 == li ||
							li + cols == win || win + cols == li))
							continue; // only the neighbourhood of the winner
						e = &node->spc->elems[i];
						radius = Eval0_BitsToFloat(e->inflRadius);
						strength = Eval0_BitsToFloat(e->inflPower);
						for(gy = 0; gy < refine; gy++)
						{
							for(gx = 0; gx < refine; gx++)
							{
								float sx = (float)wx + (float)gx * cellR;
								float sy = (float)wy + (float)gy * cellR;
								float ddx = e->pos[0] - sx;
								float ddy = e->pos[1] - sy;
								float dist = sqrtf(ddx * ddx + ddy * ddy);
								if(dist > radius)
									continue;
								rgrid[gy * refine + gx] += (double)(
									(radius - dist) * strength * (1.0f / 3.0f) / radius +
									strength * (2.0f / 3.0f));
							}
						}
					}
				}
				{
					int rX = -1, rY = -1;
					double rBest = 0.0, rScore = 0.0;
					uint32_t x, y;
					for(y = 0; y < refine; y++)
					{
						for(x = 0; x < refine; x++)
						{
							double v = rgrid[y * refine + x];
							double score;
							if(v <= 0.0)
								continue;
							score = v
								+ Eval0_GridNeighbor(rgrid, refine, refine, x, y - 1)
								+ Eval0_GridNeighbor(rgrid, refine, refine, x, y + 1)
								+ Eval0_GridNeighbor(rgrid, refine, refine, x - 1, y)
								+ Eval0_GridNeighbor(rgrid, refine, refine, x + 1, y);
							if(v > rBest || (v == rBest && score > rScore))
							{
								rBest = v;
								rScore = score;
								rX = (int)x;
								rY = (int)y;
							}
						}
					}
					if(rX < 0)
						found = 0;
					else
					{
						wx += (double)((float)rX * cellR);
						wy += (double)((float)rY * cellR);
					}
				}
				BGI_Free(rgrid);
			}
		}
		BGI_Free(grid);
		BGI_Free(cellIdx);
		BGI_Free(hasIdx);
		if(!found)
		{
			Thread_Push(t, Eval0_Translate(0xA000000B));
			return 0;
		}
		if(out)
		{
			out[0] = Eval0_Fixed16Snap(wx * 65536.0);
			out[1] = Eval0_Fixed16Snap(wy * 65536.0);
			out[2] = 0;
			out[3] = 0;
		}
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

// ---- the render jobs ("D0 80..8E") ------------------------------------------

/* "D0 80" (FUN_004836A0 -> FUN_004A3100): make a worker and answer
 * its id in *ptr; the stub pushes nothing (and drops the worker's
 * own failure answer 0xD - the worker here cannot fail to start). */
static int Opcode_Eval_JobCreate(OpenBGI_t* o, Thread_t* t) // D0 80: ptr → (nothing)
{
	uint32_t* out = PopPtr(o, t);
	Eval0Job_t* job = BGI_Alloc(sizeof *job);
	memset(job, 0, sizeof *job);
	o->vm.eval0JobCounter++;
	job->id = o->vm.eval0JobCounter;
	job->state = 0;
	job->result = 0;    // the idle sentinel appears once a result was read
	job->next = o->vm.eval0JobList;
	o->vm.eval0JobList = job;
	if(out)
		*out = job->id;
	return 0;
}

/* "D0 81" (FUN_004836C0 -> FUN_004A3230): drop the worker; 1 when
 * it was not there, 0 once it is gone */
static int Opcode_Eval_JobDelete(OpenBGI_t* o, Thread_t* t) // D0 81: id → gone
{
	uint32_t id = Thread_Pop(t);
	Eval0Job_t** link = &o->vm.eval0JobList;
	Eval0Job_t* dead;
	while(*link && (*link)->id != id)
		link = &(*link)->next;
	if(!*link)
	{
		Thread_Push(t, 1);
		return 0;
	}
	dead = *link;
	*link = dead->next;
	BGI_Free(dead->blocks);
	BGI_Free(dead);
	Thread_Push(t, 0);
	return 0;
}

/* "D0 84" (FUN_004836E0 -> FUN_004A33F0 -> FUN_00461220): the
 * per-job render parameter, a positive one; 1 names no job, 0xE a
 * busy one, 0x10 a bad parameter */
static int Opcode_Eval_JobExec(OpenBGI_t* o, Thread_t* t) // D0 84: id, param → code
{
	int32_t param = (int32_t)Thread_Pop(t);
	uint32_t jobId = Thread_Pop(t);
	Eval0Job_t* job = Eval0_FindJob(o, jobId);
	if(!job)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if(job->state != 0)
	{
		Thread_Push(t, 0xE);
		return 0;
	}
	if(param <= 0)
	{
		Thread_Push(t, Eval0_Translate(0x90000002));
		return 0;
	}
	job->execParam = param;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 87" (FUN_00483710 -> FUN_004A3390): read the job's result
 * once; *out answers it, the idle sentinel goes back in; 1 names no
 * job, 0xE a busy one, 0 when it was read */
static int Opcode_Eval_JobGetResult(OpenBGI_t* o, Thread_t* t) // D0 87: out, id → code
{
	uint32_t jobId = Thread_Pop(t);
	uint32_t* out = PopPtr(o, t);
	Eval0Job_t* job = Eval0_FindJob(o, jobId);
	if(!job)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if(job->state != 0)
	{
		Thread_Push(t, 0xE);
		return 0;
	}
	if(out)
		*out = (uint32_t)job->result;
	job->result = (int)0xFFFF0000;
	Thread_Push(t, 0);
	return 0;
}

/* "D0 88" (FUN_00483740 -> FUN_004A3450 -> FUN_00461240): stream
 * `count` field blocks (0x20D dwords each) from the script buffer
 * into the job's store and bind the field.  Sync rejects a count
 * outside 1..0x3F with 0x10; async takes any count and completes
 * with the 0x10 result.  1 names no job, 0xE a busy one. */
static int Opcode_Eval_JobSubmitField(OpenBGI_t* o, Thread_t* t) // D0 88: id, fld, count, buf, async → code
{
	uint32_t async = Thread_Pop(t);
	uint32_t* buf = PopPtr(o, t);
	uint32_t count = Thread_Pop(t);
	uint32_t fldId = Thread_Pop(t);
	uint32_t jobId = Thread_Pop(t);
	Eval0Job_t* job = Eval0_FindJob(o, jobId);
	int valid = (count >= 1 && count <= 0x3F);
	if(!job)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if(job->state != 0)
	{
		Thread_Push(t, 0xE);
		return 0;
	}
	if(!async && !valid)
	{
		Thread_Push(t, Eval0_Translate(0x90000002));
		return 0;
	}
	if(valid && buf)
	{
		uint32_t* blocks = BGI_Alloc((size_t)count * EVAL0_JOB_BLOCK_DWORDS * 4);
		memcpy(blocks, buf, (size_t)count * EVAL0_JOB_BLOCK_DWORDS * 4);
		BGI_Free(job->blocks);
		job->blocks = blocks;
		job->blockCount = count;
	}
	job->fldId = fldId; // the field the worker binds
	job->result = valid ? 0 : (int)Eval0_Translate(0x90000002);
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 8A" (FUN_004837A0 -> FUN_004A3720 -> FUN_00461750): the
 * entry walk over the submitted field's block, answered inline: a
 * block index past the stream completes with 0x11, anything else
 * with an empty entry list (the walk needs the renderer).  1 names
 * no job, 0xE a busy one. */
static int Opcode_Eval_JobSubmitCmd2(OpenBGI_t* o, Thread_t* t) // D0 8A: entries, count, id, block, max → code
{
	Thread_Pop(t); // the worker's count bound; the walk is inline
	{
		uint32_t blockIdx = Thread_Pop(t);
		uint32_t jobId = Thread_Pop(t);
		uint32_t* countOut = PopPtr(o, t);
		PopPtr(o, t); // the entries out: the walk answers none
		Eval0Job_t* job = Eval0_FindJob(o, jobId);
		if(!job)
		{
			Thread_Push(t, 1);
			return 0;
		}
		if(job->state != 0)
		{
			Thread_Push(t, 0xE);
			return 0;
		}
		if(blockIdx >= job->blockCount)
			job->result = (int)Eval0_Translate(0x90000003);
		else
		{
			if(countOut)
				*countOut = 0;
			job->result = 0;
		}
	}
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 8C" (FUN_00483800 -> FUN_004A3560 -> FUN_004613B0): rebind
 * the job's source field; the original rebuilds the renderer's view
 * and always answers success.  1 names no job, 0xE a busy one. */
static int Opcode_Eval_JobRefresh(OpenBGI_t* o, Thread_t* t) // D0 8C: id, fld → code
{
	uint32_t fldId = Thread_Pop(t);
	uint32_t jobId = Thread_Pop(t);
	Eval0Job_t* job = Eval0_FindJob(o, jobId);
	if(!job)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if(job->state != 0)
	{
		Thread_Push(t, 0xE);
		return 0;
	}
	job->fldId = fldId;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 8D" (FUN_00483830 -> FUN_004A35D0 -> FUN_004613F0): overwrite
 * the stream's block `param` from the script buffer; a param past
 * the stream answers 0x11 at once when sync, deferred to the
 * result when async.  1 names no job, 0xE a busy one. */
static int Opcode_Eval_JobSubmitBuf(OpenBGI_t* o, Thread_t* t) // D0 8D: id, param, buf, flag, async → code
{
	uint32_t async = Thread_Pop(t);
	Thread_Pop(t); // the renderer's flag
	uint32_t* buf = PopPtr(o, t);
	uint32_t param = Thread_Pop(t);
	uint32_t jobId = Thread_Pop(t);
	Eval0Job_t* job = Eval0_FindJob(o, jobId);
	if(!job)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if(job->state != 0)
	{
		Thread_Push(t, 0xE);
		return 0;
	}
	if(param >= job->blockCount)
	{
		if(!async)
		{
			Thread_Push(t, Eval0_Translate(0x90000003));
			return 0;
		}
		job->result = (int)Eval0_Translate(0x90000003);
		Thread_Push(t, Eval0_Translate(0));
		return 0;
	}
	if(buf)
		memcpy(job->blocks + (size_t)param * EVAL0_JOB_BLOCK_DWORDS, buf,
			EVAL0_JOB_BLOCK_DWORDS * 4);
	job->result = 0;
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

/* "D0 8E" (FUN_00483890 -> FUN_004A36B0 -> FUN_00461710): copy the
 * stream's block `param` out to the script buffer; a param past the
 * stream answers 0x11.  1 names no job, 0xE a busy one. */
static int Opcode_Eval_JobQueryBlock(OpenBGI_t* o, Thread_t* t) // D0 8E: out, id, param → code
{
	uint32_t param = Thread_Pop(t);
	uint32_t jobId = Thread_Pop(t);
	uint32_t* out = PopPtr(o, t);
	Eval0Job_t* job = Eval0_FindJob(o, jobId);
	if(!job)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if(job->state != 0)
	{
		Thread_Push(t, 0xE);
		return 0;
	}
	if(param >= job->blockCount)
	{
		Thread_Push(t, Eval0_Translate(0x90000003));
		return 0;
	}
	if(out)
		memcpy(out, job->blocks + (size_t)param * EVAL0_JOB_BLOCK_DWORDS,
			EVAL0_JOB_BLOCK_DWORDS * 4);
	Thread_Push(t, Eval0_Translate(0));
	return 0;
}

// ---- the world-map handlers ("D0 C0..C8", 1.685) ------------------------------

/* Aokana's line gives Eval0 a graph store behind "D0 C0..C8".  The
 * registry is process-lived - a linked list standing in for the
 * original's id map at DAT_14027cbf8, the ids come from the
 * pre-increment counter of FUN_1400fc030 and never recycle, and there
 * is deliberately no Eval0_FreeAll hook (the original keeps its maps
 * for the process lifetime too).  The handlers map their delegate's
 * HRESULT inline: each stub (0x1400d1fd0..0x1400d2444) carries its
 * own small table, which is NOT the FUN_004A1FA0 translator and must
 * not go through Eval0_Translate. */

typedef struct Eval0WorldEdge {
	uint32_t dest;             // the edge's key: the destination node
	uint32_t modeMask;         // bit k set: modeCosts[k] answers mode k
	float baseCost;           // the cost when the mode has no entry
	float modeCosts[0x20];    // the "D0 C6" mode table, keys < kind
	struct Eval0WorldEdge* next;
} Eval0WorldEdge_t;

typedef struct Eval0WorldNode {
	float pos[4];             // the "D0 C4" position, 16.16 as floats
	Eval0WorldEdge_t* edges;  // ascending by dest, the map's key order
} Eval0WorldNode_t;

typedef struct Eval0WorldMap {
	uint32_t id;
	uint32_t count;            // 0 until a "D0 C0" / "D0 C2" validates
	uint32_t kind;            // the mode-key ceiling of the edges
	Eval0WorldNode_t** nodes;
	struct Eval0WorldMap* next;
} Eval0WorldMap_t;

static Eval0WorldMap_t* s_worldMaps;
static uint32_t s_worldMapCounter;

static Eval0WorldMap_t* Eval0_FindWorldMap(uint32_t id)
{
	Eval0WorldMap_t* m;
	for(m = s_worldMaps; m; m = m->next)
		if(m->id == id)
			return m;
	return NULL;
}

static void Eval0_FreeWorldNode(Eval0WorldNode_t* node)
{
	Eval0WorldEdge_t* e;
	if(!node)
		return;
	e = node->edges;
	while(e)
	{
		Eval0WorldEdge_t* dead = e;
		e = e->next;
		BGI_Free(dead);
	}
	BGI_Free(node);
}

/* FUN_1400aa6a0: shape check (count 1..0x400, kind 0 or 2..0x20) and
 * the (re)initialisation behind it - the nodes are dropped, the table
 * resized.  "D0 C0" passes the script's words, "D0 C2" the stored ones,
 * which makes the op a reset that re-validates its own shape. */
static uint32_t Eval0_WorldMapConfig(Eval0WorldMap_t* m, uint32_t count, uint32_t kind)
{
	uint32_t i;
	if(count - 1u > 0x3ffu)
		return 0x8000000A;
	if(kind == 1 || kind > 0x20)
		return 0x80000008;
	for(i = 0; i < m->count; i++)
		Eval0_FreeWorldNode(m->nodes[i]);
	BGI_Free(m->nodes);
	m->nodes = (Eval0WorldNode_t**)BGI_Alloc((size_t)count * sizeof(Eval0WorldNode_t*));
	memset(m->nodes, 0, (size_t)count * sizeof(Eval0WorldNode_t*));
	m->count = count;
	m->kind = kind;
	return 0;
}

/* the inline HRESULT-to-status tables of the C0..C8 stubs */
static uint32_t Eval0_WorldMapStatus(uint32_t hr, const uint32_t* map, size_t n)
{
	size_t i;
	for(i = 0; i < n; i += 2)
		if(map[i] == hr)
			return map[i + 1];
	return 0xFFFFFFFF;
}

/* "D0 C0" (aokana 0x1400d23c0 -> FUN_1400fc030 -> FUN_1400c120 /
 * FUN_1400c190 / FUN_1400aa6a0): out, count, kind → status.  The
 * counter ticks, the id is taken and the map registered BEFORE the
 * shape check, and *out receives the id either way - a map whose
 * count / kind the check rejects exists (count 0, no nodes), answers
 * 2 to every node / edge / path question and is deletable by id. */
static int Opcode_Eval_WorldMapCreate(OpenBGI_t* o, Thread_t* t) // D0 C0: out, count, kind → status
{
	static const uint32_t map[] = {0, 0, 0x80000008, 5, 0x8000000A, 2};
	uint32_t kind = Thread_Pop(t);
	uint32_t count = Thread_Pop(t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	Eval0WorldMap_t* m = (Eval0WorldMap_t*)BGI_Alloc(sizeof *m);
	uint32_t hr;
	memset(m, 0, sizeof *m);
	s_worldMapCounter++;
	m->id = s_worldMapCounter;
	m->next = s_worldMaps;
	s_worldMaps = m;
	if(out)
		*out = m->id;
	hr = Eval0_WorldMapConfig(m, count, kind);
	Thread_Push(t, Eval0_WorldMapStatus(hr, map, BGI_COUNTOF(map)));
	return 0;
}

/* "D0 C1" (aokana 0x1400d2370 -> FUN_1400faa10): id → status.  The
 * id map's erase; a miss is its 0x80000007, and the drop frees the
 * nodes with their edges. */
static int Opcode_Eval_WorldMapDelete(OpenBGI_t* o, Thread_t* t) // D0 C1: id → status
{
	uint32_t id = Thread_Pop(t);
	Eval0WorldMap_t** link = &s_worldMaps;
	uint32_t i;
	while(*link && (*link)->id != id)
		link = &(*link)->next;
	if(!*link)
	{
		Thread_Push(t, 1);
		return 0;
	}
	{
		Eval0WorldMap_t* dead = *link;
		*link = dead->next;
		for(i = 0; i < dead->count; i++)
			Eval0_FreeWorldNode(dead->nodes[i]);
		BGI_Free(dead->nodes);
		BGI_Free(dead);
	}
	Thread_Push(t, 0);
	return 0;
}

/* "D0 C2" (aokana 0x1400d2320 -> FUN_1400fbb00 -> FUN_1400aa6a0):
 * id → status.  The stored count and kind go back through the shape
 * check, so the op is a wipe of nodes and edges that keeps the
 * dimensions - and a failed create (stored count 0) answers 2. */
static int Opcode_Eval_WorldMapClear(OpenBGI_t* o, Thread_t* t) // D0 C2: id → status
{
	uint32_t id = Thread_Pop(t);
	Eval0WorldMap_t* m = Eval0_FindWorldMap(id);
	uint32_t hr;
	if(!m)
	{
		Thread_Push(t, 1);
		return 0;
	}
	hr = Eval0_WorldMapConfig(m, m->count, m->kind);
	Thread_Push(t, hr == 0 ? 0 : hr == 0x8000000A ? 2 : 0xFFFFFFFF);
	return 0;
}

/* "D0 C4" (aokana 0x1400d2290 -> FUN_1400fba50 -> FUN_1400aa5f0):
 * id, idx, pos → status.  The four words of pos are int32 16.16,
 * scaled by the stub's CVTDQ2PS * 2^-16.  The node slot holds a
 * freshly built node after the call - the old one, edges included,
 * is dropped - and an index outside the map answers 2.  A null pos is
 * the layer's zero branch, which the original never reaches (its stub
 * faults on the read first); the port takes the zeros. */
static int Opcode_Eval_WorldMapSetNode(OpenBGI_t* o, Thread_t* t) // D0 C4: id, idx, pos → status
{
	uint32_t* pos = (uint32_t*)PopPtr(o, t);
	uint32_t idx = Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	Eval0WorldMap_t* m = Eval0_FindWorldMap(id);
	Eval0WorldNode_t* node;
	int i;
	if(!m)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if((int32_t)idx < 0 || idx >= m->count)
	{
		Thread_Push(t, 2);
		return 0;
	}
	Eval0_FreeWorldNode(m->nodes[idx]);
	node = (Eval0WorldNode_t*)BGI_Alloc(sizeof *node);
	for(i = 0; i < 4; i++)
		node->pos[i] = pos ? (float)(int32_t)pos[i] * (1.0f / 65536.0f) : 0.0f;
	node->edges = NULL;
	m->nodes[idx] = node;
	Thread_Push(t, 0);
	return 0;
}

/* "D0 C5" (aokana 0x1400d2220 -> FUN_1400fc8d0 -> FUN_1400aa5a0):
 * id, idx → status.  The node and its edges are freed and the slot
 * emptied; the original's entry check and range check both land in
 * its 0x8000000A, so the port answers 2 for either. */
static int Opcode_Eval_WorldMapClearNode(OpenBGI_t* o, Thread_t* t) // D0 C5: id, idx → status
{
	uint32_t idx = Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	Eval0WorldMap_t* m = Eval0_FindWorldMap(id);
	if(!m)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if((int32_t)idx < 0 || idx >= m->count || !m->nodes[idx])
	{
		Thread_Push(t, 2);
		return 0;
	}
	Eval0_FreeWorldNode(m->nodes[idx]);
	m->nodes[idx] = NULL;
	Thread_Push(t, 0);
	return 0;
}

/* "D0 C6" (aokana 0x1400d2140 -> FUN_1400fb480 -> FUN_1400aa380):
 * id, from, to, baseCost, count, array → status.  baseCost is int32
 * 16.16; the array holds packed mode words - key in the low byte,
 * the cost in the unsigned high 24 bits as 16.16 - merged into a
 * mode table where a repeated key keeps the last word.  The order of
 * the checks is the original's: the from node (range or slot empty,
 * 2), the to index (3), the base cost (must be positive, 4), then
 * each mode key - negative or at / past kind 5, its cost must also be
 * positive (4).  A count at or below zero, or a null array, leaves
 * the table empty.  The edge keyed by `to` is inserted or replaced,
 * and the to node itself is never required to exist. */
static int Opcode_Eval_WorldMapSetEdge(OpenBGI_t* o, Thread_t* t) // D0 C6: id, from, to, baseCost, count, array → status
{
	// the statuses go inline: 1 no map, 2 the from node, 3 the to index,
	// 4 a non-positive cost, 5 a mode key at or past the kind
	const uint32_t* array = (const uint32_t*)PopPtr(o, t);
	uint32_t count = Thread_Pop(t);
	uint32_t baseCost16 = Thread_Pop(t);
	uint32_t to = Thread_Pop(t);
	uint32_t from = Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	Eval0WorldMap_t* m = Eval0_FindWorldMap(id);
	uint8_t have[0x100];
	float value[0x100];
	uint32_t i;
	uint32_t k;
	float baseCost;
	Eval0WorldNode_t* node;
	Eval0WorldEdge_t** link;

	memset(have, 0, sizeof have);
	if(!m)
	{
		Thread_Push(t, 1);
		return 0;
	}
	node = (int32_t)from < 0 || from >= m->count ? NULL : m->nodes[from];
	if(!node)
	{
		Thread_Push(t, 2);
		return 0;
	}
	if((int32_t)to < 0 || to >= m->count)
	{
		Thread_Push(t, 3);
		return 0;
	}
	baseCost = (float)(int32_t)baseCost16 * (1.0f / 65536.0f);
	if(baseCost <= 0.0f)
	{
		Thread_Push(t, 4);
		return 0;
	}
	if(array) // the original reads the words blind; a null pointer is the guarded corner
		for(i = 0; (int32_t)count > 0 && i < count; i++)
		{
			k = array[i] & 0xFFu;
			have[k] = 1;
			value[k] = (float)(array[i] >> 8) * (1.0f / 65536.0f);
		}
	for(k = 0; k < 0x100; k++) // the walk is in key order, as the original's tree is
	{
		if(!have[k])
			continue;
		/* the keys are zero-extended bytes, so the original's signed
		 * key<0 branch is dead here; only the kind ceiling answers */
		if(k >= m->kind)
		{
			Thread_Push(t, 5);
			return 0;
		}
		if(value[k] <= 0.0f)
		{
			Thread_Push(t, 4);
			return 0;
		}
	}
	link = &node->edges;
	while(*link && (*link)->dest < to)
		link = &(*link)->next;
	if(!(*link && (*link)->dest == to))
	{
		Eval0WorldEdge_t* fresh = (Eval0WorldEdge_t*)BGI_Alloc(sizeof *fresh);
		memset(fresh, 0, sizeof *fresh);
		fresh->dest = to;
		fresh->baseCost = baseCost;
		fresh->next = *link;
		*link = fresh;
	}
	else
	{
		(*link)->baseCost = baseCost;
		(*link)->modeMask = 0;
		memset((*link)->modeCosts, 0, sizeof (*link)->modeCosts);
	}
	for(k = 0; k < 0x100; k++)
		if(have[k])
		{
			(*link)->modeMask |= 1u << k;
			(*link)->modeCosts[k] = value[k];
		}
	Thread_Push(t, 0);
	return 0;
}

/* "D0 C7" (aokana 0x1400d20b0 -> FUN_1400fc6e0 -> FUN_1400aa2e0):
 * id, node, key → status.  The node range and slot land in the
 * original's 0x8000000A (2), a missing edge in 0x8000000C (3), and
 * the found edge is unlinked and freed. */
static int Opcode_Eval_WorldMapClearEdge(OpenBGI_t* o, Thread_t* t) // D0 C7: id, node, key → status
{
	uint32_t key = Thread_Pop(t);
	uint32_t nodeIdx = Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	Eval0WorldMap_t* m = Eval0_FindWorldMap(id);
	Eval0WorldNode_t* node;
	Eval0WorldEdge_t** link;
	if(!m)
	{
		Thread_Push(t, 1);
		return 0;
	}
	node = (int32_t)nodeIdx < 0 || nodeIdx >= m->count ? NULL : m->nodes[nodeIdx];
	if(!node)
	{
		Thread_Push(t, 2);
		return 0;
	}
	link = &node->edges;
	while(*link && (*link)->dest != key)
		link = &(*link)->next;
	if(!*link)
	{
		Thread_Push(t, 3);
		return 0;
	}
	{
		Eval0WorldEdge_t* dead = *link;
		*link = dead->next;
		BGI_Free(dead);
	}
	Thread_Push(t, 0);
	return 0;
}

/* "D0 C8" (aokana 0x1400d1fd0 -> FUN_1400fadd0 -> FUN_1400a9f50):
 * outCount, outNodes, id, start, end, mode → status.  The original
 * runs an SPFA: a FIFO of (node, cost) snapshots over a best table
 * seeded {parent -1, cost 0}, relaxed while a candidate is cheaper or
 * the slot is fresh (cost 0), the cost being the edge's mode entry -
 * mode k, base cost when no entry carries k - times the euclidean
 * distance of the two positions (the four components, added as the
 * HADDPS pairs) plus the SNAPSHOT cost of the queue element, which
 * can go stale.  The checks answer before the walk: a start outside
 * the map or in an empty slot 2, an end outside it 6, and an end that
 * stayed at cost 0 (unreached, or start == end before anything
 * relaxed into it) 6.  On success the route is the parent chain from
 * end back to start - the nodes AFTER start, in order, so start == end
 * is an empty route of count 0 - copied to outNodes with its dword
 * length in *outCount, both only when the pointers are not null
 * (the original writes both blind).  A mode outside 0..31 finds no
 * entry and falls back to the base cost, exactly as an unsigned miss
 * in the original's tree walk does. */
static int Opcode_Eval_WorldMapFindPath(OpenBGI_t* o, Thread_t* t) // D0 C8: outCount, outNodes, id, start, end, mode → status
{
	uint32_t mode = Thread_Pop(t);
	uint32_t end = Thread_Pop(t);
	uint32_t start = Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	uint32_t* outNodes = (uint32_t*)PopPtr(o, t);
	uint32_t* outCount = (uint32_t*)PopPtr(o, t);
	Eval0WorldMap_t* m = Eval0_FindWorldMap(id);
	struct { uint32_t parent; float cost; } * best;
	uint32_t* queue;      // node, cost pairs as dwords
	uint32_t qcap, qhead, qtail;
	uint32_t i;

	if(!m)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if((int32_t)start < 0 || start >= m->count)
	{
		Thread_Push(t, 2);
		return 0;
	}
	if((int32_t)end < 0 || end >= m->count)
	{
		Thread_Push(t, 6);
		return 0;
	}
	if(!m->nodes[start])
	{
		Thread_Push(t, 2);
		return 0;
	}
	best = (void*)BGI_Alloc((size_t)m->count * sizeof *best);
	for(i = 0; i < m->count; i++)
	{
		best[i].parent = 0xFFFFFFFF;
		best[i].cost = 0.0f;
	}
	qcap = 0x40;
	queue = (uint32_t*)BGI_Alloc(qcap * 2 * sizeof *queue);
	qhead = qtail = 0;
	queue[qtail * 2] = start;
	queue[qtail * 2 + 1] = 0;      // the bit pattern of 0.0f
	qtail++;
	while(qhead != qtail)
	{
		uint32_t cur = queue[qhead * 2];
		float curCost;
		Eval0WorldNode_t* cnode;
		Eval0WorldEdge_t* e;
		memcpy(&curCost, &queue[qhead * 2 + 1], sizeof curCost);
		qhead++;
		cnode = m->nodes[cur];
		for(e = cnode->edges; e; e = e->next)
		{
			Eval0WorldNode_t* dnode = m->nodes[e->dest];
			float dx, dy, dz, dw, cost, newCost;
			if(!dnode)
				continue;
			if(mode < 0x20 && (e->modeMask >> mode & 1))
				cost = e->modeCosts[mode];
			else
				cost = e->baseCost;
			dx = dnode->pos[0] - cnode->pos[0];
			dy = dnode->pos[1] - cnode->pos[1];
			dz = dnode->pos[2] - cnode->pos[2];
			dw = dnode->pos[3] - cnode->pos[3];
			newCost = cost * sqrtf((dx * dx + dy * dy) + (dz * dz + dw * dw)) + curCost;
			if(newCost < best[e->dest].cost || best[e->dest].cost == 0.0f)
			{
				best[e->dest].parent = cur;
				best[e->dest].cost = newCost;
				if(qtail == qcap)
				{
					uint32_t* q = (uint32_t*)BGI_Alloc(qcap * 4 * sizeof *q);
					memcpy(q, queue, (size_t)qtail * 2 * sizeof *q);
					BGI_Free(queue);
					queue = q;
					qcap *= 2;
				}
				queue[qtail * 2] = e->dest;
				memcpy(&queue[qtail * 2 + 1], &newCost, sizeof newCost);
				qtail++;
			}
		}
	}
	if(!(best[end].cost > 0.0f))
	{
		BGI_Free(best);
		BGI_Free(queue);
		Thread_Push(t, 6);
		return 0;
	}
	{
		uint32_t* rev = (uint32_t*)BGI_Alloc((size_t)m->count * sizeof *rev);
		uint32_t n = 0;
		uint32_t c = end;
		while(c != start)
		{
			if(n >= m->count) // a parent chain gone circular (the original walks forever)
			{
				BGI_Free(rev);
				BGI_Free(best);
				BGI_Free(queue);
				Thread_Push(t, 6);
				return 0;
			}
			rev[n++] = c;
			c = best[c].parent;
		}
		if(outCount)
			*outCount = n;
		if(outNodes)
			for(i = 0; i < n; i++)
				outNodes[i] = rev[n - 1 - i];
		BGI_Free(rev);
	}
	BGI_Free(best);
	BGI_Free(queue);
	Thread_Push(t, 0);
	return 0;
}

// ---- the table ---------------------------------------------------------------

/* Fill o->vm.optableD0 for the selected engine profile.  The rows
 * follow the opcode sets of src/vm/opset.c: the fields grow with
 * the family (1.535), their buffer / walk opcodes arrive 1.588,
 * "D0 18" and the blit 1.599, the direction class and the render
 * jobs 1.616, the element spaces 1.636 and the two 1.653 queries.
 * "D0 1C..1F" died with 1.588 and no row covers them; the world-map
 * block "D0 C0..C8" arrives with 1.685 (the aokana stubs). */
void Vm_OptableD0Init(OpenBGI_t* o)
{
	static const OpEntry_t ops[] = {
		{0x00, Opcode_Eval_FldCreate, GEN_1_535, GEN_LAST},
		{0x01, Opcode_Eval_FldDelete, GEN_1_535, GEN_LAST},
		{0x04, Opcode_Eval_FldSetBitmap, GEN_1_535, GEN_LAST},
		{0x05, Opcode_Eval_FldRegisterBuffer, GEN_1_535, GEN_LAST},
		{0x10, Opcode_Eval_FldCreateObject, GEN_1_535, GEN_LAST},
		{0x11, Opcode_Eval_FldRemoveObject, GEN_1_535, GEN_LAST},
		{0x12, Opcode_Eval_FldClearObject, GEN_1_535, GEN_LAST},
		{0x14, Opcode_Eval_FldSetObjPos, GEN_1_535, GEN_LAST},
		{0x15, Opcode_Eval_FldSetObjOffsets, GEN_1_535, GEN_LAST},
		{0x16, Opcode_Eval_FldSetObjPair, GEN_1_535, GEN_LAST},
		{0x17, Opcode_Eval_FldSetObjBuffer, GEN_1_588, GEN_LAST},
		{0x18, Opcode_Eval_FldSetObjParam, GEN_1_599, GEN_LAST},
		{0x20, Opcode_Eval_FldObjAttach, GEN_1_588, GEN_LAST},
		{0x21, Opcode_Eval_FldObjCellQuery, GEN_1_588, GEN_LAST},
		{0x22, Opcode_Eval_FldObjQuery, GEN_1_588, GEN_LAST},
		{0x23, Opcode_Eval_FldObjRead, GEN_1_588, GEN_LAST},
		{0x28, Opcode_Eval_FldQueryVisibility, GEN_1_588, GEN_LAST},
		{0x2C, Opcode_Eval_FldSubmitBlit, GEN_1_599, GEN_LAST},
		{0x2D, Opcode_Eval_FldDirClass, GEN_1_616, GEN_LAST},
		{0x40, Opcode_Eval_SpcCreate, GEN_1_636, GEN_LAST},
		{0x41, Opcode_Eval_SpcDelete, GEN_1_636, GEN_LAST},
		{0x60, Opcode_Eval_SpcCreateElem, GEN_1_636, GEN_LAST},
		{0x61, Opcode_Eval_SpcDeleteElem, GEN_1_636, GEN_LAST},
		{0x62, Opcode_Eval_SpcSetElemParam, GEN_1_636, GEN_LAST},
		{0x63, Opcode_Eval_SpcGetElemParam, GEN_1_636, GEN_LAST},
		{0x64, Opcode_Eval_SpcSetElemPos, GEN_1_636, GEN_LAST},
		{0x65, Opcode_Eval_SpcGetElemPos, GEN_1_636, GEN_LAST},
		{0x66, Opcode_Eval_SpcSetElemNormal, GEN_1_636, GEN_LAST},
		{0x67, Opcode_Eval_SpcGetElemNormal, GEN_1_636, GEN_LAST},
		{0x68, Opcode_Eval_SpcLinkParent, GEN_1_636, GEN_LAST},
		{0x69, Opcode_Eval_SpcGetParent, GEN_1_636, GEN_LAST},
		{0x6A, Opcode_Eval_SpcGetChildren, GEN_1_636, GEN_LAST},
		{0x70, Opcode_Eval_SpcCheckPath, GEN_1_636, GEN_LAST},
		{0x71, Opcode_Eval_SpcCheckLos, GEN_1_653, GEN_LAST},
		{0x72, Opcode_Eval_SpcComputeRoute, GEN_1_636, GEN_LAST},
		{0x74, Opcode_Eval_SpcQueryNear, GEN_1_636, GEN_LAST},
		{0x75, Opcode_Eval_SpcQueryNearAt, GEN_1_636, GEN_LAST},
		{0x78, Opcode_Eval_SpcSortByDistance, GEN_1_636, GEN_LAST},
		{0x79, Opcode_Eval_SpcGetDelta, GEN_1_636, GEN_LAST},
		{0x7A, Opcode_Eval_SpcDirFromPoint, GEN_1_636, GEN_LAST},
		{0x7B, Opcode_Eval_SpcGetFocusPos, GEN_1_653, GEN_LAST},
		{0x80, Opcode_Eval_JobCreate, GEN_1_616, GEN_LAST},
		{0x81, Opcode_Eval_JobDelete, GEN_1_616, GEN_LAST},
		{0x84, Opcode_Eval_JobExec, GEN_1_616, GEN_LAST},
		{0x87, Opcode_Eval_JobGetResult, GEN_1_616, GEN_LAST},
		{0x88, Opcode_Eval_JobSubmitField, GEN_1_616, GEN_LAST},
		{0x8A, Opcode_Eval_JobSubmitCmd2, GEN_1_616, GEN_LAST},
		{0x8C, Opcode_Eval_JobRefresh, GEN_1_616, GEN_LAST},
		{0x8D, Opcode_Eval_JobSubmitBuf, GEN_1_616, GEN_LAST},
		{0x8E, Opcode_Eval_JobQueryBlock, GEN_1_616, GEN_LAST},
		{0xC0, Opcode_Eval_WorldMapCreate, GEN_1_685, GEN_LAST},
		{0xC1, Opcode_Eval_WorldMapDelete, GEN_1_685, GEN_LAST},
		{0xC2, Opcode_Eval_WorldMapClear, GEN_1_685, GEN_LAST},
		{0xC4, Opcode_Eval_WorldMapSetNode, GEN_1_685, GEN_LAST},
		{0xC5, Opcode_Eval_WorldMapClearNode, GEN_1_685, GEN_LAST},
		{0xC6, Opcode_Eval_WorldMapSetEdge, GEN_1_685, GEN_LAST},
		{0xC7, Opcode_Eval_WorldMapClearEdge, GEN_1_685, GEN_LAST},
		{0xC8, Opcode_Eval_WorldMapFindPath, GEN_1_685, GEN_LAST},
	};
	Vm_FillTable(o, o->vm.optableD0, OPFAM_D0, ops, BGI_COUNTOF(ops));
}

/* every field, space and job dropped, the registry fields back to
 * zero; the reset (Vm_ResetSubsystems) and the shutdown call this.
 * The registries are zeroed with the engine, so there is no init
 * counterpart. */
void Eval0_FreeAll(OpenBGI_t* o)
{
	while(o->vm.eval0FldList)
	{
		Eval0FldNode_t* dead = o->vm.eval0FldList;
		o->vm.eval0FldList = dead->next;
		Eval0_FldClear(dead->fld);
		BGI_Free(dead->fld);
		BGI_Free(dead);
	}
	while(o->vm.eval0SpcList)
	{
		Eval0SpcNode_t* dead = o->vm.eval0SpcList;
		uint32_t i;
		o->vm.eval0SpcList = dead->next;
		for(i = 0; i < dead->spc->capacity; i++)
		{
			BGI_Free(dead->spc->elems[i].child[0].ids);
			BGI_Free(dead->spc->elems[i].child[1].ids);
		}
		BGI_Free(dead->spc->elems);
		BGI_Free(dead->spc);
		BGI_Free(dead);
	}
	while(o->vm.eval0JobList)
	{
		Eval0Job_t* dead = o->vm.eval0JobList;
		o->vm.eval0JobList = dead->next;
		BGI_Free(dead->blocks);
		BGI_Free(dead);
	}
	o->vm.eval0FldCounter = 0;
	o->vm.eval0SpcCounter = 0;
	o->vm.eval0JobCounter = 0;
}
