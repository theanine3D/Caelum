/* Batch75 readable ports: destructors, constructors, byte swaps, camera zoom and menu helpers (pso_ep3_ports_batch75.md). */
#include "port.h"

/* Guest layout names used below (offsets inside game objects, addresses of data the functions read). */
enum { OBJ_VTABLE = 0x18 };                         /* every game object: -> its vtable (set by each constructor/destructor) */
enum { TWINTIMER_FLAGS = 0x64, TWINTIMER_PARTS = 0x24 };   /* TWindowTimer: u32 flags (bit0: time text needs update); -> window parts */
enum { TLOC_OWNER_SLOT = 0x1C };                    /* TLOC list objects: embedded owner-slot sub-object (passed by address) */
enum { LOCKON_CANDIDATE_ARRAY = 0x9C };             /* TLockOnCursor: the 11-entry candidate array */
enum { ARRAY_THUNK19_ELEMS = 0x28, ARRAY_THUNK19_ELEM_SIZE = 0x10, ARRAY_THUNK19_COUNT = 8 };
enum { SAVE_IDENTITY_SIZE = 0x41C, SAVE_GAMEDATA_SIZE = 0x358C };   /* bytes copied between the save buffer and the live save blocks */
#define TDEBUGCAMERA_VTABLE G_CAMVT_DEFAULT_ALT        /* lis -0x7fbd; addi 0x4a08 */
#define TDEBUGCAMERAORBIT_VTABLE G_CAMVT_ALT3
#define TCAMERASPLINE_VTABLE G_CAMVT_DEFAULT
#define TDEBUGCAMERAPERS_VTABLE G_CAMVT_ALT2
#define TLOC_LISTCLEAR_VTABLE G_LOCBASE_VTABLE
#define LOCKON_LIST_VTABLE G_LOCKON_LIST_VTABLE
#define TTRIGGERNOTIFIER_VTABLE G_TTRIGGERNOTIFIER_VTABLE
#define TORBITPOSITION_VTABLE G_CAMVT_THUNK
#define ARRAY_THUNK19_VTABLE G_VTABLE_TPLY_ITEM_INNER_B
#define CSN_PLURAL_TABLE G_CSN_PLURAL_TABLE           /* table checked by Math_AbsFloat in csnCheckPluralVector */
#define DESTROY_CHAIN_ALT_TABLES G_DESTROY_CHAIN_ALT_TABLES   /* u32[index] -> chain of {?, method} pairs, 8 bytes each, ended by method == 0 */
#define DESTROY_CHAIN_TABLES G_DESTROY_CHAIN_TABLES       /* same layout as above, for List_DestroyChain */
#define CLASS_VARIANT_TABLES G_CLASS_VARIANT_TABLES       /* u32[classId] -> rows of 5 u32 (0x14 bytes) per sub-variant, indexed by marker kind */
#define MEDCENTER_CALLBACK_TABLE G_U16_VALIDATORS   /* 14 entries of 0x14 bytes; the optional callback is at entry+8 */
#define MEDCENTER_ZERO_WORDS G_MEDCENTER_CLEARED_WORDS       /* 4 words cleared after the callbacks ran */
#define INDIRECT_ASSET_PTRS G_INDIRECT_ASSET_PTRS        /* 8 heap pointers freed and nulled */
#define ASSIGN_MENU_TABLE G_ASSIGN_MENU_TABLE          /* 0x10-byte entries; word 0 is passed to TObjCMAssignMenu_Create */
#define THREE_ENTRY_TABLE G_THREE_ENTRY_TABLE          /* u32 {1, 3, 2} */
#define CAMERA_VIEW_PARAMS G_CAMERA_VIEW_PARAMS         /* 72-byte view-parameter block (f32 1, 1, 320, 240, 1, 1, 500, ... 640, 480, ... 20, 15, ...) */

