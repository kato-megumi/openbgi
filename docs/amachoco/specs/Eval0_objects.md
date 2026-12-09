# Eval0 object subsystem — amachoco.exe (BGI/Ethornell, Win32)

Eval0 (master opcode 0xD0) exposes two script-visible object registries plus a
third (render-worker) registry used by the async delegates.

## Registries

| Registry | Head | Id counter | Node | Payload |
|---|---|---|---|---|
| A ("Fld" objects) | `DAT_00588ccc` | `DAT_00588cc4` | `{int id; DCTELgclGrdFldMngr* obj; node* next}` (12 B) | `DCTELgclGrdFldMngr`, 0x498 B |
| B ("Spc" objects) | `0x00588cc0` | `0x00588c9c` | 0x28 B, refcount@+8, CRITICAL_SECTION@+0xC, next@+0x24 | `DCTELgclSpcMngr`, 0x154 B |
| C (render workers) | `DAT_00588c78` | `DAT_00588c7c` | 0x78 B, next@+0x74 | event + CS + job slot |

Class names below are Ghidra RTTI/vtable labels found in the binary:
`DCTELgclFldMngr::vftable` (base), `DCTELgclGrdFldMngr::vftable`,
`DCTELgclSpcMngr::vftable`.

Error model: methods return HRESULT-style codes; the Eval0 delegate tail
`0x004a1fa0` maps them to small script error indices.

---

## 1. Structs

### 1.1 DCTELgclGrdFldMngr (0x498 bytes)

```c
/* Base DCTELgclFldMngr init: FUN_0045afa0; derived init: FUN_0045c7f0 */
struct DCTELgclGrdFldMngr {          /* size 0x498 */
    void*      vftable;              /* +0x000 DCTELgclGrdFldMngr::vftable (base ctor writes DCTELgclFldMngr::vftable first) */
    void*      field_0x04_owner;     /* +0x004 ctor arg (parent/owner ptr) */
    int        bitmap_w;             /* +0x008 SetBitmap width */
    int        bitmap_h;             /* +0x00C SetBitmap height */
    void*      bitmap16;             /* +0x010 w*h*16 B buffer, memcpy'd from script (16 B/px) */
    int        buf_id_counter;       /* +0x014 starts 0x10000000 (buffer-list id base) */
    void*      field_0x18;           /* +0x018 zero-init (buf-list tail?) */
    BufNode*   buf_list;             /* +0x01C head of 0xC-byte {id,buf,next} list */
    int        obj_id_counter;       /* +0x020 starts 0x20000000 (object-list id base) */
    int        field_0x24;           /* +0x024 zero-init */
    int        field_0x28[10];       /* +0x028..+0x4C zero-init, never touched by Group-2 fns */
    ObjNode*   obj_list;             /* +0x050 head of 0x34-byte object list */
    /* --- DCTELgclGrdFldMngr part (FUN_0045c7f0), fixed-point 16.16 --- */
    fixed16    mat[16];              /* +0x054..+0x090, see table below */
    uint16     dist_grid[16][16];    /* +0x094..+0x493: (int)sqrt(dx*dx+dy*dy)<<5, dx,dy from 8..0..7 */
    int        field_0x494;          /* +0x494 = 0 */
};
/* mat[16] init (16.16 fixed): row layout as written sequentially:
   0x0000,0x0000,0x2000,0x2000, 0xE000,0x0000,0x10000,0x2000,
   0x0000,0xE000,0x2000,0x10000, 0xE000,0xE000,0x10000,0x10000
   (0x2000 = 0.125, 0xE000 = -0.125, 0x10000 = 1.0) */
```

### 1.2 GrdFldMngr internal nodes

```c
typedef struct BufNode {             /* 0x0C, list at mgr+0x1C, ids from 0x10000000 */
    int       id;                    /* +0x00 */
    void*     data;                  /* +0x04 copy of bitmap_w*bitmap_h*4 bytes */
    BufNode*  next;                  /* +0x08 */
} BufNode;

typedef struct ObjNode {             /* 0x34, list at mgr+0x50, ids from 0x20000000 */
    int       id;                    /* +0x00 */
    int       pos_x;                 /* +0x04 (SetObjPos a; 0 <= a < bitmap_w) */
    int       pos_y;                 /* +0x08 (SetObjPos b; 0 <= b < bitmap_h) */
    int       param_c;               /* +0x0C (validated via vtable+0x18 call) */
    int       off_a;                 /* +0x10 (>=0) */
    int       off_b;                 /* +0x14 (>=0) */
    int       dbl_a;                 /* +0x18 (copied dword) */
    int       dbl_b;                 /* +0x1C (copied dword) */
    int       buf_id;                /* +0x20 BufNode id (validated) */
    int       flag_1;                /* +0x24 init 1 */
    IUnknown* obj;                   /* +0x28 refcounted sub-object (Release(1)) */
    SubItem*  sub_list;              /* +0x2C list of 0x20 B items {.., buf@0x14, buf@0x18, next@0x1C} */
    ObjNode*  next;                  /* +0x30 */
} ObjNode;
```

### 1.3 List-B node (0x28 bytes)

