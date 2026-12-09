/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * ops_ext0.c - the "B0 xx" extension instruction family: direct window
 *              blits, the mouse cursor sprite, the screen quake, child
 *              windows, the text entry control, message boxes, the input
 *              dialogs, the desktop wallpaper and the font registry.
 *              Interface: bgi/vm.h (o->vm.optableB0, Vm_OptableB0Init).
 *
 * Same conventions as ops_gfx0.c: every handler pops its operands in the
 * order the original does, validates them with the Check* routines (which
 * raise a script error and never return), calls the service and maps the
 * service's result code to a script error.  The stack comments on the
 * signature lines use the notation "a, b → r": b is on top of the stack.
 * Most handlers are thin: pop, call the module, map its result to a
 * ScriptError message.
 */
#include "bgi/vm.h"
#include "bgi/wait.h"
#include "bgi/waitobj.h"
#include "bgi/error.h"
#include "bgi/msg.h"
#include "bgi/sys.h"
#include "bgi/input.h"
#include "bgi/display.h"
#include "bgi/edit.h"
#include "bgi/dialog.h"
#include "bgi/dbg.h"
#include "bgi/gfx/bmpops.h" // the font registry
#include "bgi/gfx/typeface.h"
#include "bgi/core.h"

// raise a script error with a printf-formatted message; never returns
#define EXT_ERROR(o, t, ...)        \
	do                              \
	{                               \
		char msg_[0x104];           \
		sprintf(msg_, __VA_ARGS__); \
		ScriptError(o, msg_, (t));  \
	} while(0)

/* the messages of the aokana wave (1.678): the child-window ops share
 * five with the earlier engines (msg.h); these five are aokana's own
 * wordings, byte-exact from its binary -- the copy messages of "B0 1B"
 * and the two parameter errors of "B0 1E" / "B0 1F".  Hoist candidates
 * for msg.h once another engine needs them. */
#define MSG_EXT0_COPY_WIDTH_JA "\216w\222\350\202\263\202\351\202\275\203R\203s\201[\225\225 [ %d , %d ] \202\315\226\263\214\370\202\310\222l\202\305\202\267"
#define MSG_EXT0_COPY_WIDTH_EN "An invalid copy size [ %d , %d ] was specified"
#define MSG_EXT0_COPY_WIDTH MSG_SELECT(MSG_EXT0_COPY_WIDTH_JA, MSG_EXT0_COPY_WIDTH_EN)
#define MSG_EXT0_COPY_SOURCE_JA "\216w\222\350\202\263\202\351\202\275\203R\203s\201[\214\263\215\300\225W [ %d , %d ] \202\315\203R\203s\201[\214\263\203r\203b\203g\203}\203b\203v\202\314\212O\202\311\202\310\202\350\202\334\202\267"
#define MSG_EXT0_COPY_SOURCE_EN "The specified copy source [ %d , %d ] lies outside the source bitmap"
#define MSG_EXT0_COPY_SOURCE MSG_SELECT(MSG_EXT0_COPY_SOURCE_JA, MSG_EXT0_COPY_SOURCE_EN)
#define MSG_EXT0_COPY_DEST_JA "\216w\222\350\202\263\202\351\202\275\203R\203s\201[\220\226\215\300\225W [ %d , %d ] \202\315\203`\203\203\203C\203\213\203h\203E\203B\203\223\203h\203E\202\314\203N\203\211\203C\203A\203\223\203g\212O\202\311\202\310\202\350\202\334\202\267"
#define MSG_EXT0_COPY_DEST_EN "The specified copy destination [ %d , %d ] lies outside the child window's client area"
#define MSG_EXT0_COPY_DEST MSG_SELECT(MSG_EXT0_COPY_DEST_JA, MSG_EXT0_COPY_DEST_EN)
#define MSG_EXT0_BAD_PARAM_NO_JA "\226\263\214\370\202\310\203p\203\211\203\201\201[\203^\224\324\215\206 [ $%08X ] \202\252\216w\222\350\202\263\202\351\202\334\202\265\202\272"
#define MSG_EXT0_BAD_PARAM_NO_EN "An invalid parameter number [ $%08X ] was specified"
#define MSG_EXT0_BAD_PARAM_NO MSG_SELECT(MSG_EXT0_BAD_PARAM_NO_JA, MSG_EXT0_BAD_PARAM_NO_EN)
#define MSG_EXT0_BAD_PARAM_VALUE_JA "\226\263\214\370\202\310\203p\203\211\203\201\201[\203^\202\314\222l [ %d ] \202\252\216w\222\350\202\263\202\351\202\334\202\265\202\272"
#define MSG_EXT0_BAD_PARAM_VALUE_EN "An invalid parameter value [ %d ] was specified"
#define MSG_EXT0_BAD_PARAM_VALUE MSG_SELECT(MSG_EXT0_BAD_PARAM_VALUE_JA, MSG_EXT0_BAD_PARAM_VALUE_EN)

// -------------------------------------------------------------------------
// window
// -------------------------------------------------------------------------

/* 1.69 build 472 on: move the window to its centred default position;
 * does nothing and pushes 0 in full screen */
static int Opcode_Ext0_WindowCentre(OpenBGI_t* o, Thread_t* t) // B0 02 (1.69/472 on): → ok
{
	int x, y, ok = !o->display.fullscreen;
	if(ok)
	{
		Display_DefaultWindowPos(o, &x, &y);
		MainWin_Move(o, x, y);
	}
	Thread_Push(t, (uint32_t)ok);
	return 0;
}

// 1.69 build 451 (the retail Tayutama): move the window's outer rectangle to (x, y), in any mode, without a result
static int Opcode_Ext0_WindowSetPos_451(OpenBGI_t* o, Thread_t* t) // B0 03 (1.69/451): x, y →
{
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	MainWin_Move(o, x, y);
	return 0;
}

/* 1.69 build 472 on: move the window's outer rectangle to (x, y) when
 * windowed (nothing in full screen), then report whether the picture area
 * lies entirely on the screen at that position; the frame may hang over
 * the edge.  The test is made in both modes. */
static int Opcode_Ext0_WindowSetPos(OpenBGI_t* o, Thread_t* t) // B0 03 (1.69/472 on): x, y → inRange
{
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	int sw, sh, fw, fh, pw, ph, inRange;
	if(!o->display.fullscreen)
		MainWin_Move(o, x, y);
	MainWin_ScreenSize(o, &sw, &sh);
	MainWin_FrameMetrics(o, &fw, &fh);
	Display_GetPictureSize(o, &pw, &ph);
	// the original's bounds from SM_CXFIXEDFRAME / SM_CXSCREEN (the caption height for y): the client area, not the frame, must be inside the screen
	inRange = x >= -fw / 2 && x <= sw - pw - fw / 2 && y >= -MainWin_FrameTop(o) && y <= sh - ph - MainWin_FrameTop(o);
	BGI_UNUSED(fh);
	Thread_Push(t, (uint32_t)inRange);
	return 0;
}

// draw a managed bitmap directly onto the window at (x, y), outside the compositor
static int Opcode_Ext0_WindowBlit(OpenBGI_t* o, Thread_t* t) // B0 00: x, y, bmp →
{
	int bmp = (int)Thread_Pop(t);
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	CheckBitmapNo(o, bmp, t);
	if(Window_BlitBitmap(o, x, y, bmp) == 2) // result 1 (no window) is silent
		EXT_ERROR(o, t, MSG_BMP_NOT_EXIST, bmp);
	return 0;
}

/* show a sprite as the mouse cursor, placed at the pointer position plus
 * (dx, dy); sprite 0 restores the system cursor.  A sprite that cannot be
 * shown is a script error. */
static int Opcode_Ext0_CursorSprite(OpenBGI_t* o, Thread_t* t) // B0 04: sprite, dx, dy →
{
	int dy = (int)Thread_Pop(t);
	int dx = (int)Thread_Pop(t);
	uint32_t sprite = Thread_Pop(t);
	if(SetCursorSprite(o, sprite, dx, dy) == -1)
		ScriptError(o, MSG_BAD_SPRITE_HANDLE, t);
	return 0;
}

// hide the cursor after `ms` milliseconds without mouse movement (0 turns the feature off)
static int Opcode_Ext0_CursorAutoHide(OpenBGI_t* o, Thread_t* t) // B0 05: ms →
{
	SetCursorAutoHide(o, Thread_Pop(t));
	return 0;
}

/* 1.529 on: 1 while the cursor is visible, 0 while the auto-hide has it
 * hidden; the system programs count a hover only while it is visible */
static int Opcode_Ext0_CursorIsVisible(OpenBGI_t* o, Thread_t* t) // B0 06 (1.529 on): → visible
{
	Thread_Push(t, (uint32_t)Cursor_IsVisible(o));
	return 0;
}

/* start the screen quake and block the thread on its wait object (scheduler
 * code 2).  StartQuake allocates the wait before validating the parameters;
 * a rejected one is raised as a script error, which does not return, so the
 * object is never installed in that case. */
static int Opcode_Ext0_Quake(OpenBGI_t* o, Thread_t* t) // B0 08: pattern, amplitude, frequency, repeat, decay, fps, skip →
{
	Wait_t* w;
	int skip = (int)Thread_Pop(t);
	int fps = (int)Thread_Pop(t);
	int decay = (int)Thread_Pop(t);
	int repeat = (int)Thread_Pop(t);
	int frequency = (int)Thread_Pop(t);
	int amplitude = (int)Thread_Pop(t);
	int pattern = (int)Thread_Pop(t);
	switch((uint32_t)StartQuake(o, t, pattern, amplitude, frequency, repeat, decay, fps, skip, &w))
	{
		case 0x80000001u: EXT_ERROR(o, t, MSG_BAD_QUAKE_PATTERN, pattern); break;
		case 0x80000002u: EXT_ERROR(o, t, MSG_BAD_FREQUENCY, frequency); break;
		case 0x80000003u: EXT_ERROR(o, t, MSG_BAD_REPEAT_COUNT, repeat); break;
		case 0x80000004u:
			if(fps < 1)
				EXT_ERROR(o, t, MSG_BAD_FRAME_RATE, fps);
			else
				EXT_ERROR(o, t, MSG_BAD_FRAME_RATE_ABOVE_FREQ, fps);
			break;
		default: break;
	}
	Thread_SetWait(o, t, w);
	return 2;
}

// -------------------------------------------------------------------------
// child windows
// -------------------------------------------------------------------------

/* The 1.678 wave (aokana) adds four child-window instructions: "B0 12"
 * (a create with scroll bars), "B0 1B" (copy a part of a bitmap into
 * the client area), "B0 1E" / "B0 1F" (set / ask a bar's range or
 * position).  The vendor keeps their state in its window object -- the
 * flags at +0x38, the cached ranges at +0x3c (horizontal) and +0x40
 * (vertical), the live positions at +0x44/+0x48 and the wheel step at
 * +0x50 -- of which only its own window handler writes the positions
 * back; the port keeps the flags, the ranges and the step per slot
 * here, and answers a live position as 0.  A handle names a slot
 * whether or not the window is in use, as child.c's Child_Find takes
 * it (no used check). */
#define EXT0_CHILD_TAG 0xff000000u // the top byte of a handle (child.c's CHILD_TAG)

