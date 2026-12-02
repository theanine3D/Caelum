/* Batch70 readable ports: destructors, constructors, sys-init terms, small helpers (temp/audit_1108/b70) (pso_ep3_ports_batch70.md). */
#include "port.h"

/* Field offsets of the game objects handled in this file. */
enum {
    OBJ_VTABLE = 0x18,        /* every TObject-derived object: u32 vtable pointer */
    BGMCOL_STATE = 0x1C,      /* TObjBgmColCtrl: u32 state, constructed as 3 */
    SWITCH_STATE = 0x1C,      /* TSwitch: u8 state, constructed as 0 */
    SWITCH_FIELD_20 = 0x20,   /* TSwitch: u32, constructed as 0 */
    SWITCH_FIELD_24 = 0x24,   /* TSwitch: u32, constructed as 0 */
    EFFTAG_STATE = 0x1C,      /* TChCrEffTag: u32 set from a small-data global on reset */
    EFFTAG_CHILD = 0x28,      /* TChCrEffTag: sub-object, SetDone and cleared on reset */
    MODESEL_LAYER_A = 0x2C,   /* TGameModeSelect: UI layer deleted by DeleteLayers */
    MODESEL_LAYER_B = 0x50,   /* TGameModeSelect: second UI layer deleted by DeleteLayers */
    UIROOT_CHILD = 0x44,      /* the global UI object: child marked for delete */
    IDENT_NAME = 0x370,       /* player identity record: character name / appearance block (CharVisual) */
    APPEAR_SECTION = 0x30     /* appearance block: byte, set to 0xFF here */
};

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 2 */
/* Batch70 group 2 */