```c
typedef struct SpcNode {             /* 0x28; lookup FUN_004a28a0 / release FUN_004a28e0 */
    int               id;            /* +0x00 */
    DCTELgclSpcMngr*  spc;           /* +0x04 payload */
    LONG              refcount;      /* +0x08 interlocked ++ on lookup, -- on release */
    CRITICAL_SECTION  cs;            /* +0x0C (0x18 bytes, entered on lookup) */
    SpcNode*          next;          /* +0x24 (head 0x00588cc0) */
} SpcNode;
```

### 1.4 DCTELgclSpcMngr payload (0x154 bytes)

```c
/* ctor FUN_0045d7e0 */
struct DCTELgclSpcMngr {             /* size 0x154 */
    void*     vftable;               /* +0x000 DCTELgclSpcMngr::vftable */
    uint      capacity;              /* +0x004 elem count, init 0x40, grows x2 */
    SpcElem*  elems;                 /* +0x008 aligned_malloc(cap*0x70,16), zeroed */
    /* ---- A*/route scratch, used by FUN_0045ed40 ---- */
    int       grid_w;                /* +0x00C */
    int       grid_h;                /* +0x010 */
    void*     grid;                  /* +0x014 grid_w*grid_h*0x20 cell array */
    int       nbr_off[64];           /* +0x018..+0x117 8-direction (octile) offsets */
    int       r_start_scale;         /* +0x118 */
    int       r_start_param;         /* +0x11C */
    uint      r_start_elem;          /* +0x120 */
    float     r_f1;                  /* +0x124 (param_5) */
    float     r_f2;                  /* +0x128 (param_6) */
    int*      r_start_pos;           /* +0x12C -> elems[start].pos */
    int       r_p7;                  /* +0x130 */
    int       r_p8;                  /* +0x134 */
    int       r_p9;                  /* +0x138 (clamped) */
    void*     r_dirs;                /* +0x13C aligned_malloc(0x100,16): int4[16] step table */
    void*     r_costs;               /* +0x140 aligned_malloc(0x100,16): float4[16] */
    int       r_flag;                /* +0x144 ctor: 0; set to 1 during route */
    void*     r_engine;              /* +0x148 DAT_0053e970 if route arg12 else NULL */
    int       r_current;             /* +0x150 init -1 */
};
```

### 1.5 SpcElem — element of the elems array (0x70 bytes)

```c
typedef struct SpcElem {
    int    active;                     /* +0x00 */
    float  radius;                     /* +0x04 creation demands >= 1.0 */
    int    prm_c;                      /* +0x08 also used as float normal-scale */
    int    prm_d;                      /* +0x0C also used as float query radius */
    uint   attr;                       /* +0x10 visibility/attr mask (bits 0xFF stage,
                                          0x100, 0x200 classes; must be nonzero) */
    int    priority;                   /* +0x14 LOS compare: arg <= priority passes */
    int    infl_radius;                /* +0x18 stored as float bits; set via
                                          fixed 16.16 (FUN_0045db40), read
                                          back to fixed 16.16 (FUN_0045d770) */
    int    infl_power;                 /* +0x1C same dual interpretation */
    int    parent[2];                  /* +0x20,+0x24 parent elem ids or -1 */
    struct { int count; int* ids; } child[2]; /* +0x28/+0x2C and +0x30/+0x34 */
    int    unk_38;                     /* +0x38 zeroed */
    int    unk_3C;                     /* +0x3C zeroed */
    float  pos[4];                     /* +0x40 x,y,z,w (raw MOVSS stores) */
    float  normal[4];                  /* +0x50 normalized dir (rsqrtss + Newton) */
    float  normal_scaled[4];           /* +0x60 normal * prm_c */
} SpcElem;
```

### 1.6 Render-worker item (0x78 bytes, registry C)

```c
typedef struct RenderJob {           /* created by 0x004a3100 */
    int               id;            /* +0x000 from ++DAT_00588c7c (base 0) */
    HANDLE            hEvent;        /* +0x004 CreateEventA(manual,initial=signaled) */
    CRITICAL_SECTION  cs;            /* +0x008 spin count 4000 */
    volatile int      quit;          /* +0x020 */
    volatile int      state;         /* +0x024 0=idle 1=queued 2=running */
    int               cmd;           /* +0x028 0/1/2 */
    void*             arg0;          /* +0x02C */
    uint              arg1;          /* +0x030 */
    void*             arg2;          /* +0x034 */
    void*             arg3;          /* +0x038 */
    void*             field_3c[11];  /* +0x03C..+0x064 */
    int               result;        /* +0x068 (script error index; idle sentinel 0xFFFF0000) */
    HANDLE            hThread;       /* +0x06C _beginthreadex(FUN_004a2ff0) */
    void*             renderer;      /* +0x070 FUN_00461080(DAT_0053e970,...) */
    RenderJob*        next;          /* +0x074 (head DAT_00588c78) */
} RenderJob;
```

---

## 2. Group 1 — helpers

### 0x004a1fa0 `eval_translate_hresult(EAX in ECX) -> script error index`
Pure switch, no memory access. `MOV ECX,EAX; JMP 0x004a1fa0` in every delegate.

