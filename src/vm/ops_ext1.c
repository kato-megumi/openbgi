/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * ops_ext1.c - the "C0 xx" extension instruction family: particle screens
 *              and their patterns, rain screens, the effect frame rate and
 *              the "bwef" wind tables.  Interface: bgi/vm.h
 *              (o->vm.optableC0, Vm_OptableC0Init).
 *
 * Same conventions as ops_gfx0.c: every handler pops its operands in the
 * order the original does, validates them with the Check* routines (which
 * raise a script error and never return), calls the service and maps the
 * service's result code to a script error.  The stack comments on the
 * signature lines use the notation "a, b → r": b is on top of the stack.
 * The original reaches the screens through a layer of cdecl wrappers
 * (Fx_ptcl_*, Fx_rain_*) that only fetch the manager pointer; the handlers
 * here call the graphics manager (o->gfx.gfx) directly.
 */
#include "bgi/vm.h"
#include "bgi/error.h"
#include "bgi/msg.h"
#include "bgi/sys.h"
#include "bgi/gfx.h"
#include "bgi/gfx/gfxmgr.h"
#include "bgi/gfx/screens.h"
#include "bgi/gfx/bmpops.h"
#include "bgi/core.h"
#include <math.h>
#include <string.h>

// raise a script error with a printf-formatted message; never returns
#define EXT_ERROR(o, t, ...)        \
	do                              \
	{                               \
		char msg_[0x104];           \
		sprintf(msg_, __VA_ARGS__); \
		ScriptError(o, msg_, (t));  \
	} while(0)

#define NO_OBJECT 0xff // the manager wrappers' result for an unknown handle

// -------------------------------------------------------------------------
// particle screens
// -------------------------------------------------------------------------

/* create a particle screen of w x h pixels and push its handle; no free
 * slot or a rejected size is a script error */
static int Opcode_Ext1_PtclCreate(OpenBGI_t* o, Thread_t* t) // C0 00: w, h → handle
{
	uint32_t handle = 0;
	int h = (int)Thread_Pop(t);
	int w = (int)Thread_Pop(t);
	switch(Gfx_ParticleCreate(o, o->gfx.gfx, &handle, w, h))
	{
		case 1: ScriptError(o, MSG_NO_MORE_PTCL_SCREENS, t); break;
		case 2: EXT_ERROR(o, t, MSG_BAD_FX_SCREEN_SIZE, w, h); break;
		default: break;
	}
	Thread_Push(t, handle);
	return 0;
}

static int Opcode_Ext1_PtclDelete(OpenBGI_t* o, Thread_t* t) // C0 01: handle →
{
	if(!Gfx_ParticleDelete(o, o->gfx.gfx, Thread_Pop(t)))
		ScriptError(o, MSG_BAD_PTCL_HANDLE, t);
	return 0;
}

static int Opcode_Ext1_PtclShow(OpenBGI_t* o, Thread_t* t) // C0 04: handle, on →
{
	int on = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(!Gfx_ParticleShow(o, o->gfx.gfx, h, on))
		ScriptError(o, MSG_BAD_PTCL_HANDLE, t);
	return 0;
}

// place the screen at (x, y) on the display with an effect mode, a level and a priority
static int Opcode_Ext1_PtclSetDraw(OpenBGI_t* o, Thread_t* t) // C0 05: handle, x, y, effect, level, prio →
{
	int prio = (int)Thread_Pop(t);
	int level = (int)Thread_Pop(t);
	int effect = (int)Thread_Pop(t);
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	CheckPriority(o, (uint32_t)prio, t);
	CheckAlpha(o, (uint32_t)level, t);
	effect = (int)CheckEffectMode(o, (uint32_t)effect, t);
	if(!Gfx_ParticleSetDraw(o, o->gfx.gfx, h, x, y, effect, level, prio))
		ScriptError(o, MSG_BAD_PTCL_HANDLE, t);
	return 0;
}

/* 1.599 on (FUN_00480F90 -> FUN_00448560 -> FUN_00429940): rebuild the
 * screen's pattern-frame table: `layerCount` layers, each with the two
 * per-layer words of `priorities0` / `priorities1` (FUN_00429E80 packs the
 * first word against the screen height, checking the running total
 * against 0xFFFF; the count lands at screen+0x148, the 0x18-byte slots at
 * +0x14C, the cumulative offsets at +0x150 and the words at +0x154 /
 * +0x158).  The draw path that reads that table does not exist here, so
 * it is not stored: the handle and the layer count are validated and the
 * call logged (the flat branch's absent-path answer).  The vendor's count
 * rule is FUN_00429E80's `id - 1 <= 15` unsigned (1 .. 16 layers); the
 * "invalid layer count" error is raised outside it - this tree's closest
 * message names a bad layer. */
static int Opcode_Ext1_PtclSetLayers(OpenBGI_t* o, Thread_t* t) // C0 06 (1.599 on): handle, layerCount, &priorities0, &priorities1 →
{
	const uint32_t* priorities1 = (const uint32_t*)PopPtr(o, t);
	const uint32_t* priorities0 = (const uint32_t*)PopPtr(o, t);
	uint32_t layerCount = Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	(void)priorities0;
	(void)priorities1;
	if(!Gfx_FindParticle(o->gfx.gfx, h))
		ScriptError(o, MSG_BAD_PTCL_HANDLE, t);
	if(layerCount - 1 > 15)
		EXT_ERROR(o, t, MSG_BAD_LAYER, layerCount);
	Dbg_Log(o, "C0 06: %u layers of screen %u (table not stored)", (unsigned)layerCount, (unsigned)h);
	return 0;
}

// repaint the screen's surface from the current particle state
static int Opcode_Ext1_PtclRedraw(OpenBGI_t* o, Thread_t* t) // C0 08: handle →
{
	if(!Gfx_ParticleRedraw(o, o->gfx.gfx, Thread_Pop(t)))
		ScriptError(o, MSG_BAD_PTCL_HANDLE, t);
	return 0;
}

// redraw the screen on its own every intervalMs milliseconds (0 stops that)
static int Opcode_Ext1_PtclSetAuto(OpenBGI_t* o, Thread_t* t) // C0 09: handle, intervalMs →
{
	uint32_t ms = Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(!Ptcl_SetAuto(o, h, ms))
		ScriptError(o, MSG_BAD_PTCL_HANDLE, t);
	return 0;
}

/* the number of dirty rectangles a redraw may collect before it dirties
 * the whole layer instead (0x1000 after creation) */
