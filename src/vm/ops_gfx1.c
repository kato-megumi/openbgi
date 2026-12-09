/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * ops_gfx1.c - the "91 xx" graphics instruction family: the vector-map
 * generators, bitmap transforms, the multi-layer background, the effector
 * objects, window font / style settings, rich text output, the ruby
 * dictionary and the sprite panel, plus the switches and font settings
 * that the later builds added at the low end of the family (91 00 .. 0F).
 *
 * Same conventions as ops_gfx0.c: operands are popped in the original
 * order, "a, b → r" means b is on top of the stack, the Check* validators
 * raise and never return, result codes map to script errors.  Handlers that
 * install a wait object (the text output, 91 90 / 91 92) return scheduler
 * code 2 (end of turn, the thread blocked until the object completes);
 * everything else returns 0.  An instruction that exists only from some
 * build on names that build in its comment ("1.529 on"); the generation
 * ranges of the table at the end of the file select the handlers for the
 * running profile.  The table is declared in bgi/vm.h.
 */
#include "bgi/vm.h"
#include "bgi/wait.h"
#include "bgi/waitobj.h"
#include "bgi/error.h"
#include "bgi/sys.h"
#include "bgi/msg.h"
#include "bgi/panel.h"
#include "bgi/gfx.h"
#include "bgi/display.h"
#include "bgi/gfx/dispobj.h"
#include "bgi/gfx/gfxmgr.h"
#include "bgi/gfx/bmpops.h"
#include "bgi/gfx/bmpmgr.h"
#include "bgi/gfx/text.h"
#include "bgi/codec.h"
#include "bgi/file.h"
#include "bgi/core.h"
#include <math.h>

// raise a script error with a formatted message; never returns
#define GFX_ERROR(o, t, ...)        \
	do                              \
	{                               \
		char msg_[0x104];           \
		sprintf(msg_, __VA_ARGS__); \
		ScriptError(o, msg_, (t));  \
	} while(0)

// -------------------------------------------------------------------------
// 91 00 .. 91 0D : switches of the later builds (stored, see docs/dev/versions.md)
// -------------------------------------------------------------------------

/* 91 00 (1.653 on): on →
 * A flag of that build's frame presentation: when set, the frame is
 * presented even without a pending request.  Stored only; the display
 * here has no counterpart. */
/* a switch of the 64-bit build's picture routines.  The original knows
 * the keys 0x1220000 and 0x80111600 and answers 1 for them, 0 for any
 * other; neither has something to switch here. */
static int Opcode_Gfx1_SetPictureSwitch(OpenBGI_t* o, Thread_t* t) // 91 0A (1.685): key, value → ok
{
	uint32_t key;
	Thread_Pop(t);
	key = Thread_Pop(t);
	Thread_Push(t, key == 0x1220000u || key == 0x80111600u);
	return 0;
}

static int Opcode_Gfx1_SetPresentAlways(OpenBGI_t* o, Thread_t* t)
{
	o->ops.presentAlways = (int)Thread_Pop(t);
	return 0;
}

/* 91 06 (1.616 on): x, y →
 * An offset added to the draw position of every object whose followOffset
 * parameter is set (setParam 0xC4, the default); the display is redrawn in
 * full. */
static int Opcode_Gfx1_SetGlobalOffset(OpenBGI_t* o, Thread_t* t)
{
	int32_t y = (int32_t)Thread_Pop(t), x = (int32_t)Thread_Pop(t);
	o->gfx.dispGlobalOffset[0] = x;
	o->gfx.dispGlobalOffset[1] = y;
	Gfx_InvalidateAll(o->gfx.gfx);
	return 0;
}

/* 91 55 (1.529 on): h, h2 → code
 * Mask sprite h by the picture of sprite h2 at h2's position; h2 = 0
 * unlinks.  The code of Gfx_SpriteLinkMask is pushed as it is: 0 ok, 0xB
 * the same sprite or an unknown h2, 0xD already linked / nothing linked,
 * 0xE the mask sprite is in use, 0xF it had no user, 0xFF no sprite h. */
static int Opcode_Gfx1_SpriteLinkMask(OpenBGI_t* o, Thread_t* t)
{
	uint32_t h2 = Thread_Pop(t), h = Thread_Pop(t);
	Thread_Push(t, (uint32_t)GfxCall_SpriteLinkMask(o, h, h2));
	return 0;
}

/* 91 09 (1.653 on): mode → ok
 * mode 0 or 1 selects which of two stored limits a size clamp of that
 * build uses; 1 is pushed when the mode was accepted, 0 otherwise.
 * Stored only. */
static int Opcode_Gfx1_SetSizeLimitSelect(OpenBGI_t* o, Thread_t* t)
{
	uint32_t v = Thread_Pop(t);
	if(v <= 1)
		o->ops.sizeLimitSelect = (int)v;
	Thread_Push(t, v <= 1);
	return 0;
}

/* 91 0D (1.547 on): on →
 * When set, a variable-pitch face (one EnumFontFamiliesEx reports as
 * such) gets no half-width glyph advance adjustment in that build's glyph
 * renderer.  Stored only: the glyph renderer here takes its advances from
 * the font. */
static int Opcode_Gfx1_SetPropFontAdvance(OpenBGI_t* o, Thread_t* t)
{
	o->ops.propFontAdvance = (int)Thread_Pop(t);
	return 0;
}

/* 91 0E (1.529 on): face, sx, sy, dx, dy →
 * A per-face glyph correction of that build's font cache: the scales are
 * 16.16 in 1.0 .. 2.0, the offsets 16.16 as well, at most 1 - 1/s
 * (computed as 65536.0 - 2^32 / s in double and truncated, as the original
 * does; Sen no Hatou's ipl._bp passes an offset of 0x3333 with a scale of
 * 1.33).  An out-of-range scale or offset is a script error.  Stored only:
 * the glyph renderer here takes the faces as FreeType gives them. */
typedef struct FaceAdjust
{
	char face[0x20];        // the face name
	int32_t sx, sy, dx, dy; // scales and offsets (16.16)
	struct FaceAdjust* next;
} FaceAdjust_t;

static int Opcode_Gfx1_SetFaceAdjust(OpenBGI_t* o, Thread_t* t)
{
	int32_t dy = (int32_t)Thread_Pop(t), dx = (int32_t)Thread_Pop(t), sy = (int32_t)Thread_Pop(t),
			sx = (int32_t)Thread_Pop(t);
	const char* face = (const char*)PopPtr(o, t);
	FaceAdjust_t* a;
	int32_t sxv;
	if(sx == 0 && sy == 0 && dx == 0 && dy == 0)
	{ // all zero clears the entry (1.588 on; 1.529 rejects it as a bad scale)
		for(a = o->ops.faceAdjust; a; a = a->next)
			if(strcmp(a->face, face) == 0)
				a->sx = a->sy = a->dx = a->dy = 0;
		return 0;
	}
	// from 1.588 a zero x scale stands for the y scale
	if((sx != 0 && (sx < 0x10000 || sx > 0x20000)) || sy < 0x10000 || sy > 0x20000)
		GFX_ERROR(o, t, MSG_BAD_FACE_SCALE, (unsigned)sx, (unsigned)sy);
	sxv = sx ? sx : sy;
	if(dx > (int32_t)(65536.0 - 4294967296.0 / sxv) || dy > (int32_t)(65536.0 - 4294967296.0 / sy))
		GFX_ERROR(o, t, MSG_BAD_FACE_COORDS, (unsigned)dx, (unsigned)dy);
	for(a = o->ops.faceAdjust; a; a = a->next)
		if(strcmp(a->face, face) == 0)
			break;
	if(!a)
	{
		a = (FaceAdjust_t*)BGI_Calloc(sizeof *a);
		snprintf(a->face, sizeof a->face, "%s", face);
		a->next = o->ops.faceAdjust;
		o->ops.faceAdjust = a;
	}
	a->sx = sx;
	a->sy = sy;
	a->dx = dx;
	a->dy = dy;
	return 0;
}

/* 91 0F (1.529 on): fontNo, size, width, bold, a, b →
 * Open the font in the cache ahead of use and store two values on it: the
 * extra width (and fixed-pitch advance) of its glyphs when drawn upright
 * (a) and in italics (b) by the inline text markup.  An unknown font
 * number, a bad size or a bad width is a script error. */
static int Opcode_Gfx1_FontPreopen(OpenBGI_t* o, Thread_t* t)
{
	int handle;
	int width, size, fontNo, bold, extraUpright, extraItalic;
	const char* name;
	extraItalic = (int)Thread_Pop(t);
	extraUpright = (int)Thread_Pop(t);
	bold = (int)Thread_Pop(t);
	width = (int)Thread_Pop(t);
	size = (int)Thread_Pop(t);
	fontNo = (int)Thread_Pop(t);
	name = FontNameByNo(o, fontNo);
	if(!name)
		GFX_ERROR(o, t, MSG_BAD_FONT_NO, fontNo);
	switch((uint32_t)BmpMgr_FontOpenExtra(o, o->gfx.bmpMgr, &handle, name, size, width, bold, extraUpright, extraItalic))
	{
		case 0x80000002u: GFX_ERROR(o, t, MSG_BAD_FONT_SIZE, size); break;
		case 0x80000003u: GFX_ERROR(o, t, MSG_BAD_FONT_WIDTH, width); break;
		default: break;
	}
	return 0;
}

/* 91 04 (1.659 on): slot, data, size, arc, name, mode → code
 * DCProcRegisterBmp (aokana 0x1400e2b30): a picture held by the script,
 * DSC-compressed or plain, registered into the bitmap manager the way
 * "90 10" loads one.  The vendor decodes on a worker thread and its wait
 * ends with the code at proc+0x38 pushed: 0 ok, 1 the data is no
 * picture, 2 the manager refused the slot, -1 a decode that came out
 * empty.  slot -1 registers nothing.  The engine here runs on one
 * thread: the decode happens in place and the code goes to the script
 * at once.  A non-null `name` files the DECODED image under (arc, name)
 * in the loader's cache, as the original's two stores do (the always-on
 * one when mode is set, the "90 03" one otherwise - the port has the
 * one cache, and without "90 03" the call stores nothing).  The
 * vendor's extractor also takes a CompressedBG beside the DSC cover. */
static int Opcode_Gfx1_RegisterBmp(OpenBGI_t* o, Thread_t* t)
{
	int32_t mode = (int32_t)Thread_Pop(t);
	const char* name = (const char*)PopPtr(o, t);
	const char* arc = (const char*)PopPtr(o, t);
	uint32_t size = Thread_Pop(t);
	const void* data = PopPtr(o, t);
	int32_t slot = (int32_t)Thread_Pop(t);
	void* decoded = NULL;
	const void* img;
	uint32_t imgSize;
	int code = 0;

	(void)mode;
	if(!data || size == 0)
	{ // the worker's empty answer: nothing registered, nothing filed
		Thread_Push(t, 0xFFFFFFFFu);
		return 0;
	}
	img = data;
	imgSize = size;
	if(BGI_IsDsc(data))
	{
		decoded = BGI_Alloc(BGI_DscOutSize(data));
		img = decoded;
		imgSize = BGI_DscDecode(o, data, decoded);
	}
	else if(BGI_IsCbg(data))
	{
		decoded = BGI_Alloc(BGI_CbgOutSize(data));
		img = decoded;
		imgSize = BGI_CbgDecode(data, decoded) == 0 ? BGI_CbgOutSize(data) : 0;
	}
	if(imgSize == 0)
	{
		BGI_Free(decoded);
		Thread_Push(t, 0xFFFFFFFFu);
		return 0;
	}
	if(slot != -1)
		code = BmpOp_PutRaw(o, slot, img);
	if(code == 0 && name)
		Loader_CacheAdd(o, arc, name, img, imgSize);
	BGI_Free(decoded);
	Thread_Push(t, (uint32_t)code);
	return 0;
}

/* 91 05 (1.669 on): bmp, x, y, prio → code
 * The composed scene up to priority `prio` into the existing RGB32
 * bitmap `bmp` (aokana 0x1400e2ac0): the vendor looks the slot up
 * (none → 2, another mode than the plain 32-bit RGB → 1), clears the
 * destination and draws every object of priority <= (prio << 16) |
 * 0xFFFF at the camera (x, y).  The port's compositor takes the plain
 * script priority (its own keys are prio << 20) and has no camera: the
 * capture is at the origin, and x / y are taken and dropped. */
static int Opcode_Gfx1_CaptureScene(OpenBGI_t* o, Thread_t* t)
{
	int prio = (int)Thread_Pop(t);
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	int bmp = (int)Thread_Pop(t);
	Bmp_t info;

	(void)x;
	(void)y;
	if(!BmpOp_GetInfo(o, &info, bmp))
	{
		Thread_Push(t, 2);
		return 0;
	}
	if(info.mode != PM_RGB32)
	{
		Thread_Push(t, 1);
		return 0;
	}
	BmpOp_Clear(o, bmp, 0);
	Compositor_Snapshot(o, o->gfx.gfx->comp, &info, prio);
	Thread_Push(t, 0);
	return 0;
}

// -------------------------------------------------------------------------
// 91 10 .. 91 15 : vector (displacement) map generators
// -------------------------------------------------------------------------

/* The generators fill a vector-map bitmap slot (pixel mode PM_VECTOR) with
 * a displacement field; each maps the BmpOp_Vec* codes 0x80000001 (no
 * bitmap in the slot) and 0x80000003 (the slot is not a vector map) to
 * script errors, plus the generator's own range check where it has one. */

static int Opcode_Gfx1_VecStretchRange(OpenBGI_t* o, Thread_t* t) // 91 10: slot, ox, oy, rw, rh →
{
	int rh = (int)Thread_Pop(t), rw = (int)Thread_Pop(t);
	int oy = (int)Thread_Pop(t), ox = (int)Thread_Pop(t);
	int slot = (int)Thread_Pop(t);
	switch(BmpOp_VecStretchRange(o, slot, ox, oy, rw, rh))
	{
		case(int)0x80000001: GFX_ERROR(o, t, MSG_BMP_DST_NOT_EXIST, slot); break;
		case(int)0x80000003: GFX_ERROR(o, t, MSG_VEC_DST_NOT_VECTOR, slot); break;
		case(int)0x80000005: GFX_ERROR(o, t, MSG_BAD_STRETCH_RANGE, rw, rh); break;
		default: break;
	}
	return 0;
}

