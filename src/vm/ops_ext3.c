/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * ops_ext3.c - the "E0 xx" family (1.588 on, its own table from 1.653):
 *              the gdb slot debug group and the census dialogs of the
 *              later builds.  Interface: bgi/vm.h (o->vm.optableE0,
 *              Vm_OptableE0Init).  The contracts are pinned by the
 *              vendor decompiles cited on the handlers (subtable
 *              0x004FAF68, docs/amachoco/specs/Ext3_Ops.md).
 *
 * The family mixes two concerns: the watch group registry the gdb slot
 * ops ("E0 90" .. "E0 96", "E0 C2") read and write, and the object /
 * display list / thread census dialogs ("E0 00", "E0 40", "E0 80") plus
 * a debug flag store ("E0 C0").
 *
 * The watch registry (vendor DAT_005379D0) is a linked list of groups
 *   { +0x0 group id, +0x4 slot count, +0x8 values[], +0xC flags[],
 *     +0x10 next }
 * with a slot addressed as (group id << 8) | slot index.  Registration
 * happens outside the VM (debugger support, Ext3_RegisterWatchGroup), so
 * game scripts only ever observe an empty registry; the registry is
 * process-lived exactly like the vendor's - its nodes are owned by the
 * registrant, so there is no FreeAll (nothing to reset at shutdown).
 *
 * The census dialogs the vendor shows through FUN_00467CC0 have no host
 * counterpart here, and the object / display list state lives inside the
 * graphics modules, so "E0 00" and "E0 40" say so once on stderr; the
 * thread census of "E0 80" is enumerable from the VM's own state and is
 * logged for real.  All three pop and push nothing, as the vendor's
 * wrappers do, so the script observes nothing either way.
 * The 1.678 line moves the watch slots and adds two more: the
 * collect of "E0 90" moves to "E0 91" - its worker also measures
 * without writing when the out pointer is null - the flag store of
 * "E0 92" to "E0 93", the file dump of "E0 94" to "E0 92" with a
 * new line format ("0x%02X%02X : %d", aokana FUN_1400aaf00) and the
 * clear of "E0 96" to "E0 90"; the old "E0 94" and "E0 96" die with
 * that line (kOpSet turns them off exactly there), and "E0 20" asks
 * the object inspector dialog for a sprite or a window while "E0 3F"
 * formats the debugger's unit table.  The aokana stubs are cited on
 * the handlers.
 */
#include "bgi/vm.h"
#include "bgi/sys.h"
#include "bgi/fs.h"
#include "bgi/install.h"
#include "bgi/core.h"

// -------------------------------------------------------------------------
// the watch group registry (debugger support)
// -------------------------------------------------------------------------

typedef struct WatchGroup WatchGroup_t;
struct WatchGroup
{
	int id;
	int count;
	int* values;
	int* flags;
	WatchGroup_t* next;
};

static WatchGroup_t* s_watchGroups = NULL; // vendor DAT_005379D0
static uint32_t s_debugFlag = 0;           // vendor DAT_0053A5F0 ("E0 C0")

/* register a watch group of `count` slots (the debugger owns the two
 * arrays; registration happens outside the VM, so the registry outlives
 * every script reset).  Newer groups come first, as the vendor's list
 * head receives them. */
void Ext3_RegisterWatchGroup(int id, int count, int* values, int* flags)
{
	WatchGroup_t* node = (WatchGroup_t*)malloc(sizeof(WatchGroup_t));
	node->id = id;
	node->count = count;
	node->values = values;
	node->flags = flags;
	node->next = s_watchGroups;
	s_watchGroups = node;
}

// drop the group with that id (the debugger unregistering); a missing id does nothing
void Ext3_UnregisterWatchGroup(int id)
{
	WatchGroup_t** link = &s_watchGroups;
	while(*link)
	{
		if((*link)->id == id)
		{
			WatchGroup_t* dead = *link;
			*link = dead->next;
			free(dead);
			return;
		}
		link = &(*link)->next;
	}
}

// -------------------------------------------------------------------------
// the census dialogs
// -------------------------------------------------------------------------

