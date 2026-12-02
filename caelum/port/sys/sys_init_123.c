/* Hot-function batch123 (2026-11-27 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch123.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/* ---- Names for object fields, stack slots and constants (names only; values unchanged) ---- */
enum {
    OBJ_VTABLE = 0x18,              /* TObject-style objects keep their vtable pointer here */
    CTORA_ARG5 = 0x1C,              /* TObject_CtorWithPositionA: stored arg5 */
    CTORA_POS = 0x20,               /* Vec3 position (+0x20..+0x28) */
    CTORA_POS_Y = 0x24,
    CTORA_POS_Z = 0x28,
    CTORA_SCALE = 0x2C,             /* f1 argument */
    CTORA_ARG6 = 0x30,
};
enum {
    THUNK19_ARG5 = 0x1C, THUNK19_FLAG = 0x20, THUNK19_ARG6 = 0x24, THUNK19_ARG7 = 0x28,
    THUNK19_RECORD = 0x2C,          /* 0x18-byte record cleared by Record_Clear18B */
    THUNK19_FIELD44 = 0x44,
};
enum { ALT_ITEM = 0x24, ALT_CLEAR_FIRST = 0x28, ALT_CLEAR_LOOP = 0x2C, ALT_CLEAR_LAST = 0x3C };
enum { ARRAY200_FIRST_SLOT = 0x1C, ARRAY200_SLOTS = 0x200 };
enum { SUB6X3B_STK_RECORD = 8, SUB6X3B_STK_SLOT = 0xA, PLAYER_STATE_FLAGS = 0x4AC };
enum { FLOAT3C_VALUE = 0x3C };
enum { REC18_WORD4 = 0x10, REC18_WORD5 = 0x14 };   /* Record_Clear18B: words 4 and 5 */
enum {
    PRIO_SLOT_KEPT_COUNT = 0x4, PRIO_SLOT_BUFFER = 0x14, PRIO_ENTRY_SIZE = 0x48, PRIO_SLOT_STRIDE = 0x18,   /* as in sys/str.c */
    PRIO_ENTRY_LIST = 0x10, PRIO_RECORD_SIZE = 0x44, PRIO_OUT_SIZE = 0x8,   /* as in sys/obj_cmmain_menu.c */
};
enum { WAVE_POS = 0x4, WAVE_POS_Y = 0x8, WAVE_POS_Z = 0xC, WAVE_AGE = 0x10, WAVE_RING_RADIUS = 0x14, WAVE_RING_WIDTH = 0x18 };   /* TWaveEmitter, as in sys/object_109.c */
enum { SRV_SESSIONS = 0xE00 };                  /* card server: 4 pointers to PlayerSession (as in render/zz_modkit_battlestart.c) */
enum { ANIMTHUNK_COUNTER = 0x1C };              /* frame counter incremented by TAdPlyPltAnimCtrlGC_IsAnimating_Thunk */
enum { WINSUB_MENU = 0x20, WINSUB_MENU_PARENT = 0x1C, WINSUB_ITEM_ID = 0x21 };
enum { RELCHUNK_LOADED = 0x14, RELCHUNK_ERR_NO_FILE = 3 };
enum {
    KFI_VTABLE = OBJ_VTABLE, KFI_INT_ARG = 0x70, KFI_LINK_A = 0x74, KFI_LINK_B = 0x78, KFI_BYTE_6C = 0x6C,
    KFI_F0 = 0x2C, KFI_F1 = 0x30, KFI_F2 = 0x34, KFI_F3 = 0x38,
    KFI_STK_HI0 = 8, KFI_STK_LO0 = 0xC, KFI_STK_HI1 = 0x10, KFI_STK_LO1 = 0x14,   /* int-to-double scratch pairs */
};
#define F32_100 CONST_POOL_BELOW(0x6894)          /* f32 100.0: limit tested by Object_TestFloat3c */
#define F32_1_OVER_256 CONST_POOL_BELOW(0x4A98)   /* f32 0.00390625 (1/256) */
#define F32_ZERO_4A9C CONST_POOL_BELOW(0x4A9C)    /* f32 0.0 */
#define F32_4_5 CONST_POOL_BELOW(0x3904)          /* f32 4.5: animation-counter threshold */
#define F32_ZERO_3558 G_POOL_F32_0_0    /* f32 0.0: zero position */
#define F32_ZERO_4868 CONST_POOL_BELOW(0x4868)    /* f32 0.0 */
#define F32_500 CONST_POOL_BELOW(0x4814)          /* f32 500.0 */
#define F32_1_OVER_32768 CONST_POOL_BELOW(0x4864) /* f32 3.0517578125e-05 (2^-15): scales the random int */
#define F32_200 CONST_POOL_BELOW(0x4810)          /* f32 200.0 */
#define F32_120 CONST_POOL_BELOW(0x4824)          /* f32 120.0 */
#define F32_60 CONST_POOL_BELOW(0x4818)           /* f32 60.0 */
#define F32_ANGLE_PER_DEGREE CONST_POOL_BELOW(0x4840) /* f32 182.0444 (65536/360): degrees to angle units */
#define RAND_TWO52_HI 0x43300000u                 /* high word of the 2^52 int-to-double bias */
enum {
    CARDWHEEL_COUNT_ALL = 0x9C, CARDWHEEL_COUNT_LOW = 0xA0, CARDWHEEL_COUNT_HIGH = 0xA4,   /* used-rank counters (first 12 ranks / the rest / all) */
    CARDWHEEL_DECK_HANDLE = 0xD4, CARDWHEEL_MODE_FLAGS = 0xAD4,
    CARDWHEEL_RANK_TABLE = 0x16C, CARDWHEEL_RANK_COUNT = 0x16E,   /* 0x18 rank lists, 0x64 bytes each; halfword count at +2 of each */
    CARDWHEEL_ENTRY_FLAG = 0x6C,    /* per-entry global-flag index in the ComDeck table */
    CARDWHEEL_ENTRY_STRIDE = 0x70,
};
enum { SPEECHQ_COUNT = 0x50, SPEECHQ_CAPACITY = 10, SPEECH_COUNTERS = 0x80, SPEECH_QUEUE = 0x1C };
#define COMDECK_COUNT CONST_POOL_BELOW(0x3268)    /* s32 180: number of ComDeck entries */

/** 8002E810 PSO3_DebugModules_InitAll (21 instructions). Walks the 15-entry table of 12-byte records at 0x80435B40 and calls every non-null function pointer stored at offset 0. */
void port_DebugModules_InitAll(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    u32 r3 = 0x80430000u;                       /* lis r3, -0x7fbd (stays in r3 until a callee returns) */
    u32 entry = G_PTR_DBG_MOD_SET_EDITOR_INIT;                    /* lis -0x7fbd; addi 0x5b40 */
    for (u32 left = 0xF; left > 0; left--, entry += 0xC) {
        const u32 fn = g_u32(ctx, entry);
        ctx->gpr[12] = fn;
        if (fn != 0) {
            ctx->ctr = fn;
            r3 = guest_call(ctx, fn, r3);
        }
    }
    ctx->gpr[3] = r3;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80059054 PSO3_DbgMod_SetEditorInit (25 instructions). Allocates the 0x4400-byte editor table (256 records of 0x44 bytes), zeroes it and sets the first halfword of every record to 0xFFFF. */
void port_DbgMod_SetEditorInit(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_DBGMOD_EDITOR_TABLE, 0);
    const u32 table = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x4400);
    g_w32(ctx, G_DBGMOD_EDITOR_TABLE, table);
    if (table != 0) {
        guest_call(ctx, SDK_memset, table, 0, 0x4400);
        u32 offset = 0;
        for (int i = 0; i < 0x100; i++) {
            g_w16(ctx, g_u32(ctx, G_DBGMOD_EDITOR_TABLE) + offset, 0xFFFF);
            offset += 0x44;
        }
        ctx->gpr[3] = offset;
        ctx->gpr[4] = g_u32(ctx, G_DBGMOD_EDITOR_TABLE);
        ctx->gpr[5] = 0xFFFFFFFFu;
    }
    port_frame_leave(ctx, 0x10);
}