static int Opcode_Gfx1_VecRandom(OpenBGI_t* o, Thread_t* t) // 91 11: slot, amplitude →
{
	int amplitude = (int)Thread_Pop(t);
	int slot = (int)Thread_Pop(t);
	switch(BmpOp_VecRandom(o, slot, amplitude))
	{
		case(int)0x80000001: GFX_ERROR(o, t, MSG_BMP_DST_NOT_EXIST, slot); break;
		case(int)0x80000003: GFX_ERROR(o, t, MSG_VEC_DST_NOT_VECTOR, slot); break;
		default: break;
	}
	return 0;
}

static int Opcode_Gfx1_VecRipple(OpenBGI_t* o, Thread_t* t) // 91 12: slot, cx, cy, period, phase, amplitude →
{
	int amplitude = (int)Thread_Pop(t), phase = (int)Thread_Pop(t), period = (int)Thread_Pop(t);
	int cy = (int)Thread_Pop(t), cx = (int)Thread_Pop(t);
	int slot = (int)Thread_Pop(t);
	switch(BmpOp_VecRipple(o, slot, cx, cy, period, phase, amplitude))
	{
		case(int)0x80000001: GFX_ERROR(o, t, MSG_BMP_DST_NOT_EXIST, slot); break;
		case(int)0x80000003: GFX_ERROR(o, t, MSG_VEC_DST_NOT_VECTOR, slot); break;
		case(int)0x80000006: GFX_ERROR(o, t, MSG_BAD_RIPPLE_PERIOD, period); break;
		default: break;
	}
	return 0;
}

static int Opcode_Gfx1_VecPolar(OpenBGI_t* o, Thread_t* t) // 91 13: slot, cx, cy, angle, k →
{
	int k = (int)Thread_Pop(t);
	int32_t angle = (int32_t)Thread_Pop(t);
	int cy = (int)Thread_Pop(t), cx = (int)Thread_Pop(t);
	int slot = (int)Thread_Pop(t);
	switch(BmpOp_VecPolar(o, slot, cx, cy, angle, k))
	{
		case(int)0x80000001: GFX_ERROR(o, t, MSG_BMP_DST_NOT_EXIST, slot); break;
		case(int)0x80000003: GFX_ERROR(o, t, MSG_VEC_DST_NOT_VECTOR, slot); break;
		default: break;
	}
	return 0;
}

static int Opcode_Gfx1_VecBendAngle(OpenBGI_t* o, Thread_t* t) // 91 14: slot, cx, cy, angle, radius →
{
	int radius = (int)Thread_Pop(t);
	int32_t angle = (int32_t)Thread_Pop(t);
	int cy = (int)Thread_Pop(t), cx = (int)Thread_Pop(t);
	int slot = (int)Thread_Pop(t);
	switch(BmpOp_VecBendAngle(o, slot, cx, cy, angle, radius))
	{
		case(int)0x80000001: GFX_ERROR(o, t, MSG_BMP_DST_NOT_EXIST, slot); break;
		case(int)0x80000003: GFX_ERROR(o, t, MSG_VEC_DST_NOT_VECTOR, slot); break;
		case(int)0x80000008: GFX_ERROR(o, t, MSG_BAD_BEND_ANGLE, angle, radius); break;
		default: break;
	}
	return 0;
}

static int Opcode_Gfx1_VecBend(OpenBGI_t* o, Thread_t* t) // 91 15: slot, cx, cy, radius, height →
{
	int height = (int)Thread_Pop(t), radius = (int)Thread_Pop(t);
	int cy = (int)Thread_Pop(t), cx = (int)Thread_Pop(t);
	int slot = (int)Thread_Pop(t);
	switch(BmpOp_VecBend(o, slot, cx, cy, radius, height))
	{
		case(int)0x80000001: GFX_ERROR(o, t, MSG_BMP_DST_NOT_EXIST, slot); break;
		case(int)0x80000003: GFX_ERROR(o, t, MSG_VEC_DST_NOT_VECTOR, slot); break;
		case(int)0x80000008: GFX_ERROR(o, t, MSG_BAD_BEND_DEGREE, radius, height); break;
		default: break;
	}
	return 0;
}

/* 91 16 (1.492 on): slot, periodX, phaseX, ampX, periodY, phaseY, ampY →
 * A sine-wave vector field with independent horizontal and vertical waves
 * (BmpOp_VecSine). */
static int Opcode_Gfx1_VecSine(OpenBGI_t* o, Thread_t* t)
{
	int ampY = (int)Thread_Pop(t), phaseY = (int)Thread_Pop(t), periodY = (int)Thread_Pop(t);
	int ampX = (int)Thread_Pop(t), phaseX = (int)Thread_Pop(t), periodX = (int)Thread_Pop(t);
	int slot = (int)Thread_Pop(t);
	switch(BmpOp_VecSine(o, slot, periodX, phaseX, ampX, periodY, phaseY, ampY))
	{
		case(int)0x80000001: GFX_ERROR(o, t, MSG_BMP_DST_NOT_EXIST, slot); break;
		case(int)0x80000003: GFX_ERROR(o, t, MSG_VEC_DST_NOT_VECTOR, slot); break;
		default: break;
	}
	return 0;
}

// -------------------------------------------------------------------------
// 91 18 .. 91 1F : bitmap transforms
// -------------------------------------------------------------------------

/* The shared body of "91 18" (blend) and "91 19" (copy): dst, x, y, src, cx,
 * cy, angle, sx, sy, level, smooth →.  Draws `src` into `dst` rotated by
 * `angle` about (cx, cy) and scaled by (sx, sy), placed at (x, y); the
 * positions and scales are 16.16, `level` the blend level (0 .. 0x100,
 * validated), `smooth` selects bilinear sampling.  The copy form replaces
 * the destination pixels instead of blending over them.  Result codes: 1
 * no destination bitmap, 2 no source bitmap, 3 a scale out of range. */
static int Gfx1_Xform(OpenBGI_t* o, Thread_t* t, int copy)
{
	int smooth = (int)Thread_Pop(t), level = (int)Thread_Pop(t);
	int32_t sy = (int32_t)Thread_Pop(t), sx = (int32_t)Thread_Pop(t), angle = (int32_t)Thread_Pop(t);
	int32_t cy = (int32_t)Thread_Pop(t), cx = (int32_t)Thread_Pop(t);
	int src = (int)Thread_Pop(t);
	int32_t y = (int32_t)Thread_Pop(t), x = (int32_t)Thread_Pop(t);
	int dst = (int)Thread_Pop(t), r;
	CheckAlpha(o, level, t);
	r = copy ? BmpOp_XformCopy(o, dst, x, y, src, cx, cy, angle, sx, sy, level, smooth)
			 : BmpOp_Xform(o, dst, x, y, src, cx, cy, angle, sx, sy, level, smooth);
	switch(r)
	{
		case 1: GFX_ERROR(o, t, MSG_XFORM_OUT_INVALID, dst); break;
		case 2: GFX_ERROR(o, t, MSG_REF_BMP_INVALID, src); break;
		case 3: GFX_ERROR(o, t, MSG_BAD_SCALE2, sx, sy); break;
		default: break;
	}
	return 0;
}

static int Opcode_Gfx1_Xform(OpenBGI_t* o, Thread_t* t) // 91 18: dst, x, y, src, cx, cy, angle, sx, sy, level, smooth →
{
	return Gfx1_Xform(o, t, 0);
}

static int Opcode_Gfx1_XformCopy(OpenBGI_t* o, Thread_t* t) // 91 19: dst, x, y, src, cx, cy, angle, sx, sy, level, smooth →
{
	return Gfx1_Xform(o, t, 1);
}

// scale src by (sx, sy) (16.16) into dst; the source must be true colour
int Opcode_Gfx1_Resample(OpenBGI_t* o, Thread_t* t) // 91 1C (1.29: 90 1C): dst, src, sx, sy, smooth →
{
	int smooth = (int)Thread_Pop(t);
	int32_t sy = (int32_t)Thread_Pop(t), sx = (int32_t)Thread_Pop(t);
	int src = (int)Thread_Pop(t), dst = (int)Thread_Pop(t);
	switch(BmpOp_Resample(o, dst, src, sx, sy, smooth))
	{
		case 1: GFX_ERROR(o, t, MSG_RESAMPLE_DST_INVALID, dst); break;
		case 2: GFX_ERROR(o, t, MSG_RESAMPLE_SRC_INVALID, src); break;
		case 3: GFX_ERROR(o, t, MSG_RESAMPLE_SRC_NOT_TRUECOLOR, src); break;
		case 4: GFX_ERROR(o, t, MSG_BAD_STRETCH_RATE, sx, sy); break;
		default: break;
	}
	return 0;
}

/* 91 1B (1.492 on): dst, src, cx, cy, level →
 * The gathering add of the screen-group transition (BmpOp_GatherAdd): the
 * pixels of src are drawn toward its centre by the 16.16 gathering rates
 * cx, cy (at most 1.0) and added to dst with saturation, attenuated by
 * level (0 .. 0x100).  Both bitmaps must be 32-bit. */
static int Opcode_Gfx1_GatherAdd(OpenBGI_t* o, Thread_t* t)
{
	uint32_t level = Thread_Pop(t);
	uint32_t cy = Thread_Pop(t), cx = Thread_Pop(t);
	int src = (int)Thread_Pop(t), dst = (int)Thread_Pop(t);
	switch(BmpOp_GatherAdd(o, dst, src, cx, cy, level))
	{
		case 1: GFX_ERROR(o, t, MSG_OUT_BMP_INVALID, dst); break;
		case 2: GFX_ERROR(o, t, MSG_RESAMPLE_SRC_INVALID, src); break;
		case 4: GFX_ERROR(o, t, MSG_BAD_GATHER_RATE, (int)cx, (int)cy); break;
		case 5: GFX_ERROR(o, t, MSG_BAD_ATTENUATION, (int)level); break;
		default: break;
	}
	return 0;
}

/* 91 1D (1.492 on): dst, src, mode, colour, level →
 * The colour modes of the bust-shot control (BmpOp_ColourMode): src into
 * dst through mode 0 copy, 1 blend toward src XOR colour, 2 luminance
 * tint, 3 blend toward the colour, 4 add the colour, at `level` (0 ..
 * 0x100).  An unknown mode is a script error. */
static int Opcode_Gfx1_ColourMode(OpenBGI_t* o, Thread_t* t)
{
	int level = (int)Thread_Pop(t);
	uint32_t colour = Thread_Pop(t);
	int mode = (int)Thread_Pop(t);
	int src = (int)Thread_Pop(t), dst = (int)Thread_Pop(t);
	CheckAlpha(o, (uint32_t)level, t);
	if(o->engine.profile->gen < GEN_1_521 && (unsigned)mode > 2) // 1.501 has the modes 0 to 2 only
		GFX_ERROR(o, t, MSG_BAD_PROCESS_TYPE, mode);
	switch(BmpOp_ColourMode(o, dst, src, mode, colour, level))
	{
		case 1: GFX_ERROR(o, t, MSG_OUT_BMP_INVALID, dst); break;
		case 2: GFX_ERROR(o, t, MSG_RESAMPLE_SRC_INVALID, src); break;
		case 6: GFX_ERROR(o, t, MSG_BAD_PROCESS_TYPE, mode); break;
		default: break;
	}
	return 0;
}

// copy the 8-bit gray bitmap into the alpha channel of dst; dst pixel (px, py) takes gray pixel (px + x, py + y)
static int Opcode_Gfx1_ApplyGray(OpenBGI_t* o, Thread_t* t) // 91 1E: dst, gray, x, y →
{
	int y = (int)Thread_Pop(t), x = (int)Thread_Pop(t);
	int gray = (int)Thread_Pop(t), dst = (int)Thread_Pop(t);
	switch(BmpOp_ApplyGray(o, dst, gray, x, y))
	{
		case 1: GFX_ERROR(o, t, MSG_TARGET_BMP_INVALID, dst); break;
		case 2: GFX_ERROR(o, t, MSG_RESAMPLE_SRC_INVALID, gray); break;
		case 3: GFX_ERROR(o, t, MSG_SRC_NOT_GRAY, gray); break;
		default: break;
	}
	return 0;
}

static int Opcode_Gfx1_Duplicate(OpenBGI_t* o, Thread_t* t) // 91 1F: dst, src →
{
	int src = (int)Thread_Pop(t), dst = (int)Thread_Pop(t);
	switch(BmpOp_Duplicate(o, dst, src))
	{
		case 1: GFX_ERROR(o, t, MSG_OUT_BMP_INVALID, dst); break;
		case 2: GFX_ERROR(o, t, MSG_COPY_SRC_INVALID, src); break;
		default: break;
	}
	return 0;
}

// -------------------------------------------------------------------------
// 91 33 : objects
// -------------------------------------------------------------------------

// the fixed position of any object: 16.16 coordinates and depth
/* the object's hidden switch: any non-zero v keeps it from being drawn
 * without touching its shown, enabled or fade state (Gfx_ObjSetHidden);
 * an unknown handle is a script error */
static int Opcode_Gfx1_ObjSetHidden(OpenBGI_t* o, Thread_t* t) // 91 31 (1.573 on): h, v →
{
	int v = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(!GfxCall_ObjSetHidden(o, h, v))
		ScriptError(o, MSG_BAD_OBJ_HANDLE, t);
	return 0;
}

static int Opcode_Gfx1_ObjSetFixedPos(OpenBGI_t* o, Thread_t* t) // 91 33: h, fx, fy, fz →
{
	int32_t fz = (int32_t)Thread_Pop(t), fy = (int32_t)Thread_Pop(t), fx = (int32_t)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(!GfxCall_ObjSetFixedPos(o, h, fx, fy, fz))
		ScriptError(o, MSG_BAD_OBJ_HANDLE, t);
	return 0;
}

/* 91 1A (1.69/472 on): dst, src, colour →
 * Every pixel of dst becomes `colour` with the alpha of the source pixel;
 * 32-bit bitmaps only (anything else is silently left alone), over the
 * overlap of the two.  A missing bitmap is a script error. */
