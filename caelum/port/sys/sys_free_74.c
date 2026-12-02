/* Batch74 readable ports (pso_ep3_ports_batch74.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Field offsets used below (names by meaning where the code shows it, else by value). */
enum {
    OBJ_VTABLE = 0x18,              /* vtable pointer of the UI/TLOC objects */
    DTOR_MEMBER_20 = 0x20,          /* sub-object destroyed by SysFree_Thunk11 */
    DTOR_MEMBER_3C0 = 0x3C0,        /* sub-object destroyed by SysFree_Thunk10 */
    ARRAY11X8_ARRAY = 0x40,         /* 11x8 array member */
    ARRAY11X8_SUB_9C = 0x9C,        /* second array member */
    LEVEL_ENTRY_SIZE = 0xC,         /* bytes per level row in the level table */
    PLYSLOT_BYTE_BASE = 0x70,       /* per-slot result bytes start here */
    BYTESWAP_A_STRIDE = 0x11C,      /* entry stride swapped by ByteSwap16At2And32Alt6 */
    BYTESWAP_B_STRIDE = 0xC,        /* entry stride swapped by ByteSwap16At2_Thunk8 */
    OPTCTRL_OUTPUT_MODE_CUR = 0x1E, /* s16: output mode currently applied */
    OPTCTRL_OUTPUT_MODE_NEW = 0x20, /* s16: output mode chosen in the option window */
    CM_MENU_CREATE_ARG = 0x50,      /* argument handed to the Create call of the character-menu pages */
    PTCL_RIGHT_HAND_SLOT = 4,       /* where the right-hand object pointer is stored */
    BITS32_ENTRY_SIZE = 8,          /* bytes per entry cleared by Bits32_ClearViaThunk5 */
    OPTBACK_STATE = 0x2C,           /* s32 update state of TCCAeOptionBack */
    MAINMENU_PAD_STICK_X = 0x18,    /* u16 raw stick X in the pad object */
    MAINMENU_PAD_STICK_Y = 0x1A,    /* u16 raw stick Y in the pad object */
    STK_F64_HI = 8,                 /* stack slot: high word of the int->double trick */
    STK_F64_LO = 0xC                /* stack slot: low word (the integer) */
};

#define F64_INT_BIAS_HI 0x43300000u            /* high word of 2^52: int->double conversion trick */
#define INT_TO_F64_BIAS_ADDR G_INT_TO_F64_BIAS_ADDR       /* f64 2^52 (43300000 00000000) in the data area */
#define CONST_F32_0_4 (GUEST_R2 - 0x6954)      /* f32 0.4 */
#define CONST_F32_255 (GUEST_R2 - 0x5528)      /* f32 255.0: stick axis divisor */
#define SE_ID_51424 0x00051424u                /* sound effect id played when a character-menu page opens */
#define SD_CM_MENU_SELECTED_FLAG G_CMM_MODE_GLOBAL  /* set to 1 when a character-menu page was chosen */
#define BITS32_TABLE G_BITS32_TABLE               /* 4 consecutive 8-byte bit sets */