/** 8006A73C PSO3_Object_CtorThunk19 (29 instructions). Constructs a TObject subclass: base ctor(self, arg4), sets vtable
 *  0x8043EB44 (lis -0x7fbc; addi -0x14bc), stores args 5-7 at +0x1c/+0x24/+0x28, clears the record at +0x2c, flags +0x20 = 1,
 *  +0x44 = 0. Returns self. */
void port_Object_CtorThunk19(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = arg5;
    ctx->gpr[30] = arg6;
    ctx->gpr[31] = arg7;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);            /* PSO3_TObject_Ctor(self, parent) */
    g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TCARDTEXLOADTASK);                /* lis -0x7fbc; addi -0x14bc: vtable */
    /* store the three ctor arguments, clear the record, then mark the object ready */
    g_w32(ctx, self + THUNK19_ARG5, arg5);
    g_w32(ctx, self + THUNK19_FLAG, 0);
    g_w32(ctx, self + THUNK19_ARG6, arg6);
    g_w32(ctx, self + THUNK19_ARG7, arg7);
    guest_call(ctx, PSO3_Record_Clear18B, self + THUNK19_RECORD);
    g_w32(ctx, self + THUNK19_FLAG, 1);
    g_w32(ctx, self + THUNK19_FIELD44, 0);
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8006A7B0 PSO3_Record_Clear18B (11 instructions). Clears the 0x18-byte record at r3: words 0..3 then words 4 and 5. */
void port_Record_Clear18B(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    for (u32 off = 0; off < 0x10; off += 4) g_w32(ctx, rec + off, 0);
    g_w32(ctx, rec + REC18_WORD4, 0);
    g_w32(ctx, rec + REC18_WORD5, 0);
    ctx->gpr[4] = 0x10;
    ctx->gpr[5] = 0;
    ctx->gpr[0] = 0;
}

/** 8006A908 PSO3_Flags_AndNotViaThunkAlt (28 instructions). If `item` (r4) is non-zero and Flags_AndNotViaThunk(self, flagArg) returns 1, stores item at +0x24 and clears the words +0x28..+0x3C. Returns r3 as the original leaves it (self when item==0, the callee result, or 16 after the clear loop). */
void port_Flags_AndNotViaThunkAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], item = ctx->gpr[4], flagArg = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = item;
    ctx->gpr[30] = self;
    if (item != 0) {
        if (guest_call(ctx, PSO3_Flags_AndNotViaThunk, self, flagArg) == 1) {
            g_w32(ctx, self + ALT_ITEM, item);
            g_w32(ctx, self + ALT_CLEAR_FIRST, 0);
            for (u32 i = 0; i < 4; i++) g_w32(ctx, self + ALT_CLEAR_LOOP + 4 * i, 0);   /* +0x2C..+0x38 */
            g_w32(ctx, self + ALT_CLEAR_LAST, 0);
            ctx->gpr[3] = 16;                                                  /* loop counter register left in r3 */
        }
    } else {
        ctx->gpr[3] = self;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006AB90 PSO3_Flags_AndNotViaThunkAlt2 (17 instructions). If r4 (value) is non-zero, calls Flags_AndNotViaThunk(self, r5) and when that returns 1 stores the value at self+0x24. */
void port_Flags_AndNotViaThunkAlt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], value = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = value;
    ctx->gpr[30] = self;
    if (value != 0) {
        if ((s32)guest_call(ctx, PSO3_Flags_AndNotViaThunk, self, arg5) == 1) g_w32(ctx, self + ALT_ITEM, value);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009E3D8 PSO3_ByteSwap16At2_Thunk27 (8 instructions). Thunk: byte-swaps the 16-bit value at self + 2 (via PSO3_ByteSwap16AtPlus2); returns the callee's r3. */
void port_ByteSwap16At2_Thunk27(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    port_frame_leave(ctx, 0x10);
}

/** 8009E460 PSO3_SysInit_ChrCrBufferBCond_Init (11 instructions). Runs PSO3_SysInit_ChrCrBufferB_Init only when the small-data word at -0x440c(r13) equals 2. */
void port_SysInit_ChrCrBufferBCond_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[0] = g_u32(ctx, G_STORY_MODE_WORD_EZ);
    if ((s32)ctx->gpr[0] == 2) guest_call(ctx, PSO3_SysInit_ChrCrBufferB_Init);
    port_frame_leave(ctx, 0x10);
}

/** 8009E624 PSO3_Heap_AllocThunkB (15 instructions). Inserts (object + 0xac) of the second argument into the 0x200-slot array of the first argument (PSO3_Array200_Insert); returns the callee's r3. */
void port_Heap_AllocThunkB(CPUState* ctx) {
    const u32 self = ctx->gpr[3], object = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 entry = guest_call(ctx, PSO3_Object_GetAtAc, object);       /* PSO3_Object_GetAtAc: object + 0xac */
    guest_call(ctx, PSO3_Array200_Insert, self, entry);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009E660 PSO3_Array200_Insert (13 instructions). Stores r4 in the first empty (zero) slot of the 0x200-word array at self+0x1C and clears the slot after it; r3 ends as the slot address (or one past the array). */
void port_Array200_Insert(CPUState* ctx) {
    const u32 value = ctx->gpr[4];
    /* find the first empty slot */
    u32 slot = ctx->gpr[3] + ARRAY200_FIRST_SLOT;
    for (int i = 0; i < ARRAY200_SLOTS; i++) {
        const u32 cur = g_u32(ctx, slot);
        ctx->gpr[0] = cur;
        if (cur == 0) {
            g_w32(ctx, slot, value);
            g_w32(ctx, slot + 4, 0);
            ctx->gpr[0] = 0;
            ctx->gpr[3] = slot;
            return;
        }
        slot += 4;
    }
    ctx->gpr[3] = slot;
}

/** 800B0E34 PSO3_Object_SlotFindOrAlloc (27 instructions). Searches the 16-entry pointer table for the object (returns its index), else stores it in the first empty slot (returns that index); -1 when the table is full. */
void port_Object_SlotFindOrAlloc(CPUState* ctx) {
    const u32 object = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = object;
    u32 result = 0xFFFFFFFFu;                                      /* table full */
    for (u32 index = 0; index < 0x10; index++) {
        ctx->gpr[31] = index;
        const u32 slot = guest_call(ctx, PSO3_Table_GetPointer10, index);
        if (slot == object) { result = index; break; }
        if (slot == 0) {
            guest_call(ctx, PSO3_Table_SetPointer3, index, object);
            result = index;
            break;
        }
        ctx->gpr[31] = index + 1;
    }
    ctx->gpr[3] = result;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800C8E28 PSO3_SysInit_Buffer55e0_Init (17 instructions). Clears three globals, allocates a 0x10000-byte buffer into
 *  -0x55e0(r13) and zero-fills it. */
void port_SysInit_Buffer55e0_Init(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_MSG_LOG_FILL, 0);
    g_w32(ctx, SMALL_DATA(-0x55D8), 0);
    g_w32(ctx, SMALL_DATA(-0x55D4), 0);
    const u32 buf = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x10000);
    g_w32(ctx, G_MSG_LOG_BUFFER, buf);
    guest_call(ctx, SDK_memset, buf, 0, 0x10000);         /* memset(buf, 0, 0x10000) */
    port_frame_leave(ctx, 0x10);
}