static int Opcode_Ext1_PtclSetRectLimit(OpenBGI_t* o, Thread_t* t) // C0 0A: handle, limit →
{
	int limit = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(!Gfx_ParticleSetRectLimit(o->gfx.gfx, h, limit))
		ScriptError(o, MSG_BAD_PTCL_HANDLE, t);
	return 0;
}

/* the camera: its position (x, y, z in 16.16), its rotation angles (a, b,
 * c in 16.16 degrees), the projection distance and the projection centre
 * (cx, cy in pixels); a distance that is not positive is a script error */
static int Opcode_Ext1_PtclSetCamera(OpenBGI_t* o, Thread_t* t) // C0 0B: handle, x, y, z, a, b, c, dist, cx, cy →
{
	int cy = (int)Thread_Pop(t);
	int cx = (int)Thread_Pop(t);
	int32_t dist = (int32_t)Thread_Pop(t);
	int32_t c = (int32_t)Thread_Pop(t);
	int32_t b = (int32_t)Thread_Pop(t);
	int32_t a = (int32_t)Thread_Pop(t);
	int32_t z = (int32_t)Thread_Pop(t);
	int32_t y = (int32_t)Thread_Pop(t);
	int32_t x = (int32_t)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	switch(Gfx_ParticleSetCamera(o->gfx.gfx, h, x, y, z, a, b, c, dist, cx, cy))
	{
		case 3: EXT_ERROR(o, t, MSG_BAD_PTCL_SCALE, dist); break;
		case NO_OBJECT: ScriptError(o, MSG_BAD_PTCL_HANDLE, t); break;
		default: break;
	}
	return 0;
}

// the simulation step in milliseconds, 0 .. 100 (0 halts the simulation); outside that a script error
static int Opcode_Ext1_PtclSetInterval(OpenBGI_t* o, Thread_t* t) // C0 0C: handle, ms →
{
	int ms = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	switch(Gfx_ParticleSetInterval(o->gfx.gfx, h, ms))
	{
		case 4: EXT_ERROR(o, t, MSG_BAD_PTCL_INTERVAL, ms); break;
		case NO_OBJECT: ScriptError(o, MSG_BAD_PTCL_HANDLE, t); break;
		default: break;
	}
	return 0;
}

// advance the simulation by ms milliseconds without drawing, so the screen does not start empty
static int Opcode_Ext1_PtclPrerun(OpenBGI_t* o, Thread_t* t) // C0 0D: handle, ms →
{
	int ms = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(!Gfx_ParticlePrerun(o, o->gfx.gfx, h, ms))
		ScriptError(o, MSG_BAD_PTCL_HANDLE, t);
	return 0;
}

// remove every live particle of the screen
static int Opcode_Ext1_PtclClear(OpenBGI_t* o, Thread_t* t) // C0 0F: handle →
{
	if(!Gfx_ParticleClear(o, o->gfx.gfx, Thread_Pop(t)))
		ScriptError(o, MSG_BAD_PTCL_HANDLE, t);
	return 0;
}

/* the wind of the screen: on / off, the base and variance of its strength
 * per axis, and the hold and move times (base and variance, milliseconds)
 * of its changes */
static int Opcode_Ext1_PtclSetWind(OpenBGI_t* o, Thread_t* t) // C0 10: handle, enable, baseX, varX, baseY, varY, baseZ, varZ, holdMs, holdVarMs, moveMs, moveVarMs →
{
	int32_t args[11];
	uint32_t h;
	int i;
	for(i = 10; i >= 0; i--)
		args[i] = (int32_t)Thread_Pop(t);
	h = Thread_Pop(t);
	if(!Gfx_ParticleSetWind(o, o->gfx.gfx, h, args))
		ScriptError(o, MSG_BAD_PTCL_HANDLE, t);
	return 0;
}

/* map the result of a group setting ("C0 20" / "C0 28") to a script error:
 * 5 unknown pattern, 6 a rejected maximum, NO_OBJECT unknown handle */
static void Ext1_GroupResult(OpenBGI_t* o, Thread_t* t, int r, int pattern, int max)
{
	switch(r)
	{
		case 5: EXT_ERROR(o, t, MSG_BAD_PATTERN_NO, pattern); break;
		case 6: EXT_ERROR(o, t, MSG_BAD_MAX_OBJECTS, max); break;
		case NO_OBJECT: ScriptError(o, MSG_BAD_PTCL_HANDLE, t); break;
		default: break;
	}
}

/* the births of type A particles of a pattern on the screen: at most `max`
 * alive at a time (4096 over all groups), one born every `spawnEvery`
 * milliseconds */
static int Opcode_Ext1_PtclGroupA(OpenBGI_t* o, Thread_t* t) // C0 20: handle, pattern, max, spawnEvery →
{
	int spawnEvery = (int)Thread_Pop(t);
	int max = (int)Thread_Pop(t);
	int pattern = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	Ext1_GroupResult(o, t, Gfx_ParticleSetGroupA(o, o->gfx.gfx, h, pattern, max, spawnEvery), pattern, max);
	return 0;
}

// the same for the type B particles of a pattern
static int Opcode_Ext1_PtclGroupB(OpenBGI_t* o, Thread_t* t) // C0 28: handle, pattern, max, spawnEvery →
{
	int spawnEvery = (int)Thread_Pop(t);
	int max = (int)Thread_Pop(t);
	int pattern = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	Ext1_GroupResult(o, t, Gfx_ParticleSetGroupB(o, o->gfx.gfx, h, pattern, max, spawnEvery), pattern, max);
	return 0;
}

/* 1.492 on: fourteen more parameters of a type B pattern of the screen
 * (ParticleEngine_SetPatternBExtra says how each is scaled); an unknown
 * pattern is a script error */
static int Opcode_Ext1_PtclPatternBExtra(OpenBGI_t* o, Thread_t* t) // C0 29 (1.492 on): handle, pattern, v[14] →
{
	int32_t v[14];
	int i, pattern;
	uint32_t h;
	for(i = 13; i >= 0; i--)
		v[i] = (int32_t)Thread_Pop(t);
	pattern = (int)Thread_Pop(t);
	h = Thread_Pop(t);
	switch(Gfx_ParticleSetPatternBExtra(o, o->gfx.gfx, h, pattern, v))
	{
		case 5: EXT_ERROR(o, t, MSG_BAD_PATTERN_NO, pattern); break;
		case NO_OBJECT: ScriptError(o, MSG_BAD_PTCL_HANDLE, t); break;
		default: break;
	}
	return 0;
}

/* map the result of binding a bitmap to a pattern ("C0 24" / "C0 2C") to a
 * script error: unknown pattern, no such bitmap, a bitmap the particles
 * cannot use */