/** 80071780 PSO3_Object_InvokeFactory (19 instructions). If self is non-null, calls the allocator getter then its result as a function with self; else returns 0. */
void port_Object_InvokeFactory(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self) {
        const u32 method = guest_call(ctx, PSO3_Item_GetAllocator, self);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self);
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80085AB0 PSO3_ConstructArray_Thunk5 (20 instructions). Constructs a 10-element array of 4-byte items at self+4, inits the ten slots, returns self. */
void port_ConstructArray_Thunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, SDK___construct_array, self + 4, PSO3_Object_InitSub /* lis -0x7ff8; addi 0x5b00 */, 0, 4, 0xA);
    guest_call(ctx, PSO3_Struct_InitTenSlots, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80093A78 PSO3_SysFree_Thunk11 (20 instructions). Destructor thunk: destroys member at +0x20, frees self when arg4 (s16) > 0; returns self. */
void port_SysFree_Thunk11(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        guest_call(ctx, PSO3_SysFree_Thunk10, self + DTOR_MEMBER_20, 0xFFFFFFFFu);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80093AC8 PSO3_SysFree_Thunk10 (20 instructions). Dtor wrapper: runs sub-dtor on self+0x3C0, frees self if (s16)arg4 > 0; returns self. */
void port_SysFree_Thunk10(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        guest_call(ctx, PSO3_SysFree_Thunk3, self + DTOR_MEMBER_3C0, 0xFFFFFFFFu);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800998B0 PSO3_TLOC_ListClear_Ctor (17 instructions). Calls base ctor, sets +0x18 = vtable-ish 0x80446C0C and +0 = r13[-0x7CFC]; returns self. */
void port_TLOC_ListClear_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TLOCBase_Ctor, self);
    ctx->gpr[4] = 0x80440000u; /* lis -0x7fbc */
    ctx->gpr[3] = self;
    ctx->gpr[0] = VTABLE_TLOC_ListClear; /* lis -0x7fbc; addi 0x6c0c */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TLOC_ListClear);
    ctx->gpr[0] = g_u32(ctx, G_CLASSNAME_TLOC_LISTCLEAR);
    g_w32(ctx, self, ctx->gpr[0]);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80099B64 PSO3_TLOC_End_Ctor (17 instructions). Base ctor, then sets vtable-like ptr at +0x18 and r13 word at +0. */
void port_TLOC_End_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TLOCBase_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TLOC_End);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TLOC_END));
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80099DF0 PSO3_TLOC_Start_Ctor (17 instructions). Runs the TLOCBase ctor, then sets the vtable at +0x18 and the small-data word at +0. */
void port_TLOC_Start_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TLOCBase_Ctor, self);
    ctx->gpr[4] = 0x80440000u;                       /* lis -0x7fbc */
    ctx->gpr[0] = VTABLE_TLOC_Start;   /* 0x80440000 + 0x6CD8 */
    ctx->gpr[3] = self;
    g_w32(ctx, self + OBJ_VTABLE, ctx->gpr[0]);
    ctx->gpr[0] = g_u32(ctx, G_CLASSNAME_TLOC_START);
    g_w32(ctx, self, ctx->gpr[0]);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8009ACE0 PSO3_TMainCursor_List_Dtor (19 instructions). Destroys list (arg -1), frees self when arg4 (s16) > 0; returns self. */
void port_TMainCursor_List_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        guest_call(ctx, PSO3_SysFree_ThunkAC, self, 0xFFFFFFFFu);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8009D3EC PSO3_TLockOnCursor_Sub_DtorWrap (19 instructions). If self: sub-dtor(self,0); free self if (s16)arg4 > 0; returns self. */
void port_TLockOnCursor_Sub_DtorWrap(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        guest_call(ctx, PSO3_TLockOnCursor_Sub_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8009D818 PSO3_Array11x8_ConstructThunk (18 instructions). Constructs sub-objects of self in order; returns self. */
void port_Array11x8_ConstructThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Object_ProcessD, self);
    guest_call(ctx, PSO3_Array11x8_Ctor, self + ARRAY11X8_ARRAY);
    guest_call(ctx, PSO3_ConstructArray_Thunk13, self + ARRAY11X8_SUB_9C);
    guest_call(ctx, PSO3_Struct_InitZeroed, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800C6290 PSO3_TObjInfoCol_Create (19 instructions). Allocates 0xB0 bytes and constructs TObjInfoCol (null if alloc fails). */
void port_TObjInfoCol_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xB0);
    if (obj) {
        obj = guest_call(ctx, PSO3_TObjInfoCol_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), self);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB4FC PSO3_Bits32_Clear_Thunk6 (18 instructions). Sets u16 at +0 to 0xFFFF, clears bits at +4, then SetFloat8 with a pool constant. */
void port_Bits32_Clear_Thunk6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w16(ctx, self, 0xFFFF /* lis 1; addi -1 */);
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, self + 4);
    set_fpr(ctx, 1, g_f32(ctx, CONST_F32_0_4));
    guest_call(ctx, PSO3_Object_SetFloat8, self);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800EF2A8 PSO3_GetLevelEntry (21 instructions). Returns table[clampIndex(self)] + GetLevel(arg4)*12. */