typedef struct Ext0Scroll
{
	int flags;  // "B0 12"'s: bit 0 a horizontal bar, bit 1 a vertical one
	int hRange; // the cached range "B0 1F" mode 0 answers
	int vRange; // mode 1
	int wheel;  // "B0 1E" mode 5; a window would scroll by it
} Ext0Scroll_t;

static Ext0Scroll_t s_ext0Scroll[CHILD_SLOTS];

// the slot of a handle, used or not (child.c's Child_Find is private)
static ChildWindow_t* Ext0_ChildFind(OpenBGI_t* o, uint32_t handle, int* slot)
{
	if((handle & 0xff000000u) != EXT0_CHILD_TAG || (handle & 0xffffffu) >= CHILD_SLOTS)
		return NULL;
	*slot = (int)(handle & 0xffffffu);
	return &o->child.children[*slot];
}

/* "B0 1B" writes the client buffer directly, so it presents the window
 * itself: what child.c's private Present does for its own instructions,
 * over the same choice of where the windows live (its Host) and through
 * the same scaled picture.  A hoist of the pair into child.c would give
 * one implementation of both. */
static const OpenBGI_ChildWindows_t* Ext0_ChildHost(OpenBGI_t* o)
{
	if(o->engine.optChildFrame == 2)
		return o->host.childWindows; // --child-windows=host
	return o->engine.optChildFrame || MainWin_ViewOn(o) ? NULL : o->host.childWindows;
}

static const Bmp_t* Ext0_ChildPicture(OpenBGI_t* o, ChildWindow_t* c)
{
	int x = 0, y = 0, dstH = c->back.h, clip[4];
	if(!Window_MapBlit(o, &x, &y, &dstH, clip))
	{
		BGI_Free(c->scaled.pixels);
		memset(&c->scaled, 0, sizeof c->scaled);
		return &c->back;
	}
	if(!c->scaled.pixels && !Bmp_AllocScreen(o, &c->scaled, c->back.w, c->back.h, 0))
		return &c->back;
	Bmp_Fill(&c->scaled, NULL, 0);
	Screen_StretchTo(&c->scaled, x, y, c->back.w, dstH, &c->back, clip);
	return &c->scaled;
}

static void Ext0_ChildPresent(OpenBGI_t* o, ChildWindow_t* c)
{
	const OpenBGI_ChildWindows_t* h = Ext0_ChildHost(o);
	if(!h)
	{
		o->child.dirty = 1; // the frame draws it over the picture again
		return;
	}
	if(c->win && h->present)
	{
		const Bmp_t* p = Ext0_ChildPicture(o, c);
		h->present(o->host.user, c->win, p->pixels, p->pitch, p->w, p->h, ModeBits(p->mode));
	}
}

/* create a hidden pop-up window with a w x h client area at the screen
 * position (x, y) and push its handle; a size outside 0x20 .. 0x400 or all
 * eight slots in use is a script error */
static int Opcode_Ext0_ChildCreate(OpenBGI_t* o, Thread_t* t) // B0 10: title, x, y, w, h → handle
{
	uint32_t handle = 0;
	int h = (int)Thread_Pop(t);
	int w = (int)Thread_Pop(t);
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	const char* title = (const char*)PopPtr(o, t);
	switch(Child_Create(o, &handle, title, x, y, w, h))
	{
		case 0x80000001u: EXT_ERROR(o, t, MSG_BAD_CHILD_SIZE, w, h); break;
		case 0x80000002u: ScriptError(o, MSG_NO_MORE_CHILDREN, t); break;
		default: break;
	}
	memset(&s_ext0Scroll[handle & 0xff], 0, sizeof s_ext0Scroll[handle & 0xff]); // a fresh window: no bars, no ranges
	Thread_Push(t, handle);
	return 0;
}

static int Opcode_Ext0_ChildDestroy(OpenBGI_t* o, Thread_t* t) // B0 11: handle →
{
	if(!Child_Destroy(o, Thread_Pop(t)))
		ScriptError(o, MSG_BAD_CHILD_HANDLE2, t); // the original's Japanese message here reads "child child window"
	return 0;
}

static int Opcode_Ext0_ChildShow(OpenBGI_t* o, Thread_t* t) // B0 14: handle, show →
{
	int show = (int)Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	if(!Child_Show(o, handle, show))
		ScriptError(o, MSG_BAD_CHILD_HANDLE, t);
	return 0;
}

static int Opcode_Ext0_ChildSetTitle(OpenBGI_t* o, Thread_t* t) // B0 15: handle, title →
{
	const char* title = (const char*)PopPtr(o, t);
	uint32_t handle = Thread_Pop(t);
	if(!Child_SetTitle(o, handle, title))
		ScriptError(o, MSG_BAD_CHILD_HANDLE, t);
	return 0;
}

// move the child's outer rectangle to the screen position (x, y)
static int Opcode_Ext0_ChildMove(OpenBGI_t* o, Thread_t* t) // B0 16: handle, x, y →
{
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	if(!Child_Move(o, handle, x, y))
		ScriptError(o, MSG_BAD_CHILD_HANDLE, t);
	return 0;
}

// the child's screen position as the window manager reports it
static int Opcode_Ext0_ChildGetPos(OpenBGI_t* o, Thread_t* t) // B0 17: handle → x, y
{
	int32_t pos[2] = {0, 0};
	if(!Child_GetPos(o, pos, Thread_Pop(t)))
		ScriptError(o, MSG_BAD_CHILD_HANDLE, t);
	Thread_Push(t, (uint32_t)pos[0]);
	Thread_Push(t, (uint32_t)pos[1]);
	return 0;
}

// fill the child's back buffer with a colour and present it
static int Opcode_Ext0_ChildFill(OpenBGI_t* o, Thread_t* t) // B0 18: handle, colour →
{
	uint32_t colour = Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	if(!Child_Fill(o, handle, colour))
		ScriptError(o, MSG_BAD_CHILD_HANDLE, t);
	return 0;
}

/* blit a managed bitmap into the child's back buffer at (x, y) with an
 * effect mode and a level, then present it */
static int Opcode_Ext0_ChildDrawBitmap(OpenBGI_t* o, Thread_t* t) // B0 19: handle, x, y, bmp, effect, level →
{
	int level = (int)Thread_Pop(t);
	int effect = (int)Thread_Pop(t);
	int bmp = (int)Thread_Pop(t);
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	CheckBitmapNo(o, bmp, t);
	effect = (int)CheckEffectMode(o, (uint32_t)effect, t);
	CheckAlpha(o, (uint32_t)level, t);
	switch(Child_DrawBitmap(o, handle, x, y, bmp, effect, level))
	{
		case 0xffffffffu: ScriptError(o, MSG_BAD_CHILD_HANDLE, t); break;
		case 0x80000003u: EXT_ERROR(o, t, MSG_BMP_NOT_EXIST, bmp); break;
		case 0x80000004u: EXT_ERROR(o, t, MSG_CHILD_BMP_MODE, bmp); break;
		case 0x80000007u: EXT_ERROR(o, t, MSG_CHILD_OUT_OF_CLIENT, x, y); break;
		default: break; // the effect and the level were validated above; the other results are silent
	}
	return 0;
}

/* draw text into the child window with the bitmap manager's font cache and
 * present it; pushes the width of the widest line.  `widthPct` is the
 * horizontal scale in per cent, `prop` selects proportional spacing. */
static int Opcode_Ext0_ChildDrawText(OpenBGI_t* o, Thread_t* t) // B0 1A: handle, x, y, str, fontNo, size, widthPct, bold, prop, colour → width
{
	int32_t measure = 0;
	uint32_t colour = Thread_Pop(t);
	int prop = (int)Thread_Pop(t);
	int bold = (int)Thread_Pop(t);
	int widthPct = (int)Thread_Pop(t);
	int size = (int)Thread_Pop(t);
	int fontNo = (int)Thread_Pop(t);
	const char* str = (const char*)PopPtr(o, t);
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	CheckFontNo(o, fontNo, t);
	switch(Child_DrawText(o, handle, x, y, str, fontNo, size, widthPct, bold, prop, colour, &measure))
	{
		case 0xffffffffu: ScriptError(o, MSG_BAD_CHILD_HANDLE, t); break;
		case 0x80000009u: EXT_ERROR(o, t, MSG_FONT_SIZE_INVALID, size); break;
		case 0x8000000au: EXT_ERROR(o, t, MSG_FONT_WIDTH_INVALID, widthPct); break;
		case 0x8000000bu: EXT_ERROR(o, t, MSG_FONT_NO_INVALID, fontNo); break;
		default: break;
	}
	Thread_Push(t, (uint32_t)measure);
	return 0;
}

// ---- the aokana additions (1.678 on) ---------------------------------------

/* 1.678 on (FUN_1400d5b40 -> FUN_14006db40): "B0 10" with scroll bars:
 * bit 0 of `flags` gives the window a horizontal bar, bit 1 a vertical
 * one.  The port's windows have none; the flags gate "B0 1E" and are
 * kept with the scroll state, which this create (like "B0 10") clears. */
static int Opcode_Ext0_ChildCreateEx(OpenBGI_t* o, Thread_t* t) // B0 12 (1.678 on): title, x, y, w, h, flags → handle
{
	uint32_t handle = 0;
	int flags = (int)Thread_Pop(t);
	int h = (int)Thread_Pop(t);
	int w = (int)Thread_Pop(t);
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	const char* title = (const char*)PopPtr(o, t);
	switch(Child_Create(o, &handle, title, x, y, w, h))
	{
		case 0x80000001u: EXT_ERROR(o, t, MSG_BAD_CHILD_SIZE, w, h); break;
		case 0x80000002u: ScriptError(o, MSG_NO_MORE_CHILDREN, t); break;
		default: break;
	}
	memset(&s_ext0Scroll[handle & 0xff], 0, sizeof s_ext0Scroll[handle & 0xff]);
	s_ext0Scroll[handle & 0xff].flags = flags;
	Thread_Push(t, handle);
	return 0;
}

/* 1.678 on (FUN_1400d54b0 -> FUN_14006d530): copy the (sx, sy, w, h)
 * part of managed bitmap `bmp` to (x, y) of the child's client area, a
 * raw copy (effect 0x80, level 0) that presents the window at once.
 * The part must lie in the bitmap, the sizes must be positive and the
 * destination in the client area; the original answers each with its
 * own message.  A blit into an empty slot reports no overlap, the copy
 * destination error, as the vendor's window of a freed slot does. */