/* "E0 00" (FUN_00465810): no operands, no result.  The vendor counts the
 * live objects (FUN_0044A3B0), names each by its class (FUN_00420100:
 * BG, Map, Sprite, Window, PrtclScrn, RainScrn, Effector, Filter,
 * Virtual, Group) and shows the "%s - $%08X( %d )" rows through the
 * selection-list dialog FUN_00467CC0 (title DAT_0050E740). */
static int Opcode_Ext3_DumpObjectTable(OpenBGI_t* o, Thread_t* t)
{
	(void)o;
	(void)t;
	fprintf(stderr, "[Ext3] E0 00: the object census dialog is unavailable headless (vendor FUN_00465810)\n");
	return 0;
}

/* "E0 40" (FUN_00465950): no operands, no result.  The vendor merge-walks
 * the two display lists DAT_0053ED20 / DAT_0053ED3C and shows the rows
 * "$%08X" or "$%08X - %s [ %d , %d - %d , %d ]" (handle, class name,
 * rect; classes Sprite, Window, PrtclScrn, RainScrn, Effector, Filter,
 * Virtual, Group) under the title DAT_0050E72C. */
static int Opcode_Ext3_DumpDisplayList(OpenBGI_t* o, Thread_t* t)
{
	(void)o;
	(void)t;
	fprintf(stderr, "[Ext3] E0 40: the display list dump dialog is unavailable headless (vendor FUN_00465950)\n");
	return 0;
}

/* "E0 80" (FUN_00465B50): no operands, no result.  The vendor asks the
 * engine object (vtable+0x1C) for its thread entries and shows the
 * "%s - $%06X" rows under the title "Thread [ %d ]" (the count,
 * FUN_00431EC0).  The rows here carry the thread ids: the vendor's
 * entries have names, the threads of this machine have only their ids. */
static int Opcode_Ext3_DumpThreads(OpenBGI_t* o, Thread_t* t)
{
	Thread_t* c;
	int count = 0;
	(void)t;
	for(c = Thread_Next(o->vm.rootThread); c; c = Thread_Next(c))
	{
		fprintf(stderr, "Thread - $%06X\n", (unsigned)Thread_GetId(c));
		count++;
	}
	fprintf(stderr, "Thread [ %d ]\n", count);
	return 0;
}

// -------------------------------------------------------------------------
// the object inspector dialog and the unit table ("E0 20", "E0 3F")
// -------------------------------------------------------------------------

/* "E0 20" (aokana 0x1400ab6e0 -> FUN_1400abb40, 1.678 on): out,
 * dialogId, handle, title → status.  The vendor resolves the handle
 * through the object manager (a miss is its 0x80000014, status 7),
 * takes the object's class - only a sprite (classOrder 2) or a window
 * (3) goes on, anything else is its 0x80000010, status 8 - and hands
 * the object to the dialog the GUI side registered under `dialogId`
 * (FUN_1400ae060); an unknown id answers 0x80000000, which the stub
 * maps to its default -1.  The port has the classes but no dialog
 * manager, so a handle that resolves and passes the class check
 * reaches the same -1 (with a note on stderr); *out is written on
 * success only, which never happens here.  The gfx subsystem can be
 * down entirely - then every handle misses, as an object manager
 * without objects would. */
static int Opcode_Ext3_ObjectDialog(OpenBGI_t* o, Thread_t* t) // E0 20: out, dialogId, handle, title → status
{
	const char* title = (const char*)PopPtr(o, t); // the top of the stack
	uint32_t handle = Thread_Pop(t);
	uint32_t dialogId = Thread_Pop(t);
	uint32_t* out = (uint32_t*)PopPtr(o, t);
	DispObj_t* obj = o->gfx.gfx ? Gfx_FindObject(o->gfx.gfx, handle) : NULL;
	(void)title;
	(void)out;
	if(!obj)
		Thread_Push(t, 7u); // the handle resolves nowhere
	else if(obj->classOrder != 2 && obj->classOrder != 3)
		Thread_Push(t, 8u); // neither a sprite nor a window
	else
	{
		fprintf(stderr, "[Ext3] E0 20: the object inspector dialog %u is unavailable headless (vendor FUN_1400abb40)\n",
			(unsigned)dialogId);
		Thread_Push(t, 0xFFFFFFFFu); // an unknown dialog id: the stub's default
	}
	return 0;
}