void port_GetLevelEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    const u32 table = g_u32(ctx, g_u32(ctx, G_PLY_LEVEL_TBL));
    ctx->gpr[30] = table;
    const u32 level = guest_call(ctx, PSO3_GetLevel, arg4);
    const u32 off = level * LEVEL_ENTRY_SIZE;
    ctx->gpr[31] = off;
    const s32 idx = (s8)guest_call(ctx, PSO3_TObjPlayer_ClampIndex0To11, self);
    const u32 entry = g_u32(ctx, table + ((u32)idx << 2));
    ctx->gpr[0] = entry;
    ctx->gpr[3] = entry + off;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800EFC58 PSO3_PlySlotList10_GetFirstTechIfNotFF (21 instructions). Stores the IsNotFF result byte into self[(s16)slot + 0x70]. */
void port_PlySlotList10_GetFirstTechIfNotFF(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = slot;
    ctx->gpr[31] = arg5;
    const u32 b = guest_call(ctx, PSO3_TObjPlayer_GetByte5C, self);
    const u32 r = guest_call(ctx, PSO3_U8_IsNotFF_ThunkC, self, arg5, b);
    const u32 addr = self + (u32)(s32)(s16)slot;
    ctx->gpr[0] = (u32)(s32)(s16)slot;
    ctx->gpr[4] = addr;
    g_w8(ctx, addr + PLYSLOT_BYTE_BASE, (u8)r);
    ctx->gpr[3] = r;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800F0500 PSO3_SysFreeAndFree6 (19 instructions). If self: runs Thunk8(self,0), then SysFree(self) when (s16)flag > 0; returns self. */
void port_SysFreeAndFree6(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        guest_call(ctx, PSO3_SysFree_Thunk8, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800F054C PSO3_SysFree_Thunk8 (20 instructions). Destructor: if self non-null, releases self+4 and frees self when flags > 0; returns self. */
void port_SysFree_Thunk8(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        guest_call(ctx, PSO3_SysFree_Thunk10, self + 4, 0xFFFFFFFFu);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800F36B0 PSO3_ByteSwap16At2And32Alt6 (20 instructions). Byte-swaps header, then 12 entries of stride 0x11C at +4; r3 = last callee return. */
void port_ByteSwap16At2And32Alt6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    u32 i = 0, off = 0;
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_ByteSwap32And16, self + (off + 4));
        i++;
        off += BYTESWAP_A_STRIDE;
        ctx->gpr[30] = i;
        ctx->gpr[31] = off;
    } while ((s32)i < 0xC);
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800F4130 PSO3_ByteSwap16At2_Thunk8 (20 instructions). Byte-swap base, then 16 entries of stride 12 starting at self+4; returns last callee r3. */
void port_ByteSwap16At2_Thunk8(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_ByteSwapU16At2U32At4Alt9, self + ctx->gpr[31] + 4);
        ctx->gpr[30] += 1;
        ctx->gpr[31] += BYTESWAP_B_STRIDE;
    } while ((s32)ctx->gpr[30] < 0x10);
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80114DE4 PSO3_SysFreeAndFree5 (19 instructions). Destructor: if self non-null, releases self and frees it when flags > 0; returns self. */
void port_SysFreeAndFree5(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        guest_call(ctx, PSO3_SysFree_Thunk10, self, 0xFFFFFFFFu);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80116D08 PSO3_Pad_StopAllRumble_Thunk (17 instructions). Stops rumble; if both small-data globals are set, fills the memcard header CRC and returns 1, else 0. */
void port_Pad_StopAllRumble_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Pad_StopAllRumble);
    ctx->gpr[0] = g_u32(ctx, G_MC_CARD_OBJ);
    ctx->gpr[3] = 0;
    if (ctx->gpr[0] != 0) {
        ctx->gpr[0] = g_u32(ctx, G_MC_SYSTEM_SIZE);
        if (ctx->gpr[0] != 0) {
            guest_call(ctx, PSO3_MemCard_FillSystemHeaderWithCRC);
            ctx->gpr[3] = 1;
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 80171668 PSO3_TWindowOptionCtrl_ApplyOutputModeIfChanged (18 instructions). When s16 +0x1E differs from s16 +0x20: stop ADX, set output mode from +0x20, reset volumes. */
void port_TWindowOptionCtrl_ApplyOutputModeIfChanged(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 cur = (u32)(s32)g_s16(ctx, self + OPTCTRL_OUTPUT_MODE_CUR);
    const u32 want = (u32)(s32)g_s16(ctx, self + OPTCTRL_OUTPUT_MODE_NEW);
    ctx->gpr[3] = cur;
    ctx->gpr[0] = want;
    if ((s32)cur != (s32)want) {
        guest_call(ctx, PSO3_Adx_StopAll, cur);
        const u32 mode = (u32)(s32)g_s16(ctx, self + OPTCTRL_OUTPUT_MODE_NEW);
        ctx->gpr[3] = mode;
        guest_call(ctx, PSO3_Sound_SetOutputModeFromSysState, mode);
        guest_call(ctx, PSO3_Sound_ResetVolumes, ctx->gpr[3]);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80174EB0 PSO3_TWindowStatus_Create (20 instructions). Allocates 0x64 bytes and constructs TWindowStatus(self, arg4) (null if alloc fails). */
void port_TWindowStatus_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x64);
    if (obj) {
        obj = guest_call(ctx, PSO3_TWindowStatus_Ctor, obj, self, arg4);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80182DC4 PSO3_TWindowTimer_CreateAlt (18 instructions). Alloc 0x68, construct if non-null, MeasureTimeText(obj); returns obj. */
void port_TWindowTimer_CreateAlt(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x68);
    ctx->gpr[31] = obj;
    if (obj != 0) {
        obj = guest_call(ctx, PSO3_TWindowTimer_Ctor, obj);
        ctx->gpr[31] = obj;
    }
    guest_call(ctx, PSO3_TWindow_MeasureTimeText, obj);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TWindowMainMenu1P fields (named in readability round 3). */
enum {
    MENU1P_ACTIVE_FADE = 0x6C,   /* u8 fade counter 0..3 of the active highlight */
    MENU1P_INACTIVE_FADE = 0x6D,   /* u8 fade counter 0..3 of the inactive highlight */
};

/** 801836A8 PSO3_TWindowMainMenu1P_Ctor (20 instructions). Runs the MainMenu ctor, sets vtable +0x18 and small-data word at +0, clears bytes +0x6C/+0x6D; returns self. */
void port_TWindowMainMenu1P_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TWindowMainMenu_Ctor, self);
    ctx->gpr[0] = 0;
    ctx->gpr[4] = VTABLE_TWindowMainMenu1P;   /* 0x80460000 - 0x2F68 */
    ctx->gpr[3] = self;
    g_w32(ctx, self + OBJ_VTABLE, ctx->gpr[4]);
    ctx->gpr[4] = g_u32(ctx, G_TWINDOWMAINMENU1P_CLASS_NAME_PTR);
    g_w32(ctx, self, ctx->gpr[4]);
    g_w8(ctx, self + MENU1P_ACTIVE_FADE, 0);
    g_w8(ctx, self + MENU1P_INACTIVE_FADE, 0);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8018A938 PSO3_TChCrCharSelect_Create (18 instructions). Allocates 0x24 bytes and constructs TChCrCharSelect(self) (null if alloc fails). */
void port_TChCrCharSelect_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x24);
    if (obj) {
        obj = guest_call(ctx, PSO3_TChCrCharSelect_Ctor, obj, self);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8018B820 PSO3_TObjCMProportion_Create (18 instructions). Allocates 0x2C bytes and constructs in place; returns the object or 0 if the alloc failed. */
void port_TObjCMProportion_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2C);
    if (obj != 0) obj = guest_call(ctx, PSO3_TObjCMProportion_Ctor, obj, arg);
    ctx->gpr[0] = obj;
    ctx->gpr[3] = obj;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8018BF7C PSO3_TObjCMAutoMkData_Create (18 instructions). Allocates 0x3C bytes and constructs the object with arg; returns object or 0. */
void port_TObjCMAutoMkData_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x3C);
    if (mem) guest_call(ctx, PSO3_TObjCMAutoMkData_Ctor, mem, arg);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8018CA8C PSO3_TObjCMHairMenu_Create (18 instructions). Allocs 0x44 bytes, runs ctor(obj, arg); returns obj or 0. */
void port_TObjCMHairMenu_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 res = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x44);
    if (res != 0) res = guest_call(ctx, PSO3_TObjCMHairMenu_Ctor, res, arg);
    ctx->gpr[3] = res;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8018D6FC PSO3_TObjCMAssignMenu_Create (20 instructions). Allocates 0x5C bytes and constructs the object with two args; returns object or 0. */
void port_TObjCMAssignMenu_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x5C);
    if (mem) guest_call(ctx, PSO3_TObjCMAssignMenu_Ctor, mem, arg3, arg4);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8018DA74 PSO3_TObjCMProportion_CreateWithSE (20 instructions). Plays SE 0x51424, sets flag at r13-0x4E7C, then Create(self->+0x50). */