static void Ext1_BitmapResult(OpenBGI_t* o, Thread_t* t, uint32_t r, int pattern, int bmp)
{
	switch(r)
	{
		case 0x80000002u: EXT_ERROR(o, t, MSG_BAD_PATTERN_NO, pattern); break;
		case 0x80000004u: EXT_ERROR(o, t, MSG_BMP_NOT_EXIST, bmp); break;
		case 0x80000005u: EXT_ERROR(o, t, MSG_BMP_NOT_FOR_PARTICLES, bmp); break;
		default: break;
	}
}

/* 1.492 on: the control mode of the particle animations that "C0 18" sets
 * up (see there): 0 or 1, and 2 from 1.636 on; any other value is a script
 * error */
static int Opcode_Ext1_PtclAnimMode(OpenBGI_t* o, Thread_t* t) // C0 1F (1.492 on): mode →
{
	uint32_t mode = Thread_Pop(t);
	if(mode > (o->engine.profile->gen >= GEN_1_636 ? 2u : 1u))
		EXT_ERROR(o, t, MSG_BAD_CONTROL_MODE, mode);
	o->ops.ptclAnimMode = (int)mode;
	return 0;
}

/* 1.492 on: the bitmaps firstBmp .. firstBmp + count - 1 become the
 * animation frames of the particles of a pattern (type 0 / 1).  Every
 * particle advances its frame position by a 16.16 rate drawn once from
 * rate1 + Rnd(rate2), where the rates come from the three numbers and the
 * control mode of "C0 1F": mode 0 rate1 = frames / a, rate2 = frames / b;
 * mode 1 rate1 = frames / a, rate2 = frames / (a + b) - rate1; mode 2
 * (1.636 on) rate1 = frames / a, rate2 = rate1 * b / a (a divisor of 0
 * gives a rate of 0).  Count 0 drops the animation; a missing bitmap of the
 * range, a bad type or pattern, a range of unequal bitmaps and a rejected
 * count are script errors. */
/* the shared part of "C0 18" and "C0 1A": the frames firstBmp .. firstBmp
 * + count - 1 into a new list (NULL for a count of 0; a missing bitmap is
 * a script error) and the two rates from a, b, frames and the control
 * mode (see Opcode_Ext1_PtclAnimation) */
static Bmp_t* PtclAnimFrames(OpenBGI_t* o, Thread_t* t, int firstBmp, int count, int32_t a, int32_t b, int32_t frames,
	uint32_t* rate1, uint32_t* rate2)
{
	Bmp_t* list = NULL;
	uint32_t f16 = (uint32_t)frames << 16;
	int i, ok = 1;
	if(count > 0 && firstBmp != -1)
	{
		list = (Bmp_t*)BGI_Calloc((size_t)count * sizeof(Bmp_t));
		for(i = 0; i < count && ok; i++)
			ok = BmpMgr_GetInfo(o->gfx.bmpMgr, &list[i], firstBmp + i);
	}
	else if(count > 0)
		ok = 0;
	if(!ok)
	{
		BGI_Free(list);
		EXT_ERROR(o, t, MSG_BMP_NOT_EXIST, firstBmp);
	}
	switch(o->ops.ptclAnimMode)
	{
		case 0:
			*rate1 = a ? f16 / (uint32_t)a : 0;
			*rate2 = b ? f16 / (uint32_t)b : 0;
			if(!a || !b)
				*rate2 = 0;
			break;
		case 1:
			*rate1 = a ? f16 / (uint32_t)a : 0;
			*rate2 = (a && b) ? f16 / (uint32_t)(a + b) - *rate1 : 0;
			break;
		case 2:
			*rate1 = a ? f16 / (uint32_t)a : 0;
			*rate2 = a ? (uint32_t)(((uint64_t)*rate1 * (uint32_t)b) / (uint32_t)a) : 0;
			break;
		default: *rate1 = *rate2 = (uint32_t)count; break;
	}
	return list;
}

// the script errors of the animation setters (0 passes)
static void PtclAnimResult(OpenBGI_t* o, Thread_t* t, uint32_t r, int type, int pattern, int firstBmp, int count)
{
	switch(r)
	{
		case 0x80000001u: EXT_ERROR(o, t, MSG_BAD_PTCL_TYPE, type); break;
		case 0x80000002u: EXT_ERROR(o, t, MSG_BAD_OBJ_PATTERN, pattern); break;
		case 0x80000004u: EXT_ERROR(o, t, MSG_BMP_NOT_EXIST, firstBmp); break;
		case 0x80000005u: EXT_ERROR(o, t, MSG_BMP_RANGE_NOT_CONFORM, firstBmp, firstBmp + count - 1); break;
		case 0x80000006u: EXT_ERROR(o, t, MSG_BAD_BMP_COUNT, count); break;
		default: break;
	}
}

static int Opcode_Ext1_PtclAnimation(OpenBGI_t* o, Thread_t* t) // C0 18 (1.492 on): type, pattern, count, firstBmp, a, b, frames →
{
	int32_t frames = (int32_t)Thread_Pop(t), b = (int32_t)Thread_Pop(t), a = (int32_t)Thread_Pop(t);
	int firstBmp = (int)Thread_Pop(t), count = (int)Thread_Pop(t);
	int pattern = (int)Thread_Pop(t), type = (int)Thread_Pop(t);
	uint32_t rate1 = 0, rate2 = 0, r;
	Bmp_t* list = PtclAnimFrames(o, t, firstBmp, count, a, b, frames, &rate1, &rate2);
	r = Pattern_SetAnimation(o, type, pattern, count, list, (int32_t)rate1, (int32_t)rate2);
	BGI_Free(list);
	PtclAnimResult(o, t, r, type, pattern, firstBmp, count);
	return 0;
}

/* 1.622 on: "C0 18" for the alternate image of a type 1 pattern - a second
 * animation cross-faded into the pattern's picture by `level` (0 .. 0x100:
 * 0 the picture alone, 0x100 the alternate frame alone; prtclctrl._bp
 * fades a new animation in through it); only type 1 has one */