/** 800DC0B0 PSO3_Object_NewAndAlloc (30 instructions). Lazily allocates three global objects: a 0x9000-byte buffer (r13-0x55B0), a 0x4800-byte buffer (r13-0x55AC) and a constructed 0x60-byte array (r13-0x55C8). */
void port_Object_NewAndAlloc(CPUState* ctx) {
    u32 r3 = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, G_CTRL_BLOCKS) == 0) {
        r3 = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x9000);          /* lis 1; addi -0x7000 = 0x00009000 */
        g_w32(ctx, G_CTRL_BLOCKS, r3);
    }
    if (g_u32(ctx, G_PLAYER_SAVE_TABLE) == 0) {
        r3 = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x4800);
        g_w32(ctx, G_PLAYER_SAVE_TABLE, r3);
    }
    if (g_u32(ctx, G_SLOT_OBJ_ARRAY_4X18) == 0) {
        r3 = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x60);
        u32 obj = r3;
        if (r3 != 0) {
            r3 = guest_call(ctx, PSO3_ConstructArray_Thunk22, r3);
            obj = r3;
        }
        g_w32(ctx, G_SLOT_OBJ_ARRAY_4X18, obj);
    }
    ctx->gpr[3] = r3;
    port_frame_leave(ctx, 0x10);
}

/** 800DC128 PSO3_ConstructArray_Thunk22 (18 instructions). Constructs a 4-element array of 0x18-byte objects at self+0
 *  (ctor 0x800DC170, dtor 0x800DC018), returns self. */
void port_ConstructArray_Thunk22(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, SDK___construct_array, self, PSO3_Bits32_ConstructArray /* lis -0x7ff2; addi -0x3e90 */, PSO3_Array4x4_Dtor /* lis -0x7ff2; addi -0x3fe8 */, 0x18, 4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EBFC8 PSO3_Sub6x3B_ClearStateFlags3E (32 instructions). Handles an incoming 6x3B-kind sub-command: builds the record on
 *  the stack, copies and byte-swaps the sub-header from `self`; if the target check passes, clears state flags on the
 *  player of that slot (+0x4AC) and refreshes the party HUD if its state is 1. */
void port_Sub6x3B_ClearStateFlags3E(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Record_InitKind3b, sp + SUB6X3B_STK_RECORD);                   /* Record_InitKind3b */
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeaderRet_Thunk18, sp + SUB6X3B_STK_RECORD, self);             /* CopySubHeaderRet_Thunk18 */
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSubHeader, sp + SUB6X3B_STK_RECORD);                   /* ByteSwapSubHeader */
    if (guest_call(ctx, PSO3_FieldObjTargetCheck_15, sp + SUB6X3B_STK_RECORD) != 0) {        /* FieldObjTargetCheck_15 */
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, sp + SUB6X3B_STK_SLOT));   /* TObjPlayer_GetBySlot */
        ctx->gpr[31] = player;
        if (player != 0) {
            guest_call(ctx, PSO3_Flags_AndNot_Thunk7, player + PLAYER_STATE_FLAGS);   /* Flags_AndNot_Thunk7 */
            if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, player) != 0)  /* TObjPlayer_IsState324Eq1 */
                guest_call(ctx, PSO3_TObjPlayer_PartyHud_Refresh);               /* TObjPlayer_PartyHud_Refresh */
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800EC8EC PSO3_Bits32_SetViaThunk6 (15 instructions). When PSO3_Object_TestFloat3c(self) is non-zero, calls PSO3_Bits32_Set_Thunk6(self); otherwise returns the test result (0). */
void port_Bits32_SetViaThunk6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_Object_TestFloat3c, self) != 0) guest_call(ctx, PSO3_Bits32_Set_Thunk6, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EC928 PSO3_Object_TestFloat3c (7 instructions). Returns 1 when the float at obj+0x3C is >= the constant at r2-0x6894
 *  (false for NaN), else 0. */
void port_Object_TestFloat3c(CPUState* ctx) {
    const float value = g_f32(ctx, ctx->gpr[3] + FLOAT3C_VALUE);
    const float limit = g_f32(ctx, F32_100);
    set_fpr(ctx, 1, value);
    set_fpr(ctx, 0, limit);
    ctx->gpr[3] = (value >= limit) ? 1 : 0;
}

/** 80111444 PSO3_SysInit_SubHeap5428_Init (25 instructions). Creates the sub-heap object (size 0x14, ctor(0x1000, 0x20))
 *  into -0x5428(r13) and zeroes the 18 words at 0x804A7B98. */
void port_SysInit_SubHeap5428_Init(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    u32 heap = guest_call(ctx, PSO3_SubHeap_NewThunk, 0x14);
    if (heap != 0) heap = guest_call(ctx, PSO3_SubHeap_Ctor, heap, 0x1000, 0x20);
    g_w32(ctx, G_FREE_TABLE_A_HEAP_8057CAF8, heap);
    for (u32 off = 0; off < 0x48; off += 4)
        g_w32(ctx, G_FREE_TABLE_A /* lis -0x7fb6; addi 0x7b98 */ + off, 0);
    ctx->gpr[3] = 0x48;
    port_frame_leave(ctx, 0x10);
}

/** 80121190 PSO3_SysInit_Table7e10_Init (21 instructions). Clears the 18-word table at 0x804A7E10, sets the small-data words -0x52d0(r13) = -1 and -0x52c8(r13) = 0, then runs PSO3_AreaEvt_LoadFileIfNotAborted. */
void port_SysInit_Table7e10_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 table = G_FREE_TABLE_B;                                 /* lis -0x7fb6; addi 0x7e10 */
    for (u32 i = 0; i < 0x12; i++) g_w32(ctx, table + i * 4, 0);
    ctx->gpr[4] = table;
    ctx->gpr[5] = 0;
    g_w32(ctx, G_TSETEVENT_SINGLETON, 0xFFFFFFFFu);
    g_w32(ctx, SMALL_DATA(-0x52c8), 0);
    ctx->gpr[3] = 0xFFFFFFFFu;
    ctx->gpr[0] = 0;
    guest_call(ctx, PSO3_AreaEvt_LoadFileIfNotAborted);
    port_frame_leave(ctx, 0x10);
}

/** 80121214 PSO3_SysInit_SubHeap52cc_Init (17 instructions). Allocates a 0x14-byte object, constructs it as a sub-heap (size 0x8000, align 0x20) and stores the pointer (or 0) in small-data -0x52CC. */
void port_SysInit_SubHeap52cc_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    u32 obj = guest_call(ctx, PSO3_SubHeap_NewThunk, 0x14);
    if (obj != 0) {
        obj = guest_call(ctx, PSO3_SubHeap_Ctor, obj, 0x8000 /* lis 1; addi -0x8000 */, 0x20);
    }
    ctx->gpr[0] = obj;
    g_w32(ctx, G_FREE_TABLE_B_HEAP_8057CC54, obj);
    port_frame_leave(ctx, 0x10);
}