static int Opcode_Gfx1_BmpColourWithAlpha(OpenBGI_t* o, Thread_t* t)
{
	uint32_t colour = Thread_Pop(t);
	int src = (int)Thread_Pop(t);
	int dst = (int)Thread_Pop(t);
	Bmp_t d, s;
	int w, h, x, y;
	if(!BmpOp_GetInfo(o, &d, dst))
		GFX_ERROR(o, t, MSG_OUT_BMP_INVALID, dst);
	if(!BmpOp_GetInfo(o, &s, src))
		GFX_ERROR(o, t, MSG_RESAMPLE_SRC_INVALID, src);
	if(d.mode != 2 || s.mode != 2)
		return 0;
	w = BGI_MIN(d.w, s.w);
	h = BGI_MIN(d.h, s.h);
	for(y = 0; y < h; y++)
	{
		const uint32_t* sp = (const uint32_t*)(s.pixels + (size_t)y * (size_t)s.pitch);
		uint32_t* dp = (uint32_t*)(d.pixels + (size_t)y * (size_t)d.pitch);
		for(x = 0; x < w; x++)
			dp[x] = (sp[x] & 0xff000000u) | (colour & 0xffffffu);
	}
	return 0;
}

// 91 37 (1.69/472 on): h, x, y, z →; the first of the two 16.16 offsets added to the fixed position
static int Opcode_Gfx1_ObjSetFixedOffset(OpenBGI_t* o, Thread_t* t)
{
	int32_t z = (int32_t)Thread_Pop(t), y = (int32_t)Thread_Pop(t), x = (int32_t)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(!GfxCall_ObjSetFixedOffset(o, h, 1, x, y, z))
		ScriptError(o, MSG_BAD_OBJ_HANDLE, t);
	return 0;
}

/* 91 38 (1.69/472 on): out, h, no →
 * Read parameter `no` of object h into *out (the pointer is pushed first,
 * the number is on top): 0 the position (two values), 1 the effect, 2 the
 * level, 3 the priority (1.492 on), 0x20 the fixed position (three
 * values), -1 the filter's stored value (1.535 on), -2 the class order
 * (1.616 on), 0x7FFFFFFF a user value (1.492 on; *out names the slot, 0 ..
 * 15, and receives the value).  An unsupported number is a script error;
 * from 1.492 so is a parameter that rejects the value *out carries in. */
static int Opcode_Gfx1_ObjGetParam(OpenBGI_t* o, Thread_t* t)
{
	int no = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	int32_t* out = (int32_t*)PopPtr(o, t);
	switch(GfxCall_ObjGetParam(o, h, no, out))
	{
		case 5: GFX_ERROR(o, t, MSG_BAD_PARAM_NO, (unsigned)no); break;
		case 0xfe:
			if(o->engine.profile->gen >= GEN_1_69_476)
				GFX_ERROR(o, t, MSG_BAD_GETPARAM_ARG, (unsigned)no, (int)out[0], (unsigned)out[0]);
			break;
		case 0xff: ScriptError(o, MSG_BAD_OBJ_HANDLE, t); break;
		default: break;
	}
	return 0;
}

/* 91 97 (1.492 on): fontNo, size, width, dx, dy →
 * The ruby font: a registered face number (-1 or an unknown number keeps
 * the base face), a fixed size (0: the ruby percentage of the base size),
 * a width percentage (0: the base font's) and an offset in pixels.  A face
 * name of 0x100 bytes or more is a script error. */
static int Opcode_Gfx1_SetRubyFont(OpenBGI_t* o, Thread_t* t)
{
	int dy = (int)Thread_Pop(t), dx = (int)Thread_Pop(t), width = (int)Thread_Pop(t), size = (int)Thread_Pop(t);
	int fontNo = (int)Thread_Pop(t);
	const char* name = FontNameByNo(o, fontNo);
	if(name && strlen(name) >= 0x100)
		GFX_ERROR(o, t, MSG_BAD_FONT_NO, fontNo);
	Text_SetRubyFont(o, name, size, width, dx, dy);
	return 0;
}

/* 91 9B (1.492 on): out, str, fontNo, size, widthPct, bold, prop → r
 * The width of `str` in that font into *out: the third measure of
 * Text_Measure, the advance less half the trailing gap.  r is
 * BmpOp_FontOpen's result (0 ok, 0x80000001 bad size, 0x80000002 bad
 * width, 0x80000003 bad font number); nothing is written when the font
 * cannot be opened. */
static int Opcode_Gfx1_MeasureText(OpenBGI_t* o, Thread_t* t)
{
	int prop = (int)Thread_Pop(t), bold = (int)Thread_Pop(t), widthPct = (int)Thread_Pop(t);
	int size = (int)Thread_Pop(t), fontNo = (int)Thread_Pop(t);
	const char* str = (const char*)PopPtr(o, t);
	int32_t* out = (int32_t*)PopPtr(o, t);
	int font = 0;
	int r = BmpOp_FontOpen(o, &font, fontNo, size, widthPct, bold);
	if(r == 0)
	{
		int32_t m[3] = {0, 0, 0};
		Text_Measure(o, m, str, font, prop);
		*out = m[2];
	}
	Thread_Push(t, (uint32_t)r);
	return 0;
}

/* 91 9E (1.529 on): out, str → n
 * The "<l>..</l>" link sections of `str`: their texts into `out` (0x80
 * bytes each, see TextLink_t), the count pushed. */
static int Opcode_Gfx1_TextCountLinks(OpenBGI_t* o, Thread_t* t)
{
	const char* str = (const char*)PopPtr(o, t);
	TextLink_t* out = (TextLink_t*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)Text_CountLinks(out, str));
	return 0;
}

// 91 9F (1.529 on): out, str →; `str` without its markup into `out`
static int Opcode_Gfx1_TextStripTags(OpenBGI_t* o, Thread_t* t)
{
	const char* str = (const char*)PopPtr(o, t);
	char* out = (char*)PopPtr(o, t);
	Text_StripTags(out, str);
	return 0;
}

/* 91 F0 .. 91 F7 (1.492 on): the bitmap manager's video textures.  In the
 * original a bitmap slot can carry a "video texture", a movie decoded into
 * its pixels by a player object that the attach ("92 F2") creates.  There
 * is no video playback here, so no slot ever has a texture: each of these
 * instructions answers 4 (the original's 0x80000004) for a slot without a
 * bitmap and 1 (0x80000001) for a slot without a texture, which every slot
 * with a bitmap is.  91 F0 is the attach by name (the original answers 0
 * .. 4; always 1 here); 91 F1 reads the player state; 91 F2 releases the
 * texture; 91 F3 is a control with one value and 91 F4 one with a pointer
 * and three values; 91 F5 advances the frame; 91 F6 releases the slot;
 * 91 F7 writes the slot's last frame number (0 without a texture) and
 * pushes 1, or pushes 0 for a slot without a bitmap. */

// the shared answer: 1 for a slot with a bitmap (and so without a texture), 4 for one without
static uint32_t VideoTextureSlotCode(OpenBGI_t* o, int bmp)
{
	Bmp_t b;
	return BmpMgr_GetInfo(o->gfx.bmpMgr, &b, bmp) ? 1u : 4u;
}

static int Opcode_Gfx1_VideoTextureOpen(OpenBGI_t* o, Thread_t* t) // 91 F0: v1, v2, name, v3 → 1 (the operands are ignored)
{
	Thread_Pop(t);
	PopPtr(o, t);
	Thread_Pop(t);
	Thread_Pop(t);
	Thread_Push(t, 1);
	return 0;
}

static int Opcode_Gfx1_VideoTextureState(OpenBGI_t* o, Thread_t* t) // 91 F1: bmp, &out → code
{
	int32_t* out = (int32_t*)PopPtr(o, t);
	int bmp = (int)Thread_Pop(t);
	(void)out;
	Thread_Push(t, VideoTextureSlotCode(o, bmp));
	return 0;
}

static int Opcode_Gfx1_VideoTextureSlotOp(OpenBGI_t* o, Thread_t* t) // 91 F2 / F5 / F6: bmp → code
{
	Thread_Push(t, VideoTextureSlotCode(o, (int)Thread_Pop(t)));
	return 0;
}

// from 1.644 on the release of a slot that has a bitmap and no texture says so (4), as the originals answer
static int Opcode_Gfx1_VideoTextureRelease(OpenBGI_t* o, Thread_t* t) // 91 F2: bmp → code
{
	uint32_t code = VideoTextureSlotCode(o, (int)Thread_Pop(t));
	Thread_Push(t, o->engine.profile->gen >= GEN_1_644 ? 4u : code);
	return 0;
}

static int Opcode_Gfx1_VideoTextureControl1(OpenBGI_t* o, Thread_t* t) // 91 F3: bmp, v → code
{
	Thread_Pop(t);
	Thread_Push(t, VideoTextureSlotCode(o, (int)Thread_Pop(t)));
	return 0;
}

static int Opcode_Gfx1_VideoTextureControl4(OpenBGI_t* o, Thread_t* t) // 91 F4: bmp, &p, a, b, c → code
{
	Thread_Pop(t);
	Thread_Pop(t);
	Thread_Pop(t);
	PopPtr(o, t);
	Thread_Push(t, VideoTextureSlotCode(o, (int)Thread_Pop(t)));
	return 0;
}

static int Opcode_Gfx1_VideoTextureFrame(OpenBGI_t* o, Thread_t* t) // 91 F7: bmp, &out → 1 / 0
{
	int32_t* out = (int32_t*)PopPtr(o, t);
	int bmp = (int)Thread_Pop(t);
	Bmp_t b;
	if(!BmpMgr_GetInfo(o->gfx.bmpMgr, &b, bmp))
	{
		Thread_Push(t, 0);
		return 0;
	}
	*out = 0;
	Thread_Push(t, 1);
	return 0;
}

// -------------------------------------------------------------------------
// 91 F8 .. 91 FB : the MF movie of the 1.659 line
// -------------------------------------------------------------------------

/* The original plays one movie at a time through its MF singleton
 * (aokana DAT_140274290, the volume slot DAT_14027427c beside it): F8
 * starts one, F9 tears the current one down, FA asks whether it is
 * over, FB sets its volume.  The movie is read out of the archive and
 * decoded by the host's decoder over the whole picture (Movie_PlayEntry);
 * with no decoder, or no such entry, a start plays nothing and the movie
 * it would have played is over the moment it starts.  The state below
 * carries what the queries answer.  The store is process-lived, as the
 * vendor's singleton is. */
static struct
{
	int active; // a movie object exists (started, not torn down)
	int volume; // 0 .. 0x80, the last volume FB (or the start) set
} s_gfx1Movie;

/* 91 F8 (1.659 on): arc, name, volume → code
 * DCProcPlayMovieByMF (aokana 0x1400de1d0): the movie `name` of `arc`
 * at `volume` (clamped to 0 .. 0x80).  A null name is the open error -3
 * at once (and the previous movie, if any, keeps playing); otherwise the
 * movie starts and the script goes on (it asks FA and ends it with F9):
 * the wait's 0. */
static int Opcode_Gfx1_MovieStartMF(OpenBGI_t* o, Thread_t* t)
{
	int32_t volume = (int32_t)Thread_Pop(t);
	const char* name = (const char*)PopPtr(o, t);
	const char* arc = (const char*)PopPtr(o, t);
	int w = 0, h = 0;

	if(!name)
	{
		Thread_Push(t, 0xFFFFFFFDu);
		return 0;
	}
	volume = volume < 0 ? 0 : (volume > 0x80 ? 0x80 : volume);
	s_gfx1Movie.volume = volume; // the slot the next movie takes its volume from
	s_gfx1Movie.active = 1;      // a start while one plays stops it and starts the new one
	Display_GetPictureSize(o, &w, &h);
	Movie_PlayEntry(o, arc, name, 0, 0, w, h, (uint32_t)volume);
	Thread_Push(t, 0);
	return 0;
}

/* 91 F9 (1.659 on): → code
 * Tear the current movie down (aokana 0x1400de180): 0, or -2 when
 * there is none. */
static int Opcode_Gfx1_MovieStopMF(OpenBGI_t* o, Thread_t* t)
{
	if(!s_gfx1Movie.active)
	{
		Thread_Push(t, 0xFFFFFFFEu);
		return 0;
	}
	if(Movie_Stop(o))
		Window_Repaint(o);
	s_gfx1Movie.active = 0;
	Thread_Push(t, 0);
	return 0;
}

/* 91 FA (1.659 on): → playing
 * EX1 polls this with the same loop as 90 F2: nonzero while the movie
 * plays, zero after it ends, is stopped, or could not be opened. */
static int Opcode_Gfx1_MovieIsPlayingMF(OpenBGI_t* o, Thread_t* t)
{
	Thread_Push(t, s_gfx1Movie.active && Movie_IsPlaying(o) ? 1u : 0u);
	return 0;
}

/* 91 FB (1.659 on): volume → code
 * The volume of the current movie (aokana 0x1400de0f0), clamped to
 * 0 .. 0x80 as the original clamps it: 0, or -2 when there is none. */
static int Opcode_Gfx1_MovieSetVolumeMF(OpenBGI_t* o, Thread_t* t)
{
	int32_t volume = (int32_t)Thread_Pop(t);

	if(!s_gfx1Movie.active)
	{
		Thread_Push(t, 0xFFFFFFFEu);
		return 0;
	}
	s_gfx1Movie.volume = volume < 0 ? 0 : (volume > 0x80 ? 0x80 : volume);
	MovieFx_SetVolume(o, Movie_VolumeDb((uint32_t)s_gfx1Movie.volume));
	Thread_Push(t, 0);
	return 0;
}

// 91 99 (1.529 on): v → ok; the text engine's scale divisor (Text_SetScaleDivisor: 1 accepted, 0 rejected)
static int Opcode_Gfx1_SetTextScaleDivisor(OpenBGI_t* o, Thread_t* t)
{
	Thread_Push(t, (uint32_t)Text_SetScaleDivisor(o, (int32_t)Thread_Pop(t)));
	return 0;
}

/* 91 9A (1.529 on): func, param →
 * Set a text function (Text_SetFunction; the numbers are 0 and 0x80000000
 * .. 0x8000000A, see bgi/gfx/text.h).  An unknown number or a bad
 * parameter is a script error. */