static int Opcode_Ext1_PtclAltAnimation(OpenBGI_t* o, Thread_t* t) // C0 1A (1.622 on): type, pattern, count, firstBmp, a, b, frames, level →
{
	uint32_t level = Thread_Pop(t);
	int32_t frames = (int32_t)Thread_Pop(t), b = (int32_t)Thread_Pop(t), a = (int32_t)Thread_Pop(t);
	int firstBmp = (int)Thread_Pop(t), count = (int)Thread_Pop(t);
	int pattern = (int)Thread_Pop(t), type = (int)Thread_Pop(t);
	uint32_t rate1 = 0, rate2 = 0, r;
	Bmp_t* list;
	if(level > 0x100)
		EXT_ERROR(o, t, MSG_BAD_MIX_RATIO, level);
	list = PtclAnimFrames(o, t, firstBmp, count, a, b, frames, &rate1, &rate2);
	r = Pattern_SetAltAnimation(o, type, pattern, count, list, (int32_t)rate1, (int32_t)rate2, (int)level);
	BGI_Free(list);
	PtclAnimResult(o, t, r, type, pattern, firstBmp, count);
	return 0;
}

// 1.622 on: the mix level of the alternate image of a type 1 pattern ("C0 1A")
static int Opcode_Ext1_PtclAltLevel(OpenBGI_t* o, Thread_t* t) // C0 1B (1.622 on): type, pattern, level →
{
	uint32_t level = Thread_Pop(t);
	int pattern = (int)Thread_Pop(t), type = (int)Thread_Pop(t);
	if(level > 0x100)
		EXT_ERROR(o, t, MSG_BAD_MIX_RATIO, level);
	switch(Pattern_SetAltLevel(o, type, pattern, (int)level))
	{
		case 0x80000001u: EXT_ERROR(o, t, MSG_BAD_PTCL_TYPE, type); break;
		case 0x80000002u: EXT_ERROR(o, t, MSG_PTCL_NO_ALT_IMAGE, type, pattern); break;
		case 0x80000007u: EXT_ERROR(o, t, MSG_BAD_OBJ_PATTERN, pattern); break;
		default: break;
	}
	return 0;
}

// the managed bitmap drawn for the type A particles of a pattern (-1 for none)
static int Opcode_Ext1_PtclBitmapA(OpenBGI_t* o, Thread_t* t) // C0 24: pattern, bmp →
{
	int bmp = (int)Thread_Pop(t);
	int pattern = (int)Thread_Pop(t);
	Ext1_BitmapResult(o, t, PatternA_BindBitmap(o, pattern, bmp), pattern, bmp);
	return 0;
}

// the managed bitmap drawn for the type B particles of a pattern (-1 for none)
static int Opcode_Ext1_PtclBitmapB(OpenBGI_t* o, Thread_t* t) // C0 2C: pattern, bmp →
{
	int bmp = (int)Thread_Pop(t);
	int pattern = (int)Thread_Pop(t);
	Ext1_BitmapResult(o, t, PatternB_BindBitmap(o, pattern, bmp), pattern, bmp);
	return 0;
}

/* the birth parameters of the type A particles of a pattern (shared by
 * every screen): the spawn spread in x and z, the start height, the base
 * and variance of the velocity per axis, and the wind weight, which is
 * passed by address (the original copies it into a local and hands that
 * on).  An unknown pattern is a script error. */
static int Opcode_Ext1_PtclParamA(OpenBGI_t* o, Thread_t* t) // C0 25: pattern, xSpread, yStart, zSpread, vxBase, vxVar, vyBase, vyVar, vzBase, vzVar, &windWeight →
{
	const int32_t* windWeight = (const int32_t*)PopPtr(o, t);
	int32_t vzVar = (int32_t)Thread_Pop(t);
	int32_t vzBase = (int32_t)Thread_Pop(t);
	int32_t vyVar = (int32_t)Thread_Pop(t);
	int32_t vyBase = (int32_t)Thread_Pop(t);
	int32_t vxVar = (int32_t)Thread_Pop(t);
	int32_t vxBase = (int32_t)Thread_Pop(t);
	int32_t zSpread = (int32_t)Thread_Pop(t);
	int32_t yStart = (int32_t)Thread_Pop(t);
	int32_t xSpread = (int32_t)Thread_Pop(t);
	int pattern = (int)Thread_Pop(t);
	if(!PatternA_Set(o, pattern, xSpread, yStart, zSpread, vxBase, vxVar, vyBase, vyVar, vzBase, vzVar, *windWeight))
		EXT_ERROR(o, t, MSG_BAD_PATTERN_NO, pattern);
	return 0;
}

/* the birth parameters of the type B particles of a pattern: those of
 * "C0 25" plus a life time, a turn rate (base and variance each), fade-in
 * and fade-out times and an effect mode.  An unknown pattern is a script
 * error. */
static int Opcode_Ext1_PtclParamB(OpenBGI_t* o, Thread_t* t) // C0 2D: pattern, lifeBase, lifeVar, xSpread, yStart, zSpread, vxBase, vxVar, vyBase, vyVar, vzBase, vzVar, turnBase, turnVar, &windWeight, fadeIn, fadeOut, effect →
{
	int32_t effect = (int32_t)Thread_Pop(t);
	int32_t fadeOut = (int32_t)Thread_Pop(t);
	int32_t fadeIn = (int32_t)Thread_Pop(t);
	const int32_t* windWeight = (const int32_t*)PopPtr(o, t);
	int32_t turnVar = (int32_t)Thread_Pop(t);
	int32_t turnBase = (int32_t)Thread_Pop(t);
	int32_t vzVar = (int32_t)Thread_Pop(t);
	int32_t vzBase = (int32_t)Thread_Pop(t);
	int32_t vyVar = (int32_t)Thread_Pop(t);
	int32_t vyBase = (int32_t)Thread_Pop(t);
	int32_t vxVar = (int32_t)Thread_Pop(t);
	int32_t vxBase = (int32_t)Thread_Pop(t);
	int32_t zSpread = (int32_t)Thread_Pop(t);
	int32_t yStart = (int32_t)Thread_Pop(t);
	int32_t xSpread = (int32_t)Thread_Pop(t);
	int32_t lifeVar = (int32_t)Thread_Pop(t);
	int32_t lifeBase = (int32_t)Thread_Pop(t);
	int pattern = (int)Thread_Pop(t);
	if(!PatternB_Set(o, pattern, lifeBase, lifeVar, xSpread, yStart, zSpread, vxBase, vxVar, vyBase, vyVar, vzBase,
		   vzVar, turnBase, turnVar, *windWeight, fadeIn, fadeOut, effect))
		EXT_ERROR(o, t, MSG_BAD_PATTERN_NO, pattern);
	return 0;
}

// -------------------------------------------------------------------------
// splines ("C0 C0" .. "C0 C3", 1.616 on)
// -------------------------------------------------------------------------