/** 8012459C PSO3_Table_ResetTwoArrays (42 instructions). Zeroes the halfword at +2 of every 0x48-byte entry of the array at -0x524C(r13) (count at -0x5248(r13)), then of each of the 0x12 sub-tables at 0x804A7EE8 (stride 0x18: count at +4, array pointer at +0x14, 8-byte entries). Returns 1. */
void port_Table_ResetTwoArrays(CPUState* ctx) {
    if (g_u32(ctx, G_SD_SETENEMY_BUFFER) != 0) {
        for (s32 i = 0; i < g_s32(ctx, G_SD_SETENEMY_COUNT); i++) {
            g_w16(ctx, g_u32(ctx, G_SD_SETENEMY_BUFFER) + (u32)i * PRIO_ENTRY_SIZE + 2, 0);
        }
    }
    const u32 base = G_PRIO_ENTRIES; /* lis -0x7fb6; addi 0x7ee8 */
    for (u32 k = 0; k < 0x12; k++) {
        const u32 sub = base + k * PRIO_SLOT_STRIDE;
        if (g_u32(ctx, sub + PRIO_SLOT_BUFFER) != 0) {
            for (s32 j = 0; j < g_s32(ctx, sub + PRIO_SLOT_KEPT_COUNT); j++) {
                g_w16(ctx, g_u32(ctx, sub + PRIO_SLOT_BUFFER) + (u32)j * PRIO_OUT_SIZE + 2, 0);
            }
        }
    }
    ctx->gpr[3] = 1;
}

/** 80124644 PSO3_Table_ResetTwoArraysAlt (41 instructions). Zeroes the halfword at +2 of each 0x44-byte entry of the
 *  array at -0x5254(r13) (count -0x5250(r13)), then of every sub-array of the 18 records (0x18 bytes each) at 0x804A7EE8
 *  (count at +0, array pointer at +0x10, 8-byte entries). Returns 1. */
void port_Table_ResetTwoArraysAlt(CPUState* ctx) {
    if (g_u32(ctx, G_SD_SETOBJ_BUFFER) != 0) {
        u32 off = 0;
        for (s32 i = 0; i < (s32)g_u32(ctx, G_SD_SETOBJ_COUNT); i++, off += PRIO_RECORD_SIZE)
            g_w16(ctx, g_u32(ctx, G_SD_SETOBJ_BUFFER) + off + 2, 0);
    }
    for (u32 rec = 0; rec < 0x12; rec++) {
        const u32 base = G_PRIO_ENTRIES /* lis -0x7fb6; addi 0x7ee8 */ + rec * PRIO_SLOT_STRIDE;
        if (g_u32(ctx, base + PRIO_ENTRY_LIST) != 0) {
            u32 off = 0;
            for (s32 i = 0; i < (s32)g_u32(ctx, base); i++, off += PRIO_OUT_SIZE)
                g_w16(ctx, g_u32(ctx, base + PRIO_ENTRY_LIST) + off + 2, 0);
        }
    }
    ctx->gpr[3] = 1;
}

/** 8012A3AC PSO3_TMedicalCenterMes_ClearSlotsB (10 instructions). Clears the four words at 0x804A8288. Leaves 16 in r3. */
void port_TMedicalCenterMes_ClearSlotsB(CPUState* ctx) {
    const u32 base = G_MEDICAL_CENTER_MES_SLOTS; /* lis -0x7fb5; addi -0x7d78 */
    for (u32 i = 0; i < 4; i++) g_w32(ctx, base + 4 * i, 0);
    ctx->gpr[3] = 16;
}

/** 8012FB7C PSO3_SysInit_Slots8x0d0_Init (8 instructions). Calls List_ResetAll. */
void port_SysInit_Slots8x0d0_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_List_ResetAll);                           /* List_ResetAll */
    port_frame_leave(ctx, 0x10);
}

/** 80133410 PSO3_SysInit_Table4aa048_Init (12 instructions). Clears the 0x240-byte table at 0x804AA048. */
void port_SysInit_Table4aa048_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, SDK_memset, G_TSWITCH_FLAG_TABLE /* lis -0x7fb5; addi -0x5fb8 */, 0, 0x240);
    port_frame_leave(ctx, 0x10);
}

/** 8014D9E4 PSO3_SysInit_14d98c_Init (8 instructions). Calls PSO3_EnvSound_Reset. */
void port_SysInit_14d98c_Init(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_EnvSound_Reset);
    port_frame_leave(ctx, 0x10);
}

/** 80156FF4 PSO3_SysInit_ShortCut_Init (11 instructions). Runs the nop stub and WinSubHeap_Init, then clears the word at
 *  r13-0x4FC8. */
void port_SysInit_ShortCut_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Stub_Nop_BD);                           /* Stub_Nop_BD */
    guest_call(ctx, PSO3_SysInit_WinSubHeap_Init);                           /* SysInit_WinSubHeap_Init */
    ctx->gpr[0] = 0;
    g_w32(ctx, G_WINCTRL_INSTANCE, 0);
    port_frame_leave(ctx, 0x10);
}

/** 80194804 PSO3_TWindowSub_EnsureSingleItemMenu (34 instructions). f1 = layout arg, r3 = window, r4 = item arg, r5 = create arg. If the window has no menu (+0x20) creates one, adds the item (id 0x21), sets the flags and lays the entries out vertically with f1. */
void port_TWindowSub_EnsureSingleItemMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3], item = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->fpr[31] = ctx->fpr[1];
    ctx->gpr[30] = self;
    ctx->gpr[31] = item;
    const u32 menu0 = g_u32(ctx, self + WINSUB_MENU);
    ctx->gpr[3] = arg5;
    if (menu0 == 0) {
        const u32 menu = guest_call(ctx, PSO3_TWindowMenu_Create, arg5, 1, g_u32(ctx, self + WINSUB_MENU_PARENT));
        g_w32(ctx, self + WINSUB_MENU, menu);
        guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, self + WINSUB_MENU), item, WINSUB_ITEM_ID, 0);
        guest_call(ctx, PSO3_TWindowBase_SetFlag40, g_u32(ctx, self + WINSUB_MENU));
        guest_call(ctx, PSO3_TWindow_SetFlag74Bit7, g_u32(ctx, self + WINSUB_MENU));
        ctx->fpr[1] = ctx->fpr[31];
        guest_call(ctx, PSO3_TWindow_LayoutEntriesVertical, g_u32(ctx, self + WINSUB_MENU));
    }
    ctx->fpr[31] = saved_f31;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80194FF0 PSO3_RelChunkFile_Load (44 instructions). Loads a chunk file r4 into the object r3: query size, allocate the buffer, read everything, then set the base pointer, the data pointer and the name; sets the loaded flag (+0x14) and returns 1, or returns 0 (error code stored by the callees). */