void port_TObjCMProportion_CreateWithSE(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_SE_Play_80130608, SE_ID_51424 /* lis 5; addi 0x1424 */, 0, 0, 0);
    g_w32(ctx, SD_CM_MENU_SELECTED_FLAG, 1);
    guest_call(ctx, PSO3_TObjCMProportion_Create, g_u32(ctx, self + CM_MENU_CREATE_ARG));
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8018DAC4 PSO3_TObjCMAutoMkData_CreateWithSE (20 instructions). Plays SE 0x51424, sets r13[-0x4E7C]=1, tail-ish calls Create(self->+0x50). */
void port_TObjCMAutoMkData_CreateWithSE(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_SE_Play_80130608, SE_ID_51424 /* lis 5; addi 0x1424 */, 0, 0, 0);
    ctx->gpr[0] = 1;
    g_w32(ctx, SD_CM_MENU_SELECTED_FLAG, 1);
    guest_call(ctx, PSO3_TObjCMAutoMkData_Create, g_u32(ctx, self + CM_MENU_CREATE_ARG));
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8018DB14 PSO3_TObjCMHairMenu_CreateWithSE (20 instructions). Plays SE 0x51424, sets a flag in small data, then creates the hair menu from self->+0x50. */
void port_TObjCMHairMenu_CreateWithSE(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_SE_Play_80130608, SE_ID_51424 /* lis 5; addi 0x1424 */, 0, 0, 0);
    g_w32(ctx, SD_CM_MENU_SELECTED_FLAG, 1);
    guest_call(ctx, PSO3_TObjCMHairMenu_Create, g_u32(ctx, self + CM_MENU_CREATE_ARG));
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8018EF78 PSO3_TObjCMMainMenu_Create (18 instructions). Alloc 0x58, construct (obj, parent=self) if non-null; returns obj. */
void port_TObjCMMainMenu_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x58);
    if (obj != 0) obj = guest_call(ctx, PSO3_TObjCMMainMenu_Ctor, obj, self);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8018F424 PSO3_TObjCMMainMenu_GetStickX (18 instructions). Returns (float)(u16 at pad+0x18, via 0x43300000 double trick) / pool constant in f1. */