static int Opcode_Gfx1_SetTextFunction(OpenBGI_t* o, Thread_t* t)
{
	int32_t param = (int32_t)Thread_Pop(t);
	uint32_t func = Thread_Pop(t);
	switch(Text_SetFunction(o, func, param))
	{
		case 0x80000007: GFX_ERROR(o, t, MSG_BAD_TEXT_FUNC, func);
		case 0x80000008: GFX_ERROR(o, t, MSG_BAD_TEXT_FUNC_PARAM, param);
		default: return 0;
	}
}

// 91 36 (1.492 on): h, x, y, z →; the second fixed-position offset (build 472 has it at "92 37" as well)
static int Opcode_Gfx1_ObjSetFixedOffset2(OpenBGI_t* o, Thread_t* t)
{
	int32_t z = (int32_t)Thread_Pop(t), y = (int32_t)Thread_Pop(t), x = (int32_t)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(!GfxCall_ObjSetFixedOffset(o, h, 2, x, y, z))
		ScriptError(o, MSG_BAD_OBJ_HANDLE, t);
	return 0;
}

/* 91 3E (1.492 on): master, slave, dx, dy →
 * Attach any object to another: the slave follows the master's position
 * at the offset (dx, dy).  Script errors: an unknown master or slave, the
 * slave being the master, or a slave that already has an owner. */
static int Opcode_Gfx1_ObjAttach(OpenBGI_t* o, Thread_t* t)
{
	int dy = (int)Thread_Pop(t), dx = (int)Thread_Pop(t);
	uint32_t slave = Thread_Pop(t), master = Thread_Pop(t);
	switch(GfxCall_ObjAttach(o, master, slave, dx, dy))
	{
		case 0xff: ScriptError(o, MSG_BAD_MASTER_HANDLE, t); break;
		case 6: ScriptError(o, MSG_BAD_SLAVE_HANDLE, t); break;
		case 7: ScriptError(o, MSG_SLAVE_IS_MASTER, t); break;
		case 8: ScriptError(o, MSG_SLAVE_HAS_OWNER, t); break;
		default: break;
	}
	return 0;
}

// 91 3F (1.492 on): master, slave →; detach; an unknown handle or a slave not attached to that master is a script error
static int Opcode_Gfx1_ObjDetach(OpenBGI_t* o, Thread_t* t)
{
	uint32_t slave = Thread_Pop(t), master = Thread_Pop(t);
	switch(GfxCall_ObjDetach(o, master, slave))
	{
		case 0xff: ScriptError(o, MSG_BAD_MASTER_HANDLE, t); break;
		case 6: ScriptError(o, MSG_BAD_SLAVE_HANDLE, t); break;
		case 9: ScriptError(o, MSG_SLAVE_NOT_ATTACHED, t); break;
		default: break;
	}
	return 0;
}

// -------------------------------------------------------------------------
// 91 40 .. 91 4A : the multi-layer background
// -------------------------------------------------------------------------

/* Switch the background to the multi-layer class (type 12, eight
 * transformed layers) with layer 0 set up in one go: bitmap `bmp` with its
 * centre (cx, cy) at (x, y), rotated by `angle` and scaled by (sx, sy)
 * (all 16.16); `smooth` selects bilinear sampling. */
static int Opcode_Gfx1_BgSetLayers(OpenBGI_t* o, Thread_t* t) // 91 40: x, y, bmp, cx, cy, angle, sx, sy, smooth →
{
	int smooth = (int)Thread_Pop(t);
	int32_t sy = (int32_t)Thread_Pop(t), sx = (int32_t)Thread_Pop(t), angle = (int32_t)Thread_Pop(t);
	int32_t cy = (int32_t)Thread_Pop(t), cx = (int32_t)Thread_Pop(t);
	int bmp = (int)Thread_Pop(t);
	int y = (int)Thread_Pop(t), x = (int)Thread_Pop(t);
	CheckBitmapNo(o, bmp, t);
	switch(GfxCall_BgSetLayers(o, x, y, bmp, cx, cy, angle, sx, sy, smooth))
	{
		case 3: GFX_ERROR(o, t, MSG_BMP_INVALID, bmp); break;
		case 4: GFX_ERROR(o, t, MSG_BAD_SCALE2, sx, sy); break;
		default: break;
	}
	return 0;
}

// the result map shared by the layer calls: 1 not in multi-layer mode, 2 bad layer number
static void Gfx1_LayerResult(OpenBGI_t* o, Thread_t* t, int r, int layer)
{
	switch(r)
	{
		case 1: ScriptError(o, MSG_BG_NOT_MULTILAYER, t); break;
		case 2: GFX_ERROR(o, t, MSG_BAD_LAYER, layer); break;
		default: break;
	}
}

// make `layer` (0 .. 7) the one the generic object operations on the background (position, level) address
static int Opcode_Gfx1_BglSelect(OpenBGI_t* o, Thread_t* t) // 91 41: layer →
{
	int layer = (int)Thread_Pop(t);
	Gfx1_LayerResult(o, t, GfxCall_BglSelect(o, layer), layer);
	return 0;
}

static int Opcode_Gfx1_BglShow(OpenBGI_t* o, Thread_t* t) // 91 42: layer, on →
{
	int on = (int)Thread_Pop(t), layer = (int)Thread_Pop(t);
	Gfx1_LayerResult(o, t, GfxCall_BglShow(o, layer, on), layer);
	return 0;
}

static int Opcode_Gfx1_BglSetPos(OpenBGI_t* o, Thread_t* t) // 91 43: layer, x, y →
{
	int32_t y = (int32_t)Thread_Pop(t), x = (int32_t)Thread_Pop(t);
	int layer = (int)Thread_Pop(t);
	Gfx1_LayerResult(o, t, GfxCall_BglSetPos(o, layer, x, y), layer);
	return 0;
}

static int Opcode_Gfx1_BglSetEffect(OpenBGI_t* o, Thread_t* t) // 91 44: layer, effect →
{
	int effect = (int)Thread_Pop(t), layer = (int)Thread_Pop(t);
	effect = CheckEffectMode(o, effect, t);
	Gfx1_LayerResult(o, t, GfxCall_BglSetEffect(o, layer, effect), layer);
	return 0;
}

static int Opcode_Gfx1_BglSetLevel(OpenBGI_t* o, Thread_t* t) // 91 45: layer, level →
{
	int level = (int)Thread_Pop(t), layer = (int)Thread_Pop(t);
	CheckAlpha(o, level, t);
	Gfx1_LayerResult(o, t, GfxCall_BglSetLevel(o, layer, level), layer);
	return 0;
}

// the layer's bitmap and its rotation centre (16.16)
static int Opcode_Gfx1_BglSetBitmap(OpenBGI_t* o, Thread_t* t) // 91 46: layer, bmp, cx, cy →
{
	int32_t cy = (int32_t)Thread_Pop(t), cx = (int32_t)Thread_Pop(t);
	int bmp = (int)Thread_Pop(t), layer = (int)Thread_Pop(t), r;
	CheckBitmapNo(o, bmp, t);
	r = GfxCall_BglSetBitmap(o, layer, bmp, cx, cy);
	if(r == 3)
		GFX_ERROR(o, t, MSG_BMP_INVALID, bmp);
	else
		Gfx1_LayerResult(o, t, r, layer);
	return 0;
}

// the layer's rotation angle and scales (16.16); a scale out of range is a script error
static int Opcode_Gfx1_BglSetTransform(OpenBGI_t* o, Thread_t* t) // 91 47: layer, angle, sx, sy, smooth →
{
	int smooth = (int)Thread_Pop(t);
	int32_t sy = (int32_t)Thread_Pop(t), sx = (int32_t)Thread_Pop(t), angle = (int32_t)Thread_Pop(t);
	int layer = (int)Thread_Pop(t), r;
	r = GfxCall_BglSetTransform(o, layer, angle, sx, sy, smooth);
	if(r == 4)
		GFX_ERROR(o, t, MSG_BAD_SCALE2, sx, sy);
	else
		Gfx1_LayerResult(o, t, r, layer);
	return 0;
}

// the ease curves of the layer's angle and scale deltas
static int Opcode_Gfx1_BglSetCurves(OpenBGI_t* o, Thread_t* t) // 91 48: layer, angleCurve, scaleCurve →
{
	int scaleCurve = (int)Thread_Pop(t), angleCurve = (int)Thread_Pop(t);
	int layer = (int)Thread_Pop(t);
	Gfx1_LayerResult(o, t, GfxCall_BglSetCurves(o, layer, angleCurve, scaleCurve), layer);
	return 0;
}

// the change of the layer's centre over the tween's progress (16.16)
static int Opcode_Gfx1_BglSetCentreDelta(OpenBGI_t* o, Thread_t* t) // 91 49: layer, dcx, dcy →
{
	int32_t dcy = (int32_t)Thread_Pop(t), dcx = (int32_t)Thread_Pop(t);
	int layer = (int)Thread_Pop(t);
	Gfx1_LayerResult(o, t, GfxCall_BglSetCentreDelta(o, layer, dcx, dcy), layer);
	return 0;
}

// the change of the layer's angle and scales over the tween's progress (16.16)
static int Opcode_Gfx1_BglSetXformDelta(OpenBGI_t* o, Thread_t* t) // 91 4A: layer, dAngle, dsx, dsy →
{
	int32_t dsy = (int32_t)Thread_Pop(t), dsx = (int32_t)Thread_Pop(t), dAngle = (int32_t)Thread_Pop(t);
	int layer = (int)Thread_Pop(t);
	Gfx1_LayerResult(o, t, GfxCall_BglSetXformDelta(o, layer, dAngle, dsx, dsy), layer);
	return 0;
}

// -------------------------------------------------------------------------
// 91 60 .. 91 68 : effector objects
// -------------------------------------------------------------------------

// a new effector; its handle, or a script error when the table is full
static int Opcode_Gfx1_EffectorCreate(OpenBGI_t* o, Thread_t* t) // 91 60: → h
{
	uint32_t h = GfxCall_EffectorCreate(o);
	if(!h)
		ScriptError(o, MSG_NO_MORE_EFFECTORS, t);
	Thread_Push(t, h);
	return 0;
}

static int Opcode_Gfx1_EffectorDelete(OpenBGI_t* o, Thread_t* t) // 91 61: h →
{
	if(!GfxCall_EffectorDelete(o, Thread_Pop(t)))
		ScriptError(o, MSG_BAD_EFFECTOR_HANDLE, t);
	return 0;
}

static int Opcode_Gfx1_EffectorShow(OpenBGI_t* o, Thread_t* t) // 91 64: h, on →
{
	int on = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(!GfxCall_EffectorShow(o, h, on))
		ScriptError(o, MSG_BAD_EFFECTOR_HANDLE, t);
	return 0;
}

/* Make the effector a displacement of the screen below it through the
 * screen-sized vector map vec1 (and vec2; -1 for none); a non-zero
 * `amount` selects bilinear sampling, `level` (0 .. 0x100) is the blend
 * level and `prio` the draw priority.  Script errors: an
 * unknown handle, a map that does not exist or is not a screen-sized
 * vector map. */
static int Opcode_Gfx1_EffectorSetVector(OpenBGI_t* o, Thread_t* t) // 91 65: h, vec1, vec2, level, amount, prio →
{
	uint32_t prio = Thread_Pop(t);
	int amount = (int)Thread_Pop(t), level = (int)Thread_Pop(t);
	int vec2 = (int)Thread_Pop(t), vec1 = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	CheckPriority(o, prio, t);
	CheckAlpha(o, level, t);
	switch(GfxCall_EffectorSetVector(o, h, vec1, vec2, level, amount, prio))
	{
		case 0xff: ScriptError(o, MSG_BAD_EFFECTOR_HANDLE, t); break;
		case 1: GFX_ERROR(o, t, MSG_VEC1_INVALID, vec1); break;
		case 3: GFX_ERROR(o, t, MSG_VEC1_NOT_SCREEN, vec1); break;
		case 2: GFX_ERROR(o, t, MSG_VEC2_INVALID, vec2); break;
		case 4: GFX_ERROR(o, t, MSG_VEC2_NOT_SCREEN, vec2); break;
		default: break;
	}
	return 0;
}

// make the effector a gradient of `type` over the screen below it; an unknown type is a script error
static int Opcode_Gfx1_EffectorSetGradient(OpenBGI_t* o, Thread_t* t) // 91 66: h, type, level, prio →
{
	uint32_t prio = Thread_Pop(t);
	int level = (int)Thread_Pop(t), type = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	CheckPriority(o, prio, t);
	CheckAlpha(o, level, t);
	switch(GfxCall_EffectorSetGradient(o, h, type, level, prio))
	{
		case 0xff: ScriptError(o, MSG_BAD_EFFECTOR_HANDLE, t); break;
		case 5: GFX_ERROR(o, t, MSG_BAD_GRADIENT_TYPE2, type); break;
		default: break;
	}
	return 0;
}

/* Make the effector a ripple: `map` is a screen-sized vector-distance map,
 * `rings` the number of rings (the maximum distance, non-zero), `ripple` a
 * registered ripple pattern that must match the map.  Script errors for
 * each of those being missing or mismatched, and for an unknown handle. */
static int Opcode_Gfx1_EffectorSetRipple(OpenBGI_t* o, Thread_t* t) // 91 67: h, map, rings, ripple, level, prio →
{
	uint32_t prio = Thread_Pop(t);
	int level = (int)Thread_Pop(t), ripple = (int)Thread_Pop(t), rings = (int)Thread_Pop(t);
	int map = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	CheckPriority(o, prio, t);
	CheckAlpha(o, level, t);
	switch(GfxCall_EffectorSetRipple(o, h, map, rings, ripple, level, prio))
	{
		case 0xff: ScriptError(o, MSG_BAD_EFFECTOR_HANDLE, t); break;
		case 1: GFX_ERROR(o, t, MSG_VDMAP_INVALID, map); break;
		case 3: GFX_ERROR(o, t, MSG_VDMAP_NOT_SCREEN2, map); break;
		case 6: GFX_ERROR(o, t, MSG_BAD_MAX_DISTANCE, rings); break;
		case 7: GFX_ERROR(o, t, MSG_RIPPLE_NOT_REGISTERED, ripple); break;
		case 8: GFX_ERROR(o, t, MSG_RIPPLE_MISMATCH, ripple, map); break;
		default: break;
	}
	return 0;
}