static int Opcode_Ext0_ChildBlitRect(OpenBGI_t* o, Thread_t* t) // B0 1B (1.678 on): handle, x, y, bmp, sx, sy, w, h →
{
	int h = (int)Thread_Pop(t);
	int w = (int)Thread_Pop(t);
	int sy = (int)Thread_Pop(t);
	int sx = (int)Thread_Pop(t);
	int bmp = (int)Thread_Pop(t);
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	Bmp_t src;
	Rect_t r, full;
	ChildWindow_t* c;
	int slot;
	CheckBitmapNo(o, bmp, t);
	if(sx < 0 || sy < 0)
		EXT_ERROR(o, t, MSG_EXT0_COPY_SOURCE, sx, sy);
	if(w < 1 || h < 1)
		EXT_ERROR(o, t, MSG_EXT0_COPY_WIDTH, w, h);
	c = Ext0_ChildFind(o, handle, &slot);
	if(!c)
		ScriptError(o, MSG_BAD_CHILD_HANDLE, t);
	if(!BmpOp_GetInfo(o, &src, bmp))
		EXT_ERROR(o, t, MSG_BMP_NOT_EXIST, bmp);
	r.l = sx;
	r.t = sy;
	r.r = sx + w - 1;
	r.b = sy + h - 1;
	Rect_FromBmp(&full, &src);
	if(!Rect_Clip(&full, &r)) // the part outside the bitmap
		EXT_ERROR(o, t, MSG_EXT0_COPY_SOURCE, sx, sy);
	Bmp_Crop(&src, &full);
	switch(Bmp_Blit(&c->back, x, y, &src, 0x80, 0))
	{
		case 1: EXT_ERROR(o, t, MSG_CHILD_BMP_MODE, bmp); break;
		case 4: EXT_ERROR(o, t, MSG_EXT0_COPY_DEST, x, y); break;
		default: break; // blitted; the fixed effect and level make the other results impossible
	}
	Ext0_ChildPresent(o, c);
	return 0;
}

/* 1.678 on (FUN_1400d5390 -> FUN_14006d180): give a scroll bar its
 * range or its position.  Mode 0 / 1 set the horizontal / vertical
 * range: `value` packs the range (0 .. 65535) in its low half and the
 * page in its high half, a zero `value` resets the bar and leaves the
 * cached range "B0 1F" answers, and a range the page swallows is the
 * parameter-value error.  Mode 2 / 3 set the live positions (nothing
 * here: "B0 1F" keeps answering 0); the original validates BOTH
 * against the vertical range -- the horizontal range it loads on the
 * mode 3 path is dead code, the branch before it is always taken.  Mode
 * 5 takes the wheel step, which nothing reads.  A mode without its bar
 * is the parameter-number error. */
static int Opcode_Ext0_ChildScrollSet(OpenBGI_t* o, Thread_t* t) // B0 1E (1.678 on): handle, mode, value → 0
{
	int value = (int)Thread_Pop(t);
	int mode = (int)Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	Ext0Scroll_t* s;
	int slot;
	if(!Ext0_ChildFind(o, handle, &slot))
		ScriptError(o, MSG_BAD_CHILD_HANDLE, t);
	s = &s_ext0Scroll[slot];
	if(mode == 0 || mode == 1)
	{
		if(!(s->flags & (mode ? 2 : 1)))
			EXT_ERROR(o, t, MSG_EXT0_BAD_PARAM_NO, (unsigned)mode);
		if(value != 0)
		{
			uint32_t range = (uint32_t)value & 0xffffu;
			uint32_t page = (uint32_t)value >> 16;
			if(range - 1u + page <= page)
				EXT_ERROR(o, t, MSG_EXT0_BAD_PARAM_VALUE, value);
			if(mode == 0)
				s->hRange = (int)range;
			else
				s->vRange = (int)range;
		}
	}
	else if(mode == 2 || mode == 3)
	{
		if(!(s->flags & (mode == 2 ? 1 : 2)))
			EXT_ERROR(o, t, MSG_EXT0_BAD_PARAM_NO, (unsigned)mode);
		if(value > s->vRange) // the vertical range on both paths, as the original takes it
			EXT_ERROR(o, t, MSG_EXT0_BAD_PARAM_VALUE, value);
	}
	else if(mode == 5)
		s->wheel = value;
	else
		EXT_ERROR(o, t, MSG_EXT0_BAD_PARAM_NO, (unsigned)mode);
	Thread_Push(t, 0);
	return 0;
}

/* 1.678 on (FUN_1400d52f0 -> FUN_14006d100): ask a scroll bar: mode 0 /
 * 1 the cached ranges of the last "B0 1E", mode 2 / 3 the live
 * positions (always 0: only a window handler of the host would write
 * them).  Another mode is the parameter-number error. */
static int Opcode_Ext0_ChildScrollGet(OpenBGI_t* o, Thread_t* t) // B0 1F (1.678 on): &out, handle, mode → 0
{
	int mode = (int)Thread_Pop(t);
	uint32_t handle = Thread_Pop(t);
	int32_t* out = (int32_t*)PopPtr(o, t);
	Ext0Scroll_t* s;
	int slot;
	if(!Ext0_ChildFind(o, handle, &slot))
		ScriptError(o, MSG_BAD_CHILD_HANDLE, t);
	s = &s_ext0Scroll[slot];
	switch(mode)
	{
		case 0: *out = s->hRange; break;
		case 1: *out = s->vRange; break;
		case 2:
		case 3: *out = 0; break;
		default: EXT_ERROR(o, t, MSG_EXT0_BAD_PARAM_NO, (unsigned)mode); break;
	}
	Thread_Push(t, 0);
	return 0;
}

// -------------------------------------------------------------------------
// the text entry control
// -------------------------------------------------------------------------

/* 1.69 build 472 on: that build makes the edit control at each "B0 20"
 * and this instruction destroys it (the subclass, the font and the
 * window).  Pushes 0. */
static int Opcode_Ext0_EditDestroy(OpenBGI_t* o, Thread_t* t) // B0 21 (1.69/472 on): → 0
{
	Thread_Push(t, (uint32_t)Edit_Remove(o));
	return 0;
}

/* 1.69 build 472 on: the state the control's input method status window
 * was last given, which is whether the control is shown; Tab and Enter
 * may have hidden it since */
static int Opcode_Ext0_EditImeOpen(OpenBGI_t* o, Thread_t* t) // B0 23 (1.69/472 on): → open
{
	Thread_Push(t, (uint32_t)Edit_Shown(o));
	return 0;
}

// 1.69 build 472 on: whether Enter, besides selecting the text and giving the focus back, hides the control
static int Opcode_Ext0_EditImeCloseOnEnter(OpenBGI_t* o, Thread_t* t) // B0 28 (1.69/472 on): on →
{
	Edit_SetCloseOnEnter(o, (int)Thread_Pop(t));
	return 0;
}

// 1.636 on: the alignment of the controls the next "B0 20" makes: 0 left, 1 centred, 2 right; another value is not taken
static int Opcode_Ext0_EditAlign(OpenBGI_t* o, Thread_t* t) // B0 2A (1.636 on): align → ok
{
	Thread_Push(t, (uint32_t)Edit_SetAlign(o, Thread_Pop(t)));
	return 0;
}

// 1.69 build 472 on: swallow the single-byte printable characters (WM_CHAR 0x20 .. 0x7F) typed into the control
static int Opcode_Ext0_EditRejectAscii(OpenBGI_t* o, Thread_t* t) // B0 29 (1.69/472 on): on →
{
	Edit_RejectAscii(o, (int)Thread_Pop(t));
	return 0;
}

// the glyph width of the entry control's font from the next "B0 20" on, in percent (25 .. 200; 100 the normal); ok 0 out of range
static int Opcode_Ext0_EditFontWidth(OpenBGI_t* o, Thread_t* t) // B0 22 (1.529 on): pct → ok
{
	Thread_Push(t, (uint32_t)Edit_SetFontWidthPct(o, (int)Thread_Pop(t)));
	return 0;
}

/* position, size and show the text entry control with its current text
 * selected; `focus` gives it the keyboard.  A size outside 8 .. the picture
 * size, an unknown font number, a font size outside 8 .. 0x40 and a maxLen
 * outside 1 .. 0x100 are script errors. */
static int Opcode_Ext0_EditSetup(OpenBGI_t* o, Thread_t* t) // B0 20: x, y, w, h, fontNo, size, maxLen, focus →
{
	int focus = (int)Thread_Pop(t);
	int maxLen = (int)Thread_Pop(t);
	int size = (int)Thread_Pop(t);
	int fontNo = (int)Thread_Pop(t);
	int h = (int)Thread_Pop(t);
	int w = (int)Thread_Pop(t);
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	switch(Edit_Setup(o, x, y, w, h, fontNo, size, maxLen, focus))
	{
		case 1: EXT_ERROR(o, t, MSG_BAD_EDIT_SIZE, w, h); break;
		case 2: EXT_ERROR(o, t, MSG_BAD_FONT_NO, fontNo); break;
		case 3: EXT_ERROR(o, t, MSG_BAD_FONT_SIZE, size); break;
		case 4: EXT_ERROR(o, t, MSG_BAD_EDIT_LENGTH, maxLen); break;
		default: break;
	}
	return 0;
}

static int Opcode_Ext0_EditShow(OpenBGI_t* o, Thread_t* t) // B0 24: show →
{
	Edit_Show(o, (int)Thread_Pop(t));
	return 0;
}

// the text colour as 0x00RRGGBB
static int Opcode_Ext0_EditSetColour(OpenBGI_t* o, Thread_t* t) // B0 25: colour →
{
	Edit_SetColour(o, Thread_Pop(t));
	return 0;
}

// the text the next "B0 20" puts into the control
static int Opcode_Ext0_EditSetText(OpenBGI_t* o, Thread_t* t) // B0 26: str →
{
	Edit_SetText(o, (const char*)PopPtr(o, t));
	return 0;
}

// the control's current text into buf (0x100 bytes); pushes its length
static int Opcode_Ext0_EditGetText(OpenBGI_t* o, Thread_t* t) // B0 27: buf → length
{
	Thread_Push(t, (uint32_t)Edit_GetText(o, (char*)PopPtr(o, t)));
	return 0;
}

// -------------------------------------------------------------------------
// message boxes and dialogs
// -------------------------------------------------------------------------

/* the caption the message boxes show in their title bar: the text "B0 83"
 * stores (the vendor's DAT_0053E848; the vendor's box instructions pass no
 * caption of their own, and the box shows the store, else its default) */
static char* s_ext0BoxCaption;

// the caption of a box: the "B0 83" store, else the caller's default
static const char* Ext0_BoxCaption(const char* fallback)
{
	return s_ext0BoxCaption ? s_ext0BoxCaption : fallback;
}

/* 1.573 on (FUN_00484570 -> FUN_004768E0): set the message box caption; a
 * NULL pointer clears it (the vendor stores NULL and the box falls back to
 * its default).  No push. */
static int Opcode_Ext0_SetBoxCaption(OpenBGI_t* o, Thread_t* t) // B0 83 (1.573 on): text →
{
	const char* text = (const char*)PopPtr(o, t);
	BGI_Free(s_ext0BoxCaption);
	s_ext0BoxCaption = text ? BGI_Strdup(text) : NULL;
	return 0;
}

// an information box with the script's text
int Opcode_Ext0_MsgBoxNotice(OpenBGI_t* o, Thread_t* t) // B0 80 (1.29: 80 FF): text →
{
	MsgBoxScript(o, (const char*)PopPtr(o, t), Ext0_BoxCaption(MSG_NOTICE), OPENBGI_MB_ICONINFO);
	return 0;
}

/* the yes / no question box of "B0 81" and "B0 82": `defaultYes` selects
 * the default button; pushes 1 when "yes" was chosen */
static int Ext0_AskYesNo(OpenBGI_t* o, Thread_t* t, const char* text, int defaultYes)
{
	uint32_t flags = OPENBGI_MB_YESNO | OPENBGI_MB_ICONQUESTION | (defaultYes ? 0 : OPENBGI_MB_DEFBUTTON2);
	return WaitAsk_Box(o, t, text, Ext0_BoxCaption(MSG_CONFIRM), flags, OPENBGI_IDYES, 1);
}