/* The keyframe splines the later title programs drive animations with
 * (the vendor keeps a node {id, spline, extent cache, next} per spline
 * and allocates one 0x2638-byte spline object each).  The spline holds up
 * to 0x64 points of x, y and z, a base and an extent, and per axis the
 * coefficient cache of the natural cubic spline FUN_0044AED0 solves (n,
 * the points as doubles, the second derivatives m via the Thomas sweep
 * with 4 on the diagonal and 1 off, the per-segment b and d).
 *
 * The oldest staged table that carries them is 1.614 (every staged
 * engine 1.614 .. 1.678 has the four slots filled and 0xB0-0xB3
 * empty), so the span starts at GEN_1_616; the survey's 1.535 birth
 * has no binary to confirm it. */

#define EXT1_SPLINE_POINTS 0x64 // FUN_0044B430 stops storing at 100 points

typedef struct Ext1SplineCoeffs
{                                    // one axis of FUN_0044AED0's cache
	int n;                           // the segments (count - 1)
	double p[EXT1_SPLINE_POINTS];    // the points as doubles
	double m[EXT1_SPLINE_POINTS];    // the second derivatives (m[0] = m[n] = 0)
	double beta[EXT1_SPLINE_POINTS]; // the sweep's divisors
	double b[EXT1_SPLINE_POINTS];    // per segment
	double d[EXT1_SPLINE_POINTS];    // per segment
} Ext1SplineCoeffs_t;

typedef struct Ext1Spline
{
	int32_t x[EXT1_SPLINE_POINTS], y[EXT1_SPLINE_POINTS], z[EXT1_SPLINE_POINTS];
	int count;
	int base;       // spline+0x2628
	int extent;     // spline+0x262C
	int haveCoeffs; // spline+0x2630
	Ext1SplineCoeffs_t cx, cy, cz;
} Ext1Spline_t;

typedef struct Ext1SplineNode
{
	struct Ext1SplineNode* next;
	uint32_t id; // the vendor's ids count up from 0 (DAT_00526B5C)
	int extent;  // the node's +8 extent cache ("C0 C3" bounds `t` with it)
	Ext1Spline_t spline;
} Ext1SplineNode_t;

static Ext1SplineNode_t* s_ext1Splines;
static uint32_t s_ext1SplineCounter;

// FUN_0044B400: drop the points and the evaluated state
static void Ext1_SplineReset(Ext1Spline_t* s)
{
	s->count = 0;
	s->base = 0;
	s->extent = 0;
	s->haveCoeffs = 0;
}

// FUN_0044B430: append one point (0, silently, once 0x64 are stored)
static int Ext1_SplineAppend(Ext1Spline_t* s, int32_t x, int32_t y, int32_t z)
{
	if(s->count >= EXT1_SPLINE_POINTS)
		return 0;
	s->x[s->count] = x;
	s->y[s->count] = y;
	s->z[s->count] = z;
	s->count++;
	s->haveCoeffs = 0;
	return 1;
}

// FUN_0044B4C0: seal the collection with the extent
static void Ext1_SplineFinish(Ext1Spline_t* s, int extent)
{
	s->base = 0;
	s->extent = extent;
}

/* FUN_0044AED0: the coefficients of one axis (the vendor's constants
 * 3.0 at 0x514D10, 4.0 at 0x514D20 and 1.0 at 0x514CB8) */
static void Ext1_SplineCoeffs(Ext1SplineCoeffs_t* c, const int32_t* pts, int count)
{
	int n = count - 1;
	int i, j;
	c->n = n;
	for(i = 0; i <= n; i++)
		c->p[i] = (double)pts[i];
	c->m[0] = 0.0;
	c->m[n] = 0.0;
	c->beta[0] = 0.0;
	for(i = 1; i < n; i++)
	{
		c->m[i] = (3.0 * (c->p[i - 1] - 2.0 * c->p[i] + c->p[i + 1]) - c->m[i - 1]) / (4.0 - c->beta[i - 1]);
		c->beta[i] = 1.0 / (4.0 - c->beta[i - 1]);
	}
	for(j = n - 1; j >= 1; j--)
		c->m[j] -= c->beta[j] * c->m[j + 1];
	for(i = 0; i < n; i++)
	{
		c->d[i] = (c->m[i + 1] - c->m[i]) / 3.0;
		c->b[i] = (c->p[i + 1] - c->p[i]) - c->m[i] - c->d[i];
	}
}

// FUN_0044B130: evaluate one axis at u in [0, 1) (FUN_004E9950 is floor)
static double Ext1_SplineEvalAxis(const Ext1SplineCoeffs_t* c, double u)
{
	double v = u * (double)c->n;
	int s = (int)floor(v);
	double f;
	if(s < 0)
		s = 0;
	if(s > c->n - 1)
		s = c->n - 1;
	f = v - (double)s;
	return ((c->d[s] * f + c->m[s]) * f + c->b[s]) * f + c->p[s];
}

/* FUN_0044B4E0 (+ FUN_0044B650): the point at `tt`; 0 when the spline has
 * none (the vendor answers 0xFFFFFFFF then, `out` untouched).  Past the
 * end the last point is answered, one point is it, two points lerp with
 * the fraction of each delta truncated, more go through the spline. */
static int Ext1_SplineEval(Ext1Spline_t* s, int32_t tt, int32_t out[3])
{
	double u;
	out[0] = out[1] = out[2] = 0;
	if(s->extent == 0 || s->count == 0)
		return 0;
	if((uint32_t)(s->base + s->extent) <= (uint32_t)tt)
	{
		out[0] = s->x[s->count - 1];
		out[1] = s->y[s->count - 1];
		out[2] = s->z[s->count - 1];
		return 1;
	}
	u = (double)(tt - s->base) / (double)s->extent;
	if(s->count == 1)
	{
		out[0] = s->x[0];
		out[1] = s->y[0];
		out[2] = s->z[0];
		return 1;
	}
	if(s->count == 2)
	{
		out[0] = s->x[0] + (int32_t)((double)(s->x[1] - s->x[0]) * u);
		out[1] = s->y[0] + (int32_t)((double)(s->y[1] - s->y[0]) * u);
		out[2] = s->z[0] + (int32_t)((double)(s->z[1] - s->z[0]) * u);
		return 1;
	}
	if(!s->haveCoeffs)
	{
		Ext1_SplineCoeffs(&s->cx, s->x, s->count);
		Ext1_SplineCoeffs(&s->cy, s->y, s->count);
		Ext1_SplineCoeffs(&s->cz, s->z, s->count);
		s->haveCoeffs = 1;
	}
	out[0] = (int32_t)Ext1_SplineEvalAxis(&s->cx, u);
	out[1] = (int32_t)Ext1_SplineEvalAxis(&s->cy, u);
	out[2] = (int32_t)Ext1_SplineEvalAxis(&s->cz, u);
	return 1;
}