void port_TObjCMMainMenu_GetStickX(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 pad = guest_call(ctx, PSO3_TObjCMMainMenu_GetPad);
    const u32 raw = g_u16(ctx, pad + MAINMENU_PAD_STICK_X);
    g_w32(ctx, sp + STK_F64_HI, F64_INT_BIAS_HI /* lis 0x4330 */);
    ctx->gpr[3] = G_INITIAL_STACK /* lis -0x7fc0 */;
    ctx->fpr[2] = read_f64(ctx, INT_TO_F64_BIAS_ADDR /* lis -0x7fc0; lfd 0x7e38 */);
    g_w32(ctx, sp + STK_F64_LO, raw);
    set_fpr(ctx, 0, g_f32(ctx, CONST_F32_255));
    ctx->fpr[1] = read_f64(ctx, sp + STK_F64_HI);
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] / ctx->fpr[0]));
    port_frame_leave(ctx, 0x10);
}

/** 8018F46C PSO3_TObjCMMainMenu_GetStickY (18 instructions). f1 = (float)(u16 pad+0x1A as 2^52 double - bias) / f32(r2-0x5528). */
void port_TObjCMMainMenu_GetStickY(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 pad = guest_call(ctx, PSO3_TObjCMMainMenu_GetPad);
    const u32 val = g_u16(ctx, pad + MAINMENU_PAD_STICK_Y);
    g_w32(ctx, sp + STK_F64_HI, F64_INT_BIAS_HI);
    g_w32(ctx, sp + STK_F64_LO, val);
    ctx->gpr[4] = val;
    ctx->gpr[0] = F64_INT_BIAS_HI;
    ctx->gpr[3] = G_INITIAL_STACK /* lis -0x7fc0 */;
    ctx->fpr[2] = read_f64(ctx, INT_TO_F64_BIAS_ADDR /* lis -0x7fc0; lfd 0x7e38 */);   /* 0x80400000 + 0x7E38 */
    set_fpr(ctx, 0, g_f32(ctx, CONST_F32_255));
    ctx->fpr[1] = read_f64(ctx, sp + STK_F64_HI);
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] / ctx->fpr[0]));
    port_frame_leave(ctx, 0x10);
}