| in | out | | in | out |
|---|---|---|---|---|
| 0 | 0 | | 0x80000009 | 10 |
| 1 | 0x1D | | 0x8000000A | 11 |
| 0x80000000 | 1 | | 0x8000000B | 12 |
| 0x80000001 | 2 | | 0x90000002 | 0x10 |
| 0x80000002 | 3 | | 0x90000003 | 0x11 |
| 0x80000003 | 4 | | 0xA0000000 | 1 |
| 0x80000004 | 5 | | 0xA0000001 | 0x12 |
| 0x80000005 | 6 | | 0xA0000002 | 0x13 |
| 0x80000006 | 7 | | 0xA0000003 | 0x14 |
| 0x80000007 | 8 | | 0xA0000004 | 8 |
| 0x80000008 | 9 | | 0xA0000005 | 0x15 |
| | | | 0xA0000006 | 0x16 |
| | | | 0xA0000007 | 0x18 |
| | | | 0xA0000008 | 0x19 |
| | | | 0xA0000009 | 0x1A |
| | | | 0xA000000A | 0x1B |
| | | | 0xA000000B | 0x1C |
| 0xFFFFFFFE | -2 | | 0xFFFFFFFF/default | -1 |

### 0x004a21e0 `registryA_find_obj(id) -> DCTELgclGrdFldMngr*`
Walks List A only (head `DAT_00588ccc`, next at +8): `for(n=head;n;n=n->next) if(n->id==id) return n->obj; return NULL;`

### 0x0045afa0 `DCTELgclFldMngr::ctor(this, owner)`
Sets `vftable = DCTELgclFldMngr::vftable`, `+0x04 = owner`, zeroes
`+0x10, +0x18, +0x1C, +0x24..+0x50`, `+0x14 = 0x10000000`, `+0x20 = 0x20000000`.

### 0x0045d7e0 `DCTELgclSpcMngr::ctor(this)`
`vftable = DCTELgclSpcMngr::vftable; capacity=0x40; elems=aligned_malloc(0x1C00,16);
memset(elems,0,0x40*0x70); r_flag(+0x144)=0;`

### small helpers used below
- `0x0045c0f0 fld_find_node(mgr,id)` — walk mgr+0x50 list, next@+0x30; returns ObjNode* or NULL.
- `0x0045c110 fld_clear(mgr)` — removes every ObjNode (via 0x0045b460), frees BufNode list, frees bitmap16.
- `0x0045c180 fld_free_subitems(mgr,id)` — frees ObjNode+0x2C chain (items: buf@+0x14, buf@+0x18, next@+0x1C).
- `0x0045c1e0 fld_find_buffer(mgr,id)` — walk mgr+0x1C list; returns node+4 (data ptr).
- `0x0045d680 vec_rsqrt(float4*)` — rsqrtss of x²+y²+z²(+w²), leaves result in XMM0.
- `0x0045d710 nop()` — `RET`; used as dummy callback.
- `0x0045d770 float_to_fixed16(f)` — `(int)(f*65536.0)` with snapping of the low
  6 bits to the 64-step boundary (values within 0x40 of a step round down, within
  0xFFC0 round up).
- `0x00401200 clamp_round_double(x)` — x87 call to 0x004e9950 then clamp against
  const at 0x00514cb8 and optional round via 0x004e61f0; used to sanitize each
  component before float stores.
- `0x004a28a0 spc_acquire(id)` — registry-B lookup: walks head `0x00588cc0`
  (next@+0x24), interlocked `++refcount`, `EnterCriticalSection(node+0xC)`; NULL if absent.
- `0x004a28e0 spc_release(node)` — `LeaveCriticalSection(node+0xC)`, interlocked `--refcount`.
- `0x004a3370 job_find(id)` — walks `DAT_00588c78` (next@+0x74); also returns the
  GrdFld id in EDX (secondary out) for 0x004a3450/0x004a3560.

---

## 3. Group 2 — DCTELgclFldMngr methods (ECX=this, registry-A object)

Delegate pattern: wrappers pop N args, resolve `this` by id via 0x00498dc0 +
0x004a21e0, then `MOV ECX,EAX; JMP 0x004a1fa0`. Bad id → method returns 0x80000000.

### 0x0045b2c0 `SetBitmap(w, h, pixels16)` — (this, EDX=w, [a]=h, [b]=pixels)
```c
if (!w || !h) return 0x80000001;
fld_clear(this);                       /* 0045c110 */
vtable[+0x30]();                       /* slot 12: pre-hook */
this->bitmap_w = w; this->bitmap_h = h;
this->bitmap16 = alloc(w*h*16);
memcpy(this->bitmap16, pixels16, w*h*16);
vtable[+0x2C]();                       /* slot 11: post-hook */
return 0;
```

### 0x0045b370 `RegisterBuffer(out_id*, pixels32)` — fastcall (this saved, EDX, [a]=out, [b]=pixels)
```c
if (!this->bitmap16) return 0x80000002;
n = alloc(0xC); n->id = this->buf_id_counter;
n->data = alloc(bitmap_w*bitmap_h*4);
memcpy(n->data, pixels32, bitmap_w*bitmap_h*4);
n->next = this->buf_list; this->buf_list = n;
this->buf_id_counter++;
*out_id = n->id; return 0;
```