/* csnCheckPluralVector */
enum { CSN_FLOAT = 4, CSN_ARG = 8, CSN_DATA = 0xC };           /* fields of the checked vector object */
#define CSN_STUB_ARG G_CSN_STUB_ARG               /* argument passed to the trailing no-op stub */
/* List_DestroyChain(Alt): chain entries are 8 bytes, the method pointer sits at +4 */
enum { CHAIN_STRIDE = 8, CHAIN_METHOD = 4 };
/* TObjBgmColCtrl_CreateAll */
enum { BGMCOL_TOBJECT_SIZE = 0x1C, BGMCOL_CTRL_SIZE = 0x20 };  /* heap block sizes */
/* TObjInfoCol */
enum { INFOCOL_FLOAT_SRC = 0x68, INFOCOL_FLOAT_COPY = 0xAC };  /* f32 at +0x68 is copied to +0xAC */
enum { VTSLOT_INIT = 0x1C, VTSLOT_SEND = 0x28 };               /* vtable slots called by constructors / senders */
/* Struct30_InitFloats */
enum { STRUCT30_SLOTS = 0x30 };                                /* ten slots, initialised by Struct_InitTenSlots */
/* Object_SetThreeEntries / packet functions share a scratch buffer at sp+8 */
enum { STK_BUF = 8 };
enum { THREE_ENTRY_TARGET = 0x24 };                            /* sub-object receiving SetByteIndexed */
/* ByteSwap16At2And32Alt36 */
enum { SWAPOBJ_HOOK_BASE = 0x10000, SWAPOBJ_HOOK_OFFSET = 0x2300 };  /* hook pointer lives at self + 0x10000 - 0x2300 */
/* ByteSwap32And16Alt2 */
enum { SWAPREC_LOBBY_REC = 4, SWAPREC_BLOCK_420 = 0x420, SWAPREC_BLOCK_53C = 0x53C, SWAPREC_WORDS = 0x600, SWAPREC_WORD_COUNT = 0x1E, SWAPREC_TAIL = 0x678 };
/* Rec8_Copy_b_Thunk14 */
enum { REC_SUB_START = 4, REC_SUB_SIZE = 0xC, REC_END = 0xC4 };
/* ByteSwap16At2_Thunk3 */
enum { ENTRYLIST_COUNT_BYTE = 1, ENTRYLIST_FIRST = 0x10, ENTRYLIST_ENTRY_SIZE = 0x43C, ENTRYLIST_MAX = 0xC };
/* TMedicalCenterMes_ClearSlotsA_Thunk */
enum { MEDCENTER_ENTRY_SIZE = 0x14, MEDCENTER_ENTRY_COUNT = 0xE, MEDCENTER_TABLE_END = 0x118, MEDCENTER_CALLBACK_FROM_END = 0xC, MEDCENTER_ZERO_BYTES = 16 };
/* CharCreate_SetCameraZoom: stack slots */
enum { STK_VIEW_PARAMS = 8, STK_VIEW_PARAMS_LAST = 76, STK_VIEW_PARAMS_WIDTH = 0x10, STK_SAVED_F31 = 0x50, STK_SAVED_F31_PS0 = 0x58, STK_SAVED_F31_PS1 = 0x5C };
enum { CAMVIEW_WORDS = 18, CAMVIEW_LAST_WORD = 68 };
#define CAMERA_VIEW_PARAMS_LAST G_CAMERA_VIEW_PARAMS_LAST    /* CAMERA_VIEW_PARAMS + 0x44 */
/* TAssignMenuConfirm */
enum { ASSIGNMENU_LIST = 0x24, ASSIGNMENU_SELECTED = 0x2C, ASSIGNMENU_ARG = 0x50 };
#define ASSIGNMENU_SE_CONFIRM 0x51424u         /* lis 5; addi 0x1424: confirm sound effect id */
/* Indirect_FreeAssets */
enum { INDIRECT_ASSET_COUNT = 8 };
/* Struct_InitTriple */
enum { TRIPLE_PAIR = 4, TRIPLE_VEC_START = 0x0C, TRIPLE_VEC_SIZE = 0x0C, TRIPLE_VEC_COUNT = 3 };

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/** 8001D7D0 PSO3_TDebugCamera_Dtor (22 instructions). Sets vtable, runs base dtor, frees if flagged. */
void port_TDebugCamera_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, TDEBUGCAMERA_VTABLE /* lis -0x7fbd; addi 0x4a08 */);
        guest_call(ctx, PSO3_TPositionHolder_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80022504 PSO3_TDebugCameraOrbit_Dtor (22 instructions). Sets vtable, runs base dtor, frees if flag > 0; returns self. */
void port_TDebugCameraOrbit_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, TDEBUGCAMERAORBIT_VTABLE /* lis -0x7fbd; addi 0x4c40 */);
        guest_call(ctx, PSO3_TPositionHolder_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80022E64 PSO3_TCameraSpline_Dtor (22 instructions). Sets vtable, runs TPositionHolder dtor, frees if flag > 0; returns self. */
void port_TCameraSpline_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, TCAMERASPLINE_VTABLE /* lis -0x7fbd; addi 0x4c70 */);
        guest_call(ctx, PSO3_TPositionHolder_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8002352C PSO3_TDebugCameraPers_Dtor (22 instructions). Sets vtable, runs the base dtor, frees when delete_flags > 0. */
void port_TDebugCameraPers_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, TDEBUGCAMERAPERS_VTABLE /* lis -0x7fbd; addi 0x4eb0 */);
        guest_call(ctx, PSO3_TPositionHolder_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80028600 PSO3_csnCheckPluralVector (32 instructions). Validates a vector via two helpers; returns the table pointer or 0. */
void port_csnCheckPluralVector(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* step 1: keep self in r30, call the leading no-op stub */
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_Stub_Nop_FO, self);
    /* step 2: load the check table; it is the result unless a check fails */
    u32 table = CSN_PLURAL_TABLE; /* lis -0x7fb7; addi 0x6f60 */
    ctx->gpr[31] = table;
    set_fpr(ctx, 1, g_f32(ctx, self + CSN_FLOAT));
    /* step 3: first check on the vector data; a failure turns the result into 0 */
    const u32 arg = g_u32(ctx, self + CSN_ARG);
    if (guest_call(ctx, PSO3_ReadGlobal58B8Derived, self + CSN_DATA, arg) == 0) {
        table = 0;
        ctx->gpr[31] = 0;
    } else {
        /* step 4: second check (Math_AbsFloat against the table) */
        if (guest_call(ctx, PSO3_Math_AbsFloat, self, table) == 0) {
            table = 0;
            ctx->gpr[31] = 0;
        }
    }
    guest_call(ctx, PSO3_Stub_Nop_FP, CSN_STUB_ARG /* lis -0x7fc2; addi 0x7338 */);
    ctx->gpr[3] = table;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8004ADBC PSO3_List_DestroyChainAlt (31 instructions). Walks a table entry's chain to its end, then calls the vtable-style function pointers backwards. */
void port_List_DestroyChainAlt(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 base = DESTROY_CHAIN_ALT_TABLES /* lis -0x7fbc; addi -0x7170 */;
    ctx->gpr[4] = 0x80440000u /* lis -0x7fbc */;
    ctx->gpr[3] = base;
    u32 p = g_u32(ctx, base + (index << 2));
    ctx->gpr[31] = p;
    if (p != 0) {
        /* step 1: walk forward to the terminator (method == 0), counting entries */
        u32 count = 0;
        ctx->gpr[30] = 0;
        while (g_u32(ctx, p + CHAIN_METHOD) != 0) {
            p += CHAIN_STRIDE;
            count++;
        }
        ctx->gpr[30] = count;
        ctx->gpr[31] = p;
        /* step 2: walk back, calling each entry method (destroys the chain in reverse order) */
        for (u32 i = 0; (s32)i < (s32)count; i++) {
            ctx->gpr[29] = i;
            const u32 method = g_u32(ctx, p - CHAIN_METHOD);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            p -= CHAIN_STRIDE;
            ctx->gpr[31] = p;
            guest_call(ctx, method, ctx->gpr[3], ctx->gpr[4]);
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800530BC PSO3_TNameTagAura_Dtor (22 instructions). Sets vtable, runs base dtor, frees if flagged. */
void port_TNameTagAura_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_VOICE_NAMETAG_VTABLE /* lis -0x7fbc; addi -0x3f3c */);
        guest_call(ctx, PSO3_TFontSmallHelp_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800997E0 PSO3_TLOC_ListClear_Destroy (26 instructions). Sets vtable, frees list buffer, TObject dtor, frees if flag > 0; returns self. */
void port_TLOC_ListClear_Destroy(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, TLOC_LISTCLEAR_VTABLE /* lis -0x7fbc; addi 0x6ca8 */);
        guest_call(ctx, PSO3_TLOC_ListClear_FreeBuffer, self + TLOC_OWNER_SLOT, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009D4B0 PSO3_TLockOnCursor_CandidateEntry_Dtor (23 instructions). Destroys the candidate array and base, optionally frees; returns self. */
void port_TLockOnCursor_CandidateEntry_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self != 0) {
        guest_call(ctx, PSO3_TLockOnCursor_CandidateArray11_Dtor, self + LOCKON_CANDIDATE_ARRAY, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_SysFree_ThunkAC, self, 0xFFFFFFFFu);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s32)(s16)delete_flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009D60C PSO3_TLockOnCursor_List446c90_Dtor (22 instructions). Sets vtable, runs base dtor, frees if flag > 0; returns self. */
void port_TLockOnCursor_List446c90_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self) {
        g_w32(ctx, self + 8, LOCKON_LIST_VTABLE /* lis -0x7fbc; addi 0x6c90 */);
        guest_call(ctx, PSO3_SysFree_ThunkAC, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B4200 PSO3_TODragonfly_Dtor (22 instructions). Sets vtable, runs TObjFlyerBase dtor, frees if flag > 0; returns self. */
void port_TODragonfly_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TODragonfly);
        guest_call(ctx, PSO3_TObjFlyerBase_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B4820 PSO3_TODragonflyMachine01_Dtor (22 instructions). Sets vtable, runs the base dtor, frees when delete_flags > 0. */
void port_TODragonflyMachine01_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TODragonflyMachine01);
        guest_call(ctx, PSO3_TODragonfly_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B7644 PSO3_TObjBgmColCtrl_CreateAll (22 instructions). Allocates the TObject (stored in small data), allocates the BgmColCtrl, spawns BGM zones. */
void port_TObjBgmColCtrl_CreateAll(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* step 1: allocate and construct the TObject, remember it in small data (-0x5690) */
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, BGMCOL_TOBJECT_SIZE);
    if (obj != 0) obj = guest_call(ctx, PSO3_TObject_Ctor_80134A60, obj, 0);
    ctx->gpr[0] = obj;
    g_w32(ctx, G_BGMCOL_CTRL_OBJ_8057C890, obj);
    /* step 2: allocate and construct the BgmColCtrl */
    u32 ctrl = guest_call(ctx, PSO3_Heap_Alloc_80134514, BGMCOL_CTRL_SIZE);
    if (ctrl != 0) guest_call(ctx, PSO3_TObjBgmColCtrl_Ctor, ctrl, g_u32(ctx, G_WEIGHT_OWNER_PTR));
    /* step 3: spawn the BGM zones (r3 still holds the ctrl pointer) */
    guest_call(ctx, PSO3_TObjBgmColCtrl_SpawnBgmZones, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/** 800BD07C PSO3_TObjInfoCol_Ctor (26 instructions). Base ctor, vtable, small-data field, virtual init, copies float 0x68 to 0xAC. */
void port_TObjInfoCol_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* step 1: base constructor, then install this class vtable */
    guest_call(ctx, PSO3_TObjFieldBase_Ctor, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjInfoCol);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TOBJINFOCOL));
    /* step 2: call the virtual init (vtable slot 0x1C) */
    u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VTSLOT_INIT);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, self, arg5);
    /* step 3: copy the float at +0x68 to +0xAC */
    set_fpr(ctx, 0, g_f32(ctx, self + INFOCOL_FLOAT_SRC));
    write_f32(ctx, self + INFOCOL_FLOAT_COPY, ctx->fpr[0]);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E9CEC PSO3_Struct30_InitFloats (26 instructions). Initialises the header fields/floats of the struct, then inits its ten slots at +0x30. */
void port_Struct30_InitFloats(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* step 1: load the constants 1.0, 20.0 and 0.0 from the constant pool */
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x68B4 /* f32 1.0 */));
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x68B0 /* f32 20.0 */));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x68AC /* f32 0.0 */));
    ctx->gpr[0] = 0;
    ctx->gpr[4] = self;
    /* step 2: fill the header fields and float fields */
    g_w16(ctx, self + 2, 0);
    g_w16(ctx, self + 0, 0);
    write_f32(ctx, self + 4, ctx->fpr[2]);
    g_w16(ctx, self + 0x12, 0);
    g_w16(ctx, self + 0x10, 0);
    g_w32(ctx, self + 0x14, 0);
    g_w32(ctx, self + 0x18, 0);
    g_w32(ctx, self + 0x1C, 0);
    write_f32(ctx, self + 0x20, ctx->fpr[1]);
    write_f32(ctx, self + 0x24, ctx->fpr[2]);
    write_f32(ctx, self + 0x28, ctx->fpr[2]);
    write_f32(ctx, self + 0x2C, ctx->fpr[0]);
    /* step 3: initialise the ten slots at +0x30 */
    guest_call(ctx, PSO3_Struct_InitTenSlots, self + STRUCT30_SLOTS);
    port_frame_leave(ctx, 0x10);
}