/* 1.616 on (FUN_0049ECC0): make a spline and push its id (the ids count
 * up from 0).  The vendor leaves its 0x2638-byte object uninitialized
 * where this tree's calloc zeroes it - only what the vendor leaves to
 * chance is fixed. */
static int Opcode_Ext1_SplineCreate(OpenBGI_t* o, Thread_t* t) // C0 C0 (1.616 on): → id
{
	Ext1SplineNode_t* node;
	(void)o;
	node = (Ext1SplineNode_t*)BGI_Calloc(sizeof(Ext1SplineNode_t));
	node->id = s_ext1SplineCounter++;
	node->next = s_ext1Splines;
	s_ext1Splines = node;
	Thread_Push(t, node->id);
	return 0;
}

/* 1.616 on (FUN_0049ED70): drop the spline `id`: 0 when it existed, 1
 * when there is no such id. */
static int Opcode_Ext1_SplineDelete(OpenBGI_t* o, Thread_t* t) // C0 C1 (1.616 on): id → gone
{
	uint32_t id = Thread_Pop(t);
	Ext1SplineNode_t** link;
	(void)o;
	for(link = &s_ext1Splines; *link; link = &(*link)->next)
	{
		if((*link)->id == id)
		{
			Ext1SplineNode_t* dead = *link;
			*link = dead->next;
			BGI_Free(dead);
			Thread_Push(t, 0);
			return 0;
		}
	}
	Thread_Push(t, 1);
	return 0;
}

/* 1.616 on (FUN_004824D0 -> FUN_0049EDF0): refill the spline `id` from
 * `points` - `count` points of four dwords each, of which the first three
 * (x, y, z) are taken - and seal it with the extent.  Status codes: 2 a
 * count under 2, 3 an extent under 2, 1 an unknown id, 0 ok.  The vendor
 * reads all `count` stride-4 dwords but stores at most 0x64 points
 * (FUN_0044B430 silently refuses the rest); the same here, and where the
 * vendor would fault on a NULL pointer this tree skips the store. */
static int Opcode_Ext1_SplineSetPoints(OpenBGI_t* o, Thread_t* t) // C0 C2 (1.616 on): id, count, &points, extent → status
{
	uint32_t extent = Thread_Pop(t);
	const uint32_t* points = (const uint32_t*)PopPtr(o, t);
	uint32_t count = Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	Ext1SplineNode_t* node;
	uint32_t i;
	if(count < 2)
	{
		Thread_Push(t, 2);
		return 0;
	}
	if(extent < 2)
	{
		Thread_Push(t, 3);
		return 0;
	}
	node = s_ext1Splines;
	while(node && node->id != id)
		node = node->next;
	if(!node)
	{
		Thread_Push(t, 1);
		return 0;
	}
	Ext1_SplineReset(&node->spline);
	if(points)
		for(i = 0; i < count; i++)
			Ext1_SplineAppend(&node->spline, (int32_t)points[i * 4], (int32_t)points[i * 4 + 1], (int32_t)points[i * 4 + 2]);
	Ext1_SplineFinish(&node->spline, (int)extent);
	node->extent = (int)extent;
	Thread_Push(t, 0);
	return 0;
}

/* 1.616 on (FUN_00482520 -> FUN_0049EE70): the spline point at `t` into
 * `out` (three dwords).  Status codes: 1 an unknown id, 4 a `t` at or
 * past the extent (unsigned), -1 the spline has no points, 0 ok. */
static int Opcode_Ext1_SplineGetPoint(OpenBGI_t* o, Thread_t* t) // C0 C3 (1.616 on): &out, id, t → status
{
	int32_t tt = (int32_t)Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	int32_t* out = (int32_t*)PopPtr(o, t);
	Ext1SplineNode_t* node = s_ext1Splines;
	int32_t point[3];
	while(node && node->id != id)
		node = node->next;
	if(!node)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if((uint32_t)tt >= (uint32_t)node->extent)
	{
		Thread_Push(t, 4);
		return 0;
	}
	if(!Ext1_SplineEval(&node->spline, tt, point))
	{
		Thread_Push(t, 0xFFFFFFFFu);
		return 0;
	}
	out[0] = point[0];
	out[1] = point[1];
	out[2] = point[2];
	Thread_Push(t, 0);
	return 0;
}

// -------------------------------------------------------------------------
// rain screens
// -------------------------------------------------------------------------

/* create a rain screen of w x h pixels and push its handle; no free slot is
 * a script error.  The original tests for result 2 as the size error while
 * the manager reports 3, so a rejected size raises no error and the unset
 * handle (0) is pushed; that is reproduced. */
static int Opcode_Ext1_RainCreate(OpenBGI_t* o, Thread_t* t) // C0 40: w, h → handle
{
	uint32_t handle = 0;
	int h = (int)Thread_Pop(t);
	int w = (int)Thread_Pop(t);
	switch(Gfx_RainCreate(o, o->gfx.gfx, &handle, w, h))
	{
		case 1: ScriptError(o, MSG_NO_MORE_RAIN_SCREENS, t); break;
		case 2: EXT_ERROR(o, t, MSG_BAD_FX_SCREEN_SIZE, w, h); break;
		default: break;
	}
	Thread_Push(t, handle);
	return 0;
}

static int Opcode_Ext1_RainDelete(OpenBGI_t* o, Thread_t* t) // C0 41: handle →
{
	if(!Gfx_RainDelete(o, o->gfx.gfx, Thread_Pop(t)))
		ScriptError(o, MSG_BAD_RAIN_HANDLE, t);
	return 0;
}

// start the rain with a fresh generator, aged by prerollMs milliseconds so it does not begin empty
static int Opcode_Ext1_RainStart(OpenBGI_t* o, Thread_t* t) // C0 42: handle, prerollMs →
{
	uint32_t preroll = Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(!Gfx_RainStart(o, o->gfx.gfx, h, preroll))
		ScriptError(o, MSG_BAD_RAIN_HANDLE, t);
	return 0;
}

/* the mask bitmap of the screen: a gray (mode 3) bitmap of the screen's
 * own size, or -1 for none; a missing or unsuitable bitmap is a script error */
static int Opcode_Ext1_RainSetMask(OpenBGI_t* o, Thread_t* t) // C0 43: handle, bmp →
{
	int bmp = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	switch(Gfx_RainSetMask(o, o->gfx.gfx, h, bmp))
	{
		case 4: EXT_ERROR(o, t, MSG_RAIN_MASK_NOT_EXIST, bmp); break;
		case 5: EXT_ERROR(o, t, MSG_RAIN_MASK_INVALID, bmp); break;
		case NO_OBJECT: ScriptError(o, MSG_BAD_RAIN_HANDLE, t); break;
		default: break;
	}
	return 0;
}