void port_RelChunkFile_Load(CPUState* ctx) {
    const u32 self = ctx->gpr[3], file = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = file;
    u32 result;
    if (file == 0) {
        guest_call(ctx, PSO3_RelChunkFile_SetError, self, RELCHUNK_ERR_NO_FILE);             /* RelChunkFile_SetError(self, 3) */
        result = 0;
    } else if ((s32)guest_call(ctx, PSO3_RelChunkFile_QuerySize, self, file) == 0) {    /* QuerySize */
        result = 0;
    } else if ((s32)guest_call(ctx, PSO3_RelChunkFile_AllocBuffer, self) == 0) {          /* AllocBuffer */
        result = 0;
    } else if ((s32)guest_call(ctx, PSO3_RelChunkFile_ReadAll, self, file) == 0) {    /* ReadAll */
        result = 0;
    } else {
        guest_call(ctx, PSO3_Object_Copy8To0, self);                /* Object_Copy8To0 */
        guest_call(ctx, PSO3_ReadBE32_bViaThunk, self);                /* ReadBE32_bViaThunk */
        guest_call(ctx, PSO3_Str_OverwriteTrimmed, self, file);          /* Str_OverwriteTrimmed */
        g_w32(ctx, self + RELCHUNK_LOADED, 1);
        ctx->gpr[0] = 1;
        result = 1;
    }
    ctx->gpr[3] = result;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8019D898 PSO3_SysInit_PadAssign_Init (23 instructions). In scene 0xE with Global 4d80 == 1 sets the 7a98 global to the assigned-pad count; with 4d80 == 0 (or any other scene) runs CardBattle_InitObjects; other 4d80 values do nothing. */
void port_SysInit_PadAssign_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) != 0xE) {
        guest_call(ctx, PSO3_CardBattle_InitObjects);
    } else {
        const s32 mode = (s32)guest_call(ctx, PSO3_Global_Get4d80);
        if (mode == 1) {
            const u32 count = guest_call(ctx, PSO3_Pad_CountAssigned);
            guest_call(ctx, PSO3_Global_Set7a98_Thunk, count);
        } else if (mode == 0) {
            guest_call(ctx, PSO3_CardBattle_InitObjects);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 801A1C2C PSO3_SysInit_Slots2x1f0_Init (8 instructions). Calls Slots2x1f0_Reset. */
void port_SysInit_Slots2x1f0_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Slots2x1f0_Reset);
    port_frame_leave(ctx, 0x10);
}

/** 801CB160 PSO3_SysInit_1cb130_Init (8 instructions). Calls Global_ClearPair, which clears the two globals at r13-0x49E8 / r13-0x49E4. */
void port_SysInit_1cb130_Init(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Global_ClearPair);
    port_frame_leave(ctx, 0x10);
}

/** 801D2C4C PSO3_TKeyframeInterp_Dtor (35 instructions). Destructor: resets the vtable pointer (self+0x18), zeroes the non-zero words of the five-word table at 0x8046BBD4, runs TObject_Dtor and frees self when the delete flag (r4, signed 16-bit) is positive. Returns self. */
void port_TKeyframeInterp_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_TKEYFRAMEINTERP_VTABLE);              /* lis -0x7fb9; addi -0x4418 */
        /* clear the cached-controller pointer table */
        const u32 table = 0x8046BBD4u;                     /* lis -0x7fb9; addi -0x442c */
        for (u32 off = 0; off < 0x14; off += 4) {
            if (g_u32(ctx, table + off) != 0) g_w32(ctx, table + off, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);             /* TObject_Dtor(self, 0) */
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);   /* Heap_Free(self) */
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801D2CD8 PSO3_TObject_Ctor_Thunk (53 instructions). Constructs a TObject (self, parent), then sets its vtable (0x8046BBE8), the small-data class word, links -1/0, and four floats at +0x2c..+0x38 derived from the int argument r5 (stored at +0x70) with the constants at 0x80414008/0x80414020; byte +0x6c = 0xff. Returns self. */
void port_TObject_Ctor_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], value = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self;
    ctx->gpr[31] = value;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, parent, value);
    /* convert the int argument to float the way the game does: bias with 2^52, subtract, scale */
    const u32 biased = value ^ 0x80000000u;                        /* xoris r6,r31,0x8000 */
    const u32 table = 0x80414008u;                                 /* lis -0x7fbf; addi 0x4008 */
    const u32 bias = G_KFI_I2F_BIAS_SIGNED;                                  /* lis -0x7fbf; addi 0x4020 */
    g_w32(ctx, sp + KFI_STK_LO0, biased);
    g_w32(ctx, sp + KFI_STK_HI0, RAND_TWO52_HI);
    set_fpr(ctx, 5, read_f64(ctx, bias));                               /* lfd f5 */
    g_w32(ctx, self + OBJ_VTABLE, G_TKEYFRAMEINTERP_VTABLE);                          /* lis -0x7fb9; addi -0x4418 */
    ctx->gpr[7] = 0;
    ctx->gpr[8] = 0xFFFFFFFFu;
    set_fpr(ctx, 0, read_f64(ctx, sp + KFI_STK_HI0));
    const u32 klass = g_u32(ctx, SMALL_DATA(-0x71e8));
    g_w32(ctx, sp + KFI_STK_LO1, biased);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[5]));             /* fsubs */
    set_fpr(ctx, 4, g_f32(ctx, table + 4));
    g_w32(ctx, sp + KFI_STK_HI1, RAND_TWO52_HI);
    set_fpr(ctx, 1, (float)(ctx->fpr[0] * ctx->fpr[4]));             /* fmuls */
    set_fpr(ctx, 3, g_f32(ctx, F32_1_OVER_256));
    g_w32(ctx, self, klass);
    set_fpr(ctx, 0, read_f64(ctx, sp + KFI_STK_HI1));
    g_w32(ctx, self + KFI_LINK_B, 0xFFFFFFFFu);
    set_fpr(ctx, 2, (float)(ctx->fpr[1] * ctx->fpr[3]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[5]));
    set_fpr(ctx, 1, g_f32(ctx, table));
    g_w32(ctx, self + KFI_LINK_A, 0);
    set_fpr(ctx, 5, g_f32(ctx, F32_ZERO_4A9C));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[3]));
    fmadds_to_fpr(ctx, 0, 0, 4, 4);                                       /* fmadds f0 = f0*f4 + f4 */
    write_f32(ctx, self + KFI_F0, ctx->fpr[5]);
    write_f32(ctx, self + KFI_F1, ctx->fpr[2]);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[3]));
    write_f32(ctx, self + KFI_F2, ctx->fpr[1]);
    write_f32(ctx, self + KFI_F3, ctx->fpr[0]);
    g_w8(ctx, self + KFI_BYTE_6C, 0xFF);
    g_w32(ctx, self + KFI_INT_ARG, value);
    ctx->gpr[0] = 0xFF;
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801D2DAC PSO3_TAdPlyPltAnimCtrlGC_GetOrCreate (27 instructions). Returns the cached controller object for index
 *  `index` in the pointer table at 0x8046BBD4, creating it (0x7C bytes, ctor 0x801D2CD8(obj, arg, index)) on first use. */
void port_TAdPlyPltAnimCtrlGC_GetOrCreate(CPUState* ctx) {
    const u32 arg = ctx->gpr[3], index = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 table = 0x8046BBD4u;                          /* lis -0x7fb9; addi -0x442c */
    const u32 slot = table + (index << 2);
    ctx->gpr[29] = index;
    ctx->gpr[28] = arg;
    ctx->gpr[30] = index << 2;
    ctx->gpr[31] = table;
    if (g_u32(ctx, slot) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x7C);       /* Heap_Alloc */
        if (obj != 0)
            obj = guest_call(ctx, PSO3_TObject_Ctor_Thunk, obj, arg, index);   /* TObject_Ctor_Thunk */
        g_w32(ctx, slot, obj);
    }
    ctx->gpr[3] = g_u32(ctx, slot);
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801D6B30 PSO3_OperatorNew_Thunk (21 instructions). Allocates an 0x2000-byte block into -0x4960(r13) and a 0x40-byte
 *  table into -0x495c(r13), zeroing the table's 16 words. */