/** 8018FDEC PSO3_TObjCMIcon_Create (18 instructions). Allocates 0x1C bytes and constructs the object with arg; returns object or 0. */
void port_TObjCMIcon_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (mem) guest_call(ctx, PSO3_TObjCMIcon_Ctor, mem, arg);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80190390 PSO3_TChCrEffTag_Create (18 instructions). Allocs 0x2C bytes, runs ctor(obj, arg); returns obj or 0. */
void port_TChCrEffTag_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 res = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2C);
    if (res != 0) res = guest_call(ctx, PSO3_TChCrEffTag_Ctor, res, arg);
    ctx->gpr[3] = res;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8019B2A0 PSO3_TObjPathObj_CreateRandomAlt2_2 (19 instructions). Allocs 0xE0 bytes, runs CreateRandomAlt2(obj, [r13-0x5054], arg); returns obj or 0. */
void port_TObjPathObj_CreateRandomAlt2_2(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 res = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xE0);
    if (res != 0) res = guest_call(ctx, PSO3_TObjPathObj_CreateRandomAlt2, res, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
    ctx->gpr[3] = res;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801ABE70 PSO3_TPlyPtclObject_CreateBothHands (16 instructions). Creates the left then the right hand object at self+4 (r4 passed through unchanged). */
void port_TPlyPtclObject_CreateBothHands(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    guest_call(ctx, PSO3_TPlyPtclObjectLeftHand_Create, self + 4, arg4);
    guest_call(ctx, PSO3_TPlyPtclObjectRightHand_Create, self + 4, arg4);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801ABEF4 PSO3_SysFree_Thunk6 (20 instructions). If self: SysFreeAndFree2(self+4, -1), then SysFree(self) when (s16)flag > 0; returns self. */
void port_SysFree_Thunk6(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        guest_call(ctx, PSO3_SysFreeAndFree2, self + 4, 0xFFFFFFFFu);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AC0D8 PSO3_TPlyPtclObjectRightHand_Create (19 instructions). Alloc 0xB0, construct (obj, arg4) if non-null, store obj at self+4. */
void port_TPlyPtclObjectRightHand_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xB0);
    if (obj != 0) obj = guest_call(ctx, PSO3_TPlyPtclObjectRightHand_Ctor, obj, arg4);
    ctx->gpr[0] = obj;
    g_w32(ctx, self + PTCL_RIGHT_HAND_SLOT, obj);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AC124 PSO3_TPlyPtclObjectLeftHand_Create (19 instructions). Allocates 0xB0 bytes, constructs with arg4, stores the object pointer (or 0) to *self. */
void port_TPlyPtclObjectLeftHand_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xB0);
    if (obj) {
        obj = guest_call(ctx, PSO3_TPlyPtclObjectLeftHand_Ctor, obj, arg4);
    }
    ctx->gpr[0] = obj;
    g_w32(ctx, self, obj);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AC170 PSO3_SysFreeAndFree2 (19 instructions). If self: Thunk28(self,0), then SysFree(self) when (s16)flag > 0; returns self. */
void port_SysFreeAndFree2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        guest_call(ctx, PSO3_SysFree_Thunk28, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AC4AC PSO3_TPlyPtclObjectRightHand_Ctor (17 instructions). Base ctor, then sets vtable-ish ptr at +0x18 and word [r13-0x7320] at +0; returns self. */
void port_TPlyPtclObjectRightHand_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TPlyFollowParticleCtrl_Ctor, self);
    ctx->gpr[4] = 0x80470000u; /* lis -0x7fb9 */
    ctx->gpr[3] = self;
    ctx->gpr[0] = VTABLE_TPlyPtclObjectRightHand; /* lis -0x7fb9; addi -0x7a34 */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TPlyPtclObjectRightHand);
    g_w32(ctx, self, g_u32(ctx, G_CLASSDESC_TPLYPTCLOBJECTRIGHTHAND));
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AC5B8 PSO3_TPlyPtclObjectLeftHand_Ctor (17 instructions). Calls base ctor, sets +0x18 = 0x80468604 and +0 = r13[-0x7324]; returns self. */
void port_TPlyPtclObjectLeftHand_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TPlyFollowParticleCtrl_Ctor, self);
    ctx->gpr[4] = 0x80470000u; /* lis -0x7fb9 */
    ctx->gpr[3] = self;
    ctx->gpr[0] = VTABLE_TPlyPtclObjectLeftHand; /* lis -0x7fb9; addi -0x79fc */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TPlyPtclObjectLeftHand);
    ctx->gpr[0] = g_u32(ctx, G_CLASSDESC_TPLYPTCLOBJECTLEFTHAND);
    g_w32(ctx, self, ctx->gpr[0]);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801D2260 PSO3_Bits32_ClearViaThunk5 (19 instructions). Calls the bit-clear thunk on 4 consecutive 8-byte entries starting at 0x804D5D4C. */
