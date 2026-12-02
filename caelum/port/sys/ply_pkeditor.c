/* Batch69 readable ports: constructors, clamped byte setters, byte swaps, state helpers (temp/audit_1108/b69) (pso_ep3_ports_batch69.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/* Field offsets of the PK editor settings object (TPlyPKEditor): one byte per setting, each clamped by its setter. */
enum {
    PKEDIT_BYTE0 = 0x0,     /* on/off setting (0 or 1) */
    PKEDIT_BYTE1 = 0x1,     /* setting 0..2 */
    PKEDIT_BYTE2 = 0x2,     /* setting 0..3 */
    PKEDIT_BYTE3 = 0x3,     /* setting 0..1 */
    PKEDIT_BYTE4 = 0x4,     /* setting 0..2 */
    PKEDIT_BYTE5 = 0x5,     /* setting 0..1 */
    PKEDIT_BYTE6 = 0x6,     /* setting 0..1 */
    PKEDIT_BYTE7 = 0x7,     /* setting 0..2 */
    PKEDIT_BYTE8 = 0x8      /* setting 0..1 */
};

/* TObject layout shared by the constructors below. */
enum {
    OBJ_SUB = 0x4,          /* ptr: sub object (GetSubOrNull) */
    OBJ_VTABLE = 0x18       /* ptr: the object's vtable (set by each constructor) */
};

/* Magic-double trick for s32 -> float: high word 0x43300000 paired with (x ^ 0x80000000) builds 2^52 + 2^31 + x. */
#define MAGIC_DOUBLE_HI 0x43300000u
#define MAGIC_DOUBLE_SIGN_FLIP 0x80000000u
#define MAGIC_DOUBLE_CONST G_MAGIC_DOUBLE_CONST  /* f64 2^52 + 2^31 (high word 0x43300000, low 0x80000000) */

/* Stack slots of the magic-double conversion (sp + 8: f64 high word, sp + 0xC: low word). */
enum {
    STK_MAGIC_HI = 8,
    STK_MAGIC_LO = 0xC,
    STK_COPY_0 = 8,         /* ShortCut_Invoke: 12-byte copy on the stack */
    STK_COPY_4 = 0xC,
    STK_COPY_8 = 0x10
};

/* Character visual (same name as obj_field_base.c). */
enum { VISUAL_FLAGS = 0x32 };

/* Number of loop iterations / table sizes. */
#define TENSLOTS_COUNT 10       /* Struct_InitTenSlots: number of 4-byte slots */
#define STRSLOT_COUNT 10        /* Str_Copy_Thunk5: number of 0x40-byte string slots */
#define PROCESS19_COUNT 0x13    /* List_Process19: number of entries */

enum {
    TADTIME_FLAGS = 0x44,       /* u32 flags (bit 1: operation in progress) */
    TADTIME_CLEAR_60 = 0x60     /* u32 cleared before state 0x18 */
};

/* MemPool fields (named in readability round 3). */
enum {
    POOLNODE_SIZE = 0xC,   /* u32 size of the node's block; 0 = node unused */
};

/** 8001A52C PSO3_List_FindFreeNode (17 instructions). Scan nodes (stride 0x10, from +0x10) for one whose +0xC word is 0; return node or 0. */
void port_List_FindFreeNode(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 base = g_u32(ctx, self);
    if (base == 0) { ctx->gpr[3] = 0; return; }
    const u32 count = g_u32(ctx, self + 4);
    if (count <= 1) { ctx->gpr[3] = 0; return; }
    u32 off = 0x10;
    for (u32 n = count - 1; n != 0; n--) {
        const u32 node = base + off;
        if (g_u32(ctx, node + POOLNODE_SIZE) == 0) { ctx->gpr[3] = node; return; }
        off += 0x10;
    }
    ctx->gpr[3] = 0;
}