void port_OperatorNew_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    u32 r3 = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x2000);
    g_w32(ctx, G_SYS_BLOCK_2000, r3);
    r3 = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x40);
    g_w32(ctx, G_SYS_WORD_TABLE_16, r3);
    for (u32 off = 0; off < 0x40; off += 4) {
        r3 = g_u32(ctx, G_SYS_WORD_TABLE_16);
        g_w32(ctx, r3 + off, 0);
    }
    ctx->gpr[3] = r3;
    port_frame_leave(ctx, 0x10);
}

/** 801D6DA4 PSO3_SysAlloc_ThunkH (14 instructions). Allocates 0xB4 bytes and, if that succeeded, initialises them
 *  (PSO3_Array30_Init32xMinus1Self); stores the result (or 0) at -0x4954(r13). */
void port_SysAlloc_ThunkH(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    u32 r3 = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xB4);
    u32 r0 = r3;
    if (r3 != 0) {
        r3 = guest_call(ctx, PSO3_Array30_Init32xMinus1Self, r3);
        r0 = r3;
    }
    g_w32(ctx, G_FIELD_ITEM_LIST, r0);
    ctx->gpr[3] = r3;
    port_frame_leave(ctx, 0x10);
}

/** 801D72B0 PSO3_SysAlloc_ThunkG (14 instructions). Allocates 0xB4 bytes, initialises them with Array30_Init32xMinus1Self and stores the pointer (or 0) in small-data -0x4958. */
void port_SysAlloc_ThunkG(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xB4);
    if (obj != 0) obj = guest_call(ctx, PSO3_Array30_Init32xMinus1Self, obj);
    ctx->gpr[0] = obj;
    g_w32(ctx, G_GAME_MAG_FADE_STATE, obj);
    port_frame_leave(ctx, 0x10);
}

/** 801E1F88 PSO3_Obj_ApplyRandomYaw (86 instructions). Constructor-like initialiser: sets vtable (0x8046D394), a vector at +4..+0xC, a random integer at +0x10, a float at +0x14, a random float at +0x18, then rotates the vector at +4 around Y by a random angle (plus Global_Get164OrNull << 9) using the Ninja matrix stack. Returns self. */
void port_Obj_ApplyRandomYaw(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Vt8046d36c_Init, self);                    /* Vt8046d36c_Init */
    g_w32(ctx, self, G_WAVEEMITTER_VTABLE);                         /* lis -0x7fb9; addi -0x2c6c */
    set_fpr(ctx, 1, g_f32(ctx, F32_ZERO_4868));
    set_fpr(ctx, 0, g_f32(ctx, F32_500));
    write_f32(ctx, self + WAVE_POS, ctx->fpr[1]);
    write_f32(ctx, self + WAVE_POS_Y, ctx->fpr[1]);
    write_f32(ctx, self + WAVE_POS_Z, ctx->fpr[0]);

    /* random integer at +0x10 */
    u32 r = guest_call(ctx, SDK_rand) ^ 0x80000000u;
    g_w32(ctx, sp + 0xC, r);
    g_w32(ctx, sp + 8, RAND_TWO52_HI);
    ctx->gpr[3] = r;
    ctx->gpr[0] = RAND_TWO52_HI;
    ctx->gpr[4] = 0x80410000u;                             /* lis -0x7fbf */
    ctx->fpr[3] = read_f64(ctx, G_TWO52_BIAS);                 /* lfd 0x49f0(r4) */
    set_fpr(ctx, 2, g_f32(ctx, F32_1_OVER_32768));
    ctx->fpr[0] = read_f64(ctx, sp + 8);
    set_fpr(ctx, 1, g_f32(ctx, F32_200));
    set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[3]));
    set_fpr(ctx, 0, g_f32(ctx, F32_120));
    set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[3]));
    fmadds_to_fpr(ctx, 0, 1, 2, 0);
    {
        u64 bits;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &bits)) { union { u64 u; double d; } x = { bits }; ctx->fpr[0] = x.d; }
        union { double d; u64 u; } v = { ctx->fpr[0] };
        g_w32(ctx, sp + 0x10, (u32)(v.u >> 32));
        g_w32(ctx, sp + 0x14, (u32)v.u);
    }
    ctx->gpr[0] = g_u32(ctx, sp + 0x14);
    g_w32(ctx, self + WAVE_AGE, ctx->gpr[0]);
    write_f32(ctx, self + WAVE_RING_RADIUS, ctx->fpr[1]);

    /* random float at +0x18 */
    r = guest_call(ctx, SDK_rand) ^ 0x80000000u;
    g_w32(ctx, sp + 0x1C, r);
    g_w32(ctx, sp + 0x18, RAND_TWO52_HI);
    ctx->gpr[3] = r;
    ctx->gpr[0] = RAND_TWO52_HI;
    ctx->gpr[4] = 0x80410000u;
    ctx->fpr[3] = read_f64(ctx, G_TWO52_BIAS);
    set_fpr(ctx, 2, g_f32(ctx, F32_1_OVER_32768));
    ctx->fpr[0] = read_f64(ctx, sp + 0x18);
    set_fpr(ctx, 1, g_f32(ctx, G_WAVE_RAND_SCALE));
    set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[3]));
    set_fpr(ctx, 0, g_f32(ctx, G_WAVE_RAND_BASE));
    set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[3]));
    fmadds_to_fpr(ctx, 0, 1, 2, 0);
    write_f32(ctx, self + WAVE_RING_WIDTH, ctx->fpr[0]);

    /* yaw angle: (Global_Get164OrNull << 9) + random degrees converted to angle units */
    u32 yaw = guest_call(ctx, PSO3_Global_Get164OrNull_802296B8) << 9;           /* Global_Get164OrNull */
    ctx->gpr[30] = yaw;
    r = guest_call(ctx, SDK_rand) ^ 0x80000000u;
    g_w32(ctx, sp + 0x24, r);
    g_w32(ctx, sp + 0x20, RAND_TWO52_HI);
    ctx->gpr[3] = r;
    ctx->gpr[0] = RAND_TWO52_HI;
    ctx->gpr[4] = 0x80410000u;
    ctx->fpr[3] = read_f64(ctx, G_TWO52_BIAS);
    set_fpr(ctx, 2, g_f32(ctx, F32_1_OVER_32768));
    ctx->fpr[0] = read_f64(ctx, sp + 0x20);
    set_fpr(ctx, 1, g_f32(ctx, F32_60));
    set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[3]));
    set_fpr(ctx, 0, g_f32(ctx, F32_ANGLE_PER_DEGREE));
    set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[3]));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
    {
        u64 bits;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &bits)) { union { u64 u; double d; } x = { bits }; ctx->fpr[0] = x.d; }
        union { double d; u64 u; } v = { ctx->fpr[0] };
        g_w32(ctx, sp + 0x28, (u32)(v.u >> 32));
        g_w32(ctx, sp + 0x2C, (u32)v.u);
    }
    ctx->gpr[0] = g_u32(ctx, sp + 0x2C);
    yaw = ctx->gpr[0] + yaw;
    ctx->gpr[30] = yaw;

    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);                          /* Nj_PushMatrix */
    guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);                       /* Nj_UnitMatrix(0) */
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, yaw);                  /* Nj_RotateY(0, yaw) */
    guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, self + WAVE_POS, self + WAVE_POS);   /* Nj_CalcVector(0, vec, vec) */
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);                          /* Nj_PopMatrix */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 80242B0C PSO3_TQuadChildObject_Dtor (41 instructions). Destructor (self, flags): sets the vtable (0x8047B208), deletes the four child objects at self + 0xe00..0xe0c (virtual dtor with r4 = 1) and clears the slots, runs PSO3_TObject_Dtor(self, 0), frees self when (s16)flags > 0. Returns self; self == 0 does nothing. */
void port_TQuadChildObject_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    u32 old[6];
    for (int i = 0; i < 6; i++) old[i] = ctx->gpr[26 + i];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[26] = self;
    ctx->gpr[27] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_VT_SERVER);                      /* lis -0x7fb8; addi -0x4df8 */
        ctx->gpr[30] = 0;
        for (u32 i = 0; i < 4; i++) {
            const u32 slot = SRV_SESSIONS + i * 4;
            ctx->gpr[28] = i;
            ctx->gpr[29] = slot;
            ctx->gpr[31] = i * 4;
            const u32 child = g_u32(ctx, self + slot);
            if (child != 0) {
                const u32 method = g_u32(ctx, g_u32(ctx, child + OBJ_VTABLE) + 8);   /* vtable slot 2: deleting dtor */
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, child, 1);
                g_w32(ctx, self + slot, 0);
            }
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    for (int i = 0; i < 6; i++) ctx->gpr[26 + i] = old[i];
    port_frame_leave(ctx, 0x20);
}