/* Make the effector a rotation / zoom of the screen below it about
 * (cx, cy): `angle` and the scales are 16.16, `smooth` selects bilinear
 * sampling.  Only a zero scale is a script error (code 9); an unknown
 * handle is ignored, as in the original. */
static int Opcode_Gfx1_EffectorSetZoom(OpenBGI_t* o, Thread_t* t) // 91 68: h, cx, cy, angle, sx, sy, smooth, level, prio →
{
	uint32_t prio = Thread_Pop(t);
	int level = (int)Thread_Pop(t), smooth = (int)Thread_Pop(t);
	int32_t sy = (int32_t)Thread_Pop(t), sx = (int32_t)Thread_Pop(t), angle = (int32_t)Thread_Pop(t);
	int32_t cy = (int32_t)Thread_Pop(t), cx = (int32_t)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	CheckPriority(o, prio, t);
	CheckAlpha(o, level, t);
	if(GfxCall_EffectorSetZoom(o, h, cx, cy, angle, sx, sy, smooth, level, prio) == 9)
		GFX_ERROR(o, t, MSG_BAD_SCALE2, sx, sy);
	return 0;
}

// -------------------------------------------------------------------------
// 91 88 .. 91 8E : window font and style
// -------------------------------------------------------------------------

/* The window's text font by number: size in pixels, width in percent,
 * bold, proportional glyph placement, and whether one font size is kept
 * free on the right for readings.  Shared with the 1.58 .. 1.64 tables,
 * which had it at "90 87". */
int Opcode_Gfx1_WindowSetFont(OpenBGI_t* o, Thread_t* t) // 91 88: h, fontNo, size, widthPct, bold, prop, rubyReserve →
{
	int rubyReserve = (int)Thread_Pop(t), prop = (int)Thread_Pop(t), bold = (int)Thread_Pop(t);
	int widthPct = (int)Thread_Pop(t), size = (int)Thread_Pop(t), fontNo = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	CheckFontNo(o, fontNo, t);
	if(o->font.forceProportional)
		prop = 1; // "C8 04", a patch's wish
	switch(GfxCall_WindowSetFont(o, h, fontNo, size, widthPct, bold, prop, rubyReserve))
	{
		case 1: GFX_ERROR(o, t, MSG_FONT_SIZE_INVALID, size); break;
		case 2: GFX_ERROR(o, t, MSG_FONT_WIDTH_INVALID, widthPct); break;
		case 3: GFX_ERROR(o, t, MSG_FONT_NO_INVALID, fontNo); break;
		case -1: ScriptError(o, MSG_BAD_WINDOW_HANDLE, t); break;
		default: break;
	}
	return 0;
}

// the line gap in percent of the font size, 0 .. 800 ("90 8A" of 1.58 .. 1.64)
int Opcode_Gfx1_WindowSetSpacing(OpenBGI_t* o, Thread_t* t) // 91 89: h, pct →
{
	int pct = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	switch(GfxCall_WindowSetSpacing(o, h, pct))
	{
		case 1: GFX_ERROR(o, t, MSG_BAD_SPACING_FACTOR, pct); break;
		case -1: ScriptError(o, MSG_BAD_WINDOW_HANDLE, t); break;
		default: break;
	}
	return 0;
}

// the text direction: 0 horizontal, 1 vertical
static int Opcode_Gfx1_WindowSetDrawStyle(OpenBGI_t* o, Thread_t* t) // 91 8A: h, style →
{
	int style = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	switch(GfxCall_WindowSetDrawStyle(o, h, style))
	{
		case 1: GFX_ERROR(o, t, MSG_BAD_DRAW_STYLE, style); break;
		case -1: ScriptError(o, MSG_BAD_WINDOW_HANDLE, t); break;
		default: break;
	}
	return 0;
}

// the line alignment ("swing"): 0 none, 1 centre every line, 2 right-align it
static int Opcode_Gfx1_WindowSetSwingStyle(OpenBGI_t* o, Thread_t* t) // 91 8B: h, style →
{
	int style = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	switch(GfxCall_WindowSetSwingStyle(o, h, style))
	{
		case 1: GFX_ERROR(o, t, MSG_BAD_SWING_STYLE, style); break;
		case -1: ScriptError(o, MSG_BAD_WINDOW_HANDLE, t); break;
		default: break;
	}
	return 0;
}

// the text cursor, in text-area pixels
static int Opcode_Gfx1_WindowSetCursor(OpenBGI_t* o, Thread_t* t) // 91 8C: h, x, y →
{
	int y = (int)Thread_Pop(t), x = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	if(!GfxCall_WindowSetCursor(o, h, x, y))
		ScriptError(o, MSG_BAD_WINDOW_HANDLE, t);
	return 0;
}

// the text cursor: r is 1 (an unknown handle is a script error), then its x and y ("91 8F" of 1.58 .. 1.64)
int Opcode_Gfx1_WindowGetCursor(OpenBGI_t* o, Thread_t* t) // 91 8D: h → r, x, y
{
	int32_t pos[2];
	uint32_t h = Thread_Pop(t);
	int r = GfxCall_WindowGetCursor(o, pos, h);
	if(!r)
		ScriptError(o, MSG_BAD_WINDOW_HANDLE, t);
	Thread_Push(t, (uint32_t)r);
	Thread_Push(t, (uint32_t)pos[0]);
	Thread_Push(t, (uint32_t)pos[1]);
	return 0;
}

// status is 1 when the text cursor sits at the start of a line (the area's leading edge plus the indent), else 0
static int Opcode_Gfx1_WindowCursorStatus(OpenBGI_t* o, Thread_t* t) // 91 8E: h → status
{
	int status;
	uint32_t h = Thread_Pop(t);
	if(GfxCall_WindowCursorStatus(o, &status, h) == -1)
		ScriptError(o, MSG_BAD_WINDOW_HANDLE, t);
	Thread_Push(t, (uint32_t)status);
	return 0;
}

// -------------------------------------------------------------------------
// 91 90 .. 91 98 : rich text output and the ruby dictionary
// -------------------------------------------------------------------------

// the result map of StartTextOutW: 0x80000001 the window has no font, -1 no such window
static void Gfx1_TextOutResult(OpenBGI_t* o, Thread_t* t, int r)
{
	if(r == (int)0x80000001)
		ScriptError(o, MSG_WINDOW_NO_FONT, t);
	else if(r == -1)
		ScriptError(o, MSG_BAD_WINDOW_HANDLE, t);
}

/* 91 90: h, str, colour, instant, waitAtEnd, allowSkip, allowKeys,
 * rubyOn, hang, unused → (the last operand is popped and ignored)
 * Start the rich text output of `str` in window h and block the thread on
 * it: `instant` shows the whole text at once, `waitAtEnd` waits for a key
 * when it is complete, `allowSkip` / `allowKeys` let the user hurry it,
 * `rubyOn` draws the ruby readings, `hang` lets a leading bracket hang into
 * the margin.  The colour doubles as the ruby colour; the current shadow
 * style applies. */
static int Opcode_Gfx1_TextOut(OpenBGI_t* o, Thread_t* t)
{
	int hang, rubyOn, allowKeys, allowSkip, waitAtEnd, instant;
	uint32_t colour, h;
	const char* str;
	Thread_Pop(t);
	hang = (int)Thread_Pop(t);
	rubyOn = (int)Thread_Pop(t);
	allowKeys = (int)Thread_Pop(t);
	allowSkip = (int)Thread_Pop(t);
	waitAtEnd = (int)Thread_Pop(t);
	instant = (int)Thread_Pop(t);
	colour = Thread_Pop(t);
	str = (const char*)PopPtr(o, t);
	h = Thread_Pop(t);
	Gfx1_TextOutResult(o, t, StartTextOutW(o, t, h, str, colour, 0, instant, waitAtEnd, allowSkip, allowKeys, rubyOn, hang, 0));
	return 2;
}

/* 91 92: h, str, colour, plainStyle, instant, waitAtEnd,
 * allowSkip, allowKeys, rubyOn, hang, unused →
 * As "91 90" with `plainStyle`, which drops the shadow. */
static int Opcode_Gfx1_TextOutStyled(OpenBGI_t* o, Thread_t* t)
{
	int hang, rubyOn, allowKeys, allowSkip, waitAtEnd, instant, plainStyle;
	uint32_t colour, h;
	const char* str;
	Thread_Pop(t);
	hang = (int)Thread_Pop(t);
	rubyOn = (int)Thread_Pop(t);
	allowKeys = (int)Thread_Pop(t);
	allowSkip = (int)Thread_Pop(t);
	waitAtEnd = (int)Thread_Pop(t);
	instant = (int)Thread_Pop(t);
	plainStyle = (int)Thread_Pop(t);
	colour = Thread_Pop(t);
	str = (const char*)PopPtr(o, t);
	h = Thread_Pop(t);
	Gfx1_TextOutResult(o,
		t, StartTextOutW(o, t, h, str, colour, plainStyle, instant, waitAtEnd, allowSkip, allowKeys, rubyOn, hang, 0));
	return 2;
}

// the result map of GfxCall_WindowDrawText: 1 the window has no font, -1 no such window
static void Gfx1_DrawTextResult(OpenBGI_t* o, Thread_t* t, int r)
{
	if(r == 1)
		ScriptError(o, MSG_WINDOW_NO_FONT, t);
	else if(r == -1)
		ScriptError(o, MSG_BAD_WINDOW_HANDLE, t);
}

/* 91 91: h, str, colour, parseTags, hang →
 * Draw `str` into the window's text layer at the cursor without waiting;
 * `parseTags` interprets the ruby markup.  The colour doubles as the ruby
 * colour; the current shadow style applies. */
static int Opcode_Gfx1_DrawText(OpenBGI_t* o, Thread_t* t)
{
	int32_t style[5];
	int hang = (int)Thread_Pop(t), parseTags = (int)Thread_Pop(t);
	uint32_t colour = Thread_Pop(t);
	const char* str = (const char*)PopPtr(o, t);
	uint32_t h = Thread_Pop(t);
	Text_GetStyle(o, style);
	Gfx1_DrawTextResult(o, t, GfxCall_WindowDrawText(o, h, str, parseTags, hang, colour, colour, style));
	return 0;
}

// 91 93: h, str, colour, plainStyle, parseTags, hang →; as "91 91", plainStyle drops the shadow
static int Opcode_Gfx1_DrawTextStyled(OpenBGI_t* o, Thread_t* t)
{
	int32_t style[5];
	int hang = (int)Thread_Pop(t), parseTags = (int)Thread_Pop(t), plainStyle = (int)Thread_Pop(t);
	uint32_t colour = Thread_Pop(t);
	const char* str = (const char*)PopPtr(o, t);
	uint32_t h = Thread_Pop(t);
	if(plainStyle)
		Text_MakeStyle(o, style, 0, 0, 0, 0, 0);
	else
		Text_GetStyle(o, style);
	Gfx1_DrawTextResult(o, t, GfxCall_WindowDrawText(o, h, str, parseTags, hang, colour, colour, style));
	return 0;
}

// the ruby dictionary: a null word clears it, a null reading removes the word, otherwise the pair is added
static int Opcode_Gfx1_RubySet(OpenBGI_t* o, Thread_t* t) // 91 94: word, reading →
{
	const char* reading = (const char*)PopPtr(o, t);
	const char* word = (const char*)PopPtr(o, t);
	GfxCall_RubySet(o, word, reading);
	return 0;
}

// the ruby words of `str` as "word\reading\n" lines into `tags` (0x400 bytes); their count
static int Opcode_Gfx1_RubyParse(OpenBGI_t* o, Thread_t* t) // 91 95: str, tags → count
{
	char* tags = (char*)PopPtr(o, t);
	const char* str = (const char*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)Text_ParseTags(o, tags, str));
	return 0;
}

// add the "word\reading\n" lines of `list` to the ruby dictionary; r is 1 when the whole list was consumed
static int Opcode_Gfx1_RubyAddList(OpenBGI_t* o, Thread_t* t) // 91 96: list → r
{
	Thread_Push(t, (uint32_t)Ruby_AddList(o, (const char*)PopPtr(o, t)));
	return 0;
}

/* 91 98: charDelay, fadeSteps, pitch, rubySizePct, rubyMargin, hangBrackets →
 * The rich text parameters: the delay added per character and the steps
 * of its fade-in, the extra pixels per non-proportional character, the
 * ruby size in percent of the font (25 .. 100), the margin left for the
 * readings (the layout's indent, non-negative) and whether a leading
 * bracket hangs into the margin.  A ruby size or margin out of range is a
 * script error. */
static int Opcode_Gfx1_SetRichParams(OpenBGI_t* o, Thread_t* t)
{
	int hangBrackets = (int)Thread_Pop(t), rubyMargin = (int)Thread_Pop(t), rubySizePct = (int)Thread_Pop(t);
	int pitch = (int)Thread_Pop(t), fadeSteps = (int)Thread_Pop(t), charDelay = (int)Thread_Pop(t);
	switch(Text_SetRichParams(o, charDelay, fadeSteps, pitch, rubySizePct, rubyMargin, hangBrackets))
	{
		case(int)0x80000001: GFX_ERROR(o, t, MSG_BAD_RUBY_SIZE_RATE, rubySizePct); break;
		case(int)0x80000002: GFX_ERROR(o, t, MSG_BAD_RUBY_MARGIN, rubyMargin); break;
		default: break;
	}
	return 0;
}

/* 91 98 of 1.58: charDelay, fadeSteps, pitch, rubySizePct, hangBrackets →
 * No ruby margin yet, and the delay came in tenths of a step (the build
 * divided it by 10 before counting it down per character).  Only the size
 * is range-checked. */
static int Opcode_Gfx1_SetRichParams_158(OpenBGI_t* o, Thread_t* t)
{
	int hangBrackets = (int)Thread_Pop(t), rubySizePct = (int)Thread_Pop(t), pitch = (int)Thread_Pop(t);
	int fadeSteps = (int)Thread_Pop(t), charDelay = (int)Thread_Pop(t);
	if(Text_SetRichParams(o, (int)((uint32_t)charDelay / 10), fadeSteps, pitch, rubySizePct, 0, hangBrackets) ==
		(int)0x80000001)
		GFX_ERROR(o, t, MSG_BAD_RUBY_SIZE_RATE, rubySizePct);
	return 0;
}