void port_Bits32_ClearViaThunk5(CPUState* ctx) {
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 base = BITS32_TABLE; /* lis -0x7fb3; addi 0x5d4c : 0x804D0000 + 0x5D4C */
    ctx->gpr[3] = 0x804D0000u; /* lis -0x7fb3 */
    ctx->gpr[30] = base;
    u32 i = 0, off = 0;
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_Bits32_Clear_Thunk5, base + off);
        i++;
        off += BITS32_ENTRY_SIZE;
        ctx->gpr[29] = i;
        ctx->gpr[31] = off;
    } while ((s32)i < 4);
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801D6D30 PSO3_Heap_AllocThunk26 (16 instructions). Allocates 0x1C bytes and constructs the object with arg if allocation succeeded; r3 is the ctor result or 0. */
void port_Heap_AllocThunk26(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (mem) guest_call(ctx, PSO3_Object_CtorThunk13, mem, arg);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801D703C PSO3_Heap_AllocThunk25 (16 instructions). Allocs 0x1C bytes; if non-null runs ctor(obj, arg); r3 = ctor return or alloc result (0). */
void port_Heap_AllocThunk25(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 res = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (res != 0) {
        res = guest_call(ctx, PSO3_Object_CtorThunk12, res, arg);
    }
    ctx->gpr[3] = res;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802F8538 PSO3_TCCAeOptionBack_Update (17 instructions). State 0 -> TryCreateLayers, state 1 -> empty stub, other states do nothing. */
void port_TCCAeOptionBack_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 state = g_s32(ctx, self + OPTBACK_STATE);
    ctx->gpr[0] = (u32)state;
    if (state == 1) guest_call(ctx, PSO3_TCCAeOptionBack_EmptyStub, self);
    else if (state == 0) guest_call(ctx, PSO3_TCCAeOptionBack_TryCreateLayers, self);
    port_frame_leave(ctx, 0x10);
}

/** 8030E508 PSO3_TObjJukeBox_Create (19 instructions). Allocs 0xCC bytes, runs ctor(obj, [r13-0x5054], arg); returns obj or 0. */
void port_TObjJukeBox_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 res = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xCC);
    if (res != 0) res = guest_call(ctx, PSO3_TObjJukeBox_Ctor, res, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
    ctx->gpr[3] = res;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