### 0x0045b3f0 `CreateObject(out_id*)` — (this, EDX=out)
```c
if (!this->bitmap16) return 0x80000002;
n = alloc(0x34); memset(n,0,0x34);
n->id = this->obj_id_counter; n->pos_x = n->pos_y = -1;
n->off_a = 3; n->off_b = 0x80; n->flag_1 = 1;
n->next = this->obj_list; this->obj_list = n;
this->obj_id_counter++;
*out = n->id; return 0;
```

### 0x0045b460 `RemoveObject(id)` — (this, EDX)
Walk obj_list; on match: `fld_free_subitems`, release `node->obj` (`(*obj->vtbl[0])(1)`),
unlink (`prev->next = node->next`), free(node); return 0. Not found → 0x80000003.

### 0x0045b4d0 `ClearObjectObj(id)` — (this, EDX)
`n = fld_find_node(this,id); if(!n) return 0x80000003;`
release `n->obj` (`(*obj->vtbl[0])(1)`), `n->obj = NULL`; return 0.

### 0x0045b510 `SetObjPos(id, a, b)` — (this, EDX=id, [a], [b])
```c
if (!n) return 0x80000003;
if (a < 0 || a >= this->bitmap_w || b < 0 || b >= this->bitmap_h) return 0x80000004;
n->pos_x = a; n->pos_y = b; return 0;
```

### 0x0045b590 `SetObjParamC(id, c)` — (this, EDX=id, [a]=c)
```c
if (!n) return 0x80000003;
if (vtable[+0x18](c) == 0) return 0x8000000B;   /* slot 6 validator */
n->param_c = c; return 0;
```

### 0x0045b610 `SetObjOffsets(id, a, b)` — (this, EDX=id, [a], [b])
```c
if (!n) return 0x80000003;
if (a < 0) return 0x80000009;
if (b < 0) return 0x8000000A;
n->off_a = a; n->off_b = b; return 0;
```

### 0x0045b660 `SetObjPair(id, int pair[2])` — (this, EDX=id, [a]=ptr)
`n->dbl_a = ptr[0]; n->dbl_b = ptr[1];` (no validation). !n → 0x80000003.

### 0x0045b690 `SetObjBuffer(id, buf_id)` — (this, EDX=id, [a]=buf_id)
```c
if (!n) return 0x80000003;
if (!fld_find_buffer(this, buf_id)) return 0x80000005;
n->buf_id = buf_id; return 0;
```

### 0x0045b6e0 `ObjAttachAndDraw(id, a, b, c, d, e)` — (this, EDX=id, [a..d], [e])
```c
if (!n) return 0x80000003;
if (n->obj) (*n->obj->vtbl[0])(1);              /* release */
n->obj = vtable[+0x24]();                       /* slot 9: create sub-object */
fld_helper_0045c210(this, n->obj, n->buf_id, e);
r = FUN_004607b0(n->obj, n->pos_x, n->pos_y, &n->dbl_a, a, b, c, d);
return r ? -1 : 0;
```

### 0x0045b7c0 `ObjCmd(a, b, id, c, d)` — (this, EDX=a, [a]=b, [b]=id, [c]=c, [d]=d)
```c
n = fld_find_node(this, id); if (!n) return 0x80000003;
if (!n->obj) return 0x80000006;
r = FUN_00460870(n->obj, a, b, c, d);
/* remap: 0 -> 0; 0x80000003 -> 0x80000006; 0x80000004..5 -> 0x80000007;
   0xFFFFFFFE -> -2; other -> -1 */
```

### 0x0045b9a0 `ObjQuery(out*, id)` — (this, EDX=out, [a]=id)
```c
n = fld_find_node(this, id); if (!n) return 0x80000003;
if (!n->obj) return 0x80000006;
r = FUN_00460ac0(n->obj, out);        /* 64-bit result */
return (r == 0) ? 0 : (r == 0x80000003) ? 0x80000006 : -1;
```

### 0x0045b9f0 `ObjRead(out*, buf*, id, flag)` — (this, EDX=out, [a]=buf, [b]=id, [c]=flag)
```c
n = fld_find_node(this, id); if (!n) return 0x80000003;
if (!n->obj) return 0x80000006;
r = FUN_00460b00(n->obj, out, buf, flag);
return (r == 0) ? 0 : (r == 0x80000003) ? 0x80000006 : -1;
```

### 0x0045ba40 `SubmitBlit(a, b, c, id)` — (this, EDX=a, [a]=b, [b]=c, [c]=id)
```c
n = fld_find_node(this, id); if (!n) return 0x80000003;
return vtable[+0x38](a, b, c, n->pos_x, n->pos_y, n->param_c);   /* slot 14 */
```

---

## 4. Group 3 — Eval0 delegates (opcodes 0x60-0x8E)

All registry-B delegates share this shape (id arg resolved via FUN_004a28a0,
bad id → 0xA0000000 → script error 1):