/* ConstructArray fields (named in readability round 3). */
enum {
    ARRAYOBJ_VTABLE = 0x24,   /* u32 vtable-like pointer set by the base ctor */
};

/** 800EB6AC PSO3_ConstructArray_Thunk19 (22 instructions). Base ctor, vtable at 0x24, constructs 8 elements of 0x10 bytes at +0x28. */
void port_ConstructArray_Thunk19(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ConstructArray_Thunk, self);
    g_w32(ctx, self + ARRAYOBJ_VTABLE, ARRAY_THUNK19_VTABLE /* lis -0x7fbb; addi 0xff8 */);
    guest_call(ctx, SDK___construct_array, self + ARRAY_THUNK19_ELEMS, PSO3_TObjPlayer_SetZero_Thunk /* lis -0x7ff1; addi -0x48fc */, 0, ARRAY_THUNK19_ELEM_SIZE, ARRAY_THUNK19_COUNT);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EDF3C PSO3_Object_SetThreeEntries (30 instructions). Copies a 3-word table from 0x803ED76C to the stack and calls SetByteIndexed(self+0x24, 1, entry, 0) for each. */
void port_Object_SetThreeEntries(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 table = THREE_ENTRY_TABLE /* lis -0x7fc1; addi -0x2894 */;
    ctx->gpr[28] = self;
    ctx->gpr[30] = sp + STK_BUF;
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0;
    /* step 1: copy the 3-word table {1, 3, 2} to the stack */
    const u32 w0 = g_u32(ctx, table), w1 = g_u32(ctx, table + 4), w2 = g_u32(ctx, table + 8);
    g_w32(ctx, sp + STK_BUF, w0);
    g_w32(ctx, sp + STK_BUF + 4, w1);
    g_w32(ctx, sp + STK_BUF + 8, w2);
    /* step 2: for each of the three entries call SetByteIndexed(target, 1, entry, 0) */
    do {
        const u32 entry = g_u32(ctx, ctx->gpr[30] + ctx->gpr[31]);
        guest_call(ctx, PSO3_Object_SetByteIndexed, self + THREE_ENTRY_TARGET, 1, entry, 0);
        ctx->gpr[29] += 1;
        ctx->gpr[31] += 4;
    } while ((s32)ctx->gpr[29] < 3);
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TPlyPKEditor fields (named in readability round 3). */
enum {
    PALETTE_SLOTS_B = 0x14,   /* second array of four 4-byte action slots in the palette */
};

/** 800EE2F8 PSO3_TPlyPKEditor_ActionPalette_ByteSwap (22 instructions). Byte-swaps the header, then 4 pairs of action entries. */
void port_TPlyPKEditor_ActionPalette_ByteSwap(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    /* step 1: byte-swap the header word */
    guest_call(ctx, PSO3_ByteSwap32InPlace, self);
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0;
    /* step 2: for each of 4 slots swap the two action entries (at +4 and +0x14 of the slot) */
    do {
        const u32 entry = self + ctx->gpr[31];
        ctx->gpr[30] = entry;
        guest_call(ctx, PSO3_TPlyPKEditor_ActionEntry_ByteSwap, entry + 4);
        guest_call(ctx, PSO3_TPlyPKEditor_ActionEntry_ByteSwap, entry + PALETTE_SLOTS_B);
        ctx->gpr[29]++;
        ctx->gpr[31] += 4;
    } while ((s32)ctx->gpr[29] < 4);
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800EEEB4 PSO3_Mode_GetClassIdByVariant (24 instructions). Looks up table[classId][sub*5 + markerKind]; table base 0x804514AC. */
void port_Mode_GetClassIdByVariant(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* step 1: current sub-variant index */
    ctx->gpr[30] = self;
    ctx->gpr[31] = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0, self);
    const u32 classId = guest_call(ctx, PSO3_TObjPlayer_GetClassId_Thunk, self);
    /* step 2: row base = table[classId] + sub * 0x14 */
    const u32 row = g_u32(ctx, CLASS_VARIANT_TABLES /* lis -0x7fbb; addi 0x14ac */ + (classId << 2));
    ctx->gpr[31] = row + ctx->gpr[31] * 0x14;
    /* step 3: pick the entry by marker kind; the result is the class id */
    const u32 kind = guest_call(ctx, PSO3_TPlyOnCountOver_GetPlayerMarkerKind_Thunk, self);
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[31] + (kind << 2));
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EF9AC PSO3_U8_IsNotFF_ThunkA (26 instructions). Returns 1 if arg3 byte is not 0xFF, else (clamped index byte >= arg3 byte). */
void port_U8_IsNotFF_ThunkA(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = a5;
    ctx->gpr[29] = a3;
    ctx->gpr[30] = a4;
    /* a byte that is not 0xFF: result 1 right away; otherwise compare the clamped index byte */
    if (guest_call(ctx, PSO3_U8_IsNotFF, a5) != 0) {
        ctx->gpr[3] = 1;
    } else {
        const u32 v = guest_call(ctx, PSO3_TObjPlayer_ClampIndex0To11_Thunk2, a3, a4) & 0xFFu;
        const u32 w = a5 & 0xFFu;
        ctx->gpr[0] = 0xFFFFFFFFu;
        ctx->gpr[3] = (v >= w) ? 1u : 0u; /* subfc sets CA = v >= w; subfze r3 = CA */
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800EFBB4 PSO3_PlySlotList10_GetFirstTechIfNotFF_Thunk (22 instructions). Calls GetFirstTechIfNotFF(self, i, arg) for i in 0..Global_Return13(). */
void port_PlySlotList10_GetFirstTechIfNotFF_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = self;
    ctx->gpr[29] = arg4;
    const u32 count = guest_call(ctx, PSO3_Global_Return13);
    ctx->gpr[31] = count;
    ctx->gpr[30] = 0;
    while ((s32)ctx->gpr[30] < (s32)count) {
        guest_call(ctx, PSO3_PlySlotList10_GetFirstTechIfNotFF, self, (u32)(s32)(s16)ctx->gpr[30], arg4);
        ctx->gpr[30] += 1;
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800EFE50 PSO3_ByteSwap16At2And32Alt36 (27 instructions). Copies 16 bytes to the stack, byte-swaps them, then calls the hook stored at self+0x10000-0x2300 if set. */
void port_ByteSwap16At2And32Alt36(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* step 1: copy the 16-byte packet to the stack */
    g_w32(ctx, sp + STK_BUF, g_u32(ctx, src));
    g_w32(ctx, sp + STK_BUF + 4, g_u32(ctx, src + 4));
    g_w32(ctx, sp + STK_BUF + 8, g_u32(ctx, src + 8));
    g_w32(ctx, sp + STK_BUF + 0xC, g_u32(ctx, src + 0xC));
    /* step 2: byte-swap the copy */
    guest_call(ctx, PSO3_ByteSwap16At2And32Alt10, sp + STK_BUF);
    ctx->gpr[3] = self + SWAPOBJ_HOOK_BASE;
    /* step 3: call the optional hook pointer stored in the object, if set */
    const u32 method = g_u32(ctx, self + SWAPOBJ_HOOK_BASE - SWAPOBJ_HOOK_OFFSET);
    ctx->gpr[12] = method;
    if (method != 0) {
        ctx->ctr = method;
        guest_call(ctx, method, sp + STK_BUF);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800EFF24 PSO3_ByteSwap16At2And32Alt35 (31 instructions). Copies 16 bytes to the stack, sets byte0=0xBA and half@2=0x10, byte-swaps via Alt9, then calls vtable[0x28] (self, buf, 0x10). */
void port_ByteSwap16At2And32Alt35(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* step 1: copy the 16-byte packet to the stack */
    const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4);
    g_w32(ctx, sp + STK_BUF, w0);
    g_w32(ctx, sp + STK_BUF + 4, w1);
    const u32 w2 = g_u32(ctx, src + 8), w3 = g_u32(ctx, src + 0xC);
    g_w32(ctx, sp + STK_BUF + 8, w2);
    g_w32(ctx, sp + STK_BUF + 0xC, w3);
    /* step 2: set the packet command byte 0xBA and the size half-word 0x10 */
    g_w8(ctx, sp + STK_BUF, 0xBA);
    g_w16(ctx, sp + STK_BUF + 2, 0x10);
    /* step 3: byte-swap, then send through the vtable (slot 0x28) */
    guest_call(ctx, PSO3_ByteSwap16At2And32Alt9, sp + STK_BUF, w3, 0xBA);
    const u32 vt = g_u32(ctx, self + OBJ_VTABLE);
    const u32 method = g_u32(ctx, vt + VTSLOT_SEND);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, self, sp + STK_BUF, 0x10);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800F014C PSO3_ByteSwap32And16Alt2 (28 instructions). Byte-swaps a record: header, lobby rec, sub-blocks and 30 words at +0x600. */
void port_ByteSwap32And16Alt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* step 1: swap the header, the lobby record and the two sub-blocks */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    guest_call(ctx, PSO3_LobbyRec_ByteSwapAll, self + SWAPREC_LOBBY_REC);
    guest_call(ctx, PSO3_ByteSwap32And16, self + SWAPREC_BLOCK_420);
    guest_call(ctx, PSO3_ByteSwap32InPlace_ThunkD, self + SWAPREC_BLOCK_53C);
    /* step 2: swap the 30 words at +0x600 one by one */
    u32 i = 0, off = 0;
    do {
        ctx->gpr[30] = i;
        ctx->gpr[31] = off;
        guest_call(ctx, PSO3_ByteSwap32InPlace, self + (off + SWAPREC_WORDS));
        i++;
        off += 4;
    } while ((s32)i < SWAPREC_WORD_COUNT);
    /* step 3: swap the trailing word */
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + SWAPREC_TAIL);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800F41B4 PSO3_Rec8_Copy_b_Thunk14 (23 instructions). Copies the first word, then copies 16 sub-records of 0xC bytes via 0x800F4210; returns self. */
void port_Rec8_Copy_b_Thunk14(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 dst = self + REC_SUB_START, from = src + REC_SUB_START;
    const u32 end = self + REC_END;
    ctx->gpr[28] = self;
    ctx->gpr[30] = dst;
    ctx->gpr[29] = from;
    ctx->gpr[31] = end;
    /* step 1: copy the first word; step 2: copy the 16 sub-records of 0xC bytes */
    g_w32(ctx, self, g_u32(ctx, src));
    do {
        guest_call(ctx, PSO3_Rec8_Copy_b_Thunk6, dst, from);
        dst += REC_SUB_SIZE;
        from += REC_SUB_SIZE;
        ctx->gpr[30] = dst;
        ctx->gpr[29] = from;
    } while (dst < end);
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800F5260 PSO3_ByteSwap16At2_Thunk3 (24 instructions). Swaps header, then up to min(byte[1],12) 0x43C-byte entries. */
void port_ByteSwap16At2_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* step 1: swap the header */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    /* step 2: swap each entry, at most min(count byte, 12) of them */
    u32 i = 0, off = 0;
    for (;;) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = off;
        if (!((s32)i < (s32)g_u8(ctx, self + ENTRYLIST_COUNT_BYTE))) break;
        if (!((s32)i < ENTRYLIST_MAX)) break;
        guest_call(ctx, PSO3_ByteSwapU16At2U32At4And32Alt, self + (off + ENTRYLIST_FIRST));
        i++;
        off += ENTRYLIST_ENTRY_SIZE;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80114FAC PSO3_SaveSlot_SelectAndCopy (21 instructions). Stores slot index, copies identity and game data blocks, then clears hands/stats and syncs. */
void port_SaveSlot_SelectAndCopy(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* step 1: remember the selected slot (small data -0x53FC) */
    g_w32(ctx, G_SAVE_SLOT_INDEX, slot);
    /* step 2: copy the identity block from the save buffer to the live block */
    u32 r3 = guest_call(ctx, PSO3_GetIdentityPtr, g_u32(ctx, G_SAVE_BLOCK_A_8057CB08));
    guest_call(ctx, SDK_memmove, g_u32(ctx, G_SAVE_IDENTITY_COPY_8057CB10), r3, SAVE_IDENTITY_SIZE);
    /* step 3: copy the game data block the same way */
    r3 = guest_call(ctx, PSO3_GetGameDataPtr, g_u32(ctx, G_SAVE_BLOCK_A_8057CB08));
    guest_call(ctx, SDK_memmove, g_u32(ctx, G_SAVE_GAMEDATA_COPY_8057CB14), r3, SAVE_GAMEDATA_SIZE);
    /* step 4: clear hands/stats and sync */
    guest_call(ctx, PSO3_CharSave_ClearHandsAndStatsAndSync, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/** 801186DC PSO3_MemCard_WriteSaveFile (26 instructions). Stores a global into two words, copies identity and game data into the save buffer, encrypts and creates the file entry. */
void port_MemCard_WriteSaveFile(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* step 1: store the global into both crypt seed words */
    u32 r3 = guest_call(ctx, PSO3_GetGlobal5404_Field118);
    const u32 tbl = G_CRYPT_SEEDS /* lis -0x7fb6; addi 0x7d28 */;
    ctx->gpr[4] = tbl;
    g_w32(ctx, tbl + 4, r3);
    g_w32(ctx, tbl, r3);
    /* step 2: copy identity and game data from the live blocks into the save buffer */
    r3 = guest_call(ctx, PSO3_GetIdentityPtr, g_u32(ctx, G_SAVE_BLOCK_A_8057CB08));
    guest_call(ctx, SDK_memmove, r3, g_u32(ctx, G_SAVE_IDENTITY_COPY_8057CB10), SAVE_IDENTITY_SIZE);
    r3 = guest_call(ctx, PSO3_GetGameDataPtr, g_u32(ctx, G_SAVE_BLOCK_A_8057CB08));
    guest_call(ctx, SDK_memmove, r3, g_u32(ctx, G_SAVE_GAMEDATA_COPY_8057CB14), SAVE_GAMEDATA_SIZE);
    /* step 3: encrypt the buffer and create the file entry */
    guest_call(ctx, PSO3_EncryptBlock, g_u32(ctx, G_SAVE_BLOCK_A_8057CB08));
    guest_call(ctx, PSO3_CreateFileEntry, 1);
    port_frame_leave(ctx, 0x10);
}

/** 801201E0 PSO3_List_DestroyChain (31 instructions). Walks table[idx] (base 0x8044FCE8) to its terminator, then calls the vtable-style entry at -4 of each element backwards. */
void port_List_DestroyChain(CPUState* ctx) {
    const u32 idx = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[4] = 0x80450000u /* lis -0x7fbb */;
    ctx->gpr[3] = DESTROY_CHAIN_TABLES /* lis -0x7fbb; addi -0x318 */;
    ctx->gpr[31] = g_u32(ctx, DESTROY_CHAIN_TABLES /* lis -0x7fbb; addi -0x318 */ + (idx << 2));
    if (ctx->gpr[31] != 0) {
        /* step 1: walk forward to the terminator (method == 0), counting entries in r30 */
        ctx->gpr[30] = 0;
        while (g_u32(ctx, ctx->gpr[31] + CHAIN_METHOD) != 0) {
            ctx->gpr[31] += CHAIN_STRIDE;
            ctx->gpr[30] += 1;
        }
        /* step 2: walk back, calling each entry method (destroys the chain in reverse order) */
        ctx->gpr[29] = 0;
        while ((s32)ctx->gpr[29] < (s32)ctx->gpr[30]) {
            const u32 method = g_u32(ctx, ctx->gpr[31] - CHAIN_METHOD);
            ctx->gpr[12] = method; ctx->ctr = method;
            ctx->gpr[31] -= CHAIN_STRIDE;
            guest_call(ctx, method, ctx->gpr[3], ctx->gpr[4]);
            ctx->gpr[29] += 1;
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801250CC PSO3_Handler_DispatchById (23 instructions). Finds handler by id (s16 at self); calls its method with self+4, else returns 0. */
void port_Handler_DispatchById(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* id -1 means no handler: return 0; otherwise look the handler up, call its method with self+4 */
    if (g_s16(ctx, self) == -1) {
        ctx->gpr[3] = 0;
    } else {
        ctx->gpr[4] = sp + STK_BUF;
        if ((s32)guest_call(ctx, PSO3_Handler_FindById, self, sp + STK_BUF) < 0) {
            ctx->gpr[3] = 0;
        } else {
            const u32 method = g_u32(ctx, sp + STK_BUF + 4);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, self + 4, ctx->gpr[4]);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8012DD04 PSO3_TMedicalCenterMes_ClearSlotsA_Thunk (31 instructions). Calls ClearSlotsA, runs 14 optional callbacks backwards through a 0x14-stride table, then zeroes 4 words. */
void port_TMedicalCenterMes_ClearSlotsA_Thunk(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* step 1: clear the slots */
    guest_call(ctx, PSO3_TMedicalCenterMes_ClearSlotsA);
    const u32 tbl = MEDCENTER_CALLBACK_TABLE /* lis -0x7fbb; addi 0x63b8 */;
    ctx->gpr[3] = tbl;
    u32 count = MEDCENTER_ENTRY_COUNT;
    u32 p = tbl + MEDCENTER_TABLE_END;
    ctx->gpr[30] = count;
    ctx->gpr[31] = p;
    /* step 2: run the 14 optional callbacks from the last table entry to the first */
    do {
        const u32 fn = g_u32(ctx, p - MEDCENTER_CALLBACK_FROM_END);
        p -= MEDCENTER_ENTRY_SIZE;
        ctx->gpr[31] = p;
        ctx->gpr[12] = fn;
        if (fn != 0) {
            ctx->ctr = fn;
            guest_call(ctx, fn, ctx->gpr[3]);
        }
        count--;
        ctx->gpr[30] = count;
    } while ((s32)count > 0);
    /* step 3: zero the 4 words, then leave the r3/r4/r5 values the compiled code left */
    const u32 zero = MEDCENTER_ZERO_WORDS /* lis -0x7fb5; addi -0x7d68 */;
    for (u32 off = 0; off < MEDCENTER_ZERO_BYTES; off += 4) g_w32(ctx, zero + off, 0);
    ctx->gpr[3] = MEDCENTER_ZERO_BYTES;
    ctx->gpr[4] = zero;
    ctx->gpr[5] = 0;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8013F18C PSO3_TTriggerNotifier_Dtor (28 instructions). Sets vtable, unregisters, frees buffers, clears 0xB0, base dtor, frees if flagged. */
void port_TTriggerNotifier_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, TTRIGGERNOTIFIER_VTABLE /* lis -0x7fba; addi -0x6724 */);
        guest_call(ctx, PSO3_TObjFieldBase_Unregister, self);
        guest_call(ctx, PSO3_TObj_FreeBuffers9C, self);
        g_w32(ctx, self + 0xB0, 0);
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80182EA4 PSO3_TWindowTimer_Update (31 instructions). If flag bit0 at +0x64 is set, updates the time text from two table entries; then updates/lerps the window position and draws its parts. */
void port_TWindowTimer_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    /* step 1: if flag bit0 is set, refresh the time text from the two table entries */
    if (g_u32(ctx, self + TWINTIMER_FLAGS) & 1) {
        const u32 a = (u32)(s32)(s16)guest_call(ctx, PSO3_Table_GetEntrySigned, 1);
        ctx->gpr[31] = a;
        const u32 b = (u32)(s32)(s16)guest_call(ctx, PSO3_Table_GetEntrySigned, 0);
        guest_call(ctx, PSO3_TWindowTimer_SetTimeText, self, b, a);
    }
    /* step 2: base window update, target position, lerp to it, then draw all parts */
    guest_call(ctx, PSO3_TWindow_Thunk150ebc, self);
    guest_call(ctx, PSO3_TWindowTimer_UpdateTargetPos, self);
    guest_call(ctx, PSO3_TWindowTimer_LerpToTargetPos, self);
    guest_call(ctx, PSO3_WinParts_DrawAll, self, self + TWINTIMER_PARTS);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80182F78 PSO3_TWindowTimer_Ctor (29 instructions). Constructs the window entry base, sets vtable/fields, updates target pos and rect; returns self. */
void port_TWindowTimer_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* step 1: construct the window entry base */
    const u32 r6 = guest_call(ctx, PSO3_Global_GetAddr313488, self);
    guest_call(ctx, PSO3_TWindowEntryBase_Ctor, self, G_WINDOWTIMER_POS /* lis -0x7fba; addi -0x312c */, 4, r6);
    /* step 2: install the vtable, copy the small-data word, clear the flags */
    ctx->gpr[0] = 0;
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowTimer);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWTIMER_CLASS_NAME_PTR));
    g_w32(ctx, self + TWINTIMER_FLAGS, 0);
    /* step 3: compute the target position and sync the window rect from it */
    guest_call(ctx, PSO3_TWindowTimer_UpdateTargetPos, self);
    guest_call(ctx, PSO3_TWindow_SyncRectFromTarget_8014E8F0, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80183650 PSO3_TWindowMainMenu1P_Dtor (22 instructions). Sets vtable, runs the base dtor, frees when delete_flags > 0. */
void port_TWindowMainMenu1P_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowMainMenu1P);
        guest_call(ctx, PSO3_TWindowMainMenu_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801899F4 PSO3_CharCreate_SetCameraZoom (32 instructions). Copies 72-byte view-param block, sets one float from zoom, calls camera setter, stores zoom to r13-0x74B0. */
void port_CharCreate_SetCameraZoom(CPUState* ctx) {
    const double oldF31 = ctx->fpr[31], oldPs31 = ctx->ps1[31];
    const double zoom = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x60);
    /* step 1: save f31 (and its second half) in the frame, then use f31 for the zoom */
    union { u64 u; double d; } sv = { 0 };
    sv.d = oldF31;
    g_w32(ctx, sp + STK_SAVED_F31, (u32)(sv.u >> 32));
    g_w32(ctx, sp + STK_SAVED_F31 + 4, (u32)sv.u);
    write_f32(ctx, sp + STK_SAVED_F31_PS0, oldF31);   /* CHECK: psq_st f31 qr0 (ps0 and ps1 stored as singles) */
    write_f32(ctx, sp + STK_SAVED_F31_PS1, oldPs31);
    ctx->fpr[31] = zoom;
    /* step 2: copy the 72-byte view-parameter block to the stack */
    for (u32 k = 0; k < CAMVIEW_WORDS; k++)
        g_w32(ctx, sp + STK_VIEW_PARAMS + 4 * k, g_u32(ctx, CAMERA_VIEW_PARAMS /* lis -0x7fba; addi 0x5140 */ + 4 * k));
    ctx->gpr[3] = g_u32(ctx, CAMERA_VIEW_PARAMS + CAMVIEW_LAST_WORD);
    ctx->gpr[0] = ctx->gpr[3];
    ctx->gpr[4] = CAMERA_VIEW_PARAMS_LAST;
    ctx->gpr[5] = sp + STK_VIEW_PARAMS_LAST;
    /* step 3: width = 640 * (0.5 + 0.22 * zoom) goes into the copied block */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x5768 /* f32 0.22 */));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x576C /* f32 0.5 */));
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x5770 /* f32 640.0 */));
    fmadds_to_fpr(ctx, 0, 1, 31, 0);
    set_fpr(ctx, 0, (float)(ctx->fpr[2] * ctx->fpr[0]));
    write_f32(ctx, sp + STK_VIEW_PARAMS_WIDTH, ctx->fpr[0]);
    /* step 4: apply the block to the camera, store the zoom in small data, restore f31 */
    guest_call(ctx, PSO3_TCameraCtrl_SetViewParamsViaThunk2, sp + STK_VIEW_PARAMS);
    write_f32(ctx, G_CHARCREATE_CAMERA_ZOOM, ctx->fpr[31]);
    ctx->fpr[31] = g_f32(ctx, sp + STK_SAVED_F31_PS0);   /* CHECK: psq_l f31 qr0 */
    ctx->ps1[31] = g_f32(ctx, sp + STK_SAVED_F31_PS1);
    ctx->fpr[31] = read_f64(ctx, sp + 0x50);
    port_frame_leave(ctx, 0x60);
}

/** 8018A478 PSO3_TOrbitPosition_Dtor (22 instructions). Sets vtable, runs TPositionHolder dtor, optionally frees; returns self. */
void port_TOrbitPosition_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, TORBITPOSITION_VTABLE /* lis -0x7fba; addi 0x51d0 */);
        guest_call(ctx, PSO3_TPositionHolder_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s32)(s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8018B868 PSO3_TObjCMProportion_Dtor (25 instructions). Sets vtable, resets camera zoom, base dtor, frees if flagged. */
void port_TObjCMProportion_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self != 0) {
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x56D4 /* f32 1.0: default camera zoom */));
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCMProportion);
        guest_call(ctx, PSO3_CharCreate_SetCameraZoom);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8018BFC4 PSO3_TObjCMAutoMkData_Dtor (25 instructions). Sets vtable, resets camera zoom, TObject dtor, frees if flag > 0; returns self. */