/* 91 98 of 1.29: charDelay, fadeSteps, rubySizePct, hangBrackets →
 * The form of "91 98" before the character pitch: the four values the
 * setter of 1.29 stores (read from its handler); the pitch keeps its
 * value. */
static int Opcode_Gfx1_SetRichParams_129(OpenBGI_t* o, Thread_t* t)
{
	int hangBrackets = (int)Thread_Pop(t), rubySizePct = (int)Thread_Pop(t);
	int fadeSteps = (int)Thread_Pop(t), charDelay = (int)Thread_Pop(t);
	if(Text_SetRichParams(o, (int)((uint32_t)charDelay / 10), fadeSteps, o->text.charPitch, rubySizePct, 0, hangBrackets) ==
		(int)0x80000001)
		GFX_ERROR(o, t, MSG_BAD_RUBY_SIZE_RATE, rubySizePct);
	return 0;
}

// -------------------------------------------------------------------------
// 91 9C, 91 9D : rich text into a bitmap
// -------------------------------------------------------------------------

/* The result map of BmpOp_DrawText: 0x80000001 bad font size, 0x80000002
 * bad font width, 0x80000003 bad font number, 0x80000004 no bitmap in the
 * slot. */
static void Gfx1_BmpTextResult(OpenBGI_t* o, Thread_t* t, int r, int bmp, int fontNo, int size, int widthPct)
{
	switch(r)
	{
		case(int)0x80000001: GFX_ERROR(o, t, MSG_FONT_SIZE_INVALID, size); break;
		case(int)0x80000002: GFX_ERROR(o, t, MSG_FONT_WIDTH_INVALID, widthPct); break;
		case(int)0x80000003: GFX_ERROR(o, t, MSG_FONT_NO_INVALID, fontNo); break;
		case(int)0x80000004: GFX_ERROR(o, t, MSG_BMP_NOT_EXIST, bmp); break;
		default: break;
	}
}

/* 91 9C: bmp, x, y, str, parseTags, tags, fontNo, size, widthPct,
 * bold, prop, hang, spacing, colour → lines
 * Lay `str` out as rich text into bitmap `bmp` at (x, y) with the given
 * font and push the number of lines it took; `parseTags` interprets the
 * ruby markup, `tags` is the ruby list "91 95" produced.  The colour
 * doubles as the ruby colour, the current shadow style applies. */
static int Opcode_Gfx1_BmpDrawText(OpenBGI_t* o, Thread_t* t)
{
	int32_t style[5], lines;
	uint32_t colour = Thread_Pop(t);
	int spacing = (int)Thread_Pop(t), hang = (int)Thread_Pop(t), prop = (int)Thread_Pop(t), bold = (int)Thread_Pop(t);
	int widthPct = (int)Thread_Pop(t), size = (int)Thread_Pop(t), fontNo = (int)Thread_Pop(t);
	const char* tags = (const char*)PopPtr(o, t);
	int parseTags = (int)Thread_Pop(t);
	const char* str = (const char*)PopPtr(o, t);
	int y = (int)Thread_Pop(t), x = (int)Thread_Pop(t), bmp = (int)Thread_Pop(t), r;
	CheckBitmapNo(o, bmp, t);
	CheckFontNo(o, fontNo, t);
	Text_GetStyle(o, style);
	r = BmpOp_DrawText(o, bmp, &lines, x, y, str, parseTags, tags, fontNo, size, widthPct, bold, prop, hang, spacing, colour,
		colour, style);
	Gfx1_BmpTextResult(o, t, r, bmp, fontNo, size, widthPct);
	Thread_Push(t, (uint32_t)lines);
	return 0;
}

/* 91 9D: bmp, x, y, str, parseTags, tags, fontNo, size, widthPct,
 * bold, prop, hang, spacing, colour, plainStyle → lines
 * As "91 9C" with `plainStyle`, which drops the shadow. */
static int Opcode_Gfx1_BmpDrawTextStyled(OpenBGI_t* o, Thread_t* t)
{
	int32_t style[5], lines;
	int plainStyle = (int)Thread_Pop(t);
	uint32_t colour = Thread_Pop(t);
	int spacing = (int)Thread_Pop(t), hang = (int)Thread_Pop(t), prop = (int)Thread_Pop(t), bold = (int)Thread_Pop(t);
	int widthPct = (int)Thread_Pop(t), size = (int)Thread_Pop(t), fontNo = (int)Thread_Pop(t);
	const char* tags = (const char*)PopPtr(o, t);
	int parseTags = (int)Thread_Pop(t);
	const char* str = (const char*)PopPtr(o, t);
	int y = (int)Thread_Pop(t), x = (int)Thread_Pop(t), bmp = (int)Thread_Pop(t), r;
	CheckBitmapNo(o, bmp, t);
	CheckFontNo(o, fontNo, t);
	if(plainStyle)
		Text_MakeStyle(o, style, 0, 0, 0, 0, 0);
	else
		Text_GetStyle(o, style);
	r = BmpOp_DrawText(o, bmp, &lines, x, y, str, parseTags, tags, fontNo, size, widthPct, bold, prop, hang, spacing, colour,
		colour, style);
	Gfx1_BmpTextResult(o, t, r, bmp, fontNo, size, widthPct);
	Thread_Push(t, (uint32_t)lines);
	return 0;
}

// -------------------------------------------------------------------------
// 91 DB : knobs
// -------------------------------------------------------------------------

// the handle of the knob the mouse is dragging ("90 D0" registry), 0 when none
static int Opcode_Gfx1_KnobDragHandle(OpenBGI_t* o, Thread_t* t) // 91 DB (1.588 on): → h
{
	Thread_Push(t, Knob_DragHandle(o));
	return 0;
}

// -------------------------------------------------------------------------
// 91 B8 .. 91 BF : the sprite panel
// -------------------------------------------------------------------------

// a sprite panel proc on window h (SubObj_Create kind 1; an unknown handle still creates one, on no window); its id
static int Opcode_Gfx1_SprPanelCreate(OpenBGI_t* o, Thread_t* t) // 91 B8: h → id
{
	uint32_t id = SubObj_Create(o, Thread_Pop(t), 1);
	if(id == 0xffffffffu)
		ScriptError(o, MSG_SOMETHING_WRONG, t); // no such window: the originals stop on a fault
	Thread_Push(t, id);
	return 0;
}

/* Start the sprite panel `id` from the script's descriptor record.  r: 0
 * ok, 1 no such proc, 2 the descriptor or its group table is unusable,
 * 3 a button table is unusable, 4 the proc is not a sprite panel. */
static int Opcode_Gfx1_SprPanelStart(OpenBGI_t* o, Thread_t* t) // 91 BA: id, desc → r
{
	const void* desc = PopPtr(o, t);
	uint32_t id = Thread_Pop(t);
	Thread_Push(t, (uint32_t)SprPanel_Start(o, id, desc, t));
	return 0;
}

// define user key map `no` (4 .. 7) of the panels: 24 actions, one per standard-key bit; a bad number is a script error
static int Opcode_Gfx1_SetKeyMap(OpenBGI_t* o, Thread_t* t) // 91 BF: no, actions →
{
	const uint32_t* actions = (const uint32_t*)PopPtr(o, t);
	int no = (int)Thread_Pop(t);
	if(!Panel_SetKeyMap(o, no, actions))
		GFX_ERROR(o, t, MSG_BAD_KEY_ASSIGNMENT, no);
	return 0;
}

// 91 03, 0A, 0B, 0C : the engine switches of the amachoco-era builds
// -------------------------------------------------------------------------

/* the values 91 0A / 91 0B / 91 0C store (the original's plain globals
 * DAT_0052CD04, DAT_0052CCE0, DAT_00526604, DAT_0052CD40); nothing in this
 * tree reads them back */
static uint32_t s_global526604, s_global52CD40;

/* 91 03 (1.616 on): name1, name2, data, size → status
 * Appends a record to the original's trace stream (DAT_0052F0D0).  That
 * stream does not exist here: the append is logged through Dbg_Log and 0
 * ("recorded") is pushed, as the main table's 0x7C-style absent-path
 * answers do.  (Divergence: the original pushes -1 while the stream is
 * closed, and nothing is recorded.) */
static int Opcode_Gfx1_TraceLogAppend(OpenBGI_t* o, Thread_t* t)
{
	uint32_t size = Thread_Pop(t);
	const char* data = (const char*)PopPtr(o, t);
	const char* name2 = (const char*)PopPtr(o, t);
	const char* name1 = (const char*)PopPtr(o, t);
	(void)data;
	Dbg_Log(o, "91 03: trace append [%s] [%s] %u bytes (stream closed)", name1, name2, (unsigned)size);
	Thread_Push(t, 0);
	return 0;
}

// 91 0B (1.616 on): v → ; a plain global store
static int Opcode_Gfx1_SetGlobal526604(OpenBGI_t* o, Thread_t* t)
{
	(void)o;
	s_global526604 = Thread_Pop(t);
	return 0;
}

/* 91 0C (1.553 on): v → accepted
 * The font rasteriser selector: a value below 2 (unsigned) is stored and 1
 * pushed, anything else is rejected with 0. */
static int Opcode_Gfx1_SetFontEngine(OpenBGI_t* o, Thread_t* t)
{
	uint32_t v = Thread_Pop(t);
	(void)o;
	if(v < 2)
	{
		s_global52CD40 = v;
		Thread_Push(t, 1);
	}
	else
		Thread_Push(t, 0);
	return 0;
}

// -------------------------------------------------------------------------
// 91 17 : the lens vector map
// -------------------------------------------------------------------------

/* 91 17 (1.573 on): slot, xc, yc, xe, ye, strength →
 * Fill the vector map `slot` with a lens: with (ax, ay) the first pair
 * popped below the strength and (cx, cy) the second, edge = the distance
 * between the two points, denom = edge + strength (as an unsigned number),
 * every pixel (col, row) gets
 *   k = sin(sqrt((col - cx)^2 + (row - cy)^2) * pi/2 / denom)
 *   dx = (int16)((int)(k * (col - cx) + ax - col) << 4)
 *   dy = (int16)((ay - cy) << 4)
 * (the conversions are the original's truncating ones).  Script errors: an
 * empty slot, a bitmap that is not a non-empty vector map. */
static int Opcode_Gfx1_VecLens(OpenBGI_t* o, Thread_t* t)
{
	uint32_t strength = Thread_Pop(t);
	int cy = (int)Thread_Pop(t), cx = (int)Thread_Pop(t);
	int ay = (int)Thread_Pop(t), ax = (int)Thread_Pop(t);
	int slot = (int)Thread_Pop(t);
	Bmp_t b;
	double ex, ey, denom;
	int col, row;
	if(!BmpMgr_GetInfo(o->gfx.bmpMgr, &b, slot))
		GFX_ERROR(o, t, MSG_BMP_DST_NOT_EXIST, slot);
	if(b.mode != PM_VECTOR || (uint32_t)b.w == 0 || (uint32_t)b.h == 0)
		GFX_ERROR(o, t, MSG_VEC_DST_NOT_VECTOR, slot);
	ex = (double)(cx - ax);
	ey = (double)(cy - ay);
	denom = sqrt(ey * ey + ex * ex) + (double)strength;
	for(row = 0; row < b.h; row++)
	{
		int16_t* p = (int16_t*)(b.pixels + (size_t)row * (size_t)b.pitch);
		double dy = (double)(row - cy);
		int16_t v = (int16_t)((uint32_t)(ay - cy) << 4);
		for(col = 0; col < b.w; col++)
		{
			double dxs = (double)(col - cx);
			double k = sin(sqrt(dxs * dxs + dy * dy) * 1.5707963267948966 / denom);
			p[2 * col] = (int16_t)((uint32_t)BGI_Ftol(k * dxs + (double)(ax - col)) << 4);
			p[2 * col + 1] = v;
		}
	}
	return 0;
}

// -------------------------------------------------------------------------
// 91 3D, 91 69 : object position read-out, effector level
// -------------------------------------------------------------------------

/* 91 3D (1.588 on): out, h →
 * Write the object's draw position (x, y, two int32) to `out`; an unknown
 * handle is a script error.  The handle is popped first. */
static int Opcode_Gfx1_ObjGetDrawPos(OpenBGI_t* o, Thread_t* t)
{
	uint32_t h = Thread_Pop(t);
	int32_t* out = (int32_t*)PopPtr(o, t);
	DispObj_t* obj = Gfx_FindObject(o->gfx.gfx, h);
	int32_t pos[2];
	if(!obj)
		ScriptError(o, MSG_BAD_OBJ_HANDLE, t);
	DispObj_GetDrawPos(o, obj, pos);
	out[0] = pos[0];
	out[1] = pos[1];
	return 0;
}

/* 91 69 (1.529 on): h, level, prio →
 * Set an effector's level and priority; a visible effector repaints the
 * screen and every one is re-sorted.  Script errors: a bad priority or level,
 * an unknown handle. */
static int Opcode_Gfx1_EffectorSetLevel(OpenBGI_t* o, Thread_t* t)
{
	uint32_t prio = Thread_Pop(t);
	int level = (int)Thread_Pop(t);
	uint32_t h = Thread_Pop(t);
	DispObj_t* obj;
	CheckPriority(o, prio, t);
	CheckAlpha(o, (uint32_t)level, t);
	obj = Gfx_FindEffector(o->gfx.gfx, h);
	if(!obj)
		ScriptError(o, MSG_BAD_EFFECTOR_HANDLE, t);
	DispObj_SetLevel(o, obj, level);
	DispObj_SetPriority(obj, prio);
	if(DispObj_IsVisible(o, obj))
		Compositor_InvalidateAll(o->gfx.gfx->comp);
	Compositor_Resort(o, o->gfx.gfx->comp, obj);
	return 0;
}

// -------------------------------------------------------------------------
// 91 70 .. 91 7F : landscape objects
// -------------------------------------------------------------------------