/** 8028C640 PSO3_CardWheel_ResetAndRank (93 instructions). Clears the counters (+0x9C, +0xA0, +0xA4) and the 0x960-byte rank table at +0x16C, adds every valid deck entry of the table at 0x80425360 (stride 0x70) to its rank list (stride 0x64), then counts the used ranks (first 12 -> +0xA0, the rest -> +0xA4, all -> +0x9C). r3 is left as 0x960. */
void port_CardWheel_ResetAndRank(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    ctx->gpr[31] = self;
    g_w32(ctx, self + CARDWHEEL_COUNT_LOW, 0);
    g_w32(ctx, self + CARDWHEEL_COUNT_HIGH, 0);
    g_w32(ctx, self + CARDWHEEL_COUNT_ALL, 0);
    guest_call(ctx, SDK_memset, self + CARDWHEEL_RANK_TABLE, 0, 0x960);
    /* add every valid deck entry to the rank list of its id */
    const s32 entryCount = g_s32(ctx, COMDECK_COUNT);
    const u32 table = G_COMDECK_TABLE; /* lis -0x7fbe; addi 0x5360 */
    ctx->gpr[29] = (u32)entryCount;
    ctx->gpr[28] = table;
    for (s32 i = 0; i < entryCount; i++) {
        const u32 entry = table + (u32)i * CARDWHEEL_ENTRY_STRIDE;
        ctx->gpr[26] = (u32)i;
        ctx->gpr[30] = (u32)i * CARDWHEEL_ENTRY_STRIDE;
        ctx->gpr[27] = entry;
        const u32 id = guest_call(ctx, PSO3_Object_GetSignedHalf4C, entry);
        ctx->gpr[25] = id;
        u32 flags = guest_call(ctx, PSO3_Deck_Validate_Thunk, g_u32(ctx, self + CARDWHEEL_DECK_HANDLE), 1, entry + 4, 0x1F, 0, 0);
        ctx->gpr[27] = flags;
        const u32 testFlag = guest_call(ctx, PSO3_GlobalFlag_TestBool_Thunk, g_u32(ctx, entry + CARDWHEEL_ENTRY_FLAG));
        int proceed;
        if (testFlag != 0 && (flags & 0x00100000u) == 0) proceed = 1;
        else proceed = (g_u32(ctx, self + CARDWHEEL_MODE_FLAGS) & 3) != 0;
        if (!proceed) continue;
        const s32 rank = (s32)guest_call(ctx, PSO3_CardWheel_FindRank, id, 0x18);
        if (rank == -1) continue;
        if (g_u32(ctx, self + CARDWHEEL_MODE_FLAGS) & 2) { flags = 0; ctx->gpr[27] = 0; }
        guest_call(ctx, PSO3_List_AppendTriple, self + (u32)(rank * 0x64 + CARDWHEEL_RANK_TABLE), id, (u32)i, flags);
    }
    ctx->gpr[26] = (u32)entryCount > 0 ? (u32)entryCount : 0;
    /* count the used ranks: the first 12 go to the low counter, the rest to the high one */
    u32 used = 0;
    for (u32 r = 0; r < 0x18; r++) {
        const s32 count = g_s16(ctx, self + CARDWHEEL_RANK_COUNT + r * 0x64);
        if (count > 0) {
            if ((s32)used < 0xC) {
                g_w32(ctx, self + CARDWHEEL_COUNT_LOW, g_u32(ctx, self + CARDWHEEL_COUNT_LOW) + 1);
                g_w32(ctx, self + CARDWHEEL_COUNT_ALL, g_u32(ctx, self + CARDWHEEL_COUNT_ALL) + 1);
            } else {
                g_w32(ctx, self + CARDWHEEL_COUNT_HIGH, g_u32(ctx, self + CARDWHEEL_COUNT_HIGH) + 1);
                g_w32(ctx, self + CARDWHEEL_COUNT_ALL, g_u32(ctx, self + CARDWHEEL_COUNT_ALL) + 1);
            }
        }
        used++;
    }
    ctx->gpr[3] = 0x18 * 0x64;
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802A0C88 PSO3_Mem_MoveThunk2 (19 instructions). Copies two 0x28-byte blocks: 0x8047FD04 -> 0x804F2548 and
 *  0x8047FD2C -> 0x804F2570 (memmove). */
void port_Mem_MoveThunk2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, SDK_memmove, G_THRESHOLD_TABLE /* lis -0x7fb1; addi 0x2548 */, G_THRESHOLD_TABLE_INIT /* lis -0x7fb8; addi -0x2fc */, 0x28);
    guest_call(ctx, SDK_memmove, G_RANK_TABLE /* lis -0x7fb1; addi 0x2570 */, G_TABLE_804F2570_INIT /* lis -0x7fb8; addi -0x2d4 */, 0x28);
    port_frame_leave(ctx, 0x10);
}