/* helper from draft 5 */
/* Shared body of the four stmw r30 destructors: store vtable at +0x18, call base dtor(self, 0), free if (s16)flag > 0. */
static void q70_g5_dtor(CPUState* ctx, u32 vtable, u32 baseDtor) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, vtable);
        guest_call(ctx, baseDtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8001B6E0 PSO3_TmpBuf_Release (21 instructions). If the one-shot flag is clear and the string at 0x80496548 equals arg, set the flag and clear that string's first byte. */
void port_TmpBuf_Release(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, G_TMP_BUF_RELEASED_FLAG) == 0) {
        if (guest_call(ctx, SDK_strcmp, G_TMP_BUF_KEY_80496548 /* lis -0x7fb7; addi 0x6548 */, arg) == 0) {
            g_w32(ctx, G_TMP_BUF_RELEASED_FLAG, 1);
            ctx->gpr[3] = G_OS_LIS_LEFTOVER /* lis -0x7fb7 */;
            g_w8(ctx, G_TMP_BUF_KEY_80496548 /* lis -0x7fb7; addi 0x6548 */, 0);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 8001DECC PSO3_TPositionHolder_Dtor (22 instructions). Sets vtable, runs base dtor, frees self when flag > 0; returns self. */
void port_TPositionHolder_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_CAMVT_BASE /* lis -0x7fbd; addi 0x4aa4 */);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8003D1B8 PSO3_Array11x8_Ctor (20 instructions). Constructs an 11-element array of 8-byte items at self+4, clears the object, returns self. */
void port_Array11x8_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, SDK___construct_array, self + 4, PSO3_Object_ProcessF /* lis -0x7ffc; addi -0x2df8 */, 0, 8, 0xB);
    guest_call(ctx, PSO3_Object_Clear0F, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80049DCC PSO3_TObjControl_Dtor (22 instructions). Sets vtable then calls base dtor; frees self if flag > 0; returns self. */
void port_TObjControl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s16 flags = (s16)ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjControl);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if (flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8004BA48 PSO3_TTaskBase_Dtor (22 instructions). Sets vtable, runs base dtor, frees self if flags > 0, returns self. */
void port_TTaskBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_STR_B_01A_W_HUKU2 /* lis -0x7fbc; addi -0x7050 */);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008E698 PSO3_TArrayResetTask_Dtor (22 instructions). If self: set vtable, call base dtor(self,0), free self when (s16)flags > 0; returns self. */
void port_TArrayResetTask_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_VTBL_TLIGHT16); /* lis -0x7fbc; addi 0x695c */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s32)(s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008F4B0 PSO3_TAnonVt1844692c_Dtor (22 instructions). Dtor: vtable 0x8044692C, base dtor, optional free; returns self. */
void port_TAnonVt1844692c_Dtor(CPUState* ctx) {
    q70_g5_dtor(ctx, G_VTABLE_OBJECT_WITH_AMBIENT_LIGHT /* lis -0x7fbc; addi 0x692c */, PSO3_TLightObjectBase_Dtor);
}

/** 8009D860 PSO3_ConstructArray_Thunk13 (21 instructions). __construct_array(self+4, ..., 0xC, 0xB) then Object_Clear0E(self); returns self. */
void port_ConstructArray_Thunk13(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, SDK___construct_array, self + 4,
               PSO3_Bits32_CtorViaThunk3 /* lis -0x7ff6; addi -0x274c */,
               PSO3_TLockOnCursor_CandidateSub_Dtor /* lis -0x7ff6; addi -0x2a98 */, 0xC, 0xB);
    guest_call(ctx, PSO3_Object_Clear0E, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B0170 PSO3_Bits32_SetViaThunk (22 instructions). If the mask test passes, sets bit (arg3 & 0xFFFF) in word arg2 of the array at self+0x9C. */
void port_Bits32_SetViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4], bit = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = idx;
    ctx->gpr[31] = bit;
    if ((s32)guest_call(ctx, PSO3_Mask_TestSubset, self, idx, bit) != 0) {
        const u32 arr = g_u32(ctx, self + 0x9C);
        const u32 sh = (bit & 0xFFFFu) & 0x3Fu;
        const u32 mask = (sh & 0x20u) ? 0u : (1u << (sh & 0x1Fu));
        guest_call(ctx, PSO3_Bits32_Set, arr + (idx << 2), mask);
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800B2FC4 PSO3_TObjFlyerBase_Dtor (22 instructions). Sets vtable then calls base dtor; frees self if flag > 0; returns self. */
void port_TObjFlyerBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s16 flags = (s16)ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TOBJFLYERBASE /* lis -0x7fbb; addi -0x2768 */);
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        if (flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B7724 PSO3_TObjBgmColCtrl_Ctor (21 instructions). Base ctor, set vtable, copy SD global to +0, field 0x1c=3, clear SD global; returns self. */
void port_TObjBgmColCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjBgmColCtrl);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TOBJBGMCOLCTRL));
    g_w32(ctx, self + BGMCOL_STATE, 3);
    g_w32(ctx, G_LOBBY_BGM_SEASON, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800BC320 PSO3_TObjEnvSoundEx_Dtor (22 instructions). Sets vtable, runs TObjRootBase dtor, frees self if flags > 0, returns self. */
void port_TObjEnvSoundEx_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjEnvSoundEx);
        guest_call(ctx, PSO3_TObjRootBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800BCF18 PSO3_TObjInfoCol_Dtor (22 instructions). If self: set vtable, call base dtor(self,0), free self when (s16)flags > 0; returns self. */
void port_TObjInfoCol_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjInfoCol); /* lis -0x7fbb; addi -0x1188 */
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        if ((s32)(s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800C8F9C PSO3_Global5C28_SetAndStore (20 instructions). Calls 8004D46C(arg3,arg4), 80389688(ret,arg4), DCStoreRange(*arg4, 0x37000), then SysFreeIfNotNull(first ret). */
void port_Global5C28_SetAndStore(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = arg4;
    const u32 r = guest_call(ctx, PSO3_SetGlobal5C28_Call59138, arg3, arg4);
    ctx->gpr[31] = r;
    guest_call(ctx, 0x80389688u, r, arg4);
    guest_call(ctx, SDK_DCStoreRange, g_u32(ctx, arg4), 0x37000u /* lis 3; addi 0x7000 */);
    guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, r);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800ECFA4 PSO3_U8_IsNotFF_ThunkD (20 instructions). Store byte at +0x11: arg4, or 0 if IsNotFF false and (arg4&0xff) > 0x1d. */
void port_U8_IsNotFF_ThunkD(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    u32 value = arg4;
    ctx->gpr[30] = self;
    ctx->gpr[31] = value;
    if (guest_call(ctx, PSO3_U8_IsNotFF, value) == 0 && (value & 0xFF) > 0x1D) value = 0;
    g_w8(ctx, self + 0x11, (u8)value);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EFCAC PSO3_PlySlotList10_Clear (22 instructions). Zero u16 at +6, then SetBothU16(self, i, 0xFFFF, 0) for i in 0..9. */
void port_PlySlotList10_Clear(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    ctx->gpr[31] = 0x00010000u; /* lis r31, 1 */
    g_w16(ctx, self + 6, 0);
    for (u32 i = 0; i < 10; i++) {
        ctx->gpr[30] = i;
        guest_call(ctx, PSO3_TNpcPlayer_Pair_SetBothU16, self, i, 0xFFFFu, 0);
    }
    ctx->gpr[30] = 10;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800F03BC PSO3_ByteSwap16And32InPlace4 (22 instructions). Byte-swaps a u16 at +4 and u32s at +8..+0x18. */
void port_ByteSwap16And32InPlace4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0xC);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x10);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x14);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x18);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8011692C PSO3_SaveSlot_IsUsed_Thunk3 (21 instructions). Returns 1 if slot < 7, the global save object exists and IsUsed(obj, slot) is nonzero, else 0. */
void port_SaveSlot_IsUsed_Thunk3(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = slot;
    if (slot >= 7) {
        ctx->gpr[3] = 0;
    } else {
        const u32 obj = g_u32(ctx, G_SAVE_BLOCK_A_8057CB08);
        ctx->gpr[3] = obj;
        if (obj != 0 && guest_call(ctx, PSO3_SaveSlot_IsUsed, obj, slot) != 0) ctx->gpr[3] = 1;
        else ctx->gpr[3] = 0;
    }
    port_frame_leave(ctx, 0x10);
}