```c
void delegate(args..., int id, ...) {
    err = 0xA0000000;
    n = spc_acquire(id);
    if (n) { err = inner(n->spc, args...); spc_release(n); }
    FUN_004a1fa0(err);
}
```
None of them issue vtable calls (`CALL [ESI+slot]`); the inner methods are
direct calls. Inner-method error codes: 0xA0000001 bad idx/inactive,
0xA0000002 bad value, 0xA0000003 zero surface, 0xA0000004 blocked,
0xA0000005 slot >= 2, 0xA0000006 no route, 0xA0000007 sync-flag mismatch.

| Delegate | Inner (thiscall on SpcMngr) | Meaning |
|---|---|---|
| 0x004a2900 | 0x0045d8a0 | CreateElement(idx<=0xFFF, posZ, dead, posX, posY, normalZ/radius, normalY, normalX, prmC, prmD, attr, priority) |
| 0x004a29b0 | 0x0045daa0 | DeleteElement(idx) |
| 0x004a29f0 | 0x0045db40 | SetElemParam(idx, which 0..6, val) |
| 0x004a2a30 | 0x0045dc50 | GetElemParam(out*, idx, which) |
| 0x004a2a70 | 0x0045dd40 | SetElemPos(idx, float3) |
| 0x004a2ad0 | 0x0045ddf0 | GetElemPos(out int4*, idx) |
| 0x004a2b10 | 0x0045de20 | SetElemNormal(idx, float3) |
| 0x004a2b70 | 0x0045df60 | GetElemNormal(out int4*, idx) |
| 0x004a2bb0 | 0x0045df90 | LinkParent(idx, slot 0/1, parent/-1) |
| 0x004a2bf0 | 0x0045e160 | GetParent(out*, idx, slot) |
| 0x004a2c30 | 0x0045e1b0 | GetChildren(out arr?, out*, idx, slot) |
| 0x004a2c80 | 0x0045ec70 | CheckPathClear(radius=elem+4) -> 0xA0000004 if blocked |
| 0x004a2ce0 | 0x0045ecd0 | LOS check variant (returns bool) |
| 0x004a2d50 | 0x0045ed40 | ComputeRoute(out, out_n, idxA, idxB, f1, f2, a, b, c, d, flag) |
| 0x004a2dc0 | 0x0045f430 | QueryNear(out, out_n, idx, mask) radius=elem+0xC |
| 0x004a2e10 | 0x0045f480 | QueryNearAt(out, out_n, ?, float radius, idx, mask) |
| 0x004a2e90 | 0x0045f4d0 | SortByDistance(out, out_n, idx, mask) |
| 0x004a2ee0 | 0x0045f660 | GetDelta(out, idxA, idxB) = pos(B)-pos(A) |
| 0x004a2f20 | 0x0045f700 | DirFromPoint(out, idx, float3) = point-pos |
| 0x004a2f80 | 0x0045e230 | GetFocusPos(out16, a..f, idx, mask, alpha) |
| 0x0045d710 | (none) | no-op delegate |

### Inner bodies (key formulas)

**0x0045d8a0 CreateElement** (VM handler 0x00482BF0, verified 2026-09-25):
13 pops + spc id, pop order (first pop first):
priority (raw int32), attr (raw, low byte must be != 0), prmD (fixed),
prmC (fixed), radius (fixed, >= 1.0; doubles as the normal z input),
normalY (fixed), normalX (fixed), dead slot (passed as inner arg, never
read), posZ (fixed), posY (fixed), posX (fixed), idx (raw, <= 0xFFF).
Fixed slots convert with `*(1/65536.0)` (CVTDQ2PS * [0x00514BC8] =
0x37800000). Rejects idx>0xFFF (0xA0000001); grows `elems` with
`do { cap *= 2 } while (cap <= idx)` (alloc old*0xE0 bytes, copy old*0x70,
zero the rest); requires `radius >= 1.0` (0xA0000002, checked after the
grow) and `(uint8_t)attr != 0` (0xA0000003); then:
```c
e->active=1; e->radius=radius; e->prm_c=c; e->prm_d=d; e->attr=attr;
e->priority=priority; e->parent[0]=e->parent[1]=-1;
e->child[0].count=e->child[1].count=0; (ptrs zeroed)
e->infl_radius=e->infl_power=-1;
e->pos = snap(posX), snap(posY), snap(posZ), 0;   /* FUN_00401200 snap */
e->normal=e->normal_scaled=0;
FUN_0045de20(this, idx, x=normalX, y=normalY, z=radius); /* code discarded */
return 0;
```
A zero-length normal leaves normal/normal_scaled zeroed (the 0xA0000002
from SetElemNormal is dropped; the handler still pushes 0).

**0x0045daa0 DeleteElement**: detaches both parent slots (`FUN_0045df90(...,slot,-1)`
for the elem and for each id in its child lists), frees the two child arrays,
`memset(elem,0,0x70)`.

**0x0045db40 SetElemParam** (disassembly 2026-09-25): slots 0/1/2/5/6 take
the operand as fixed 16.16 and store float bits —
`MOVD XMM0, val; CVTDQ2PS; MULSS [0x00514BC8] (1/65536); MOVSS` :
```c
which 0 -> e->radius   (+0x04) fixed->float   which 3 -> e->attr      (+0x10) raw int
which 1 -> e->prm_c    (+0x08) fixed->float   which 4 -> e->priority  (+0x14) raw int
which 2 -> e->prm_d    (+0x0C) fixed->float   which 5 -> e->infl_radius (+0x18) fixed->float
which 6 -> e->infl_power (+0x1C) fixed->float else 0xA0000002
```