static int Opcode_Ext1_RainShow(OpenBGI_t* o, Thread_t* t) // C0 44: handle, on →
{
	int on = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(!Gfx_RainShow(o, o->gfx.gfx, h, on))
		ScriptError(o, MSG_BAD_RAIN_HANDLE, t);
	return 0;
}

// place the screen at (x, y) on the display with an effect mode, a level and a priority
static int Opcode_Ext1_RainSetDraw(OpenBGI_t* o, Thread_t* t) // C0 45: handle, x, y, effect, level, prio →
{
	int prio = (int)Thread_Pop(t);
	int level = (int)Thread_Pop(t);
	int effect = (int)Thread_Pop(t);
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	CheckPriority(o, (uint32_t)prio, t);
	CheckAlpha(o, (uint32_t)level, t);
	effect = (int)CheckEffectMode(o, (uint32_t)effect, t);
	if(Gfx_RainSetDraw(o, o->gfx.gfx, h, x, y, effect, level, prio) == NO_OBJECT)
		ScriptError(o, MSG_BAD_RAIN_HANDLE, t);
	return 0;
}

/* the box the drops live in: they are born at height yTop with x in
 * [xMin, xMax) and z in the given range, and die at or below yBottom */
static int Opcode_Ext1_RainSetArea(OpenBGI_t* o, Thread_t* t) // C0 46: handle, xMin, yTop, zMin, xMax, yBottom, zMax →
{
	int zMax = (int)Thread_Pop(t);
	int yBottom = (int)Thread_Pop(t);
	int xMax = (int)Thread_Pop(t);
	int zMin = (int)Thread_Pop(t);
	int yTop = (int)Thread_Pop(t);
	int xMin = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(Gfx_RainSetArea(o, o->gfx.gfx, h, xMin, yTop, zMin, xMax, yBottom, zMax) == NO_OBJECT)
		ScriptError(o, MSG_BAD_RAIN_HANDLE, t);
	return 0;
}

/* map the result of a one-value rain setter to a script error: 3 the value
 * was rejected (`badValueMsg` takes it), NO_OBJECT unknown handle */
static void Ext1_RainValueResult(OpenBGI_t* o, Thread_t* t, int r, const char* badValueMsg, int value)
{
	if(r == 3)
		EXT_ERROR(o, t, badValueMsg, value);
	else if(r == NO_OBJECT)
		ScriptError(o, MSG_BAD_RAIN_HANDLE, t);
}

// the distance a drop falls per stage (0 is rejected)
static int Opcode_Ext1_RainSetFall(OpenBGI_t* o, Thread_t* t) // C0 47: handle, n →
{
	int n = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	Ext1_RainValueResult(o, t, Gfx_RainSetFall(o, o->gfx.gfx, h, n), MSG_BAD_RAIN_FALL, n);
	return 0;
}

// the length of a drop's streak (0 is rejected)
static int Opcode_Ext1_RainSetLength(OpenBGI_t* o, Thread_t* t) // C0 48: handle, n →
{
	int n = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	Ext1_RainValueResult(o, t, Gfx_RainSetLength(o, o->gfx.gfx, h, n), MSG_BAD_RAIN_LENGTH, n);
	return 0;
}

// the ARGB colour of the streaks
static int Opcode_Ext1_RainSetColour(OpenBGI_t* o, Thread_t* t) // C0 49: handle, argb →
{
	uint32_t argb = Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(Gfx_RainSetColour(o, o->gfx.gfx, h, argb) == NO_OBJECT)
		ScriptError(o, MSG_BAD_RAIN_HANDLE, t);
	return 0;
}

// the number of drops born per stage
static int Opcode_Ext1_RainSetPerStage(OpenBGI_t* o, Thread_t* t) // C0 4A: handle, n →
{
	int n = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(Gfx_RainSetPerStage(o, o->gfx.gfx, h, n) == NO_OBJECT)
		ScriptError(o, MSG_BAD_RAIN_HANDLE, t);
	return 0;
}

// the milliseconds per stage (0 is rejected)
static int Opcode_Ext1_RainSetStageMs(OpenBGI_t* o, Thread_t* t) // C0 4B: handle, ms →
{
	int n = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	Ext1_RainValueResult(o, t, Gfx_RainSetStageMs(o, o->gfx.gfx, h, n), MSG_BAD_RAIN_STAGE_TIME, n);
	return 0;
}

// the camera position
static int Opcode_Ext1_RainSetCamera(OpenBGI_t* o, Thread_t* t) // C0 4C: handle, x, y, z →
{
	int z = (int)Thread_Pop(t);
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(Gfx_RainSetCamera(o, o->gfx.gfx, h, x, y, z) == NO_OBJECT)
		ScriptError(o, MSG_BAD_RAIN_HANDLE, t);
	return 0;
}

// the camera angles, in 0.1 degree units
static int Opcode_Ext1_RainSetAngles(OpenBGI_t* o, Thread_t* t) // C0 4D: handle, a, b, c →
{
	int c = (int)Thread_Pop(t);
	int b = (int)Thread_Pop(t);
	int a = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(Gfx_RainSetAngles(o, o->gfx.gfx, h, a, b, c) == NO_OBJECT)
		ScriptError(o, MSG_BAD_RAIN_HANDLE, t);
	return 0;
}

// the projection distance, which is also the near plane (0 is rejected)
static int Opcode_Ext1_RainSetDistance(OpenBGI_t* o, Thread_t* t) // C0 4E: handle, n →
{
	int n = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	Ext1_RainValueResult(o, t, Gfx_RainSetDistance(o, o->gfx.gfx, h, n), MSG_BAD_RAIN_PROJECTION, n);
	return 0;
}

/* switch the particle and rain effects on or off and set their frame rate;
 * a rate outside 1 .. 1000 is a script error */
static int Opcode_Ext1_EffectFps(OpenBGI_t* o, Thread_t* t) // C0 4F: enable, fps →
{
	uint32_t fps = Thread_Pop(t);
	int enable = (int)Thread_Pop(t);
	if(!Fx_SetEffectFps(o, enable, fps))
		EXT_ERROR(o, t, MSG_BAD_FRAME_RATE, fps);
	return 0;
}

// -------------------------------------------------------------------------
// wind tables
// -------------------------------------------------------------------------