/* append `s` to the growable text buffer; the text stays NUL-terminated,
 * so the copy out is a plain strcpy */
static void Ext3_TextPut(char** buf, size_t* len, size_t* cap, const char* s)
{
	size_t n = strlen(s);
	if(*len + n + 1 > *cap)
	{
		size_t c = *cap ? *cap : 0x100;
		char* q;
		while(*len + n + 1 > c)
			c *= 2;
		q = (char*)BGI_Alloc(c);
		if(*len)
			memcpy(q, *buf, *len);
		BGI_Free(*buf);
		*buf = q;
		*cap = c;
	}
	memcpy(*buf + *len, s, n);
	*len += n;
	(*buf)[*len] = 0;
}

/* "E0 3F" (aokana 0x1400ab680 -> FUN_1400c38a0 -> FUN_1400c3100 /
 * FUN_140092f40, 1.678 on): out, desc → len.  The descriptor walks the
 * debugger's unit table: dword 0 the group count (1..0x100), dword 1 a
 * VM pointer to the groups (stride 0x40: dword 0 the unit count in its
 * low word, 1..0x400, dword 2 a VM pointer to the units, stride 0xC4,
 * thirteen dwords each: valid, visibility, position x/y, origin x/y,
 * bitmap count, change interval, four base bitmaps, the VPD bitmap).
 * The text is a group header, three lines per unit and a blank line
 * per group, in the vendor's exact formats (% 3d / % 4d are printf's
 * space flag); the push is its byte length, and the out text takes a
 * copy only when the pointer is not null.  A count out of range or a
 * null group / unit pointer answers 0xFFFFFFFF and writes nothing
 * (the layer's statuses 2 and 3 collapse into that word at the stub).
 * A null descriptor is the port's guard; the vendor crashes on it. */
static int Opcode_Ext3_DumpUnitTable(OpenBGI_t* o, Thread_t* t) // E0 3F: out, desc → len
{
	const uint32_t* desc = (const uint32_t*)PopPtr(o, t); // the top of the stack
	char* out = (char*)PopPtr(o, t);
	char* buf = NULL;
	size_t len = 0, cap = 0;
	char line[0x100];
	const uint8_t* groups;
	uint32_t g;

	if(!desc || desc[0] - 1u > 0xffu)
		goto fail;
	groups = (const uint8_t*)ResolvePtr(o, desc[1], t);
	if(!groups)
		goto fail;
	for(g = 0; g < desc[0]; g++)
	{
		const uint32_t* group = (const uint32_t*)(groups + (size_t)g * 0x40);
		uint32_t unitCount = group[0] & 0xFFFFu;
		const uint8_t* units;
		uint32_t u;
		if(unitCount - 1u > 0x3ffu)
			goto fail;
		units = (const uint8_t*)ResolvePtr(o, group[2], t);
		if(!units)
			goto fail;
		snprintf(line, sizeof line, "- Group [ %d ] -\n\n", (int)g);
		Ext3_TextPut(&buf, &len, &cap, line);
		for(u = 0; u < unitCount; u++)
		{
			const int32_t* unit = (const int32_t*)(units + (size_t)u * 0xC4);
			snprintf(line, sizeof line,
				"\tUnit [ % 3d ] / Validity : %s / Visibility : %s / ",
				(int)u, unit[0] ? "TRUE " : "FALSE", unit[1] ? "TRUE " : "FALSE");
			Ext3_TextPut(&buf, &len, &cap, line);
			snprintf(line, sizeof line, "Position( % 4d, % 4d ) / Origin( % 4d, % 4d ) / ",
				unit[2], unit[3], unit[4], unit[5]);
			Ext3_TextPut(&buf, &len, &cap, line);
			snprintf(line, sizeof line,
				"Bitmaps : %d / ChangeInterval : %d / BaseBitmaps( %d, %d, %d, %d ) / BitmapForVPD : %d\n",
				unit[6], unit[7], unit[8], unit[9], unit[10], unit[11], unit[12]);
			Ext3_TextPut(&buf, &len, &cap, line);
		}
		Ext3_TextPut(&buf, &len, &cap, "\n");
	}
	if(out)
		strcpy(out, buf);
	Thread_Push(t, (uint32_t)len);
	BGI_Free(buf);
	return 0;

fail:
	BGI_Free(buf);
	Thread_Push(t, 0xFFFFFFFFu);
	return 0;
}