/* The original's landscape (pillar scene) objects live in a table of 4
 * handles 0xA1000000 | slot.  This tree has no landscape renderer, so the
 * instructions keep the table, its handle checks, validators and the "map
 * set" state, and never evaluate the map, part or layout blobs: the
 * original's errors that depend on their contents (bad line / column /
 * pillar / part, missing bitmap, silhouette) cannot arise here, and a map
 * query answers with a zero word.  The original's messages for the
 * landscape errors are not in the message table; they are raised in
 * English. */
#define LAND_TAG   0xA1000000u
#define LAND_SLOTS 4

typedef struct Landscape
{
	int inUse;
	uint32_t create[6];
	uint32_t param;
	int mapSet;
	uint32_t mapParam[2];
	uint32_t effectMode, effectLevel, effectPriority;
} Landscape_t;

static Landscape_t s_landscapes[LAND_SLOTS];
static int s_landscapeCount;

static Landscape_t* Land_Find(OpenBGI_t* o, Thread_t* t, uint32_t h)
{
	if((h & 0xFF000000u) != LAND_TAG || (h & 0xFFFFFFu) >= LAND_SLOTS || !s_landscapes[h & 0xFFFFFFu].inUse)
		ScriptError(o, "An invalid landscape handle was specified", t);
	return &s_landscapes[h & 0xFFFFFFu];
}

static Landscape_t* Land_FindWithMap(OpenBGI_t* o, Thread_t* t, uint32_t h)
{
	Landscape_t* l = Land_Find(o, t, h);
	if(!l->mapSet)
		ScriptError(o, "The landscape map has not been set", t);
	return l;
}

// 91 70 (1.529 on): p1 .. p6 → h ; the handle, or a script error when the 4 are in use
static int Opcode_Gfx1_LandscapeCreate(OpenBGI_t* o, Thread_t* t)
{
	uint32_t p[6];
	int i;
	for(i = 0; i < 6; i++)
		p[i] = Thread_Pop(t);
	if(s_landscapeCount > LAND_SLOTS - 1)
		ScriptError(o, "No more landscape objects can be created", t);
	for(i = 0; i < LAND_SLOTS && s_landscapes[i].inUse; i++)
		;
	memset(&s_landscapes[i], 0, sizeof(Landscape_t));
	s_landscapes[i].inUse = 1;
	memcpy(s_landscapes[i].create, p, sizeof(p));
	s_landscapeCount++;
	Thread_Push(t, LAND_TAG | (uint32_t)i);
	return 0;
}

static int Opcode_Gfx1_LandscapeDestroy(OpenBGI_t* o, Thread_t* t) // 91 71: h →
{
	Landscape_t* l = Land_Find(o, t, Thread_Pop(t));
	l->inUse = 0;
	s_landscapeCount--;
	return 0;
}

/* 91 73: out, h, coord → 1
 * Sample the map at `coord` into the 4 bytes at `out` (a zero word here);
 * script errors: an unknown handle, no map set. */
static int Opcode_Gfx1_LandscapeMapQuery(OpenBGI_t* o, Thread_t* t)
{
	uint32_t coord = Thread_Pop(t), h = Thread_Pop(t);
	uint8_t* out = (uint8_t*)PopPtr(o, t);
	(void)coord;
	Land_FindWithMap(o, t, h);
	memset(out, 0, 4);
	Thread_Push(t, 1);
	return 0;
}

static int Opcode_Gfx1_LandscapeSetParam(OpenBGI_t* o, Thread_t* t) // 91 74: h, v →
{
	uint32_t v = Thread_Pop(t);
	Land_Find(o, t, Thread_Pop(t))->param = v;
	return 0;
}

/* 91 75: h, p4, p5, mode, level, prio →
 * The landscape's effect: priority, level (0 .. 256) and mode are
 * validated first, then the handle. */
static int Opcode_Gfx1_LandscapeSetEffect(OpenBGI_t* o, Thread_t* t)
{
	uint32_t prio = Thread_Pop(t), level = Thread_Pop(t), mode = Thread_Pop(t);
	uint32_t p4 = Thread_Pop(t), p5 = Thread_Pop(t), h = Thread_Pop(t);
	Landscape_t* l;
	(void)p4;
	(void)p5;
	CheckPriority(o, prio, t);
	CheckAlpha(o, level, t);
	CheckEffectMode(o, mode, t);
	l = Land_Find(o, t, h);
	l->effectMode = mode;
	l->effectLevel = level;
	l->effectPriority = prio;
	return 0;
}

// 91 76: h, a, b, c, d, e → ; the layout (only the handle is checked)
static int Opcode_Gfx1_LandscapeSetLayout(OpenBGI_t* o, Thread_t* t)
{
	int i;
	for(i = 0; i < 5; i++)
		Thread_Pop(t);
	Land_Find(o, t, Thread_Pop(t));
	return 0;
}

// 91 78: h, v6, v5, params, v3, v2, config → ; build a part from two blobs (only the handle is checked)
static int Opcode_Gfx1_LandscapeBuildPart(OpenBGI_t* o, Thread_t* t)
{
	uint32_t h;
	(void)PopPtr(o, t);
	Thread_Pop(t);
	Thread_Pop(t);
	(void)PopPtr(o, t);
	Thread_Pop(t);
	Thread_Pop(t);
	h = Thread_Pop(t);
	Land_Find(o, t, h);
	return 0;
}

// 91 79: h, v3, v2, map → ; load the map (it is only recorded as set)
static int Opcode_Gfx1_LandscapeMapLoad(OpenBGI_t* o, Thread_t* t)
{
	Landscape_t* l;
	uint32_t v2, v3, h;
	(void)PopPtr(o, t);
	v2 = Thread_Pop(t);
	v3 = Thread_Pop(t);
	h = Thread_Pop(t);
	l = Land_Find(o, t, h);
	l->mapSet = 1;
	l->mapParam[0] = v2;
	l->mapParam[1] = v3;
	return 0;
}

// 91 7A: h, v3, v2, buffer → ; map info (only the handle is checked)
static int Opcode_Gfx1_LandscapeMapInfo(OpenBGI_t* o, Thread_t* t)
{
	uint32_t h;
	(void)PopPtr(o, t);
	Thread_Pop(t);
	Thread_Pop(t);
	h = Thread_Pop(t);
	Land_Find(o, t, h);
	return 0;
}

// 91 7B: h, count, pairs, v3, v2, level → ; floor cells (level validated, then the handle)
static int Opcode_Gfx1_LandscapeSetFloorCells(OpenBGI_t* o, Thread_t* t)
{
	uint32_t level = Thread_Pop(t);
	uint32_t h;
	Thread_Pop(t);
	Thread_Pop(t);
	(void)PopPtr(o, t);
	Thread_Pop(t);
	h = Thread_Pop(t);
	CheckAlpha(o, level, t);
	Land_Find(o, t, h);
	return 0;
}

// 91 7C: h, src, dst → ; copy a part image (only the handle is checked)
static int Opcode_Gfx1_LandscapeTransferPart(OpenBGI_t* o, Thread_t* t)
{
	Thread_Pop(t);
	Thread_Pop(t);
	Land_Find(o, t, Thread_Pop(t));
	return 0;
}

// 91 7D: h, pillar, line, column → ; set a pillar cell (only the handle is checked)
static int Opcode_Gfx1_LandscapeSetPillarCell(OpenBGI_t* o, Thread_t* t)
{
	Thread_Pop(t);
	Thread_Pop(t);
	Thread_Pop(t);
	Land_Find(o, t, Thread_Pop(t));
	return 0;
}

/* 91 7E (1.547 on): out, h, v2, v1 → 1
 * Scan the map into the 4 bytes at `out` (a zero word here); script errors:
 * an unknown handle, no map set. */
static int Opcode_Gfx1_LandscapeMapScan(OpenBGI_t* o, Thread_t* t)
{
	uint32_t h;
	uint8_t* out;
	Thread_Pop(t);
	Thread_Pop(t);
	h = Thread_Pop(t);
	out = (uint8_t*)PopPtr(o, t);
	Land_FindWithMap(o, t, h);
	memset(out, 0, 4);
	Thread_Push(t, 1);
	return 0;
}

/* 91 7F (1.547 on): value, h, v2, v1 → 1
 * Write a map cell (not stored here); script errors: an unknown handle, no
 * map set. */
static int Opcode_Gfx1_LandscapeMapWrite(OpenBGI_t* o, Thread_t* t)
{
	uint32_t h;
	Thread_Pop(t);
	Thread_Pop(t);
	h = Thread_Pop(t);
	Thread_Pop(t);
	Land_FindWithMap(o, t, h);
	Thread_Push(t, 1);
	return 0;
}

// -------------------------------------------------------------------------
// 91 BB : the button panel's cell values
// -------------------------------------------------------------------------

/* 91 BB (1.529 on): id, col, row, value → status
 * Set the enabled value of the button at (group col, index row) of the panel
 * `id` and of its hit object, and mark the panel dirty.  Pushes 0 done, 1 no
 * panel with that id, 2 the group is out of range, 3 the index is out of
 * range, 4 the panel is not running.  A button that is not drawn is left
 * alone (status 0). */
static int Opcode_Gfx1_GridCellSetValue(OpenBGI_t* o, Thread_t* t)
{
	int32_t value = (int32_t)Thread_Pop(t), row = (int32_t)Thread_Pop(t), col = (int32_t)Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	ObjProc_t* proc = SubObj_Find(o, id);
	ButtonPanel_t* p;
	int i;
	if(!proc || proc->kind != 0x80)
	{
		Thread_Push(t, 1);
		return 0;
	}
	p = (ButtonPanel_t*)proc;
	if(p->started != 1)
	{
		Thread_Push(t, 4);
		return 0;
	}
	if(col < 0 || col >= p->groupCount)
	{
		Thread_Push(t, 2);
		return 0;
	}
	if(row < 0 || row >= p->groups[col].count)
	{
		Thread_Push(t, 3);
		return 0;
	}
	for(i = 0; i < p->total; i++)
	{
		PanelInfo_t* pi = &p->buttons[i];
		if(pi->group != col || pi->index != row)
			continue;
		if(!pi->hasBitmap)
			break;
		if(pi->virt)
			DispObj_SetEnabled(pi->virt, value);
		pi->button->enabled = value;
		ObjProc_MarkDirty(&p->p);
		break;
	}
	Thread_Push(t, 0);
	return 0;
}

// -------------------------------------------------------------------------
// 91 BC / 91 BD : the extended icon panel of the 1.685 line
// -------------------------------------------------------------------------

/* The 1.685 line adds a kind-2 "DCIPIconEEx" panel (aokana 0x1400de630
 * BC, 0x1400de540 BD): the vendor mints its id of the icon-panel
 * counter and hangs it on the window; 91 BD configures and starts it
 * from a cell / layer / point-array descriptor.  The port has no such
 * panel class: what the script can still tell is the id registry and
 * the lookup codes.  The ids are 0x40000000 on, disjoint from the
 * SubObj ids (o->panel.procSerial).  The store is process-lived, as
 * the vendor's counter and list are. */
typedef struct Gfx1EEx
{
	uint32_t id;
	uint32_t window;
} Gfx1EEx_t;

#define GFX1_EEX_MAX 64

static Gfx1EEx_t s_gfx1EEx[GFX1_EEX_MAX];
static uint32_t s_gfx1EExCount;

static Gfx1EEx_t* Gfx1EExFind(uint32_t id)
{
	uint32_t i;
	for(i = 0; i < s_gfx1EExCount; i++)
		if(s_gfx1EEx[i].id == id)
			return &s_gfx1EEx[i];
	return NULL;
}

/* 91 BC (1.685 on): h → id
 * A kind-2 EEx panel on window h (91 B8 with kind 1 is the sprite
 * panel).  The vendor looks the window up first and aborts on an
 * unknown handle; the port checks it the same way and mints an id of
 * its registry (the last one again when the registry is full - the
 * vendor's list never runs out). */
static int Opcode_Gfx1_IconPanelEExCreate(OpenBGI_t* o, Thread_t* t)
{
	uint32_t h = Thread_Pop(t);
	uint32_t id;

	if(!Gfx_FindWindow(o->gfx.gfx, h))
		ScriptError(o, MSG_BAD_WINDOW_HANDLE, t);
	if(s_gfx1EExCount < GFX1_EEX_MAX)
	{
		id = 0x40000000u + s_gfx1EExCount;
		s_gfx1EEx[s_gfx1EExCount].id = id;
		s_gfx1EEx[s_gfx1EExCount].window = h;
		s_gfx1EExCount++;
	}
	else
		id = 0x40000000u + GFX1_EEX_MAX - 1u;
	Thread_Push(t, id);
	return 0;
}

/* 91 BD (1.685 on): id, cell, layer, count, points, v6 .. v11 → code
 * Configure and start the EEx panel: the vendor walks its cell array
 * (0x48-stride, flags bit 0x10000) for the cell, the layer table
 * (0x20-stride), wants count >= 2, a palette of the shared pool and
 * v10 >= 2, and hands the panel the four 16.16 points per entry.  The
 * port has no panel to configure, so the answers are the ones its
 * lookups give: 1 no proc with that id, 2 the cell index is out of
 * range (the port's cell array is empty: every index is), 4 a panel
 * that is no EEx (a 91 B8 sprite-panel id).  The vendor's 3 (a bad
 * layer) comes after its cell lookup and its 5 / 8 (count, v10) after
 * that: unreachable here, like the vendor's own 6 / 7; a dry palette
 * pool would make the vendor read [RSP+0x60] for its code. */
static int Opcode_Gfx1_IconPanelEExStart(OpenBGI_t* o, Thread_t* t)
{
	int32_t v11 = (int32_t)Thread_Pop(t);
	int32_t v10 = (int32_t)Thread_Pop(t);
	int32_t v9 = (int32_t)Thread_Pop(t);
	int32_t v8 = (int32_t)Thread_Pop(t);
	int32_t v7 = (int32_t)Thread_Pop(t);
	int32_t v6 = (int32_t)Thread_Pop(t);
	const uint32_t* points = (const uint32_t*)PopPtr(o, t);
	int32_t count = (int32_t)Thread_Pop(t);
	int32_t layer = (int32_t)Thread_Pop(t);
	int32_t cell = (int32_t)Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	ObjProc_t* proc;

	(void)points;
	(void)count;
	(void)layer;
	(void)cell;
	(void)v6;
	(void)v7;
	(void)v8;
	(void)v9;
	(void)v10;
	(void)v11;
	if(Gfx1EExFind(id))
	{ // the panel exists; its cell array is empty, so no index is in it
		Thread_Push(t, 2);
		return 0;
	}
	proc = SubObj_Find(o, id);
	if(!proc || proc->kind != 0x80)
	{
		Thread_Push(t, 1);
		return 0;
	}
	Thread_Push(t, 4); // a panel, but no kind-2 EEx
	return 0;
}