/** 80031398 PSO3_SysInit_Sub21Cam_Term (17 instructions). Releases and frees the camera texture pointer in small data. */
void port_SysInit_Sub21Cam_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 tex = g_u32(ctx, G_SUB21_CAM_TEXTURE);
    ctx->gpr[3] = tex;
    if (tex) guest_call(ctx, PSO3_Nj_ReleaseTexture_Thunk8, tex);
    tex = g_u32(ctx, G_SUB21_CAM_TEXTURE);
    ctx->gpr[3] = tex;
    if (tex) {
        guest_call(ctx, PSO3_SysFree_8002C634, tex);
        ctx->gpr[0] = 0;
        g_w32(ctx, G_SUB21_CAM_TEXTURE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800313DC PSO3_SysInit_Sub21Cam_Init (18 instructions). Clear cam slot; if current sub-scene is 0x21 allocate 0x28 bytes, store it and init. */
void port_SysInit_Sub21Cam_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_SUB21_CAM_TEXTURE, 0);
    ctx->gpr[3] = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    if ((s32)ctx->gpr[3] == 0x21) {
        const u32 mem = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x28);
        g_w32(ctx, G_SUB21_CAM_TEXTURE, mem);
        if (mem != 0) guest_call(ctx, PSO3_Nj_SetTextureInfoAndName, mem);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800315B4 PSO3_Object_CtorThunk9 (17 instructions). Calls TObject ctor, then sets vtable-like ptr at +0x18 and stores arg5 at +0x1C; returns self. */
void port_Object_CtorThunk9(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, G_VTBL_SCREEN_CAPTURE /* lis -0x7fbd; addi 0x6174 */);
    g_w32(ctx, self + 0x1C, arg5);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8004B628 PSO3_Object_CtorThunk23 (18 instructions). TObject ctor, sets vtable, global instance and clears +0x24. */
void port_Object_CtorThunk23(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, G_FADE_VTABLE /* lis -0x7fbc; addi -0x70c8 */);
    g_w32(ctx, G_FADE_OBJECT_INSTANCE, self);
    g_w32(ctx, self + 0x24, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80069FFC PSO3_Record_GetByte5 (18 instructions). Returns byte at +5 if record kind pair valid and byte nonzero, else 1. */
void port_Record_GetByte5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_Record_IsValidKindPair, self) != 0) {
        const u32 b = g_u8(ctx, self + 5);
        ctx->gpr[3] = b;
        if (b == 0) ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 1;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8008C574 PSO3_Str_CompareThunk2 (19 instructions). Scans string for first '.', then strcmp(rest after it, arg4); -1 if no '.'. */
void port_Str_CompareThunk2(CPUState* ctx) {
    const u32 arg4 = ctx->gpr[4];
    u32 p = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    for (;;) {
        const u32 ch = g_u8(ctx, p);
        ctx->gpr[5] = ch;
        if ((s8)ch == 0) { ctx->gpr[3] = 0xFFFFFFFFu; break; }
        if ((s8)ch == 0x2E) {
            guest_call(ctx, SDK_strcmp, p + 1, arg4);
            break;
        }
        p++;
    }
    port_frame_leave(ctx, 0x10);
}

/* Vt80446c9c fields (named in readability round 3). */
enum {
    VT_FIELD_10 = 0x10,   /* vtable slot of the Vt80446c9c object (0x80446C9C) */
};

/** 8009AC98 PSO3_TMainCursor_Sub446c9c_Dtor (18 instructions). Sets vtable, frees self if flag > 0; returns self. */
void port_TMainCursor_Sub446c9c_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self) {
        g_w32(ctx, self + VT_FIELD_10, G_VTABLE_TMAINCURSOR_SUB /* lis -0x7fbc; addi 0x6c9c */);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8009D728 PSO3_TLockOnCursor_List446c90_Ctor (17 instructions). Calls base ctor, sets vtable 0x80446C90 at +8 and 0 at +4, returns self. */
void port_TLockOnCursor_List446c90_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Object_ProcessD, self);
    g_w32(ctx, self + 8, G_LOCKON_LIST_VTABLE /* lis -0x7fbc; addi 0x6c90 */);
    g_w32(ctx, self + 4, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800C0820 PSO3_SysInit_SinBoard_Term (19 instructions). Frees the board pointer in small data and releases the texture if set. */
void port_SysInit_SinBoard_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 p = g_u32(ctx, G_NJ_TEXMEM_BUF);
    if (p != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p);
        g_w32(ctx, G_NJ_TEXMEM_BUF, 0);
        const u32 r3 = G_SB_TEXLIST /* lis -0x7fb6; lwzu 0x244c */;
        const u32 r4 = g_u32(ctx, r3);
        ctx->gpr[3] = r3;
        ctx->gpr[4] = r4;
        if (g_u32(ctx, r4 + 8) != 0) guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, r3, r4);
    } else {
        ctx->gpr[3] = 0;
    }
    port_frame_leave(ctx, 0x10);
}