/** 802ADAB4 PSO3_TAdPlyPltAnimCtrlGC_IsAnimating_Thunk (32 instructions). Increments the counter at self + 0x1c; when it (as a float) exceeds the constant at -0x3904(r2) and a global at -0x4990(r13) exists and PSO3_TAdPlyPltAnimCtrlGC_IsAnimating(global) is 0, copies self + 0x28 into self + 0x20. */
void port_TAdPlyPltAnimCtrlGC_IsAnimating_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    set_fpr(ctx, 0, g_f32(ctx, F32_4_5));
    ctx->gpr[31] = self;
    const u32 count = g_u32(ctx, self + ANIMTHUNK_COUNTER) + 1;
    g_w32(ctx, sp + 8, RAND_TWO52_HI);
    set_fpr(ctx, 2, read_f64(ctx, G_ANIM_CTRL_I2D_MAGIC));                        /* lis -0x7fbe; lfd -0xa68 */
    g_w32(ctx, self + ANIMTHUNK_COUNTER, count);
    g_w32(ctx, sp + 0xC, count ^ 0x80000000u);
    ctx->gpr[0] = count ^ 0x80000000u;
    ctx->gpr[4] = count;
    ctx->gpr[3] = 0x80420000u;
    set_fpr(ctx, 1, read_f64(ctx, sp + 8));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
    /* once the counter passes the threshold and the controller is idle, copy +0x28 into +0x20 */
    if (ctx->fpr[1] > ctx->fpr[0]) {
        const u32 global = guest_call(ctx, PSO3_Global_Get4990);
        if (global != 0) {
            if ((s32)guest_call(ctx, PSO3_TAdPlyPltAnimCtrlGC_IsAnimating, global) == 0)
                g_w32(ctx, self + 0x20, g_u32(ctx, self + 0x28));
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802D1328 PSO3_TObject_CtorWithPositionA (36 instructions). Constructor: TObject_Ctor(self, parent), then vtable
 *  0x80481458, +0x1C = arg5, +0x30 = arg6, position (+0x20..0x28) copied from the vector in arg7 or zeroed, +0x2C = f1.
 *  Returns self. */
void port_TObject_CtorWithPositionA(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], vec = ctx->gpr[7];
    const double f1 = ctx->fpr[1];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31], saved_ps1_f31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    {   /* stfd f31, 0x20(r1); psq_st f31, 0x28(r1) */
        union { double d; u64 u; } b = { saved_f31 };
        g_w32(ctx, sp + 0x20, (u32)(b.u >> 32));
        g_w32(ctx, sp + 0x24, (u32)b.u);
        union { float f; u32 u; } p0 = { (float)saved_f31 }, p1 = { (float)saved_ps1_f31 };
        g_w32(ctx, sp + 0x28, p0.u);
        g_w32(ctx, sp + 0x2C, p1.u);
    }
    ctx->fpr[31] = f1;
    ctx->gpr[28] = self;
    ctx->gpr[29] = arg5;
    ctx->gpr[30] = arg6;
    ctx->gpr[31] = vec;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, parent);             /* TObject_Ctor(self, parent) */
    g_w32(ctx, self + OBJ_VTABLE, G_POSITIONALSE_VTABLE /* lis -0x7fb8; addi 0x1458 */);
    g_w32(ctx, self + CTORA_ARG5, arg5);
    g_w32(ctx, self + CTORA_ARG6, arg6);
    /* position: copy the caller's vector, or zero it */
    if (vec != 0) {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CTORA_POS, vec);     /* Vec3_Copy */
    } else {
        const float zero = g_f32(ctx, F32_ZERO_3558);
        set_fpr(ctx, 0, zero);
        write_f32(ctx, self + CTORA_POS_Z, zero);
        write_f32(ctx, self + CTORA_POS_Y, zero);
        write_f32(ctx, self + CTORA_POS, zero);
    }
    write_f32(ctx, self + CTORA_SCALE, f1);
    ctx->gpr[3] = self;
    ctx->fpr[31] = saved_f31;
    ctx->ps1[31] = (double)(float)saved_ps1_f31;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802EA518 PSO3_SysInit_Table64b8_Init (10 instructions). Zeroes the 12 words at 0x804F64B8. Leaf. */
void port_SysInit_Table64b8_Init(CPUState* ctx) {
    for (u32 off = 0; off < 0x30; off += 4)
        g_w32(ctx, G_PLAYER_BATTLE_CTX_ARRAY /* lis -0x7fb1; addi 0x64b8 */ + off, 0);
    ctx->gpr[3] = 0x30;
}

/** 802F190C PSO3_Speech_PickLine (45 instructions). Picks a speech line for request (self, req): req->s16[0] must be 0..3 and req->s32[4] 0..12, else returns the small-data word -0x3ba8(r13); otherwise uses PSO3_MapMsg_PickLine when the CPU group index is >= 0, the map has dialogue and the word at -0x3b9c(r13) is 0, else PSO3_AITalk_PickLine. */
void port_Speech_PickLine(CPUState* ctx) {
    const u32 self = ctx->gpr[3], req = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    ctx->gpr[30] = req;
    const s32 group = g_s16(ctx, req);
    ctx->gpr[3] = (u32)group;
    ctx->gpr[0] = (u32)group;
    if (group < 0 || group >= 4) {
        ctx->gpr[3] = g_u32(ctx, G_SPEECH_NO_LINE_RESULT);
    } else {
        const s32 slot = g_s32(ctx, req + 4);
        ctx->gpr[0] = (u32)slot;
        if (slot < 0 || slot >= 0xD) {
            ctx->gpr[3] = g_u32(ctx, G_SPEECH_NO_LINE_RESULT);
        } else {
            const u32 index = guest_call(ctx, PSO3_Map_CpuGroupIndex, (u32)group);
            const u32 valid = ((index >> 31) ^ 1) & 0xFF;
            ctx->gpr[31] = valid;
            const u32 hasDialogue = guest_call(ctx, PSO3_MapMsg_HasAnyDialogue, self);
            if (valid != 0 && hasDialogue != 0 && g_u32(ctx, G_AITALK_SCENARIO_DATA) == 0)
                guest_call(ctx, PSO3_MapMsg_PickLine, self, req);
            else
                guest_call(ctx, PSO3_AITalk_PickLine, self, req);
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802F1DEC PSO3_Speech_Raise (21 instructions). r3 = speech id (halfword), r4 = parameter. If the speech object (-0x3BA4(r13)) exists and its per-id counter at +0x80+id*4 is not positive, pushes the (id, param) pair onto its queue (+0x1C). */
void port_Speech_Raise(CPUState* ctx) {
    const u32 id = ctx->gpr[3], param = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, G_TALKCTX_INSTANCE);
    ctx->gpr[5] = obj;
    if (obj != 0) {
        g_w16(ctx, sp + 8, id);
        g_w32(ctx, sp + 0xC, param);
        const u32 slot = obj + (u32)((s32)(s16)id * 4);
        ctx->gpr[3] = slot;
        if (g_s32(ctx, slot + SPEECH_COUNTERS) <= 0) {
            guest_call(ctx, PSO3_SpeechQueue_Push, obj + SPEECH_QUEUE, sp + 8);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 802F2070 PSO3_SpeechQueue_Push (22 instructions). Appends the 6-byte record at r4 to the queue (8-byte entries from self, count at self + 0x50, max 10). Returns 1 when pushed, 0 when the queue is full. */
void port_SpeechQueue_Push(CPUState* ctx) {
    const u32 self = ctx->gpr[3], record = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const s32 count = g_s32(ctx, self + SPEECHQ_COUNT);
    ctx->gpr[0] = (u32)count;
    if (count >= SPEECHQ_CAPACITY) {
        ctx->gpr[3] = 0;
    } else {
        guest_call(ctx, PSO3_Struct_Copy6B, self + ((u32)count << 3), record);
        const u32 now = g_u32(ctx, self + SPEECHQ_COUNT);
        ctx->gpr[4] = now;
        ctx->gpr[3] = 1;
        ctx->gpr[0] = now + 1;
        g_w32(ctx, self + SPEECHQ_COUNT, now + 1);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