/* load a "bwef" table from the file `name` of archive `arc` into `out` (8
 * bytes per entry; `base` is added to every entry's first number) and its
 * entry count into *count.  Pushes 0, or 0x80000001 for a missing or empty
 * file, 0x80000002 for a bad magic, 0x80000003 for a size that does not
 * match the count; no script error.
 *
 * The argument order is the one the programs push: Nursery Rhyme's
 * anmmngrm calls it as (out, &count, "nrarc05.arc", <voice name>, <first
 * mouth bitmap>) for the lip data of a voice - one entry per step, the
 * mouth frame to show (plus `base`) and the time of a step. */
static int Opcode_Ext1_LoadBwef(OpenBGI_t* o, Thread_t* t) // C0 F0: out, &count, arc, name, base → result
{
	uint32_t base = Thread_Pop(t);
	const char* name = (const char*)PopPtr(o, t);
	const char* arc = (const char*)PopPtr(o, t);
	int32_t* count = (int32_t*)PopPtr(o, t);
	BwefEntry_t* out = (BwefEntry_t*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)LoadBwef(o, arc, name, out, count, base));
	return 0;
}

// register the handlers of the family (Vm_FillTable picks those of the selected engine profile)
void Vm_OptableC0Init(OpenBGI_t* o)
{
	static const OpEntry_t ops[] = {
		{0x00, Opcode_Ext1_PtclCreate, GEN_FIRST, GEN_LAST},
		{0x01, Opcode_Ext1_PtclDelete, GEN_FIRST, GEN_LAST},
		{0x04, Opcode_Ext1_PtclShow, GEN_FIRST, GEN_LAST},
		{0x05, Opcode_Ext1_PtclSetDraw, GEN_FIRST, GEN_LAST},
		{0x06, Opcode_Ext1_PtclSetLayers, GEN_1_599, GEN_LAST},
		{0x08, Opcode_Ext1_PtclRedraw, GEN_FIRST, GEN_LAST},
		{0x09, Opcode_Ext1_PtclSetAuto, GEN_FIRST, GEN_LAST},
		{0x0A, Opcode_Ext1_PtclSetRectLimit, GEN_FIRST, GEN_LAST},
		{0x0B, Opcode_Ext1_PtclSetCamera, GEN_FIRST, GEN_LAST},
		{0x0C, Opcode_Ext1_PtclSetInterval, GEN_FIRST, GEN_LAST},
		{0x0D, Opcode_Ext1_PtclPrerun, GEN_FIRST, GEN_LAST},
		{0x0F, Opcode_Ext1_PtclClear, GEN_FIRST, GEN_LAST},
		{0x10, Opcode_Ext1_PtclSetWind, GEN_FIRST, GEN_LAST},
		{0x20, Opcode_Ext1_PtclGroupA, GEN_FIRST, GEN_LAST},
		{0x18, Opcode_Ext1_PtclAnimation, GEN_1_69_451, GEN_LAST},
		{0x1A, Opcode_Ext1_PtclAltAnimation, GEN_1_622, GEN_LAST},
		{0x1B, Opcode_Ext1_PtclAltLevel, GEN_1_622, GEN_LAST},
		{0x1F, Opcode_Ext1_PtclAnimMode, GEN_1_69_476, GEN_LAST},
		{0x24, Opcode_Ext1_PtclBitmapA, GEN_FIRST, GEN_LAST},
		{0x25, Opcode_Ext1_PtclParamA, GEN_FIRST, GEN_LAST},
		/* 1.29 has only the particles of type A, at C0 10, C0 14 and C0 15 */
		{0x10, Opcode_Ext1_PtclGroupA, GEN_1_29, GEN_1_29},
		{0x14, Opcode_Ext1_PtclBitmapA, GEN_1_29, GEN_1_29},
		{0x15, Opcode_Ext1_PtclParamA, GEN_1_29, GEN_1_29},
		{0x28, Opcode_Ext1_PtclGroupB, GEN_FIRST, GEN_LAST},
		{0x29, Opcode_Ext1_PtclPatternBExtra, GEN_1_69_476, GEN_LAST},
		{0x2C, Opcode_Ext1_PtclBitmapB, GEN_FIRST, GEN_LAST},
		{0x2D, Opcode_Ext1_PtclParamB, GEN_FIRST, GEN_LAST},
		{0x40, Opcode_Ext1_RainCreate, GEN_FIRST, GEN_LAST},
		{0x41, Opcode_Ext1_RainDelete, GEN_FIRST, GEN_LAST},
		{0x42, Opcode_Ext1_RainStart, GEN_FIRST, GEN_LAST},
		{0x43, Opcode_Ext1_RainSetMask, GEN_FIRST, GEN_LAST},
		{0x44, Opcode_Ext1_RainShow, GEN_FIRST, GEN_LAST},
		{0x45, Opcode_Ext1_RainSetDraw, GEN_FIRST, GEN_LAST},
		{0x46, Opcode_Ext1_RainSetArea, GEN_FIRST, GEN_LAST},
		{0x47, Opcode_Ext1_RainSetFall, GEN_FIRST, GEN_LAST},
		{0x48, Opcode_Ext1_RainSetLength, GEN_FIRST, GEN_LAST},
		{0x49, Opcode_Ext1_RainSetColour, GEN_FIRST, GEN_LAST},
		{0x4A, Opcode_Ext1_RainSetPerStage, GEN_FIRST, GEN_LAST},
		{0x4B, Opcode_Ext1_RainSetStageMs, GEN_FIRST, GEN_LAST},
		{0x4C, Opcode_Ext1_RainSetCamera, GEN_FIRST, GEN_LAST},
		{0x4D, Opcode_Ext1_RainSetAngles, GEN_FIRST, GEN_LAST},
		{0x4E, Opcode_Ext1_RainSetDistance, GEN_FIRST, GEN_LAST},
		{0x4F, Opcode_Ext1_EffectFps, GEN_FIRST, GEN_LAST},
		{0xF0, Opcode_Ext1_LoadBwef, GEN_FIRST, GEN_LAST},
		{0xC0, Opcode_Ext1_SplineCreate, GEN_1_535, GEN_LAST},
		{0xC1, Opcode_Ext1_SplineDelete, GEN_1_535, GEN_LAST},
		{0xC2, Opcode_Ext1_SplineSetPoints, GEN_1_535, GEN_LAST},
		{0xC3, Opcode_Ext1_SplineGetPoint, GEN_1_535, GEN_LAST},
	};
	Vm_FillTable(o, o->vm.optableC0, OPFAM_C0, ops, BGI_COUNTOF(ops));
}