**0x0045dc50 GetElemParam**: same 7 slots; fixed slots (0/1/2/5/6) convert
the stored float back to fixed 16.16 through 0x0045d770 — `f*65536`
rounded to nearest-even, then quantized to whole 65536 steps with a
64-wide dead zone at each boundary (low16 < 64 -> floor to 64k; low16 >
65472 -> ceil to 64k; constants 0x00515060/0x00515150/0x005151a0) — and
the fixed dword is pushed to *out. Raw slots copied verbatim.

**0x0045dd40 SetElemPos** (VM handler 0x00482DF0): pops z, y, x (fixed
16.16 each), idx, spcId. `e->pos = (snap(x), snap(y), snap(z), 0)` — every
component passes the near-integer snap helper 0x00401200 (double floor/
ceil, eps 1/1024) before the float store. Bad idx/inactive elem ->
0xA0000001.

**0x0045de20 SetElemNormal** (VM handler 0x00482F20; real math):
pops z, y, x (fixed 16.16 each), idx, spcId. Components are snapped
(FUN_00401200) before the math:
```c
n  = (snap(x), snap(y), snap(z)); len2 = x*x+y*y+z*z;
if (len2 <= 0) return 0xA0000002;
r  = rsqrtss(len2);
r  = r*1.5 - 0.5*r*r*r*len2;                 /* constants 0x00514C58 / 0x00514E54 */
e->normal[0..2]   = r*x, r*y, r*z;  e->normal[3]   = 0;
e->normal_scaled  = normal * (float)e->prm_c;
```
The return code is pushed through the translation table (0 / 0x12 /
0x13); CreateElement is the only caller that discards it.

**0x0045df90 LinkParent(idx, slot<2, p)**: slot >= 2 → 0xA0000005.
- p == -1 (detach): remove idx from old parent's child list, `e->parent[slot] = -1`.
- p valid: detach first, then grow p's child array ( doubling/0x40 start),
  append idx, `e->parent[slot] = p`.

**0x0045e160 GetParent**: `*out = e->parent[slot]` (slot >= 2 → 0xA0000005).

**0x0045e1b0 GetChildren**: copies compacted child id array (skipping -1 slots)
to caller buffer, `*out_count = n`.

**0x0045e230 GetFocusPos → 0x0045e2a0** (heaviest float op): requires the
sync/flag arg == 0 else 0xA0000007; validates args (0xA0000008/9/A when 0).
Builds a `w*h*8`-byte double accumulation grid, projects every active element
(`attr & alpha`, skipping idx) into cells by `pos + cell*0.5`, runs a
3x3-smoothed centroid search (double accumulation with FUN_0045ec30 neighbor
sums), then at `res*res` refinement adds radial falloff per element:
```c
contrib = (radius - dist) * strength * (1/3) * rcpss(radius) + strength * (2/3)
```
where `radius = *(float*)&e->infl_radius`, `strength = *(float*)&e->infl_power`.
Result (x,y) written to the 16-byte out buffer as fixed 16.16 via the 64-step
quantizer (four dwords) or raw floats.

**0x0045ec70 / 0x0045ecd0 → 0x0045f7f0 LOS test**: capsule test between two
float3 points (from XMM0/XMM1) with radius `e->radius`; builds a 2-sample
segment description (32 x 16-byte records on stack: point pairs, delta vectors,
rcpss-normalized squared lengths); for every other active elem matching
`(attr & mask)` (class bits 0x100/0x200 must agree), rejects when start point
is closer than to end and `radius_arg <= e->priority`, then does
point-segment squared-distance compare (`d2 - t*invLen2*t*d2 >= r*r` blocks).
Returns true when nothing blocks; 0x0045f7a0 maps `false → 0xA0000004`.

**0x0045ed40 ComputeRoute** (A* on an octile grid): checks both elems active;
`scale = 1/f2 (rcpps+Newton)`, `w = |(int)floor((dx)*2*scale)|`, `h = |dy term|`;
requires `w<step*4+1 && h<...` else 0xA0000006; allocates `grid = w*h*0x20`
(16.16-byte cells: `{int next; ...}` chains), zeroes the 64-int neighbor table
at +0x18, fills the 8-direction offset/cost tables at +0x13C (int4: dx,dy,id,flag)
and +0x140 (float4: cost, half-cost, 0,0 built from `f2`), stores start elem,
positions, params at +0x118..+0x138, sets `+0x144=1`, optionally hooks the
engine global `DAT_0053e970` (via FUN_0044d8d0 register callback FUN_00460680),
loops `FUN_004601b0` until 0, then walks the cell chain collecting
`{x,y,z,w}` path points into the caller array (`*out2 = count`), frees the
three scratch buffers.