int Opcode_Ext0_MsgBoxYesNo(OpenBGI_t* o, Thread_t* t) // B0 81 (1.29: 80 FE): text, defaultYes → yes
{
	int defaultYes = (int)Thread_Pop(t);
	const char* text = (const char*)PopPtr(o, t);
	return Ext0_AskYesNo(o, t, text, defaultYes);
}

// style 1 asks OK / cancel, anything else yes / no; pushes 1 when confirmed
static int Opcode_Ext0_MsgBoxConfirm(OpenBGI_t* o, Thread_t* t) // B0 82: text, style, defaultYes → confirmed
{
	int defaultYes = (int)Thread_Pop(t);
	int style = (int)Thread_Pop(t);
	const char* text = (const char*)PopPtr(o, t);
	if(style == 1)
	{
		uint32_t flags = OPENBGI_MB_OKCANCEL | OPENBGI_MB_ICONQUESTION | (defaultYes ? 0 : OPENBGI_MB_DEFBUTTON2);
		return WaitAsk_Box(o, t, text, Ext0_BoxCaption(MSG_CONFIRM), flags, OPENBGI_IDOK, 1);
	}
	return Ext0_AskYesNo(o, t, text, defaultYes);
}

// a dialog's request: its answer is the instruction's result
static int Ext0_AskDialog(OpenBGI_t* o, Thread_t* t, uint32_t req)
{
	return WaitAsk_Begin(o, WaitAsk_New(o, t, sizeof(WaitAsk_t), "WaitDialog", NULL, NULL), req);
}

/* a dialog with one text field of at most maxLen characters, preset to
 * `initial` (from 1.616 on a negative maxLen: a digits-only field of
 * -maxLen); `out` (0x100 bytes) receives the entry.  1 ok, 0 cancelled. */
static int Opcode_Ext0_DialogInput1(OpenBGI_t* o, Thread_t* t) // B0 84: out, title, initial, maxLen → ok
{
	int maxLen = (int)Thread_Pop(t);
	const char* initial = (const char*)PopPtr(o, t);
	const char* title = (const char*)PopPtr(o, t);
	char* out = (char*)PopPtr(o, t);
	return Ext0_AskDialog(o, t, Dialog_AskInput1(o, out, title, initial, maxLen));
}

/* a dialog with two labelled text fields; out1 and out2 (0x100 bytes each)
 * receive the entries.  1 ok, 0 cancelled. */
static int Opcode_Ext0_DialogInput2(OpenBGI_t* o, Thread_t* t) // B0 85: out1, out2, title, label1, initial1, maxLen1, label2, initial2, maxLen2 → ok
{
	int maxLen2 = (int)Thread_Pop(t);
	const char* initial2 = (const char*)PopPtr(o, t);
	const char* label2 = (const char*)PopPtr(o, t);
	int maxLen1 = (int)Thread_Pop(t);
	const char* initial1 = (const char*)PopPtr(o, t);
	const char* label1 = (const char*)PopPtr(o, t);
	const char* title = (const char*)PopPtr(o, t);
	char* out2 = (char*)PopPtr(o, t);
	char* out1 = (char*)PopPtr(o, t);
	return Ext0_AskDialog(o, t, Dialog_AskInput2(o, out1, out2, title, label1, initial1, maxLen1, 0, label2, initial2, maxLen2, 0, 0));
}

/* "B0 85" with a layout (non-zero: the two fields side by side, resource
 * 0x7E) and a digits-only switch per field (only digits are typed in, and
 * a '-' while the field is empty).  1 ok, 0 cancelled. */
static int Opcode_Ext0_DialogInput2Ex(OpenBGI_t* o, Thread_t* t) // B0 87 (1.573 on): layout, out1, out2, title, label1, initial1, maxLen1, digits1, label2, initial2, maxLen2, digits2 → ok
{
	int digits2 = (int)Thread_Pop(t);
	int maxLen2 = (int)Thread_Pop(t);
	const char* initial2 = (const char*)PopPtr(o, t);
	const char* label2 = (const char*)PopPtr(o, t);
	int digits1 = (int)Thread_Pop(t);
	int maxLen1 = (int)Thread_Pop(t);
	const char* initial1 = (const char*)PopPtr(o, t);
	const char* label1 = (const char*)PopPtr(o, t);
	const char* title = (const char*)PopPtr(o, t);
	char* out2 = (char*)PopPtr(o, t);
	char* out1 = (char*)PopPtr(o, t);
	int layout = (int)Thread_Pop(t);
	return Ext0_AskDialog(o, t,
		Dialog_AskInput2(o, out1, out2, title, label1, initial1, maxLen1, digits1 != 0, label2, initial2, maxLen2, digits2 != 0, layout != 0));
}

/* 1.573 on (FUN_00484680 -> FUN_00467330): the number entry dialog (the
 * vendor's resource 0x7D, DialogBoxParamW): a discarded scalar, the number
 * to show, and three strings (the vendor resolves all three after the two
 * pops).  The dialog is not provided: the operands are dropped with a log
 * line and 1 (IDOK) is pushed, as the main table's 0x7C absent-path
 * answers do. */
static int Opcode_Ext0_DialogNumberInput(OpenBGI_t* o, Thread_t* t) // B0 86 (1.573 on): str1, str2, str3, number, ignored → ok
{
	const char* str3;
	const char* str2;
	const char* str1;
	uint32_t number;
	Thread_Pop(t); // discarded
	number = Thread_Pop(t);
	str3 = (const char*)PopPtr(o, t);
	str2 = (const char*)PopPtr(o, t);
	str1 = (const char*)PopPtr(o, t);
	Dbg_Log(o, "B0 86: number dialog %u [%s] [%s] [%s] -> IDOK", (unsigned)number,
		str1 ? str1 : "", str2 ? str2 : "", str3 ? str3 : "");
	Thread_Push(t, 1);
	return 0;
}

/* 1.616 on: a dialog (resource 0x79 of those builds) that offers the
 * entries of `items` (a text, one entry per line) under `caption` and
 * copies the chosen one into `out` (`size` bytes); 1 chosen, 0 cancelled.
 * The title program of Haruka Ao no Hanayome ni picks the game's
 * language with it after the "change the language?" question.  The
 * dialog is not provided: the operands are dropped and 0 (cancelled) is
 * pushed, so the game keeps its language. */
static int Opcode_Ext0_DialogSelect(OpenBGI_t* o, Thread_t* t) // B0 8C (1.616 on): out, size, caption, items → chosen
{
	PopPtr(o, t); // items
	PopPtr(o, t); // caption
	Thread_Pop(t);
	PopPtr(o, t);
	Thread_Push(t, 0);
	return 0;
}

/* the player profile dialog: four 0x100-byte text buffers that hold the
 * initial texts and receive the entries (surname, given name, nickname,
 * first-person pronoun) and the birthday as 0-based month and day indices,
 * in and out.  Always pushes 1: the dialog has no cancel. */
static int Opcode_Ext0_DialogProfile(OpenBGI_t* o, Thread_t* t) // B0 8F: surname, givenName, nickname, pronoun, &month, &day → ok
{
	int32_t* day = (int32_t*)PopPtr(o, t);
	int32_t* month = (int32_t*)PopPtr(o, t);
	char* pronoun = (char*)PopPtr(o, t);
	char* nickname = (char*)PopPtr(o, t);
	char* givenName = (char*)PopPtr(o, t);
	char* surname = (char*)PopPtr(o, t);
	return Ext0_AskDialog(o, t, Dialog_AskProfile(o, surname, givenName, nickname, pronoun, month, day));
}

// set the desktop wallpaper to the image file at `path`, stretched and / or tiled; the OS result is ignored
static int Opcode_Ext0_SetWallpaper(OpenBGI_t* o, Thread_t* t) // B0 F0: path, stretch, tile →
{
	int tile = (int)Thread_Pop(t);
	int stretch = (int)Thread_Pop(t);
	const char* path = (const char*)PopPtr(o, t);
	SetWallpaper(o, path, stretch, tile);
	return 0;
}

// -------------------------------------------------------------------------
// the modeless message windows ("B0 A0" .. "B0 A3", 1.588 on)
// -------------------------------------------------------------------------

/* The registry the four instructions share (the vendor keeps a node per
 * window, DAT_00526B68-shaped: id, the HWND, a shown flag; a message
 * queue per window).  The host has no modeless dialogs here: a window is
 * a registry node only, and the queues stay empty (nothing posts to
 * them). */
typedef struct Ext0Window
{
	struct Ext0Window* next;
	uint32_t id;
	int shown; // the vendor's node+0xC flag "B0 A2" toggles
} Ext0Window_t;

static Ext0Window_t* s_ext0Windows;
static uint32_t s_ext0WindowCounter;

static Ext0Window_t* Ext0_FindWindow(uint32_t id)
{
	Ext0Window_t* w;
	for(w = s_ext0Windows; w; w = w->next)
		if(w->id == id)
			return w;
	return NULL;
}

/* 1.588 on (FUN_00484840 -> FUN_00468290): create a message window.  A
 * non-zero `mode` is refused (the vendor's 0x80000001 path), the vendor
 * hands the new window its `lParam`, the id is answered through `out`, and
 * 1 (created) is pushed; 0 on either refusal (the vendor also answers 0
 * when its CreateDialog fails).  The new window starts hidden. */
static int Opcode_Ext0_MsgWindowCreate(OpenBGI_t* o, Thread_t* t) // B0 A0 (1.588 on): lParam, mode, &outId → ok
{
	uint32_t* outId = (uint32_t*)PopPtr(o, t);
	int mode = (int)Thread_Pop(t);
	uint32_t lParam = Thread_Pop(t);
	Ext0Window_t* w;
	(void)lParam;
	if(mode != 0)
	{
		Thread_Push(t, 0);
		return 0;
	}
	w = (Ext0Window_t*)BGI_Calloc(sizeof(Ext0Window_t));
	w->id = ++s_ext0WindowCounter;
	w->next = s_ext0Windows;
	s_ext0Windows = w;
	if(outId)
		*outId = w->id;
	Thread_Push(t, 1);
	return 0;
}

/* 1.588 on (FUN_00484890 -> FUN_00468330): destroy the message window
 * `id`: 1 when it existed, 0 when it did not (the vendor's 0x80000000
 * path). */
static int Opcode_Ext0_MsgWindowClose(OpenBGI_t* o, Thread_t* t) // B0 A1 (1.588 on): id → ok
{
	uint32_t id = Thread_Pop(t);
	Ext0Window_t** link;
	(void)o;
	for(link = &s_ext0Windows; *link; link = &(*link)->next)
	{
		if((*link)->id == id)
		{
			Ext0Window_t* dead = *link;
			*link = dead->next;
			BGI_Free(dead);
			Thread_Push(t, 1);
			return 0;
		}
	}
	Thread_Push(t, 0);
	return 0;
}

/* 1.588 on (FUN_004848C0 -> FUN_004683A0): show or hide the window `id`
 * (`show` 0 / non-zero).  The vendor acts only when the flag would change
 * (the same state answers 0x80000000): 1 pushed when it changed, 0
 * otherwise. */