// -------------------------------------------------------------------------

/* Fill o->vm.optable91 for the selected engine profile.  Each entry
 * names the opcode, its handler and the generations that have it
 * (GEN_FIRST .. GEN_LAST for one that never changed); where an opcode
 * changed meaning between builds (91 8C .. 8F, 91 98) two entries with
 * disjoint ranges cover it, see Vm_FillTable. */
void Vm_Optable91Init(OpenBGI_t* o)
{
	static const OpEntry_t ops[] = {
		{0x00, Opcode_Gfx1_SetPresentAlways, GEN_1_644, GEN_LAST},
		{0x0A, Opcode_Gfx1_SetPictureSwitch, GEN_1_636, GEN_LAST},
		{0x69, Opcode_Gfx1_EffectorSetLevel, GEN_1_529, GEN_LAST},
		{0x70, Opcode_Gfx1_LandscapeCreate, GEN_1_529, GEN_LAST},
		{0x71, Opcode_Gfx1_LandscapeDestroy, GEN_1_529, GEN_LAST},
		{0x73, Opcode_Gfx1_LandscapeMapQuery, GEN_1_529, GEN_LAST},
		{0x74, Opcode_Gfx1_LandscapeSetParam, GEN_1_529, GEN_LAST},
		{0x75, Opcode_Gfx1_LandscapeSetEffect, GEN_1_529, GEN_LAST},
		{0x76, Opcode_Gfx1_LandscapeSetLayout, GEN_1_529, GEN_LAST},
		{0x78, Opcode_Gfx1_LandscapeBuildPart, GEN_1_529, GEN_LAST},
		{0x79, Opcode_Gfx1_LandscapeMapLoad, GEN_1_529, GEN_LAST},
		{0x7A, Opcode_Gfx1_LandscapeMapInfo, GEN_1_529, GEN_LAST},
		{0x7B, Opcode_Gfx1_LandscapeSetFloorCells, GEN_1_529, GEN_LAST},
		{0x7C, Opcode_Gfx1_LandscapeTransferPart, GEN_1_529, GEN_LAST},
		{0x7D, Opcode_Gfx1_LandscapeSetPillarCell, GEN_1_529, GEN_LAST},
		{0x7E, Opcode_Gfx1_LandscapeMapScan, GEN_1_547, GEN_LAST},
		{0x7F, Opcode_Gfx1_LandscapeMapWrite, GEN_1_547, GEN_LAST},
		{0xBB, Opcode_Gfx1_GridCellSetValue, GEN_1_529, GEN_LAST},
		{0x06, Opcode_Gfx1_SetGlobalOffset, GEN_1_610, GEN_LAST},
		{0x55, Opcode_Gfx1_SpriteLinkMask, GEN_1_494, GEN_LAST},
		{0x09, Opcode_Gfx1_SetSizeLimitSelect, GEN_1_644, GEN_LAST},
		{0x03, Opcode_Gfx1_TraceLogAppend, GEN_1_616, GEN_LAST},
		{0x0B, Opcode_Gfx1_SetGlobal526604, GEN_1_616, GEN_LAST},
		{0x0C, Opcode_Gfx1_SetFontEngine, GEN_1_553, GEN_LAST},
		{0x0D, Opcode_Gfx1_SetPropFontAdvance, GEN_1_535, GEN_LAST},
		{0x0E, Opcode_Gfx1_SetFaceAdjust, GEN_1_521, GEN_LAST},
		{0x0F, Opcode_Gfx1_FontPreopen, GEN_1_521, GEN_LAST},
		{0x04, Opcode_Gfx1_RegisterBmp, GEN_1_678, GEN_LAST},
		{0x05, Opcode_Gfx1_CaptureScene, GEN_1_678, GEN_LAST},
		{0x10, Opcode_Gfx1_VecStretchRange, GEN_FIRST, GEN_LAST},
		{0x11, Opcode_Gfx1_VecRandom, GEN_FIRST, GEN_LAST},
		{0x12, Opcode_Gfx1_VecRipple, GEN_FIRST, GEN_LAST},
		{0x17, Opcode_Gfx1_VecLens, GEN_1_573, GEN_LAST},
		{0x3D, Opcode_Gfx1_ObjGetDrawPos, GEN_1_588, GEN_LAST},
		{0x13, Opcode_Gfx1_VecPolar, GEN_FIRST, GEN_LAST},
		{0x14, Opcode_Gfx1_VecBendAngle, GEN_FIRST, GEN_LAST},
		{0x15, Opcode_Gfx1_VecBend, GEN_FIRST, GEN_LAST},
		{0x16, Opcode_Gfx1_VecSine, GEN_1_69_476, GEN_LAST},
		{0x18, Opcode_Gfx1_Xform, GEN_FIRST, GEN_LAST},
		{0x19, Opcode_Gfx1_XformCopy, GEN_FIRST, GEN_LAST},
		{0x1B, Opcode_Gfx1_GatherAdd, GEN_1_69_476, GEN_LAST},
		{0x1C, Opcode_Gfx1_Resample, GEN_FIRST, GEN_LAST},
		{0x1D, Opcode_Gfx1_ColourMode, GEN_1_494, GEN_LAST},
		{0x1E, Opcode_Gfx1_ApplyGray, GEN_FIRST, GEN_LAST},
		{0x1F, Opcode_Gfx1_Duplicate, GEN_FIRST, GEN_LAST},
		{0x1A, Opcode_Gfx1_BmpColourWithAlpha, GEN_1_69_461, GEN_LAST},
		{0x31, Opcode_Gfx1_ObjSetHidden, GEN_1_573, GEN_LAST},
		{0x33, Opcode_Gfx1_ObjSetFixedPos, GEN_FIRST, GEN_LAST},
		{0x36, Opcode_Gfx1_ObjSetFixedOffset2, GEN_1_69_476, GEN_LAST},
		{0x37, Opcode_Gfx1_ObjSetFixedOffset, GEN_1_69_461, GEN_LAST},
		{0x38, Opcode_Gfx1_ObjGetParam, GEN_1_69_461, GEN_LAST},
		{0x3E, Opcode_Gfx1_ObjAttach, GEN_1_69_476, GEN_LAST},
		{0x3F, Opcode_Gfx1_ObjDetach, GEN_1_69_476, GEN_LAST},
		{0x97, Opcode_Gfx1_SetRubyFont, GEN_1_69_476, GEN_LAST},
		{0x99, Opcode_Gfx1_SetTextScaleDivisor, GEN_1_521, GEN_LAST},
		{0x9B, Opcode_Gfx1_MeasureText, GEN_1_69_476, GEN_LAST},
		{0x9A, Opcode_Gfx1_SetTextFunction, GEN_1_521, GEN_LAST},
		{0x9E, Opcode_Gfx1_TextCountLinks, GEN_1_521, GEN_LAST},
		{0x9F, Opcode_Gfx1_TextStripTags, GEN_1_521, GEN_LAST},
		{0xF0, Opcode_Gfx1_VideoTextureOpen, GEN_1_69_451, GEN_LAST},
		{0xF1, Opcode_Gfx1_VideoTextureState, GEN_1_69_451, GEN_LAST},
		{0xF2, Opcode_Gfx1_VideoTextureRelease, GEN_1_69_451, GEN_LAST},
		{0xF3, Opcode_Gfx1_VideoTextureControl1, GEN_1_69_461, GEN_LAST},
		{0xF4, Opcode_Gfx1_VideoTextureControl4, GEN_1_69_461, GEN_LAST},
		{0xF5, Opcode_Gfx1_VideoTextureSlotOp, GEN_1_69_461, GEN_LAST},
		{0xF6, Opcode_Gfx1_VideoTextureSlotOp, GEN_1_69_461, GEN_LAST},
		{0xF7, Opcode_Gfx1_VideoTextureFrame, GEN_1_69_476, GEN_LAST},
		{0xF8, Opcode_Gfx1_MovieStartMF, GEN_1_678, GEN_LAST},
		{0xF9, Opcode_Gfx1_MovieStopMF, GEN_1_678, GEN_LAST},
		{0xFA, Opcode_Gfx1_MovieIsPlayingMF, GEN_1_678, GEN_LAST},
		{0xFB, Opcode_Gfx1_MovieSetVolumeMF, GEN_1_678, GEN_LAST},
		{0x40, Opcode_Gfx1_BgSetLayers, GEN_FIRST, GEN_LAST},
		{0x41, Opcode_Gfx1_BglSelect, GEN_FIRST, GEN_LAST},
		{0x42, Opcode_Gfx1_BglShow, GEN_FIRST, GEN_LAST},
		{0x43, Opcode_Gfx1_BglSetPos, GEN_FIRST, GEN_LAST},
		{0x44, Opcode_Gfx1_BglSetEffect, GEN_FIRST, GEN_LAST},
		{0x45, Opcode_Gfx1_BglSetLevel, GEN_FIRST, GEN_LAST},
		{0x46, Opcode_Gfx1_BglSetBitmap, GEN_FIRST, GEN_LAST},
		{0x47, Opcode_Gfx1_BglSetTransform, GEN_FIRST, GEN_LAST},
		{0x48, Opcode_Gfx1_BglSetCurves, GEN_FIRST, GEN_LAST},
		{0x49, Opcode_Gfx1_BglSetCentreDelta, GEN_FIRST, GEN_LAST},
		{0x4A, Opcode_Gfx1_BglSetXformDelta, GEN_FIRST, GEN_LAST},
		{0x60, Opcode_Gfx1_EffectorCreate, GEN_FIRST, GEN_LAST},
		{0x61, Opcode_Gfx1_EffectorDelete, GEN_FIRST, GEN_LAST},
		{0x64, Opcode_Gfx1_EffectorShow, GEN_FIRST, GEN_LAST},
		{0x65, Opcode_Gfx1_EffectorSetVector, GEN_FIRST, GEN_LAST},
		{0x66, Opcode_Gfx1_EffectorSetGradient, GEN_FIRST, GEN_LAST},
		{0x67, Opcode_Gfx1_EffectorSetRipple, GEN_FIRST, GEN_LAST},
		{0x68, Opcode_Gfx1_EffectorSetZoom, GEN_FIRST, GEN_LAST},
		{0x88, Opcode_Gfx1_WindowSetFont, GEN_FIRST, GEN_LAST},
		{0x89, Opcode_Gfx1_WindowSetSpacing, GEN_FIRST, GEN_LAST},
		{0x8A, Opcode_Gfx1_WindowSetDrawStyle, GEN_FIRST, GEN_LAST},
		{0x8B, Opcode_Gfx1_WindowSetSwingStyle, GEN_FIRST, GEN_LAST},
		/* until 1.64 the text-layer operations of the window sat here (91 8C
		 * .. 8F); 1.66 moved them to 92 8C / 92 8D / 92 8E / 91 8D and put the
		 * cursor operations at 91 8C .. 8E */
		{0x8C, Opcode_Gfx2_WindowShowText, GEN_FIRST, GEN_1_64},
		{0x8C, Opcode_Gfx1_WindowSetCursor, GEN_1_66, GEN_LAST},
		{0x8D, Opcode_Gfx2_WindowDrawToText, GEN_FIRST, GEN_1_64},
		{0x8D, Opcode_Gfx1_WindowGetCursor, GEN_1_66, GEN_LAST},
		{0x8E, Opcode_Gfx2_WindowClear, GEN_FIRST, GEN_1_64},
		{0x8E, Opcode_Gfx1_WindowCursorStatus, GEN_1_66, GEN_LAST},
		{0x8F, Opcode_Gfx1_WindowGetCursor, GEN_FIRST, GEN_1_64},
		{0x90, Opcode_Gfx1_TextOut, GEN_FIRST, GEN_LAST},
		{0x91, Opcode_Gfx1_DrawText, GEN_FIRST, GEN_LAST},
		{0x92, Opcode_Gfx1_TextOutStyled, GEN_FIRST, GEN_LAST},
		{0x93, Opcode_Gfx1_DrawTextStyled, GEN_FIRST, GEN_LAST},
		{0x94, Opcode_Gfx1_RubySet, GEN_FIRST, GEN_LAST},
		{0x95, Opcode_Gfx1_RubyParse, GEN_FIRST, GEN_LAST},
		{0x96, Opcode_Gfx1_RubyAddList, GEN_FIRST, GEN_LAST},
		{0x98, Opcode_Gfx1_SetRichParams_158, GEN_FIRST, GEN_1_58},
		{0x98, Opcode_Gfx1_SetRichParams_129, GEN_1_29, GEN_1_29},
		{0x98, Opcode_Gfx1_SetRichParams, GEN_1_64, GEN_LAST},
		{0x9C, Opcode_Gfx1_BmpDrawText, GEN_FIRST, GEN_LAST},
		{0x9D, Opcode_Gfx1_BmpDrawTextStyled, GEN_FIRST, GEN_LAST},
		{0xB8, Opcode_Gfx1_SprPanelCreate, GEN_FIRST, GEN_LAST},
		{0xBA, Opcode_Gfx1_SprPanelStart, GEN_FIRST, GEN_LAST},
		{0xBC, Opcode_Gfx1_IconPanelEExCreate, GEN_1_685, GEN_LAST},
		{0xBD, Opcode_Gfx1_IconPanelEExStart, GEN_1_685, GEN_LAST},
		{0xBF, Opcode_Gfx1_SetKeyMap, GEN_FIRST, GEN_LAST},
		{0xDB, Opcode_Gfx1_KnobDragHandle, GEN_1_588, GEN_LAST},
	};
	Vm_FillTable(o, o->vm.optable91, OPFAM_91, ops, BGI_COUNTOF(ops));
}