// -------------------------------------------------------------------------
// the gdb slot ops
// -------------------------------------------------------------------------

/* "E0 90" (FUN_00465FB0 -> FUN_00465D50): outP → count.  The pairs of
 * every group slot whose value is non-zero and whose flag bit 0 is
 * clear, 8 bytes per row { u32 (id low byte << 8) | slot, u32 value },
 * then the count.  The 1.678 line moves the collect to "E0 91" and
 * gives this slot to the clear. */
static int Opcode_Ext3_CollectWatchValues(OpenBGI_t* o, Thread_t* t) // E0 90: out → count
{
	uint8_t* out = (uint8_t*)PopPtr(o, t);
	WatchGroup_t* g;
	int count = 0;
	int i;
	for(g = s_watchGroups; g; g = g->next)
	{
		for(i = 0; i < g->count; i++)
		{
			if(g->values[i] != 0 && !(g->flags[i] & 1))
			{
				*(uint32_t*)(out + count * 8) = ((uint32_t)(g->id & 0xFF) << 8) | (uint32_t)i;
				*(uint32_t*)(out + count * 8 + 4) = (uint32_t)g->values[i];
				count++;
			}
		}
	}
	Thread_Push(t, (uint32_t)count);
	return 0;
}

/* "E0 91" (aokana 0x1400aae60 -> FUN_1400ab0d0, 1.678 on): out →
 * count.  The collect that takes over from "E0 90" at 1.678, same
 * rows and order, and the worker guards its out pointer: null
 * measures the count without writing. */
static int Opcode_Ext3_CollectWatchValues91(OpenBGI_t* o, Thread_t* t) // E0 91: out → count
{
	uint8_t* out = (uint8_t*)PopPtr(o, t);
	WatchGroup_t* g;
	int count = 0;
	int i;
	for(g = s_watchGroups; g; g = g->next)
	{
		for(i = 0; i < g->count; i++)
		{
			if(g->values[i] != 0 && !(g->flags[i] & 1))
			{
				if(out)
				{
					*(uint32_t*)(out + count * 8) = ((uint32_t)(g->id & 0xFF) << 8) | (uint32_t)i;
					*(uint32_t*)(out + count * 8 + 4) = (uint32_t)g->values[i];
				}
				count++;
			}
		}
	}
	Thread_Push(t, (uint32_t)count);
	return 0;
}

/* "E0 92" (FUN_00465FE0 -> FUN_00465F70, through 1.669): value, code
 * → status.  code>>8 selects the group (a miss answers 3), code&0xFF
 * the slot (>= count answers 4), and 0 is pushed on a store.  The
 * store goes to the group's flags[slot]: the stub writes node+0xC,
 * the flags array (the flat port wrote values[] there; the stub is
 * ground truth - a slot is collected and dumped while its value is
 * set and its flag bit 0 is clear, so the flag is what the op arms
 * and disarms).  From 1.678 the renumbered "E0 93" (aokana
 * 0x1400aadd0 -> FUN_1400aaeb0) serves the same store. */
static int Opcode_Ext3_SetWatchValue(OpenBGI_t* o, Thread_t* t) // E0 92: code, value → status
{
	uint32_t value = Thread_Pop(t); // the top of the stack
	uint32_t code = Thread_Pop(t);
	uint32_t group = code >> 8;
	uint32_t index = code & 0xFF;
	WatchGroup_t* g;
	for(g = s_watchGroups; g; g = g->next)
	{
		if((uint32_t)g->id == group)
		{
			uint32_t status;
			if(index < (uint32_t)g->count)
			{
				g->flags[index] = (int)value;
				status = 0;
			}
			else
				status = 4;
			Thread_Push(t, status);
			return 0;
		}
	}
	Thread_Push(t, 3u);
	return 0;
}