/** 80120190 PSO3_SpawnRecord_Init (20 instructions). Zeroes 0x3C bytes, sets +0=-1, +2=current scene object, +4=0xFFFF. */
void port_SpawnRecord_Init(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, SDK_memset, self, 0, 0x3C);
    g_w16(ctx, self, 0xFFFFu);
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
    g_w16(ctx, self + 2, scene & 0xFFFFu);
    g_w16(ctx, self + 4, 0xFFFFu);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801236AC PSO3_GlobalBuf5270_Alloc (20 instructions). Allocates via SysAlloc2, stores ptr and size in small data; returns 1 on success. */
void port_GlobalBuf5270_Alloc(CPUState* ctx) {
    const u32 size = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = size;
    const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, size);
    g_w32(ctx, G_SETDAT_FILE_BUF, buf);
    if (buf) {
        g_w32(ctx, G_SETDAT_FILE_BUF_CAP, size);
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[0] = 0;
        ctx->gpr[3] = 0;
        g_w32(ctx, G_SETDAT_FILE_BUF, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801257BC PSO3_TSetManager_Dtor (22 instructions). Sets vtable then calls base dtor; frees self if flag > 0; returns self. */
void port_TSetManager_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s16 flags = (s16)ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TSetManager);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if (flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8012DB18 PSO3_TShopGenerator_Dtor (22 instructions). Sets vtable, runs TObjRootBase dtor, frees self if flags > 0, returns self. */
void port_TShopGenerator_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TShopGenerator);
        guest_call(ctx, PSO3_TObjRootBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80133084 PSO3_TSwitch_Dtor (22 instructions). If self: set vtable, call base dtor(self,0), free self when (s16)flags > 0; returns self. */
void port_TSwitch_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TSwitch); /* lis -0x7fba; addi -0x7110 */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s32)(s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8013338C PSO3_TSwitch_Ctor (21 instructions). TObject_Ctor(self), set vtable and fields; returns self. */
void port_TSwitch_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TSwitch); /* lis -0x7fba; addi -0x7110 */
    g_w32(ctx, self, g_u32(ctx, G_TSWITCH_CLASS_PTR));
    g_w8(ctx, self + SWITCH_STATE, 0);
    g_w32(ctx, self + SWITCH_FIELD_20, 0);
    g_w32(ctx, self + SWITCH_FIELD_24, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80138FDC PSO3_TTecCtrl_Dtor (22 instructions). Dtor: vtable 0x80459484, TObject dtor, optional free; returns self. */
void port_TTecCtrl_Dtor(CPUState* ctx) {
    q70_g5_dtor(ctx, VTABLE_TTecCtrl, PSO3_TObject_Dtor);
}

/** 801515E0 PSO3_TWindowBreakIn_Dtor (22 instructions). Sets vtable, runs base dtor, frees self when flag > 0; returns self. */
void port_TWindowBreakIn_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowBreakIn);
        guest_call(ctx, PSO3_TWindowEntryBase_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8015474C PSO3_UIObject_MarkForDelete_ThunkB (20 instructions). Clears bit 3 of a global halfword; if the global object has a child at +0x44, marks it for delete and zeroes the pointer. */
void port_UIObject_MarkForDelete_ThunkB(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 flags = g_u16(ctx, G_WINDOW_SYS_FLAGS);
    u32 obj = g_u32(ctx, G_WINCTRL_INSTANCE);
    ctx->gpr[3] = obj;
    g_w16(ctx, G_WINDOW_SYS_FLAGS, flags & ~0x8u);
    if (obj != 0) {
        const u32 child = g_u32(ctx, obj + UIROOT_CHILD);
        ctx->gpr[3] = child;
        if (child != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
            obj = g_u32(ctx, G_WINCTRL_INSTANCE);
            ctx->gpr[3] = obj;
            g_w32(ctx, obj + UIROOT_CHILD, 0);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 8017333C PSO3_TWindowRoom_Dtor (22 instructions). Sets vtable then calls base dtor; frees self if flag > 0; returns self. */
void port_TWindowRoom_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s16 flags = (s16)ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowRoom);
        guest_call(ctx, PSO3_TWindowEntryBase_Dtor, self, 0);
        if (flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80174E00 PSO3_TWindowStatus_Dtor (22 instructions). Sets vtable, runs TWindowEntryBase dtor, frees self if flags > 0, returns self. */
void port_TWindowStatus_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowStatus);
        guest_call(ctx, PSO3_TWindowEntryBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80174E58 PSO3_TWindowStatus_Ctor (22 instructions). TWindowEntryBase_Ctor(self, vt, (s16)arg5, arg4), set vtable and field 0; returns self. */
void port_TWindowStatus_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TWindowEntryBase_Ctor, self, G_WINDOWSTATUS_POS /* lis -0x7fba; addi -0x3eb0 */, (u32)(s32)(s16)arg5, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowStatus); /* lis -0x7fba; addi -0x3e9c */
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWSTATUS_CLASS_NAME_PTR));
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80186428 PSO3_CharVisual_CopyFromIdentity (20 instructions). Copies Table13 entry 0 into current identity +0x370, sets byte +0x30 to 0xFF; r3 = CharVisual_Copy result. */
void port_CharVisual_CopyFromIdentity(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, 0xFFFFu /* lis 1; addi -1 */);
    const u32 dst = ident + IDENT_NAME;
    ctx->gpr[31] = dst;
    const u32 src = guest_call(ctx, PSO3_Table13_GetPtr, 0);
    guest_call(ctx, PSO3_CharVisual_Copy, dst, src);
    g_w8(ctx, dst + APPEAR_SECTION, 0xFF);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8018A814 PSO3_TChCrCharSelect_Dtor (22 instructions). Dtor: vtable 0x80465270, TObject dtor, optional free; returns self. */
void port_TChCrCharSelect_Dtor(CPUState* ctx) {
    q70_g5_dtor(ctx, VTABLE_TChCrCharSelect, PSO3_TObject_Dtor);
}

/** 8018CAD4 PSO3_TObjCMHairMenu_Dtor (22 instructions). Sets vtable, runs base dtor, frees self when flag > 0; returns self. */
void port_TObjCMHairMenu_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCMHairMenu);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8018D74C PSO3_TObjCMAssignMenu_Dtor (22 instructions). Sets vtable then calls base dtor; frees self if flag > 0; returns self. */
void port_TObjCMAssignMenu_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s16 flags = (s16)ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCMAssignMenu);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if (flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8018F938 PSO3_TableD4c50_InitAndApply (21 instructions). Init8x3(count, arr), then ClearEntry(arr[i]) for i < count (signed). */
void port_TableD4c50_InitAndApply(CPUState* ctx) {
    const u32 count = ctx->gpr[3], arr = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = count;
    ctx->gpr[29] = arr;
    guest_call(ctx, PSO3_TableD4c50_Init8x3, count, arr);
    u32 i = 0, off = 0;
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    while ((s32)i < (s32)count) {
        guest_call(ctx, PSO3_Table_ClearEntry, g_u32(ctx, arr + off));
        i++; off += 4;
        ctx->gpr[30] = i;
        ctx->gpr[31] = off;
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80190188 PSO3_TChCrEffTag_Reset (20 instructions). If +0x28 set: SetDone(it), clear it; then +0x1c = SD global. */
void port_TChCrEffTag_Reset(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 obj = g_u32(ctx, self + EFFTAG_CHILD);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_TChCrEffTag_SetDone, obj);
        g_w32(ctx, self + EFFTAG_CHILD, 0);
    }
    g_w32(ctx, self + EFFTAG_STATE, g_u32(ctx, G_CHCR_SELECTION_8057AAC4));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8019211C PSO3_SysInit_SpecialCam_Term (22 instructions). Clears a global; in special camera areas releases and frees the camera texture buffer. */
void port_SysInit_SpecialCam_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, SMALL_DATA(-0x4e44), 0);
    if (guest_call(ctx, PSO3_Scene_IsSpecialCameraArea_80191C70) != 0) {
        u32 buf = g_u32(ctx, G_SPECIALCAM_TEXTURE_OBJ);
        ctx->gpr[3] = buf;
        if (buf != 0) guest_call(ctx, PSO3_Nj_ReleaseTexture_Thunk8, buf);
        buf = g_u32(ctx, G_SPECIALCAM_TEXTURE_OBJ);
        ctx->gpr[3] = buf;
        if (buf != 0) {
            guest_call(ctx, PSO3_SysFree_8002C634, buf);
            g_w32(ctx, G_SPECIALCAM_TEXTURE_OBJ, 0);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 80192174 PSO3_SysInit_SpecialCam_Init (21 instructions). In a special-camera area allocates a 0x28 object and stores it plus its +0x1C pointer in r13 globals. */
void port_SysInit_SpecialCam_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if ((s32)guest_call(ctx, PSO3_Scene_IsSpecialCameraArea_80191C70) != 0) {
        g_w32(ctx, SMALL_DATA(-0x4E44), 0);
        const u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x28);
        g_w32(ctx, G_SPECIALCAM_TEXTURE_OBJ, obj);
        if (obj != 0) {
            guest_call(ctx, PSO3_Nj_SetTextureInfoAndName, obj);
            ctx->gpr[3] = g_u32(ctx, G_SPECIALCAM_TEXTURE_OBJ);
            g_w32(ctx, G_NJ_TEXLIST_C, ctx->gpr[3] + 0x1C);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 801933B0 PSO3_TOpeningMovieSeq_Dtor (22 instructions). If self: set vtable, call base dtor(self,0), free self when (s16)flags > 0; returns self. */
void port_TOpeningMovieSeq_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TOPENINGMOVIESEQ); /* lis -0x7fba; addi 0x5dd4 */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s32)(s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80196048 PSO3_TTecRaFoieEff_Dtor (22 instructions). Dtor: vtable 0x804665B4, TObject dtor, optional free; returns self. */
void port_TTecRaFoieEff_Dtor(CPUState* ctx) {
    q70_g5_dtor(ctx, G_TECRAFOIEEFF_VTABLE /* lis -0x7fba; addi 0x65b4 */, PSO3_TObject_Dtor);
}

/** 80199CA8 PSO3_TAdSelectCurGC_Dtor (22 instructions). Sets vtable, runs base dtor, frees self when flag > 0; returns self. */
void port_TAdSelectCurGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdSelectCurGC);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8019C704 PSO3_TObjPathObj_Dtor (22 instructions). Sets vtable then calls base dtor; frees self if flag > 0; returns self. */
void port_TObjPathObj_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s16 flags = (s16)ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjPathObj);
        guest_call(ctx, PSO3_TObjRootBase_Dtor, self, 0);
        if (flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801A0610 PSO3_TAdFadeGC_Dtor (22 instructions). Sets vtable, runs TObject dtor, frees self if flags > 0, returns self. */
void port_TAdFadeGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdFadeGC);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801A506C PSO3_Slots16x24_Reset (19 instructions). Calls Struct24_Init on each of 16 entries of 0x24 bytes starting at 0x804D5100. */
void port_Slots16x24_Reset(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 base = G_SORTED_RECORD_TABLE /* lis -0x7fb3; addi 0x5100 */;
    ctx->gpr[3] = 0x804D0000u;
    ctx->gpr[30] = base;
    for (u32 i = 0, off = 0; (s32)i < 0x10; i++, off += 0x24) {
        ctx->gpr[29] = i;
        ctx->gpr[31] = off;
        guest_call(ctx, PSO3_Struct24_Init, base + off);
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801AC748 PSO3_Mode_UseAltAssetSet (21 instructions). Returns 1 if mode==3 and area 0, else the alt-asset flag as 0/1. */
void port_Mode_UseAltAssetSet(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 mode = g_s32(ctx, G_NPC_DIFFICULTY);
    ctx->gpr[0] = (u32)mode;
    if (mode == 3) {
        const s32 area = (s32)guest_call(ctx, PSO3_Area_GetCurrent);
        if (area == 0) { ctx->gpr[3] = 1; port_frame_leave(ctx, 0x10); return; }
    }
    ctx->gpr[3] = ((s32)guest_call(ctx, PSO3_Mode_GetAltAssetFlag) != 0) ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/** 801BAC78 PSO3_TTitleRoot_Dtor (22 instructions). If self: set vtable, call base dtor(self,0), free self when (s16)flags > 0; returns self. */
void port_TTitleRoot_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_TTITLEROOT_VTABLE); /* lis -0x7fb9; addi -0x6410 */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s32)(s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801BB52C PSO3_TGameModeSelect_DeleteLayers (22 instructions). For fields +0x2c and +0x50: if set, MarkForDelete and clear. */
void port_TGameModeSelect_DeleteLayers(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    u32 obj = g_u32(ctx, self + MODESEL_LAYER_A);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        g_w32(ctx, self + MODESEL_LAYER_A, 0);
    }
    obj = g_u32(ctx, self + MODESEL_LAYER_B);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        g_w32(ctx, self + MODESEL_LAYER_B, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Struct10 fields (named in readability round 3). */
enum {
    STRUCT10_CARD_RECORD = 0xC,   /* pointer to the battle card table record (+0x20) of the index */
    STRUCT10_SUB = 0x10,   /* embedded Struct2c sub-struct, initialised by Struct2c_Init */
};

/** 801D084C PSO3_Struct10_InitFromIndex (22 instructions). Stores two halfwords, two -1 words, a table pointer indexed by the second halfword, then inits the sub-struct at +0x10. */
void port_Struct10_InitFromIndex(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w16(ctx, self, a & 0xFFFFu);
    g_w16(ctx, self + 2, b & 0xFFFFu);
    g_w32(ctx, self + 4, 0xFFFFFFFFu);
    g_w32(ctx, self + 8, 0xFFFFFFFFu);
    const s32 idx = (s32)g_s16(ctx, self + 2);
    g_w32(ctx, self + STRUCT10_CARD_RECORD, G_BATTLE_CARD_TABLE /* lis -0x7fb6; addi 0x2918 */ + (u32)(idx * 0x50) + 0x20);
    guest_call(ctx, PSO3_Struct2c_Init, self + STRUCT10_SUB, 0xFFFFFFFFu, b, self);
    port_frame_leave(ctx, 0x10);
}

/** 801D08E0 PSO3_Struct10_InitSentinel (22 instructions). Writes sentinel header fields, inits sub-struct at +0x10; returns self. */
void port_Struct10_InitSentinel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w16(ctx, self, 0xFFFF);
    g_w16(ctx, self + 2, 0);
    g_w32(ctx, self + 4, 0xFFFFFFFFu);
    g_w32(ctx, self + 8, 0xFFFFFFFFu);
    g_w32(ctx, self + STRUCT10_CARD_RECORD, 0);
    ctx->gpr[4] = 0;
    guest_call(ctx, PSO3_Struct2c_Init, self + STRUCT10_SUB, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802AAD4C PSO3_Window_CloseAndDelete (19 instructions). Closes window object and deletes second object held in small data, clearing both slots. */
void port_Window_CloseAndDelete(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 p = g_u32(ctx, G_PLAYERSEL_WINDOW);
    ctx->gpr[3] = p;
    if (p) {
        guest_call(ctx, PSO3_Window_Close, p);
        ctx->gpr[0] = 0;
        g_w32(ctx, G_PLAYERSEL_WINDOW, 0);
    }
    p = g_u32(ctx, G_NEWZEROED_BLOCK);
    ctx->gpr[3] = p;
    if (p) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, p);
        ctx->gpr[0] = 0;
        g_w32(ctx, G_NEWZEROED_BLOCK, 0);
    }
    port_frame_leave(ctx, 0x10);
}