void port_TObjCMAutoMkData_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self != 0) {
        /* original leaves r3 = lis value 0x80460000 (lis -0x7fba) as the first argument */
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x56D4 /* f32 1.0: default camera zoom */));
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCMAutoMkData);
        guest_call(ctx, PSO3_CharCreate_SetCameraZoom, G_SYSFREE_ARG_BLOCK /* lis -0x7fba */);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8018DB64 PSO3_TAssignMenuConfirm_OnConfirm (28 instructions). Plays confirm SE, sets flag, creates assign menu for the selected entry. */
void port_TAssignMenuConfirm_OnConfirm(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* step 1: confirm sound, set the small-data flag (-0x4E7C) */
    guest_call(ctx, PSO3_SE_Play_80130608, ASSIGNMENU_SE_CONFIRM, 0, 0, 0);
    g_w32(ctx, G_CMM_MODE_GLOBAL, 1);
    /* step 2: look up the selected entry in the menu table and create the assign menu for it */
    const u32 table = ASSIGN_MENU_TABLE; /* lis -0x7fba; addi 0x5338 */
    const u32 idx = g_u32(ctx, self + ASSIGNMENU_SELECTED) << 2;
    const u32 list = g_u32(ctx, self + ASSIGNMENU_LIST);
    const u32 a3 = g_u32(ctx, self + ASSIGNMENU_ARG);
    const u32 ent = g_u32(ctx, list + idx) << 4;
    const u32 a4 = g_u32(ctx, table + ent);
    guest_call(ctx, PSO3_TObjCMAssignMenu_Create, a3, a4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80197388 PSO3_Indirect_FreeAssets (25 instructions). Clears statics, frees indirect info, then frees and nulls 8 heap pointers. */
void port_Indirect_FreeAssets(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* step 1: clear statics and free the indirect info */
    guest_call(ctx, PSO3_StaticInit_Clear6B);
    guest_call(ctx, PSO3_IndirectInfo_Free);
    /* step 2: free each of the 8 heap pointers and null the slot */
    const u32 base = INDIRECT_ASSET_PTRS; /* lis -0x7fb3; addi 0x4ca8 */
    ctx->gpr[29] = base;
    ctx->gpr[30] = 0;
    u32 off = 0;
    for (u32 i = 0; i < INDIRECT_ASSET_COUNT; i++, off += 4) {
        ctx->gpr[28] = i;
        ctx->gpr[31] = off;
        const u32 p = g_u32(ctx, base + off);
        ctx->gpr[3] = p;
        if (p != 0) {
            guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, p);
            g_w32(ctx, base + off, 0);
        }
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801ABF44 PSO3_Struct_InitTriple (28 instructions). Inits self+4, sets two u16 to 0xFFFF and three float triples at self+0xC.. to a constant; returns self. */
void port_Struct_InitTriple(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* step 1: init the pair at +4; both u16 ids become 0xFFFF (none) */
    guest_call(ctx, PSO3_Object_InitZeroPair, self + TRIPLE_PAIR);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5088 /* f32 0.0 */));
    g_w16(ctx, self + 2, 0xFFFF);
    g_w16(ctx, self + 0, 0xFFFF);
    /* step 2: set the three float triples starting at +0xC to 0.0 */
    u32 off = 0;
    for (u32 i = 0; i < TRIPLE_VEC_COUNT; i++) {
        const u32 base = self + off + TRIPLE_VEC_START;
        off += TRIPLE_VEC_SIZE;
        write_f32(ctx, base + 8, ctx->fpr[0]);
        write_f32(ctx, base + 4, ctx->fpr[0]);
        write_f32(ctx, base + 0, ctx->fpr[0]);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AC454 PSO3_TPlyPtclObjectRightHand_Dtor (22 instructions). Sets vtable, runs base dtor, frees if flagged. */
void port_TPlyPtclObjectRightHand_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TPlyPtclObjectRightHand);
        guest_call(ctx, PSO3_TPlyFollowParticleCtrl_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AC560 PSO3_TPlyPtclObjectLeftHand_Dtor (22 instructions). Sets vtable, runs base dtor, frees if flag > 0; returns self. */
void port_TPlyPtclObjectLeftHand_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TPlyPtclObjectLeftHand);
        guest_call(ctx, PSO3_TPlyFollowParticleCtrl_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AC92C PSO3_TWindowPartyStatus_Dtor (22 instructions). Sets vtable, runs TWindowStatus dtor, frees if flag > 0; returns self. */
void port_TWindowPartyStatus_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowPartyStatus);
        guest_call(ctx, PSO3_TWindowStatus_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801BF5A4 PSO3_MemCard_ReadSystemFileChecked_Thunk (24 instructions). Maps ReadSystemFileChecked result to flags: -2 -> 0x30, -3 or -1 -> 0x10, else 0. */
void port_MemCard_ReadSystemFileChecked_Thunk(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    u32 flags = 0;
    ctx->gpr[31] = 0;
    /* result mapping: -2 -> 0x30, -3 or -1 -> 0x10, everything else 0 */
    const s32 res = (s32)guest_call(ctx, PSO3_MemCard_ReadSystemFileChecked);
    if (res == -2) flags |= 0x30;
    else if (res < -2) { if (res >= -3) flags |= 0x10; }
    else if (res < 0) flags |= 0x10;
    ctx->gpr[3] = flags;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802A253C PSO3_BattleStats_ResetAll (24 instructions). Runs the card/battle-stat reset sequence on self. */
void port_BattleStats_ResetAll(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* reset sequence: init card table, unscramble stats, rebuild records/counts/totals, scramble again, clear table */
    guest_call(ctx, PSO3_CardTable_Init, self);
    guest_call(ctx, PSO3_BattleStats_Clear, self);
    guest_call(ctx, PSO3_BattleStats_Unscramble, self);
    guest_call(ctx, PSO3_BattleStats_InitOpponentRecords, self);
    guest_call(ctx, PSO3_CardCount_AddAndDateTime, self);
    guest_call(ctx, PSO3_CardInventory_RecomputeGroupTotals, self);
    guest_call(ctx, PSO3_BattleStats_Scramble, self);
    guest_call(ctx, PSO3_CardTable_Clear, ctx->gpr[3]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCCAdAeSinglePlyFileSelect fields (named in readability round 3). */
enum {
    FILESEL_LAYER_A = 0x74,   /* TAeLayer 0x1F created in Ctor (null = layer missing) */
};

/** 802DCE2C PSO3_TCCAdAeSinglePlyFileSelect_State2_Update (25 instructions). Builds the layout on a state change, then refreshes slot texts if layers are present and self+0x74 is set. */
void port_TCCAdAeSinglePlyFileSelect_State2_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* step 1: on entering the state build the (wide) layout */
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self) != 0) guest_call(ctx, PSO3_TCCAdAeSinglePlyFileSelect_BuildLayout_Wide, self);
    /* step 2: once the layers exist and self+0x74 is non-zero, refresh the slot texts */
    if (guest_call(ctx, PSO3_TCCAdAeSinglePlyFileSelect_AreLayersMissing, self) == 0 && g_u32(ctx, self + FILESEL_LAYER_A) != 0)
        guest_call(ctx, PSO3_TCCAdAeSinglePlyFileSelect_RefreshSlotTexts, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802E0910 PSO3_TOFlyMekaHero_Dtor (22 instructions). Sets vtable, runs the base dtor, frees when delete_flags > 0. */
void port_TOFlyMekaHero_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TOFlyMekaHero);
        guest_call(ctx, PSO3_TODragonflyMachine01_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8031175C PSO3_TObjFlyCom_Dtor (26 instructions). Sets vtable, unregisters, frees buffers, runs the base dtor, frees when delete_flags > 0. */
void port_TObjFlyCom_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flags = ctx->gpr[4];  /* (s16) > 0 means: free the object after destroying it */
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r30/r31 keep self and the delete flags across the calls (callee-saved; restored at the end) */
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flags;
    /* a null self is a no-op; otherwise: install this class vtable, run the base destructor, free on request */
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjFlyCom);
        guest_call(ctx, PSO3_TObjFieldBase_Unregister, self);
        guest_call(ctx, PSO3_TObj_FreeBuffers9C, self);
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        /* delete flag: only free the memory when the object was heap-allocated by the caller */
        if ((s16)delete_flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* a destructor returns self */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