static int Opcode_Ext0_MsgWindowShow(OpenBGI_t* o, Thread_t* t) // B0 A2 (1.588 on): id, show → changed
{
	int show = (int)Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	Ext0Window_t* w;
	(void)o;
	w = Ext0_FindWindow(id);
	if(!w || (w->shown != 0) == (show != 0))
	{
		Thread_Push(t, 0);
		return 0;
	}
	w->shown = show;
	Thread_Push(t, 1);
	return 0;
}

/* 1.588 on (FUN_00484900 -> FUN_00467DE0): dequeue a message of the window
 * `id` into `out` (two dwords).  The vendor's answers: 0 message written,
 * 1 queue empty, -1 unknown window, -2 anything else.  The queues are
 * always empty here (the dialogs that post to them are not provided), so
 * 1 is pushed once the window exists, -1 when it does not; `out` is left
 * untouched either way. */
static int Opcode_Ext0_MsgWindowReceive(OpenBGI_t* o, Thread_t* t) // B0 A3 (1.588 on): &outMsg, id → status
{
	uint32_t id = Thread_Pop(t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	(void)out;
	if(!Ext0_FindWindow(id))
	{
		Thread_Push(t, 0xFFFFFFFFu);
		return 0;
	}
	Thread_Push(t, 1);
	return 0;
}

// -------------------------------------------------------------------------
// the configuration dialogs ("B0 60" .. "B0 6F", 1.678 on)
// -------------------------------------------------------------------------

/* aokana's settings dialogs: the script builds one from parts -- a
 * caption and a text ("B0 60"), up to three lines of explanation
 * ("B0 6A"), buttons ("B0 68") whose lists take items ("B0 6C" of a
 * fixed value, "B0 6D" of a script cell that "B0 66" re-reads) --
 * asks what the player chose ("B0 67", "B0 6F") and closes it
 * ("B0 61").  The host has no such dialog: each window is a node of a
 * registry here, and the message queue of "B0 67" (four dwords a
 * message) stays empty, answering its `empty' 6.
 *
 * An item's kind says how its value is shown (the vendor's
 * FUN_1400b0550): 0 a decimal, 1 an unsigned, 2 0x%08X, 3 a 16.16
 * fixed point, 4 TRUE / FALSE, 5 a string; "B0 6C" / "B0 6D" refuse
 * anything else.  The port keeps the value and the kind; the text it
 * would show needs no formatting of its own. */

typedef struct Ext0CfgItem
{
	struct Ext0CfgItem* next;
	int kind;              // 0 .. 5
	int live;              // "B0 6D" on: "B0 66" re-reads `backing'
	int32_t value;         // kinds 0 .. 4: the value shown
	char* text;            // kind 5: the copy of the string shown
	const void* backing;   // live: the cell "B0 66" re-reads
	int32_t extra;         // "B0 6D"'s last operand, stored unused as the vendor keeps it
} Ext0CfgItem_t;

typedef struct Ext0CfgButton
{
	struct Ext0CfgButton* next;
	char* label;        // the text of the button (stored; nothing reads it)
	Ext0CfgItem_t* items;
	int nItems;         // the index "B0 6C" / "B0 6D" answer
} Ext0CfgButton_t;

typedef struct Ext0CfgDialog
{
	struct Ext0CfgDialog* next;
	uint32_t id;
	char* title;      // "B0 60"'s, kept as the vendor keeps its node
	char* text;       // its text operand
	int x, y;         // its position ("B0 62" moves, "B0 63" answers)
	int c, d;         // its two configuration numbers (stored; nothing reads them)
	int nTexts;       // "B0 6A": up to three
	char* texts[3];
	int nButtons;     // "B0 68": the index it answers
	Ext0CfgButton_t* buttons;
} Ext0CfgDialog_t;

static Ext0CfgDialog_t* s_ext0CfgDialogs;
static uint32_t s_ext0CfgCounter;

static Ext0CfgDialog_t* Ext0_FindCfgDialog(uint32_t id)
{
	Ext0CfgDialog_t* dlg;
	for(dlg = s_ext0CfgDialogs; dlg; dlg = dlg->next)
		if(dlg->id == id)
			return dlg;
	return NULL;
}

// the button `index' of the dialog, in the order "B0 68" added them; NULL when there is none
static Ext0CfgButton_t* Ext0_CfgButton(Ext0CfgDialog_t* dlg, uint32_t index)
{
	Ext0CfgButton_t* b;
	if(index >= (uint32_t)dlg->nButtons)
		return NULL;
	for(b = dlg->buttons; index--; b = b->next)
		;
	return b;
}

// the item `index' of a button, in the order it was added; NULL when there is none
static Ext0CfgItem_t* Ext0_CfgItem(Ext0CfgButton_t* b, uint32_t index)
{
	Ext0CfgItem_t* it;
	if(index >= (uint32_t)b->nItems)
		return NULL;
	for(it = b->items; index--; it = it->next)
		;
	return it;
}

static void Ext0_CfgAddItem(Ext0CfgButton_t* b, Ext0CfgItem_t* it)
{
	Ext0CfgItem_t** link;
	for(link = &b->items; *link; link = &(*link)->next)
		;
	*link = it;
	b->nItems++;
}

static void Ext0_FreeCfgDialog(Ext0CfgDialog_t* dlg) // the node with all its parts
{
	Ext0CfgButton_t* b;
	int i;
	for(b = dlg->buttons; b; )
	{
		Ext0CfgButton_t* deadButton = b;
		Ext0CfgItem_t* it;
		b = b->next;
		for(it = deadButton->items; it; )
		{
			Ext0CfgItem_t* deadItem = it;
			it = it->next;
			BGI_Free(deadItem->text);
			BGI_Free(deadItem);
		}
		BGI_Free(deadButton->label);
		BGI_Free(deadButton);
	}
	for(i = 0; i < 3; i++)
		BGI_Free(dlg->texts[i]);
	BGI_Free(dlg->text);
	BGI_Free(dlg->title);
	BGI_Free(dlg);
}

/* 1.678 on (FUN_1400d4f40 -> FUN_1400ac960): make a configuration
 * dialog with `title` and `text` at the position (a, b); `c` and `d`
 * are kept with it.  Its id goes to `out`, the vendor's formula
 * counting from 0xF8000001 -- whose OR makes the ids of its second and
 * its third dialog alike, which the port keeps.  The headless host
 * always makes the node, so 0 is answered; the original answers -1
 * when its CreateDialog fails. */
static int Opcode_Ext0_CfgDlgCreate(OpenBGI_t* o, Thread_t* t) // B0 60 (1.678 on): &out, title, text, a, b, c, d → status
{
	int d = (int)Thread_Pop(t);
	int c = (int)Thread_Pop(t);
	int b = (int)Thread_Pop(t);
	int a = (int)Thread_Pop(t);
	const char* text = (const char*)PopPtr(o, t);
	const char* title = (const char*)PopPtr(o, t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	Ext0CfgDialog_t* dlg = (Ext0CfgDialog_t*)BGI_Calloc(sizeof(Ext0CfgDialog_t));
	(void)o;
	dlg->id = ++s_ext0CfgCounter | 0xF8000001u;
	dlg->title = BGI_Strdup(title ? title : ""); // (the port's resolver rejects a NULL pointer first, so the vendor's default-caption path is not reached)
	dlg->text = BGI_Strdup(text ? text : "");
	dlg->x = a;
	dlg->y = b;
	dlg->c = c;
	dlg->d = d;
	dlg->next = s_ext0CfgDialogs;
	s_ext0CfgDialogs = dlg;
	*out = dlg->id;
	Thread_Push(t, 0);
	return 0;
}

/* 1.678 on (FUN_1400d4ef0 -> FUN_1400ac850): close the dialog `id`:
 * 0 when it was there, 1 when it was not. */
static int Opcode_Ext0_CfgDlgClose(OpenBGI_t* o, Thread_t* t) // B0 61 (1.678 on): id → status
{
	uint32_t id = Thread_Pop(t);
	Ext0CfgDialog_t** link;
	(void)o;
	for(link = &s_ext0CfgDialogs; *link; link = &(*link)->next)
	{
		if((*link)->id == id)
		{
			Ext0CfgDialog_t* dead = *link;
			*link = dead->next;
			Ext0_FreeCfgDialog(dead);
			Thread_Push(t, 0);
			return 0;
		}
	}
	Thread_Push(t, 1);
	return 0;
}

/* 1.678 on (FUN_1400d4e70 -> FUN_1400ac7d0): move the dialog `id` to
 * (x, y) -- the position "B0 63" answers, as the window would have
 * moved. */
static int Opcode_Ext0_CfgDlgMove(OpenBGI_t* o, Thread_t* t) // B0 62 (1.678 on): id, x, y → status
{
	int y = (int)Thread_Pop(t);
	int x = (int)Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	Ext0CfgDialog_t* dlg;
	(void)o;
	dlg = Ext0_FindCfgDialog(id);
	if(!dlg)
	{
		Thread_Push(t, 1);
		return 0;
	}
	dlg->x = x;
	dlg->y = y;
	Thread_Push(t, 0);
	return 0;
}

/* 1.678 on (FUN_1400d4e00 -> FUN_1400ac780): the dialog `id`'s position
 * into `out` (two dwords) -- the live window rectangle in the original,
 * which is where "B0 62" put it. */
static int Opcode_Ext0_CfgDlgGetPos(OpenBGI_t* o, Thread_t* t) // B0 63 (1.678 on): &out, id → status
{
	uint32_t id = Thread_Pop(t);
	int32_t* out = (int32_t*)PopPtr(o, t);
	Ext0CfgDialog_t* dlg;
	(void)o;
	dlg = Ext0_FindCfgDialog(id);
	if(!dlg)
	{
		Thread_Push(t, 1);
		return 0;
	}
	out[0] = dlg->x;
	out[1] = dlg->y;
	Thread_Push(t, 0);
	return 0;
}

// re-read the live items of one dialog ("B0 66"): its fixed items keep what they were given
static void Ext0_CfgRefresh(Ext0CfgDialog_t* dlg)
{
	Ext0CfgButton_t* b;
	for(b = dlg->buttons; b; b = b->next)
	{
		Ext0CfgItem_t* it;
		for(it = b->items; it; it = it->next)
		{
			if(!it->live)
				continue;
			if(it->kind <= 3)
			{
				int32_t now = *(const int32_t*)it->backing;
				if(it->value != now)
					it->value = now;
			}
			else if(it->kind == 4)
			{
				int32_t now = *(const int32_t*)it->backing;
				if((it->value != 0) != (now != 0))
					it->value = now;
			}
			else if(it->kind == 5)
			{
				const char* now = (const char*)it->backing;
				if(strcmp(it->text ? it->text : "", now ? now : "") != 0)
				{
					BGI_Free(it->text);
					it->text = BGI_Strdup(now ? now : "");
				}
			}
		}
	}
}

/* 1.678 on (FUN_1400d4db0 -> FUN_1400acba0): refresh what the live
 * items ("B0 6D") show from their cells -- id 0 every dialog, and
 * always 0 answered: the original returns 0 even for an unknown id, so
 * its stub's 1 is dead code. */
static int Opcode_Ext0_CfgDlgUpdate(OpenBGI_t* o, Thread_t* t) // B0 66 (1.678 on): id → 0
{
	uint32_t id = Thread_Pop(t);
	Ext0CfgDialog_t* dlg;
	(void)o;
	for(dlg = s_ext0CfgDialogs; dlg; dlg = dlg->next)
		if(id == 0 || dlg->id == id)
			Ext0_CfgRefresh(dlg);
	Thread_Push(t, 0);
	return 0;
}

/* 1.678 on (FUN_1400d4d30 -> FUN_1400ac700): take a message of the
 * dialog `id` into `out` (four dwords).  Nothing posts one here, so the
 * answer is 6 (the queue is empty) once the dialog exists and 1 when
 * it does not; `out` is left untouched either way. */
static int Opcode_Ext0_CfgDlgReceive(OpenBGI_t* o, Thread_t* t) // B0 67 (1.678 on): &out, id → status
{
	uint32_t id = Thread_Pop(t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	(void)o;
	(void)out;
	if(!Ext0_FindCfgDialog(id))
	{
		Thread_Push(t, 1);
		return 0;
	}
	Thread_Push(t, 6);
	return 0;
}

/* 1.678 on (FUN_1400d4cb0 -> FUN_1400b07b0): add the button `label`
 * to the dialog `id`; its index goes to `out`.  An unknown id answers
 * -1: the vendor's impl returns 0x80000000 and its stub's default
 * takes it (its 0x80000007 -> 1 branch is dead code). */
static int Opcode_Ext0_CfgDlgAddButton(OpenBGI_t* o, Thread_t* t) // B0 68 (1.678 on): &out, id, label → status
{
	const char* label = (const char*)PopPtr(o, t);
	uint32_t id = Thread_Pop(t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	Ext0CfgDialog_t* dlg;
	Ext0CfgButton_t* b;
	Ext0CfgButton_t** link;
	(void)o;
	dlg = Ext0_FindCfgDialog(id);
	if(!dlg)
	{
		Thread_Push(t, 0xFFFFFFFFu);
		return 0;
	}
	b = (Ext0CfgButton_t*)BGI_Calloc(sizeof(Ext0CfgButton_t));
	b->label = BGI_Strdup(label);
	for(link = &dlg->buttons; *link; link = &(*link)->next) // the list keeps the order of the indexes
		;
	*link = b;
	*out = (uint32_t)dlg->nButtons++;
	Thread_Push(t, 0);
	return 0;
}

/* 1.678 on (FUN_1400d4c20 -> FUN_1400ac5c0): add the line `str` to the
 * dialog `id`, at most three; its index goes to `out`.  1 an unknown
 * dialog, 5 no room left. */
static int Opcode_Ext0_CfgDlgAddText(OpenBGI_t* o, Thread_t* t) // B0 6A (1.678 on): &out, id, str → status
{
	const char* str = (const char*)PopPtr(o, t);
	uint32_t id = Thread_Pop(t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	Ext0CfgDialog_t* dlg;
	(void)o;
	dlg = Ext0_FindCfgDialog(id);
	if(!dlg)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if(dlg->nTexts >= 3)
	{
		Thread_Push(t, 5);
		return 0;
	}
	dlg->texts[dlg->nTexts] = BGI_Strdup(str);
	*out = (uint32_t)dlg->nTexts++;
	Thread_Push(t, 0);
	return 0;
}

/* 1.678 on (FUN_1400d4b00 -> FUN_1400b0980): add the fixed item
 * `value` of the kind `kind` to the button `buttonIndex` of the dialog
 * `id`; its index within the button goes to `out`.  1 an unknown
 * dialog, 2 an unknown button, 4 an unknown kind.  A kind 5 value is
 * the string at the pointer, resolved before the dialog is looked at
 * as the original's stub resolves it. */
static int Opcode_Ext0_CfgDlgAddItem(OpenBGI_t* o, Thread_t* t) // B0 6C (1.678 on): &out, id, buttonIndex, label, kind, value → status
{
	int value = (int)Thread_Pop(t);
	int kind = (int)Thread_Pop(t);
	const char* label = (const char*)PopPtr(o, t); // the item's label, which the vendor stores; nothing reads it
	int buttonIndex = (int)Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	Ext0CfgDialog_t* dlg;
	Ext0CfgButton_t* b;
	Ext0CfgItem_t* it;
	const char* strValue = NULL; // kinds 0 .. 4 keep their value; kind 5 its string
	(void)label;
	if(kind == 5)
		strValue = (const char*)ResolvePtr(o, (uint32_t)value, t); // resolved before the dialog is looked at, as the original's stub does
	dlg = Ext0_FindCfgDialog(id);
	if(!dlg)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if(!(b = Ext0_CfgButton(dlg, (uint32_t)buttonIndex)))
	{
		Thread_Push(t, 2);
		return 0;
	}
	if((uint32_t)kind > 5u)
	{
		Thread_Push(t, 4);
		return 0;
	}
	it = (Ext0CfgItem_t*)BGI_Calloc(sizeof(Ext0CfgItem_t));
	it->kind = kind;
	if(kind == 5)
		it->text = BGI_Strdup(strValue);
	else
		it->value = value;
	Ext0_CfgAddItem(b, it);
	*out = (uint32_t)(b->nItems - 1);
	Thread_Push(t, 0);
	return 0;
}

/* 1.678 on (FUN_1400d49f0 -> FUN_1400b0980): the live counterpart:
 * the item shows the cell `value` (always a pointer) and starts from
 * its content; "B0 66" re-reads it.  `extra` is stored unused, as the
 * vendor keeps it.  The statuses are "B0 6C"'s. */
static int Opcode_Ext0_CfgDlgAddLiveItem(OpenBGI_t* o, Thread_t* t) // B0 6D (1.678 on): &out, id, buttonIndex, label, kind, value, extra → status
{
	int32_t extra = (int32_t)Thread_Pop(t);
	const void* backing = PopPtr(o, t);
	int kind = (int)Thread_Pop(t);
	const char* label = (const char*)PopPtr(o, t); // the item's label, which the vendor stores; nothing reads it
	int buttonIndex = (int)Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	Ext0CfgDialog_t* dlg;
	Ext0CfgButton_t* b;
	Ext0CfgItem_t* it;
	(void)label;
	dlg = Ext0_FindCfgDialog(id);
	if(!dlg)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if(!(b = Ext0_CfgButton(dlg, (uint32_t)buttonIndex)))
	{
		Thread_Push(t, 2);
		return 0;
	}
	if((uint32_t)kind > 5u)
	{
		Thread_Push(t, 4);
		return 0;
	}
	it = (Ext0CfgItem_t*)BGI_Calloc(sizeof(Ext0CfgItem_t));
	it->kind = kind;
	it->live = 1;
	it->backing = backing;
	it->extra = extra;
	if(kind == 5)
		it->text = BGI_Strdup((const char*)backing);
	else
		it->value = *(const int32_t*)backing;
	Ext0_CfgAddItem(b, it);
	*out = (uint32_t)(b->nItems - 1);
	Thread_Push(t, 0);
	return 0;
}

/* 1.678 on (FUN_1400d4920 -> FUN_1400ac430): the item `itemIndex` of
 * the button `buttonIndex` of the dialog `id`: its value (kind 5: a
 * copy of its string, the original's plain byte copy) into `outVal`,
 * its kind into `outKind`.  1 an unknown dialog, 2 an unknown button,
 * 3 an unknown item. */
static int Opcode_Ext0_CfgDlgGetItem(OpenBGI_t* o, Thread_t* t) // B0 6F (1.678 on): &outVal, &outKind, id, buttonIndex, itemIndex → status
{
	int itemIndex = (int)Thread_Pop(t);
	int buttonIndex = (int)Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	int32_t* outKind = (int32_t*)PopPtr(o, t);
	int32_t* outVal = (int32_t*)PopPtr(o, t);
	Ext0CfgDialog_t* dlg;
	Ext0CfgButton_t* b;
	Ext0CfgItem_t* it;
	(void)o;
	if(!(dlg = Ext0_FindCfgDialog(id)))
	{
		Thread_Push(t, 1);
		return 0;
	}
	if(!(b = Ext0_CfgButton(dlg, (uint32_t)buttonIndex)))
	{
		Thread_Push(t, 2);
		return 0;
	}
	if(!(it = Ext0_CfgItem(b, (uint32_t)itemIndex)))
	{
		Thread_Push(t, 3);
		return 0;
	}
	if(it->kind == 5)
		strcpy((char*)outVal, it->text ? it->text : ""); // the original's plain copy, no bound of its own
	else
		*outVal = it->value;
	*outKind = it->kind;
	Thread_Push(t, 0);
	return 0;
}

// -------------------------------------------------------------------------
// later additions: the child window's copy text and the font registry
// -------------------------------------------------------------------------

/* 1.69 build 472 on: the text that Ctrl+C in the child window copies to the
 * clipboard.  The text is popped first, then the handle: the originals
 * take the top of the stack as the pointer. */
static int Opcode_Ext0_ChildSetCopyText(OpenBGI_t* o, Thread_t* t) // B0 1C (1.69/472 on): h, text →
{
	const char* text = (const char*)PopPtr(o, t);
	uint32_t h = Thread_Pop(t);
	if(!Child_SetCopyText(o, h, text))
		ScriptError(o, MSG_BAD_CHILD_HANDLE, t);
	return 0;
}

/* 1.69 build 472 on: register a font face name; pushes its font number, as
 * the fontNo operands of the text instructions take it */
static int Opcode_Ext0_FontRegister(OpenBGI_t* o, Thread_t* t) // B0 C0 (1.69/472 on): name → no
{
	const char* name = (const char*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)FontNames_Register(o, name, -1));
	return 0;
}

/* 1.529 on: the same with a charset selector (`kind` 0 / 1); the faces
 * are resolved by name, so the selector is passed through unused */
static int Opcode_Ext0_FontRegisterEx(OpenBGI_t* o, Thread_t* t) // B0 C1 (1.529 on): name, kind → no
{
	int kind = (int)Thread_Pop(t);
	const char* name = (const char*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)FontNames_Register(o, name, kind));
	return 0;
}

// 1.69 build 472 on: add a font file from the game directory to the installed faces; 1 when the system took it
static int Opcode_Ext0_FontAddFile(OpenBGI_t* o, Thread_t* t) // B0 C2 (1.69/472 on): file → ok
{
	const char* file = (const char*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)FontNames_AddFile(o, file));
	return 0;
}

// 1.492 on: the same for a font file inside an archive
static int Opcode_Ext0_FontAddFileArc(OpenBGI_t* o, Thread_t* t) // B0 C3 (1.492 on): arc, file → ok
{
	const char* file = (const char*)PopPtr(o, t);
	const char* arc = (const char*)PopPtr(o, t);
	Thread_Push(t, (uint32_t)FontNames_AddFileFromArc(o, arc, file));
	return 0;
}

// 1.535 on: the face used in place of `face` when that one is not installed
static int Opcode_Ext0_FontSetFallback(OpenBGI_t* o, Thread_t* t) // B0 C7 (1.535 on): fallback, face →
{
	const char* face = (const char*)PopPtr(o, t);
	const char* fallback = (const char*)PopPtr(o, t);
	FontNames_SetFallback(o, face, fallback);
	return 0;
}

/* 1.521 on: the installed Shift-JIS faces (charset 0x80).  With a NULL
 * buffer the number of bytes their NUL-terminated names take is pushed;
 * otherwise the names are written to the buffer, one after the other, and
 * their count is pushed.  (The builds 1.521 to 1.573 do the same: the
 * originals answer so.) */
static int Opcode_Ext0_FontEnum(OpenBGI_t* o, Thread_t* t) // B0 C4 (1.521 on): buf → n
{
	char* buf = (char*)PopPtr(o, t);
	int bytes = 0;
	int n = Typefaces_Enum(o, buf, 0x80, &bytes);
	Thread_Push(t, (uint32_t)(buf ? n : bytes));
	return 0;
}

/* 1.653 on: the same for a given charset (the Windows charset numbers:
 * 0x80 Shift-JIS, 0 ANSI, 0x86 GB2312, 0x88 Big5) */
static int Opcode_Ext0_FontEnumCharset(OpenBGI_t* o, Thread_t* t) // B0 C5 (1.653 on): buf, charset → n
{
	int charset = (int)Thread_Pop(t);
	char* buf = (char*)PopPtr(o, t);
	int bytes = 0;
	int n = Typefaces_Enum(o, buf, charset, &bytes);
	Thread_Push(t, (uint32_t)(buf ? n : bytes));
	return 0;
}

/* 1.547 on: 1 when a face of that name is installed for any of a list of
 * charsets (Shift-JIS then ANSI in 1.547; Shift-JIS, GB2312 and Big5 from
 * 1.653 on, for the Chinese editions), each tried with EnumFontFamiliesEx
 * in the original.  The found face's pitch (lfPitchAndFamily & 3: 0
 * default, 1 fixed, 2 variable) is written to `out`; the font back ends
 * here do not report it, so the default pitch goes there. */
static int Opcode_Ext0_FontExistsEx(OpenBGI_t* o, Thread_t* t) // B0 C6 (1.547 on): out, face → f
{
	const char* face = (const char*)PopPtr(o, t);
	int32_t* out = (int32_t*)PopPtr(o, t);
	int found = Typefaces_Exists(o, face);
	if(found)
		*out = 0;
	Thread_Push(t, (uint32_t)found);
	return 0;
}

/* the font aliases of "B0 C8": the face a requested name opens as when
 * Windows substituted it.  The vendor keeps them in its font registry
 * (a name it finds gets its value replaced, a new one goes in front);
 * the port's typeface back end resolves by name itself, so the pairs
 * are stored and nothing reads them (the "B0 28" precedent).  A hoist
 * of the store into the font registry would serve both. */
typedef struct Ext0FontAlias
{
	struct Ext0FontAlias* next;
	char* name;
	char* value;
} Ext0FontAlias_t;

static Ext0FontAlias_t* s_ext0FontAliases;

/* 1.678 on (FUN_1400d3f80 -> FUN_14006b4d0): the name `name` opens as
 * the face `value`. */
static int Opcode_Ext0_FontAlias(OpenBGI_t* o, Thread_t* t) // B0 C8 (1.678 on): name, value →
{
	const char* value = (const char*)PopPtr(o, t);
	const char* name = (const char*)PopPtr(o, t);
	Ext0FontAlias_t* alias;
	(void)o;
	for(alias = s_ext0FontAliases; alias; alias = alias->next)
	{
		if(strcmp(alias->name, name) == 0)
		{
			BGI_Free(alias->value);
			alias->value = BGI_Strdup(value);
			return 0;
		}
	}
	alias = (Ext0FontAlias_t*)BGI_Calloc(sizeof(Ext0FontAlias_t));
	alias->name = BGI_Strdup(name);
	alias->value = BGI_Strdup(value);
	alias->next = s_ext0FontAliases;
	s_ext0FontAliases = alias;
	return 0;
}

/* 1.678 on (FUN_1400d3f60 -> FUN_1400be370): register the default
 * faces "ＭＳ ゴシック" and "ＭＳ 明朝" (the original takes the wide
 * names on a Japanese system and the ASCII ones else; the port's msg.h
 * macros are the wide ones, and its back ends resolve by name either
 * way).  The original also drops the font files "B0 C2" / "B0 C3" added
 * and makes its screen text object anew, which the port has no
 * counterpart of. */
static int Opcode_Ext0_FontRegisterDefaults(OpenBGI_t* o, Thread_t* t) // B0 CF (1.678 on): →
{
	(void)t;
	FontNames_Register(o, MSG_FONT_GOTHIC, -1);
	FontNames_Register(o, MSG_FONT_MINCHO, -1);
	return 0;
}

/* ——— the watch windows: a debug-inspector subsystem that lives only in
 * 1.668-1.669 (koiniha 1.668.4 stubs 0x48C060 / 0x48C0F0 / 0x48C140 /
 * 0x48C1B0; the slots are empty again in amachoco3 1.678, so the span is
 * GEN_1_669..GEN_1_669).  "B0 B0" makes a modeless watch dialog
 * (template 0xA2), "B0 B1" closes it, "B0 B4" adds a listbox item and
 * "B0 B8" an entry under one; the host has no dialogs, so a watch is a
 * registry node like the message windows and the configuration dialogs —
 * the stack contracts, the ids and the status codes are real. */

/* the watch registry: the vendor keeps a node per window (FUN_0046DF10 /
 * FUN_0046DFA0 register it; FUN_0046C5E0 finds one by id).  The ids count
 * up from 0xF8000001 (++DAT_00549404 | 0xF8000001) — the same formula the
 * aokana configuration dialogs use, from a counter of their own. */
typedef struct Ext0WatchEntry
{
	struct Ext0WatchEntry* next;
	int kind;       /* "B0 B8"'s format type, 0 .. 5 (kept; nothing reads it) */
	int32_t value;  /* kinds 0 .. 4: the value; kind 5: unused (see valueText) */
	char* text;     /* the op's own string, kept as the vendor keeps its label */
	char* valueText; /* kind 5: the copy of the value string; else NULL */
} Ext0WatchEntry_t;

typedef struct Ext0WatchItem
{
	struct Ext0WatchItem* next;
	char* label;              /* "B0 B4"'s string (stored; nothing reads it) */
	int nEntries;             /* the entries "B0 B8" appended, in order */
	Ext0WatchEntry_t* entries;
} Ext0WatchItem_t;

typedef struct Ext0Watch
{
	struct Ext0Watch* next;
	uint32_t id;
	char* f;          /* the two strings of the template 0xA2, kept in the */
	char* e;          /* vendor's node in f-then-e order */
	int d, c, b, a;   /* the four plain ints, kept unused as the vendor does */
	int nItems;       /* the items "B0 B4" appended, in order */
	Ext0WatchItem_t* items;
} Ext0Watch_t;

static Ext0Watch_t* s_ext0Watches;
static uint32_t s_ext0WatchCounter;

static Ext0Watch_t* Ext0_FindWatch(uint32_t id)
{
	Ext0Watch_t* w;
	for(w = s_ext0Watches; w; w = w->next)
		if(w->id == id)
			return w;
	return NULL;
}

// the item `index' of the watch, in the order "B0 B4" added them; NULL when there is none
static Ext0WatchItem_t* Ext0_WatchItem(Ext0Watch_t* w, uint32_t index)
{
	Ext0WatchItem_t* it;
	if(index >= (uint32_t)w->nItems)
		return NULL;
	for(it = w->items; index--; it = it->next)
		;
	return it;
}

static void Ext0_FreeWatch(Ext0Watch_t* w) // the node with all its parts
{
	Ext0WatchItem_t* it;
	for(it = w->items; it; )
	{
		Ext0WatchItem_t* deadItem = it;
		Ext0WatchEntry_t* en;
		it = it->next;
		for(en = deadItem->entries; en; )
		{
			Ext0WatchEntry_t* deadEntry = en;
			en = en->next;
			BGI_Free(deadEntry->text);
			BGI_Free(deadEntry->valueText);
			BGI_Free(deadEntry);
		}
		BGI_Free(deadItem->label);
		BGI_Free(deadItem);
	}
	BGI_Free(w->f);
	BGI_Free(w->e);
	BGI_Free(w);
}

/* 1.668 (FUN_0048C060 -> FUN_0046C880): make a watch window from the two
 * strings `f' and `e' and the four ints `d', `c', `b', `a' — the vendor
 * creates its modeless dialog (template 0xA2, node {hwnd, f, e, d, c, b, a,
 * 1, 0}; the ints d and c travel by one address, &{d, c}, a quirk this side
 * needs no equivalent for), answers the new id through `out' —
 * ++counter | 0xF8000001 — registers the node and shows the window; the
 * stub pushes 0 when the create returned 0, else -1.  The headless host
 * always makes the node, so 0 is answered. */
static int Opcode_Ext0_WatchCreate(OpenBGI_t* o, Thread_t* t) // B0 B0 (1.668 on): &outId, f, e, d, c, b, a → ok
{
	uint32_t a = Thread_Pop(t);
	uint32_t b = Thread_Pop(t);
	uint32_t c = Thread_Pop(t);
	uint32_t d = Thread_Pop(t);
	const char* e = (const char*)PopPtr(o, t);
	const char* f = (const char*)PopPtr(o, t);
	uint32_t* outId = (uint32_t*)PopPtr(o, t);
	Ext0Watch_t* w = (Ext0Watch_t*)BGI_Calloc(sizeof(Ext0Watch_t));
	(void)o;
	w->id = ++s_ext0WatchCounter | 0xF8000001u;
	w->f = BGI_Strdup(f ? f : "");
	w->e = BGI_Strdup(e ? e : "");
	w->d = (int)d;
	w->c = (int)c;
	w->b = (int)b;
	w->a = (int)a;
	w->next = s_ext0Watches;
	s_ext0Watches = w;
	*outId = w->id;
	Thread_Push(t, 0);
	return 0;
}

/* 1.668 (FUN_0048C0F0 -> FUN_0046CC00): close the watch `id'.  The vendor
 * looks the node up (missing: its 0x80000007, which the stub answers as 1),
 * calls DestroyWindow on it and answers 0 regardless of that call's result
 * — there is no other status in the implementation; the stub's -1 arm is
 * dead.  This side drops the node; 1 when there is no such watch. */
static int Opcode_Ext0_WatchClose(OpenBGI_t* o, Thread_t* t) // B0 B1 (1.668 on): id → status
{
	uint32_t id = Thread_Pop(t);
	Ext0Watch_t** link;
	(void)o;
	for(link = &s_ext0Watches; *link; link = &(*link)->next)
	{
		if((*link)->id == id)
		{
			Ext0Watch_t* dead = *link;
			*link = dead->next;
			Ext0_FreeWatch(dead);
			Thread_Push(t, 0);
			return 0;
		}
	}
	Thread_Push(t, 1);
	return 0;
}

/* 1.668 (FUN_0048C140 -> FUN_0046CC20): add the string `str' as the next
 * item of the watch `id' (the vendor sends its listbox — control 0x445 —
 * the message 0x133E with the item, and appends to the node's item array,
 * stride 0x24).  The item's index — the count before the append — goes to
 * `out'.  Statuses: 0 ok, 1 no such watch (the vendor's 0x80000007), -1
 * the vendor's windowing failure (not reachable here). */
static int Opcode_Ext0_WatchAddItem(OpenBGI_t* o, Thread_t* t) // B0 B4 (1.668 on): &outIndex, id, str → status
{
	const char* str = (const char*)PopPtr(o, t);
	uint32_t id = Thread_Pop(t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	Ext0Watch_t* w;
	Ext0WatchItem_t* it;
	Ext0WatchItem_t** link;
	(void)o;
	w = Ext0_FindWatch(id);
	if(!w)
	{
		Thread_Push(t, 1);
		return 0;
	}
	it = (Ext0WatchItem_t*)BGI_Calloc(sizeof(Ext0WatchItem_t));
	for(link = &w->items; *link; link = &(*link)->next)
		;
	*link = it;
	it->label = BGI_Strdup(str ? str : ""); // kept as the vendor keeps it; shown by nothing
	w->nItems++;
	if(out)
		*out = (uint32_t)(w->nItems - 1);
	Thread_Push(t, 0);
	return 0;
}

/* 1.668 (FUN_0048C1B0 -> FUN_0046D0D0 -> FUN_0046CEB0): add an entry under
 * item `itemIndex' of the watch `id' — the formatted `value' (kinds: 0 a
 * decimal, 1 an unsigned, 2 a hex, 3 a fixed point scaled by the vendor's
 * DAT_00521440, 4 a char, 5 a string, for which the vendor resolves `value'
 * itself: X = (kind == 5) ? resolve(value) : &value) plus the op's own
 * `str', wide-converted into the node's entry array (stride 0x38, control
 * 0x442).  Statuses: 0 ok, 1 no such watch (0x80000007), 2 an item index
 * past the item count (0x80000004), 3 a kind other than 0 .. 5 (the
 * formatter's 0x80000009), -1 the vendor's catch-all (not reachable here).
 *
 * The stack carries a sixth word below `id' that the stub resolves and
 * discards — an anomaly of the vendor's stub this port reproduces by
 * popping it the same way, so the stack stays level. */
static int Opcode_Ext0_WatchAddEntry(OpenBGI_t* o, Thread_t* t) // B0 B8 (1.668 on): discarded, id, itemIndex, str, kind, value → status
{
	uint32_t value = Thread_Pop(t);
	uint32_t kind = Thread_Pop(t);
	const char* str = (const char*)PopPtr(o, t);
	uint32_t itemIndex = Thread_Pop(t);
	uint32_t id = Thread_Pop(t);
	(void)PopPtr(o, t); // the stub's own sixth pop: resolved, then dropped
	Ext0Watch_t* w;
	Ext0WatchItem_t* item;
	Ext0WatchEntry_t* entry;
	Ext0WatchEntry_t** link;
	const char* valueText = NULL;
	(void)o;
	w = Ext0_FindWatch(id);
	if(!w)
	{
		Thread_Push(t, 1);
		return 0;
	}
	if(itemIndex >= (uint32_t)w->nItems)
	{
		Thread_Push(t, 2);
		return 0;
	}
	if(kind > 5)
	{
		Thread_Push(t, 3);
		return 0;
	}
	if(kind == 5)
		valueText = (const char*)ResolvePtr(o, value, t); // the vendor resolves the string itself
	item = Ext0_WatchItem(w, itemIndex);
	entry = (Ext0WatchEntry_t*)BGI_Calloc(sizeof(Ext0WatchEntry_t));
	entry->kind = (int)kind;
	entry->value = (int32_t)(kind == 5 ? 0 : value);
	entry->text = BGI_Strdup(str ? str : "");
	entry->valueText = kind == 5 ? BGI_Strdup(valueText ? valueText : "") : NULL;
	for(link = &item->entries; *link; link = &(*link)->next)
		;
	*link = entry;
	item->nEntries++;
	Thread_Push(t, 0);
	return 0;
}

// register the handlers of the family (Vm_FillTable picks those of the selected engine profile)
// register the handlers of the family (Vm_FillTable picks those of the selected engine profile)
void Vm_OptableB0Init(OpenBGI_t* o)
{
	static const OpEntry_t ops[] = {
		{0x00, Opcode_Ext0_WindowBlit, GEN_FIRST, GEN_LAST},
		{0x02, Opcode_Ext0_WindowCentre, GEN_1_69_461, GEN_LAST},
		{0x03, Opcode_Ext0_WindowSetPos_451, GEN_1_69_451, GEN_1_69_461},
		{0x03, Opcode_Ext0_WindowSetPos, GEN_1_69_472, GEN_LAST},
		{0x04, Opcode_Ext0_CursorSprite, GEN_FIRST, GEN_LAST},
		{0x05, Opcode_Ext0_CursorAutoHide, GEN_FIRST, GEN_LAST},
		{0x06, Opcode_Ext0_CursorIsVisible, GEN_1_521, GEN_LAST},
		{0x08, Opcode_Ext0_Quake, GEN_FIRST, GEN_LAST},
		{0x10, Opcode_Ext0_ChildCreate, GEN_FIRST, GEN_LAST},
		{0x11, Opcode_Ext0_ChildDestroy, GEN_FIRST, GEN_LAST},
		{0x12, Opcode_Ext0_ChildCreateEx, GEN_1_678, GEN_LAST},
		{0x1B, Opcode_Ext0_ChildBlitRect, GEN_1_678, GEN_LAST},
		{0x1E, Opcode_Ext0_ChildScrollSet, GEN_1_678, GEN_LAST},
		{0x1F, Opcode_Ext0_ChildScrollGet, GEN_1_678, GEN_LAST},
		{0x14, Opcode_Ext0_ChildShow, GEN_FIRST, GEN_LAST},
		{0x15, Opcode_Ext0_ChildSetTitle, GEN_FIRST, GEN_LAST},
		{0x16, Opcode_Ext0_ChildMove, GEN_FIRST, GEN_LAST},
		{0x17, Opcode_Ext0_ChildGetPos, GEN_FIRST, GEN_LAST},
		{0x18, Opcode_Ext0_ChildFill, GEN_FIRST, GEN_LAST},
		{0x19, Opcode_Ext0_ChildDrawBitmap, GEN_FIRST, GEN_LAST},
		{0x1A, Opcode_Ext0_ChildDrawText, GEN_FIRST, GEN_LAST},
		{0x1C, Opcode_Ext0_ChildSetCopyText, GEN_1_69_461, GEN_LAST},
		{0xC0, Opcode_Ext0_FontRegister, GEN_1_69_451, GEN_LAST},
		{0xC1, Opcode_Ext0_FontRegisterEx, GEN_1_521, GEN_LAST},
		{0xC2, Opcode_Ext0_FontAddFile, GEN_1_69_461, GEN_LAST},
		{0xC3, Opcode_Ext0_FontAddFileArc, GEN_1_69_476, GEN_LAST},
		{0xC4, Opcode_Ext0_FontEnum, GEN_1_521, GEN_LAST},
		{0xC5, Opcode_Ext0_FontEnumCharset, GEN_1_651, GEN_LAST},
		{0xC6, Opcode_Ext0_FontExistsEx, GEN_1_535, GEN_LAST},
		{0xC7, Opcode_Ext0_FontSetFallback, GEN_1_535, GEN_LAST},
		{0xC8, Opcode_Ext0_FontAlias, GEN_1_656, GEN_LAST},
		{0xCF, Opcode_Ext0_FontRegisterDefaults, GEN_1_678, GEN_LAST},
		{0x60, Opcode_Ext0_CfgDlgCreate, GEN_1_678, GEN_LAST},
		{0x61, Opcode_Ext0_CfgDlgClose, GEN_1_678, GEN_LAST},
		{0x62, Opcode_Ext0_CfgDlgMove, GEN_1_678, GEN_LAST},
		{0x63, Opcode_Ext0_CfgDlgGetPos, GEN_1_678, GEN_LAST},
		{0x66, Opcode_Ext0_CfgDlgUpdate, GEN_1_678, GEN_LAST},
		{0x67, Opcode_Ext0_CfgDlgReceive, GEN_1_678, GEN_LAST},
		{0x68, Opcode_Ext0_CfgDlgAddButton, GEN_1_678, GEN_LAST},
		{0x6A, Opcode_Ext0_CfgDlgAddText, GEN_1_678, GEN_LAST},
		{0x6C, Opcode_Ext0_CfgDlgAddItem, GEN_1_678, GEN_LAST},
		{0x6D, Opcode_Ext0_CfgDlgAddLiveItem, GEN_1_678, GEN_LAST},
		{0x6F, Opcode_Ext0_CfgDlgGetItem, GEN_1_678, GEN_LAST},
		{0xA0, Opcode_Ext0_MsgWindowCreate, GEN_1_588, GEN_LAST},
		{0xA1, Opcode_Ext0_MsgWindowClose, GEN_1_588, GEN_LAST},
		{0xA2, Opcode_Ext0_MsgWindowShow, GEN_1_588, GEN_LAST},
		{0xA3, Opcode_Ext0_MsgWindowReceive, GEN_1_588, GEN_LAST},
		{0xB0, Opcode_Ext0_WatchCreate, GEN_1_669, GEN_1_669},
		{0xB1, Opcode_Ext0_WatchClose, GEN_1_669, GEN_1_669},
		{0xB4, Opcode_Ext0_WatchAddItem, GEN_1_669, GEN_1_669},
		{0xB8, Opcode_Ext0_WatchAddEntry, GEN_1_669, GEN_1_669},
		{0x20, Opcode_Ext0_EditSetup, GEN_FIRST, GEN_LAST},
		{0x21, Opcode_Ext0_EditDestroy, GEN_1_69_461, GEN_LAST},
		{0x22, Opcode_Ext0_EditFontWidth, GEN_1_521, GEN_LAST},
		{0x23, Opcode_Ext0_EditImeOpen, GEN_1_69_461, GEN_LAST},
		{0x24, Opcode_Ext0_EditShow, GEN_FIRST, GEN_LAST},
		{0x25, Opcode_Ext0_EditSetColour, GEN_FIRST, GEN_LAST},
		{0x26, Opcode_Ext0_EditSetText, GEN_FIRST, GEN_LAST},
		{0x27, Opcode_Ext0_EditGetText, GEN_FIRST, GEN_LAST},
		{0x28, Opcode_Ext0_EditImeCloseOnEnter, GEN_1_69_461, GEN_LAST},
		{0x29, Opcode_Ext0_EditRejectAscii, GEN_1_69_461, GEN_LAST},
		{0x2A, Opcode_Ext0_EditAlign, GEN_1_636, GEN_LAST},
		{0x80, Opcode_Ext0_MsgBoxNotice, GEN_FIRST, GEN_LAST},
		{0x81, Opcode_Ext0_MsgBoxYesNo, GEN_FIRST, GEN_LAST},
		{0x83, Opcode_Ext0_SetBoxCaption, GEN_1_573, GEN_LAST},
		{0x86, Opcode_Ext0_DialogNumberInput, GEN_1_573, GEN_LAST},
		{0x82, Opcode_Ext0_MsgBoxConfirm, GEN_FIRST, GEN_LAST},
		{0x84, Opcode_Ext0_DialogInput1, GEN_FIRST, GEN_LAST},
		{0x85, Opcode_Ext0_DialogInput2, GEN_FIRST, GEN_LAST},
		{0x87, Opcode_Ext0_DialogInput2Ex, GEN_1_573, GEN_LAST},
		{0x8C, Opcode_Ext0_DialogSelect, GEN_1_610, GEN_LAST},
		{0x8F, Opcode_Ext0_DialogProfile, GEN_FIRST, GEN_LAST},
		{0xF0, Opcode_Ext0_SetWallpaper, GEN_FIRST, GEN_LAST},
	};
	Vm_FillTable(o, o->vm.optableB0, OPFAM_B0, ops, BGI_COUNTOF(ops));
}