// the file both dump ops write: kind 0 prefixes the game directory (the
// vendor's root path getter FUN_0046F470), kind 1 the shell folder
// FUN_00471C60(buf, 1) (the desktop, GetSpecialFolder's 1) - the vendor
// goes on opening even when the shell call fails, so the same happens
// here - and joins them with a "\\" where one is missing, as the vendor's
// FUN_004730C0 does.  NULL when the open failed: the caller answers the
// vendor's status 2.
static FsFile_t* Ext3_OpenDump(OpenBGI_t* o, const char* name, uint32_t kind)
{
	char root[0x104];
	char path[0x208];
	size_t n;
	if(kind == 0)
		strcpy(root, o->files.baseDir);
	else
	{
		root[0] = 0;
		GetSpecialFolder(o, root, 1);
	}
	n = strlen(root);
	sprintf(path, n && root[n - 1] != '\\' && root[n - 1] != '/' ? "%s\\%s" : "%s%s", root, name);
	return Fs_FileOpenWrite(o, path);
}

/* one line per slot the collect ops would take (a value set, flag bit 0
 * clear), newest group first; `aokana` writes the 1.678 format of
 * FUN_1400aaf00 ("0x%02X%02X : %d\n", the group id as it is), else the
 * 1.653 one of FUN_00465DC0 ("%02X%02X = %d (0x%X)\n", id & 0xFF) */
static void Ext3_WriteWatchLines(FsFile_t* f, int aokana)
{
	WatchGroup_t* g;
	for(g = s_watchGroups; g; g = g->next)
	{
		int i;
		for(i = 0; i < g->count; i++)
		{
			if(g->values[i] != 0 && !(g->flags[i] & 1))
			{
				char line[0x40];
				int n;
				if(aokana)
					n = snprintf(line, sizeof line, "0x%02X%02X : %d\n",
						(unsigned)g->id, (unsigned)i, g->values[i]);
				else
					n = snprintf(line, sizeof line, "%02X%02X = %d (0x%X)\n",
						(unsigned)(g->id & 0xFF), (unsigned)i, g->values[i],
						(unsigned)g->values[i]);
				Fs_FileWrite(f, line, (uint32_t)n);
			}
		}
	}
}

/* "E0 94" (FUN_00466020 -> FUN_00465DC0): name, kind → status.  One line
 * per group slot whose value is non-zero and whose flag bit 0 is clear;
 * a kind other than 0/1 answers 1 without touching the disc, a failed
 * open answers 2, success 0.  Dies with 1.669 - the 1.678 line moves
 * the dump to "E0 92". */
static int Opcode_Ext3_DumpWatchValuesFile(OpenBGI_t* o, Thread_t* t) // E0 94: name, kind → status
{
	uint32_t kind = Thread_Pop(t); // the top of the stack
	const char* name = (const char*)PopPtr(o, t);
	FsFile_t* f;
	if(kind > 1)
	{
		Thread_Push(t, 1u);
		return 0;
	}
	f = Ext3_OpenDump(o, name, kind);
	if(!f)
	{
		Thread_Push(t, 2u);
		return 0;
	}
	Ext3_WriteWatchLines(f, 0);
	Fs_FileClose(f);
	Thread_Push(t, 0u);
	return 0;
}

/* "E0 92" (aokana 0x1400aae10 -> FUN_1400aaf00, 1.678 on): name, kind
 * → status.  The renumber of the old "E0 94" into the freed slot: the
 * same operands, statuses and root selection, the line format of the
 * aokana branch of Ext3_WriteWatchLines. */
static int Opcode_Ext3_DumpWatchValuesFile92(OpenBGI_t* o, Thread_t* t) // E0 92: name, kind → status
{
	uint32_t kind = Thread_Pop(t); // the top of the stack
	const char* name = (const char*)PopPtr(o, t);
	FsFile_t* f;
	if(kind > 1)
	{
		Thread_Push(t, 1u);
		return 0;
	}
	f = Ext3_OpenDump(o, name, kind);
	if(!f)
	{
		Thread_Push(t, 2u);
		return 0;
	}
	Ext3_WriteWatchLines(f, 1);
	Fs_FileClose(f);
	Thread_Push(t, 0u);
	return 0;
}