/** 800D376C PSO3_GetLevel (19 instructions). Clamps a level argument into [0, TObjPlayer_Return3E6()]. */
void port_GetLevel(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* clamp v into [0, max level] */
    s32 v = (s32)ctx->gpr[3];
    ctx->gpr[31] = (u32)v;
    if (v < 0) {
        v = 0;
        ctx->gpr[31] = 0;
    } else {
        const s32 max = (s32)guest_call(ctx, PSO3_TObjPlayer_Return3E6);
        if (v > max) {
            v = (s32)guest_call(ctx, PSO3_TObjPlayer_Return3E6);
            ctx->gpr[31] = (u32)v;
        }
    }
    ctx->gpr[3] = (u32)v;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DCC7C PSO3_Flags_AndNot_Thunk (17 instructions). Clears flag 1, sets object field to -1, stores global 0. */
void port_Flags_AndNot_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Flags_AndNot_8001967C, self, 1);
    guest_call(ctx, PSO3_Object_Set4E, self, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_Global_Store509cIfNot4, 0);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800E96A8 PSO3_Struct_InitTenSlots (19 instructions). Zero word 0, init ten 4-byte slots at +4 via 80085B30. */
void port_Struct_InitTenSlots(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 slot = self + 4;
    s32 i = 0;
    ctx->gpr[30] = slot;
    ctx->gpr[31] = 0;
    g_w32(ctx, self, 0);
    do {
        guest_call(ctx, PSO3_Struct_InitFFFF5, slot);
        i++;
        slot += 4;
        ctx->gpr[30] = slot;
        ctx->gpr[31] = (u32)i;
    } while (i < TENSLOTS_COUNT);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED628 PSO3_TPlyPKEditor_SetClampedByteAt8 (16 instructions). Stores byte at +8; value >= 2 replaced by stub (0). */
void port_TPlyPKEditor_SetClampedByteAt8(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 val = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((val & 0xFF) >= 2) {
        val = guest_call(ctx, PSO3_Stub_Return0_I, self, val);
    }
    g_w8(ctx, self + PKEDIT_BYTE8, (u8)val);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED668 PSO3_TPlyPKEditor_SetClampedByteAt7 (16 instructions). Stores byte at +7; value replaced by stub result if (value&0xFF) >= 3. */
void port_TPlyPKEditor_SetClampedByteAt7(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 val = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((val & 0xFFu) >= 3) {
        val = guest_call(ctx, PSO3_Stub_Return0_J, self);
    }
    g_w8(ctx, self + PKEDIT_BYTE7, val);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED6A8 PSO3_TPlyPKEditor_SetClampedByteAt6 (16 instructions). Stores byte at +6; value >= 2 is replaced by stub 0x800ED300 result. */
void port_TPlyPKEditor_SetClampedByteAt6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 val = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((val & 0xFF) >= 2) {
        val = guest_call(ctx, PSO3_Stub_Return0_K, self, val);
    }
    ctx->gpr[4] = val;
    g_w8(ctx, self + PKEDIT_BYTE6, (u8)val);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED6E8 PSO3_TPlyPKEditor_SetClampedByteAt5 (16 instructions). Stores byte at +5; value >= 2 is replaced by the stub (0). */
void port_TPlyPKEditor_SetClampedByteAt5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 value = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((value & 0xFFu) >= 2) {
        value = guest_call(ctx, PSO3_Stub_Return0_L, self, ctx->gpr[4]);
        ctx->gpr[4] = value;
    }
    g_w8(ctx, self + PKEDIT_BYTE5, value);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED728 PSO3_TPlyPKEditor_SetClampedByteAt4 (16 instructions). Stores byte at +4; value >= 3 replaced by stub (0). */
void port_TPlyPKEditor_SetClampedByteAt4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 val = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((val & 0xFF) >= 3) {
        val = guest_call(ctx, PSO3_Stub_Return0_M, self, val);
    }
    g_w8(ctx, self + PKEDIT_BYTE4, (u8)val);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED768 PSO3_TPlyPKEditor_SetClampedByteAt3 (16 instructions). Stores byte at +3; value replaced by stub result if (value&0xFF) >= 2. */
void port_TPlyPKEditor_SetClampedByteAt3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 val = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((val & 0xFFu) >= 2) {
        val = guest_call(ctx, PSO3_Stub_Return0_N, self);
    }
    g_w8(ctx, self + PKEDIT_BYTE3, val);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED7A8 PSO3_TPlyPKEditor_SetClampedByteAt2 (16 instructions). Stores byte at +2; value >= 4 is replaced by stub 0x800ED3F0 result. */
void port_TPlyPKEditor_SetClampedByteAt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 val = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((val & 0xFF) >= 4) {
        val = guest_call(ctx, PSO3_Stub_Return0_O, self, val);
    }
    ctx->gpr[4] = val;
    g_w8(ctx, self + PKEDIT_BYTE2, (u8)val);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED7E8 PSO3_TPlyPKEditor_SetClampedByteAt1 (16 instructions). Stores byte at +1; value >= 3 is replaced by the stub (0). */
void port_TPlyPKEditor_SetClampedByteAt1(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 value = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((value & 0xFFu) >= 3) {
        value = guest_call(ctx, PSO3_Stub_Return0_P, self, ctx->gpr[4]);
        ctx->gpr[4] = value;
    }
    g_w8(ctx, self + PKEDIT_BYTE1, value);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED828 PSO3_TPlyPKEditor_SetClampedBool (16 instructions). Store byte arg at +0; if arg>=2 store result of 80061588 instead. */
void port_TPlyPKEditor_SetClampedBool(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 val = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((val & 0xFF) >= 2) {
        val = guest_call(ctx, PSO3_Global_Return0J, self);
    }
    g_w8(ctx, self + PKEDIT_BYTE0, (u8)val);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800EFD04 PSO3_List_Process19 (17 instructions). Call 800EFD48(self, i) for i = 0..18. */
void port_List_Process19(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    for (s32 i = 0; i < PROCESS19_COUNT; i++) {
        ctx->gpr[31] = (u32)i;
        guest_call(ctx, PSO3_Object_SetFF, self, (u32)(s32)(s16)i);
    }
    ctx->gpr[31] = PROCESS19_COUNT;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800EFEBC PSO3_ByteSwap16At2And32Alt10 (17 instructions). Swaps 16-bit at +2 via helper, then 32-bit words at +4,+8,+0xC. */
void port_ByteSwap16At2And32Alt10(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0xC);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800EFFA0 PSO3_ByteSwap16At2And32Alt9 (17 instructions). Byte-swaps the 16-bit at +2 (via helper) and the 32-bit words at +4,+8,+0xC. */
void port_ByteSwap16At2And32Alt9(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0xC);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800F037C PSO3_ByteSwap32InPlaceViaThunk (16 instructions). Byte-swaps the 32-bit words at +4,+8,+0xC. */
void port_ByteSwap32InPlaceViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0xC);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800F146C PSO3_ByteSwapU16At2U32At4And32Alt (17 instructions). Byte-swaps header, two words at +8/+0xC and the lobby records at +0x20. */
void port_ByteSwapU16At2U32At4And32Alt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap_U16At2_U32At4, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0xC);
    guest_call(ctx, PSO3_LobbyRec_ByteSwapAll, self + 0x20);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80124210 PSO3_Table_FindSubById (19 instructions). Walks table[id] (16-byte entries, -1 terminated) for s16 key; returns entry+0xC or 0. */
void port_Table_FindSubById(CPUState* ctx) {
    const u32 id = ctx->gpr[3], keyp = ctx->gpr[4];
    const u32 tab = G_TABLE_SCENE_HANDLERS /* lis -0x7fbb; addi 0x2f8 */;
    const u32 first = g_u32(ctx, tab + (id << 2));
    u32 entry = first;
    ctx->gpr[3] = 0;
    if (first == 0) return;
    for (;;) {
        const s32 cur = g_s16(ctx, entry);
        ctx->gpr[3] = (u32)cur;
        if (cur == -1) break;
        if (cur == g_s16(ctx, keyp)) {
            ctx->gpr[3] = g_u32(ctx, entry + 0xC);
            return;
        }
        entry += 0x10;
    }
    ctx->gpr[3] = 0;
}

/** 80125814 PSO3_TSetManager_Ctor (19 instructions). TObject ctor, then +0x18 = table ptr, +0 = r13 global, +0x1C = 0; returns self. */
void port_TSetManager_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TSetManager);
    g_w32(ctx, self, g_u32(ctx, G_TSETMANAGER_CLASS_PTR));
    g_w32(ctx, self + 0x1C, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80139034 PSO3_TTecCtrl_Ctor (19 instructions). Base ctor, vtable 0x80459484 at +0x18, small-data word at +0, 0 at +0x1C, returns self. */
void port_TTecCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TTecCtrl);
    g_w32(ctx, self, g_u32(ctx, G_TTECCTRL_CLASS_PTR));
    g_w32(ctx, self + 0x1C, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80155908 PSO3_ShortCut_Invoke_ThunkA (18 instructions). Copies a 12-byte constant to the stack and calls ShortCut_Invoke(arg4, &copy). */
void port_ShortCut_Invoke_ThunkA(CPUState* ctx) {
    const u32 arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 src = 0x8045AE94u /* lis -0x7fba; addi -0x516c */;
    const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8);
    g_w32(ctx, sp + STK_COPY_0, w0);
    g_w32(ctx, sp + STK_COPY_4, w1);
    g_w32(ctx, sp + STK_COPY_8, w2);
    guest_call(ctx, PSO3_ShortCut_Invoke, arg4, sp + STK_COPY_0);
    port_frame_leave(ctx, 0x20);
}

/** 8015610C PSO3_Object_ProcessSlot (16 instructions). Looks up slot[idx] in the global table; if non-null calls the (nop) handler on it. */
void port_Object_ProcessSlot(CPUState* ctx) {
    const u32 idx = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 table = g_u32(ctx, G_WINCTRL_INSTANCE);
    ctx->gpr[5] = table;
    if (table != 0) {
        const u32 obj = g_u32(ctx, table + (idx << 2) + 0x4C);
        ctx->gpr[3] = obj;
        if (obj != 0) guest_call(ctx, PSO3_Stub_Nop_BF, obj);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80186090 PSO3_SysInit_ChrCrBufferB_Init (17 instructions). Allocates 0x50000 bytes into -0x4eec(r13) if -0x4ef0(r13) is set and buffer is empty. */
void port_SysInit_ChrCrBufferB_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, G_CHCR_INIT_FLAG_8057D030) != 0 && g_u32(ctx, G_CHCR_BUFFER_B_8057D034) == 0) {
        const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, 0x50000u); /* lis r3, 5 */
        g_w32(ctx, G_CHCR_BUFFER_B_8057D034, buf);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80186218 PSO3_CharVisual_Copy_Thunk (17 instructions). If (s8)(self+0x32) & 0xA call 8018625C(self), else CharVisual_Copy(0x804B0334, self). */
void port_CharVisual_Copy_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 flags = (s32)(s8)g_u8(ctx, self + VISUAL_FLAGS);
    if (flags & 0xA) {
        guest_call(ctx, PSO3_Global_SetMinus1At31, self);
    } else {
        guest_call(ctx, PSO3_CharVisual_Copy, G_CHAR_VISUAL_COPY /* lis -0x7fb5; addi 0x334 */, self);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80189888 PSO3_TObjCMMenu_ApplyIfAboveThreshold (16 instructions). If f2 > threshold (or unordered), draws the full-screen overlay with a 2-float constant pair on the stack. */
void port_TObjCMMenu_ApplyIfAboveThreshold(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const double f2 = ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5778));
    if (!(f2 <= ctx->fpr[0])) {
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5774));
        write_f32(ctx, sp + 0xC, ctx->fpr[0]);
        write_f32(ctx, sp + 8, ctx->fpr[0]);
        guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlayWithMaterial_Thunk2, arg3, arg4, sp + 8);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8018FE8C PSO3_TObjCMIcon_Ctor (17 instructions). TObject ctor, sets vtable and copies a small-data word to +0. */
void port_TObjCMIcon_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCMIcon);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TOBJCMICON));
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801950F8 PSO3_Object_GetSubOrNull (17 instructions). Returns self->sub (+4) if CheckAtLeast19(sub) is nonzero, else 0. */
void port_Object_GetSubOrNull(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_CheckAtLeast19, g_u32(ctx, self + OBJ_SUB)) != 0) ctx->gpr[3] = g_u32(ctx, self + OBJ_SUB);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80197574 PSO3_IndirectInfo_Free (19 instructions). Frees and clears the two heap pointers at -0x4de8(r13) and -0x4de0(r13). */
void port_IndirectInfo_Free(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 p = g_u32(ctx, G_INDIRECT_BUFFER_PTR);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, p);
        g_w32(ctx, G_INDIRECT_BUFFER_PTR, 0);
    }
    p = g_u32(ctx, G_INDIRECT_TABLE_PTR);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, p);
        g_w32(ctx, G_INDIRECT_TABLE_PTR, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801A799C PSO3_TAdTimeSetGC_SetStateIfIdle (18 instructions). If memcard op state is 0, clears +0x60 and sets state 0x18. */
void port_TAdTimeSetGC_SetStateIfIdle(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_MemCard_GetOpState, self) == 0) {
        g_w32(ctx, self + TADTIME_CLEAR_60, 0);
        guest_call(ctx, PSO3_TAdTimeSetGC_SetState, self, 0x18);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801A79E8 PSO3_TAdTimeSetGC_CloseGuildAndSetState (17 instructions). If flag 2 at +0x44 is clear, closes the guild card file and sets state 4. */
void port_TAdTimeSetGC_CloseGuildAndSetState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((g_u32(ctx, self + TADTIME_FLAGS) & 2) == 0) {
        guest_call(ctx, PSO3_MemCard_CloseGuildCardFile, self);
        guest_call(ctx, PSO3_TAdTimeSetGC_SetState, self, 4);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801A7AB4 PSO3_TAdTimeSetGC_CloseSystemAndSetState (18 instructions). If flag 2 of +0x44 is clear: closes the memcard system file and sets state 2. */
void port_TAdTimeSetGC_CloseSystemAndSetState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((g_u32(ctx, self + TADTIME_FLAGS) & 2u) == 0) {
        guest_call(ctx, PSO3_MemCard_CloseSystemFile, 0);
        guest_call(ctx, PSO3_TAdTimeSetGC_SetState, self, 2);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TChoiceMenu fields (named in readability round 3). */
enum {
    CHOICEMENU_TEXTS = 0x4C,   /* table of 10 choice text strings, 0x40 bytes each */
};

/** 801BA994 PSO3_Str_Copy_Thunk5 (17 instructions). If 0 <= index(r5) < 10: strcpy(self + 0x4c + index*0x40, src). */
void port_Str_Copy_Thunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const s32 index = (s32)ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (index >= 0 && index < STRSLOT_COUNT) {
        guest_call(ctx, SDK_strcpy, self + (((u32)index << 6) + CHOICEMENU_TEXTS), src);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801D6CEC PSO3_Object_CtorThunk13 (17 instructions). TObject ctor, set vtable at +0x18, init array from r13-0x4954 pointer, return self. */
void port_Object_CtorThunk13(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, G_TFIELDITEMRENDERERA_VTABLE /* lis -0x7fb9; addi -0x3c70 */);
    guest_call(ctx, PSO3_Array30_Init32xMinus1, g_u32(ctx, G_FIELD_ITEM_LIST));
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801D6FAC PSO3_Object_CtorThunk12 (17 instructions). TObject ctor, sets vtable, inits the 32-entry array via small-data pointer. */
void port_Object_CtorThunk12(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, G_TFIELDITEMRENDERERB_VTABLE /* lis -0x7fb9; addi -0x3c58 */);
    guest_call(ctx, PSO3_Array30_Init32xMinus1, g_u32(ctx, G_GAME_MAG_FADE_STATE));
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802513D4 PSO3_Float_CompareLessThan2 (16 instructions). Returns ((float)(s32)r4 >= *(float*)(r5+4)) using the 0x43300000 magic-double trick, via fcmpo/cror(lt|eq) on f2 vs f0. */
void port_Float_CompareLessThan2(CPUState* ctx) {
    const u32 arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 xored = arg4 ^ MAGIC_DOUBLE_SIGN_FLIP;
    g_w32(ctx, sp + STK_MAGIC_LO, xored);
    ctx->gpr[0] = MAGIC_DOUBLE_HI;
    ctx->gpr[4] = 0x80420000u; /* lis r4, -0x7fbe */
    set_fpr(ctx, 1, 0.0);
    ctx->fpr[1] = read_f64(ctx, MAGIC_DOUBLE_CONST); /* lis -0x7fbe; addi -0x5430: 0x80420000 - 0x5430 = 0x8041ABD0 (lfd f1) */
    g_w32(ctx, sp + STK_MAGIC_HI, MAGIC_DOUBLE_HI);
    set_fpr(ctx, 2, g_f32(ctx, arg5 + 4));
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_MAGIC_HI) - ctx->fpr[1]));
    ctx->gpr[3] = (ctx->fpr[2] < ctx->fpr[0] || ctx->fpr[2] == ctx->fpr[0]) ? 1u : 0u; /* fcmpo f2,f0; cror eq = lt|eq; extract eq */
    port_frame_leave(ctx, 0x10);
}

/** 80251430 PSO3_Float_CompareLessThan (16 instructions). Returns 1 if *(float*)arg5 <= (float)(s32)arg3 (ordered), else 0. */
void port_Float_CompareLessThan(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + STK_MAGIC_LO, arg3 ^ MAGIC_DOUBLE_SIGN_FLIP);
    g_w32(ctx, sp + STK_MAGIC_HI, MAGIC_DOUBLE_HI);
    const double magic = read_f64(ctx, MAGIC_DOUBLE_CONST /* lis -0x7fbe; lfd -0x5430 */);
    ctx->fpr[1] = magic; /* lfd f1 */
    set_fpr(ctx, 2, g_f32(ctx, arg5));
    const double f0 = (float)(read_f64(ctx, sp + STK_MAGIC_HI) - magic);
    set_fpr(ctx, 0, f0);
    /* CHECK: original uses fcmpo (raises FPSCR invalid flag on NaN) and leaves cr0 modified; only the r3 result is mirrored */
    const double f2 = ctx->fpr[2];
    ctx->gpr[3] = (f2 < f0 || f2 == f0) ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/** 80271C3C PSO3_StaticInit_8047be38 (17 instructions). Zeroes four words at 0x804EBE38 then calls a nop stub. */
void port_StaticInit_8047be38(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 base = G_SHOP_NPC_SLOTS /* lis -0x7fb1; addi -0x41c8 */;
    u32 off = 0;
    for (int i = 0; i < 4; i++) { g_w32(ctx, base + off, 0); off += 4; }
    ctx->gpr[0] = 4;
    ctx->gpr[5] = 0;
    guest_call(ctx, PSO3_Stub_Nop_L, off, base, 0);
    port_frame_leave(ctx, 0x10);
}

/** 802856C4 PSO3_Str_CopyN6 (17 instructions). strncpy(dest=arg4, src = base + (count-1)*0x128 + 4, 0x40) with base=[self], count=[self+4]. */
void port_Str_CopyN6(CPUState* ctx) {
    const u32 self = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 count = g_u32(ctx, self + 4);
    const u32 base = g_u32(ctx, self);
    const u32 src = base + (u32)(((s32)(count - 1)) * 0x128) + 4;
    guest_call(ctx, SDK_strncpy, dest, src, 0x40);
    port_frame_leave(ctx, 0x10);
}

/** 802E4DEC PSO3_Counter_InitThree (17 instructions). Clears the record, then stores halfwords r5,r4,r6 at +4,+6,+8. */
void port_Counter_InitThree(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = a4;
    ctx->gpr[30] = a5;
    ctx->gpr[31] = a6;
    /* clear the record, then store the three halfwords */
    guest_call(ctx, PSO3_Record_ClearSixShorts, self);
    g_w16(ctx, self + 4, a5);
    g_w16(ctx, self + 6, a4);
    g_w16(ctx, self + 8, a6);
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_ELEM = 0x1C,   /* embedded layout element; its vtable word is stored here */
};

/** 802FB6B4 PSO3_TAeLayer_Ctor_Thunk (17 instructions). TAeLayer ctor, set +0x18 = 0x80486690 and +0x1C = that+0x18, return self. */
void port_TAeLayer_Ctor_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TAeLayer_Ctor, self);
    const u32 vt = 0x80486690u; /* lis -0x7fb8; addi 0x6690 */
    ctx->gpr[3] = self;
    g_w32(ctx, self + OBJ_VTABLE, vt);
    g_w32(ctx, self + AELAYER_ELEM, vt + 0x18);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