**0x0045fea0 QueryNear** (via 0x0045f430 / 0x0045f480): for all active elems
except idx matching `(attr_low8 & mask_low8)` plus class rules
(`attr&0x100` vs `mask&0x100`, `attr&0x200` vs `mask&0x200`):
```c
r = query_radius + e->radius;    /* 0x0045f430 uses e->prm_d (+0x0C) as float */
if (dist2(point, e->pos) < r*r) out[count++] = idx;
*out2 = count; return 0;
```

**0x0045f4d0 SortByDistance**: allocates `cap*32` scratch; for each matching
elem computes `delta = e->pos - center` (float4), `FUN_0045d680` (rsqrt norm),
stores `{idx, dist4}` and inserts into a singly linked list sorted ascending by
distance; then copies `{idx, dx,dy,dz,dw}` quintuples to the out array,
`*out2 = count`.

**0x0045f660 GetDelta**: `*out = idxB; out[1..4] = pos(B)-pos(A)` (float4 via
FUN_0045d680). **0x0045f700 DirFromPoint**: `out[0] = -1; out[1..4] = point-pos`.

---

## 5. Async render-thread delegates (registry C; opcodes beyond 0x8E group)

These do NOT use FUN_004a28a0. Errors: job not found → 1; busy (state != 0) → 0xE.

- **0x004a3100 CreateRenderJob(out*)**: `alloc(0x78)`, `++DAT_00588c7c`,
  `CreateEventA(NULL,TRUE,TRUE,NULL)`, `InitializeCriticalSectionAndSpinCount(cs,4000)`,
  `_beginthreadex(FUN_004a2ff0)`; `renderer = FUN_00461080(DAT_0053e970, ...)`;
  push on `DAT_00588c78`; `*out = id`. Thread create fail → 0xD (after cleanup).
- **0x004a3230 DestroyRenderJob(id)**: `quit=1`, wait engine-frame gate
  (FUN_0045a810/FUN_0045a920 loop), `SetEvent(hEvent)`, spin on thread handle
  (`WaitForSingleObject(...,1)` while WAIT_TIMEOUT), release renderer
  (`(*renderer->vtbl[0])(1)`), close/delete/free, unlink.
- **0x004a33f0 JobExec(id, param)** (sync path): if idle →
  `FUN_00461220(renderer, param)` inside CS, translate via 0x004a1fa0; busy → 0xE.
- **0x004a3390 JobGetResult(out*, id)**: `*out = job->result (+0x68)`;
  `job->result = 0xFFFF0000` (consume). Idle sentinel; busy → 0xE.
- **0x004a3450 JobSubmitField(jobid, buf, count, async)**: resolves the
  GrdFld object of the job via FUN_004a21e0 (registry A) from the job's EDX id;
  if async: `alloc(count*0x834)`, memcpy, `state=1, cmd=0, arg0=obj, arg1=count,
  arg2=buf`, `SetEvent`; else sync `FUN_00461240(renderer, obj, count, buf)`.
  0x834 = 2100 bytes per block (GrdFld state stream).
- **0x004a3560 JobRefresh(jobid)**: registry-A lookup; idle → `FUN_004613b0(renderer, obj)`.
- **0x004a35d0 JobSubmitBuf(id, param, buf, flag, async)**: async copies the fixed
  0x20D-dword (0x834-byte) block (`state=1, cmd=1, arg0=param, arg1=buf,
  arg2=flag`, SetEvent); sync `FUN_004613f0(renderer, param, buf, flag)`.
- **0x004a36b0 JobQuery(out*, id, param)**: idle → `FUN_00461710(renderer, out, param)`.
- **0x004a3720 JobCmd2(p0, p1, id, p3, p4)**: `state=1, cmd=2, arg0=p0, arg1=p1,
  arg2=p3, arg3=p4`, SetEvent; busy → 0xE.

**Worker FUN_004a2ff0**: loop { EnterCS; if state==1 → state=2, leave CS, run
cmd 0 = FUN_00461240(renderer,arg0,arg1,arg2) [+free arg2],
cmd 1 = FUN_004613f0(renderer,arg0,arg1,arg2) [free arg1],
cmd 2 = FUN_00461750(renderer,arg0,arg1,arg2,arg3), else result=0xF;
`result = FUN_004a1fa0(...)`; state=0; ResetEvent; wait event } until quit.

---

## 6. Constants and globals referenced

- Globals: `DAT_00588ccc`/`DAT_00588cc4` (registry A), `0x00588cc0`/`0x00588c9c`
  (registry B), `DAT_00588c78`/`DAT_00588c7c` (registry C),
  `DAT_0053e970` (engine renderer singleton), `0x00515310` (cell-size rounding
  table ±0.5), `0x00514c00`/`0x00514cb8` (double clamp constants).
- Fixed-point constants: `1/65536.0 = 1.5258789e-05` (float args → 16.16),
  `65536.0` (16.16 → float), 0x2000/0xE000/0x10000 (0.125/-0.125/1.0),
  `1/3`, `2/3` (falloff weights in 0x0045e2a0), Newton coefficients 1.5 / -0.5.