/* "E0 96" (FUN_00466060 -> 0x00465D20), no operands, no result - the
 * vendor wrapper is `call; xor eax,eax; ret`; the same body serves the
 * renumbered "E0 90" from 1.678 (aokana 0x1400aae90 ->
 * FUN_1400ab160).  Every group's values[] is memset to 0; the flags
 * are left alone. */
static int Opcode_Ext3_ClearWatchValues(OpenBGI_t* o, Thread_t* t) // E0 96:
{
	WatchGroup_t* g;
	(void)o;
	(void)t;
	for(g = s_watchGroups; g; g = g->next)
		memset(g->values, 0, (size_t)g->count * sizeof(int));
	return 0;
}

/* "E0 C0" (FUN_00466360 -> FUN_004660A0): value → nothing.  The dword is
 * the debug flag DAT_0053A5F0 (next to the "B0 86" product-key param
 * DAT_0053A5F4); the vendor stores it and nothing reads it. */
static int Opcode_Ext3_SetDebugFlag(OpenBGI_t* o, Thread_t* t) // E0 C0: value →
{
	(void)o;
	s_debugFlag = Thread_Pop(t);
	return 0;
}

/* "E0 C2" (FUN_00466380 -> FUN_00466210): name, kind → status.  The same
 * root selection and statuses as "E0 94"; the vendor's file takes the
 * script log entry list DAT_005379D4 (entries {+0 id, +4 text, +8 next}).
 * The port never populates such a list, so the file comes out empty -
 * exactly the vendor's answer for an empty list. */
static int Opcode_Ext3_DumpLogToFile(OpenBGI_t* o, Thread_t* t) // E0 C2: name, kind → status
{
	uint32_t kind = Thread_Pop(t); // the top of the stack
	const char* name = (const char*)PopPtr(o, t);
	FsFile_t* f;
	if(kind > 1)
	{
		Thread_Push(t, 1u);
		return 0;
	}
	f = Ext3_OpenDump(o, name, kind);
	if(!f)
	{
		Thread_Push(t, 2u);
		return 0;
	}
	Fs_FileClose(f);
	Thread_Push(t, 0u);
	return 0;
}

// register the handlers of the family (Vm_FillTable picks those of the
// selected engine profile; the spans are the kOpSet family-E0 rows)
void Vm_OptableE0Init(OpenBGI_t* o)
{
	static const OpEntry_t ops[] = {
		{0x00, Opcode_Ext3_DumpObjectTable, GEN_1_588, GEN_LAST},
		{0x20, Opcode_Ext3_ObjectDialog, GEN_1_678, GEN_LAST},
		{0x3F, Opcode_Ext3_DumpUnitTable, GEN_1_678, GEN_LAST},
		{0x40, Opcode_Ext3_DumpDisplayList, GEN_1_588, GEN_LAST},
		{0x80, Opcode_Ext3_DumpThreads, GEN_1_588, GEN_LAST},
		{0x90, Opcode_Ext3_CollectWatchValues, GEN_1_653, GEN_1_669},
		{0x90, Opcode_Ext3_ClearWatchValues, GEN_1_678, GEN_LAST},
		{0x91, Opcode_Ext3_CollectWatchValues91, GEN_1_678, GEN_LAST},
		{0x92, Opcode_Ext3_SetWatchValue, GEN_1_653, GEN_1_669},
		{0x92, Opcode_Ext3_DumpWatchValuesFile92, GEN_1_678, GEN_LAST},
		{0x93, Opcode_Ext3_SetWatchValue, GEN_1_678, GEN_LAST},
		{0x94, Opcode_Ext3_DumpWatchValuesFile, GEN_1_653, GEN_1_669},
		{0x96, Opcode_Ext3_ClearWatchValues, GEN_1_653, GEN_1_669},
		{0xC0, Opcode_Ext3_SetDebugFlag, GEN_1_636, GEN_LAST},
		{0xC2, Opcode_Ext3_DumpLogToFile, GEN_1_636, GEN_LAST},
	};
	Vm_FillTable(o, o->vm.optableE0, OPFAM_E0, ops, BGI_COUNTOF(ops));
}