- Error codes: 0x80000001 (no bitmap), 0x80000002 (no bitmap/no buffer),
  0x80000003 (bad object id), 0x80000004 (pos out of range), 0x80000005
  (bad buffer id), 0x80000006 (no sub-object), 0x80000007 (cmd rejected),
  0x80000009/0xA (negative offsets), 0x8000000B (param validator failed),
  0xA0000000 (bad Spc id), 0xA0000001-7 (element errors, see section 4),
  0xE (worker busy), 0xD (thread create failed), 0xF (unknown worker cmd).
- No string literals are referenced by any function in this set.

---

## 7. The world-map block (aokana_1685.exe, "D0 C0..C8", 1.685 only)

A fourth script-visible registry arrives with the 1.685 line (aokana x64; nothing
of it exists in amachoco). One id-keyed list of maps, file-static in the port
(`s_worldMaps`), id counter pre-increment (first id 1); `Eval0_FreeAll` does not
free it — `C1` is the only deleter, exactly like the vendor's process-lived object.

| Op | aokana stub | Worker | Contract (pop order top-first) |
|---|---|---|---|
| C0 | `0x1400d23c0` | `FUN_1400fc030` → `FUN_1400c120` → `FUN_1400aa6a0` | `kind, count, outP` → status: register a map, id to `*outP`. `count−1 > 0x3FF` → 2; `kind==1 ∥ kind>0x20` → 5; else 0. The id is taken and `*outP` written **before** the shape check — a rejected map exists (deletable via C1) |
| C1 | `0x1400d2370` | registry unlink | `id` → 0 deleted / 1 missing |
| C2 | `0x1400d2320` | `FUN_1400fbb00` = `a9f30(&kind)+a9f40(&count)+aa6a0` re-run | `id` → 0: free all nodes, re-allocate `count` slots, keep kind/count. Stored count 0 → 2; missing → 1 |
| C4 | `0x1400d2290` | `FUN_1400fba50` → `FUN_1400aa5f0` | `posP, idx, id` → status: set node `idx` to 4 dwords of signed 16.16 (CVTDQ2PS+MULPS 1/65536). `idx` OOR → 2; replaces the slot |
| C5 | `0x1400d2220` | `FUN_1400fc8d0` → `FUN_1400aa5a0` | `idx, id` → 0: free+NULL the slot; OOR/empty → 2; missing map → 1 |
| C6 | `0x1400d2140` | `FUN_1400fb480` → `FUN_1400aa380` | `arrayP, count, baseCost16, to, from, id` → status: add/replace the edge `from→to`. Check order: map 1, from OOR/empty 2, `to≥count` 3, `baseCost≤0` 4, mode key ≥ kind 5 (via `a9f30`), mode value ≤ 0 4. Packed mode word: key = `word&0xFF` (zero-extended, the key<0 branch is dead), value = `(word>>8) × 2⁻¹⁶` **unsigned**; duplicate keys last-wins; `count≤0`/null array → empty mode table; the `to` node need not exist. A temp map is built first (duplicate keys collapse) and copied in — find-or-insert keyed by `to`, ascending by dest |
| C7 | `0x1400d20b0` | `FUN_1400fc6e0` → `FUN_1400aa2e0` | `key, node, id` → 0: remove the edge `node→key`; 3 edge missing, 2 node empty, 1 no map |
| C8 | `0x1400d1fd0` | `FUN_1400fadd0` → `FUN_1400a9f50` | `mode, end, start, id, outNodesP, outCountP` → status: SPFA walk. Either out pointer may be null (vendor writes blind; the port guards). Edge cost = (mode-table entry for key==mode, else baseCost; mode ≥ 0x20 or unset bit → baseCost) × `sqrtf(dx²+dy²+dz²+dw²)` between positions; FIFO queue of (node, cost-snapshot); relax iff `newCost < best ∥ best == 0` (ties keep the first). Statuses: map miss 1, start OOR 2, `end≥count` 6 (`0x80000010`, checked before the start-entry null → 2), unreachable / `best[end].cost ≤ 0` → 6. Route = parent chain end→start excluding start, dword count in `*outCountP` |

Manager layout (vendor): entries vector begin@+8/end@+0x10/cap@+0x18, count@+0x20
(`a9f40` = &count), kind@+0x24 (`a9f30` = &kind), best vector @+0x28/+0x30/+0x38,
queue @+0x40, queue size @+0x48. Status translation: 0x80000007→1, 0x80000008→5,
0x8000000A→2, 0x8000000B→5, 0x8000000C→3, 0x80000010→6, 0→0 — but the stubs
inline their own tables per op (C0 {0:0, 8:5, A:2, else −1}; C2 {0:0, 7:1, else −1};
C6 {0:0, 7:1, 8:4, A:2, B:5, C:3, else −1}; C8 {0:0, 7:1, A:2, 10:6, else −1}),
NOT via the shared `Eval0_Translate`.

Port notes (`src/vm/ops_eval0.c`, tests/eval0.c `TestWorldMap`): the registry is
file-static with process lifetime; edges are kept ascending by dest so the SPFA
iteration order matches the vendor's map. Documented guard divergences: C4 posPtr
null → zeros; C6 arrayPtr null → empty temp; C8 out/outCount null → skip writes;
C8 route-walk cap: a parent chain that reaches `n ≥ count` answers 6 where the
vendor would loop forever on malformed input.
