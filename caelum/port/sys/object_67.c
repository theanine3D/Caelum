/* Batch67 readable ports: small helpers, static init / term, heap thunks, bit tests (temp/audit_1108/b67) (pso_ep3_ports_batch67.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Names used by the small helpers below (values are unchanged guest offsets / constants). */
#define GAME_HEAP_SLOT          (-0x58B0) /* r13 slot: pointer to the main game heap object */
#define CAMCTRL_SIZE            0x1D4     /* sizeof(TCameraCtrl) */
#define CAMCTRL_TABLE_FLAGS     8         /* flags word inside the view-param table at 0x804965A8 */
#define CAMCTRL_TABLE_FLAG_SET_VIEW 0x400 /* when set, SetViewParams is called */
#define BSWAP4_SUBBLOCK         0x1C      /* second sub-block that is byte-swapped after the head */
#define BSWAP16_FIELD_A         8         /* s16 field byte-swapped by ..._Thunk13 */
#define BSWAP16_FIELD_B         6         /* s16 field byte-swapped by ..._Thunk12 */
#define STK_SWAP_TMP            8         /* stack slot holding the s16 being byte-swapped */
#define LOCKON_FLAGS            8         /* TLockOnCursor flags word (bit 1, bit 2 tested / set / cleared) */
#define LOCKON_FLAGS_B          0x1C      /* second flags word tested by Bits32_Test_Thunk4 */
#define LOCKON_FLAG_1           1
#define LOCKON_FLAG_2           2
#define SLOT_77E0               (-0x77E0) /* r13 slot copied by Copy77E0To77DC, then reset */
#define SLOT_4FF0               (-0x4FF0) /* r13 flag set to 1 after the copy */
#define INITTABLE_COUNT_38      0x38      /* entries in the init table at 0x80459D90 */
#define SYSINIT_CLEAR_WORDS     4         /* word count of the 0x804A81D0 / 0x804A8288 / 0x804F2510 / 0x804F2538 tables */
#define SYSINIT_TABLE_A_BYTES   0x240     /* size of the block at 0x804AA048 cleared on terminate */
#define OBJ_PARENT              0x20      /* TObject parent pointer */

/** 8001E9B0 PSO3_TCameraCtrl_Create (13 instructions). Allocates 0x1D4 bytes and constructs a TCameraCtrl in it with the r13-0x5070 value. */
void port_TCameraCtrl_Create(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* allocate the camera controller object */
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, CAMCTRL_SIZE);
    /* construct it in place (the allocation can fail and return 0) */
    if (mem) {
        const u32 arg = g_u32(ctx, G_GAME_OBJ_ROOT_B);
        guest_call(ctx, PSO3_TCameraCtrl_Ctor, mem, arg);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8001ECC8 PSO3_TCameraCtrl_SetViewParamsViaThunk2 (13 instructions). Calls SetViewParams when flag 0x400 at table+8 is set. */
void port_TCameraCtrl_SetViewParamsViaThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 arg7 = ctx->gpr[7], arg8 = ctx->gpr[8], arg9 = ctx->gpr[9], arg10 = ctx->gpr[10];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 tbl = G_CAM_MODE_BLOCK; /* lis -0x7fb7; addi 0x65a8 */
    /* table pointer becomes the second argument; test the "set view" flag */
    ctx->gpr[4] = tbl;
    ctx->gpr[0] = g_u32(ctx, tbl + CAMCTRL_TABLE_FLAGS) & CAMCTRL_TABLE_FLAG_SET_VIEW;
    if (ctx->gpr[0] != 0) guest_call(ctx, PSO3_TCameraCtrl_SetViewParams, self, tbl, arg5, arg6, arg7, arg8, arg9, arg10);
    port_frame_leave(ctx, 0x10);
}

/** 80025DF4 PSO3_ByteSwap32And16InPlace4 (13 instructions). Byte-swaps the object at self, then the sub-block at self+0x1C. */
void port_ByteSwap32And16InPlace4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* swap the head, then the sub-block */
    guest_call(ctx, PSO3_ByteSwap32InPlace, self);
    guest_call(ctx, PSO3_ByteSwap32And16Alt3, self + BSWAP4_SUBBLOCK);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80028940 PSO3_OperatorDelete_Thunk7 (13 instructions). Deletes the object in the global slot (if any) and clears the slot. */
void port_OperatorDelete_Thunk7(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, G_COLL_RAY_TRI_LIST);
    ctx->gpr[3] = obj;
    if (obj) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, obj);
        g_w32(ctx, G_COLL_RAY_TRI_LIST, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8003D208 PSO3_Object_ProcessF (12 instructions). Calls InitTimerAndFloat on self and returns self. */
void port_Object_ProcessF(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self; /* keep self in r31 like the original */
    guest_call(ctx, PSO3_Struct_InitTimerAndFloat, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8005E798 PSO3_Heap58B0_Alloc (10 instructions). Allocates arg from the heap object stored at -0x58B0(r13). */
void port_Heap58B0_Alloc(CPUState* ctx) {
    const u32 size = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = size;
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(GAME_HEAP_SLOT));
    guest_call(ctx, PSO3_Heap_AllocFrom_8009E8B4, ctx->gpr[3], size);
    port_frame_leave(ctx, 0x10);
}

/** 80060478 PSO3_Record_InitDefaults28 (12 instructions). Sets record defaults and returns the record. */
void port_Record_InitDefaults28(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Record_SetDefaults28, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800682D8 PSO3_ByteSwap16InPlace_Thunk13 (12 instructions). Copies the s16 at self+8 to the stack, byte-swaps it in place, returns it sign-extended. */
void port_ByteSwap16InPlace_Thunk13(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w16(ctx, sp + STK_SWAP_TMP, (u16)g_s16(ctx, self + BSWAP16_FIELD_A));
    guest_call(ctx, PSO3_ByteSwap16InPlace, sp + STK_SWAP_TMP);
    ctx->gpr[3] = (u32)(s32)g_s16(ctx, sp + STK_SWAP_TMP);
    port_frame_leave(ctx, 0x10);
}

/** 8006832C PSO3_ByteSwap16InPlace_Thunk12 (12 instructions). Copies the s16 at +6 to the stack, byte-swaps it, returns it sign-extended. */
void port_ByteSwap16InPlace_Thunk12(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w16(ctx, sp + STK_SWAP_TMP, (u16)g_s16(ctx, self + BSWAP16_FIELD_B));
    guest_call(ctx, PSO3_ByteSwap16InPlace, sp + STK_SWAP_TMP);
    ctx->gpr[3] = (u32)(s32)g_s16(ctx, sp + STK_SWAP_TMP);
    port_frame_leave(ctx, 0x10);
}

/** 80085B00 PSO3_Object_InitSub (12 instructions). Runs the struct init and returns self. */
void port_Object_InitSub(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Struct_InitFFFF5, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009CB20 PSO3_TLockOnCursor_TestFlag2 (10 instructions). Tests bit 2 of the flags word at self+8. */
void port_TLockOnCursor_TestFlag2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Bits32_Test_8001968C, self + LOCKON_FLAGS, LOCKON_FLAG_2);
    port_frame_leave(ctx, 0x10);
}

/** 8009CB74 PSO3_Bits32_SetViaThunk4 (10 instructions). Bits32_Set(self+8, 1). */
void port_Bits32_SetViaThunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Bits32_Set, self + LOCKON_FLAGS, LOCKON_FLAG_1);
    port_frame_leave(ctx, 0x10);
}

/** 8009CBC4 PSO3_Bits32_SetViaThunk5 (10 instructions). Calls Bits32_Set(self + 8, 2). */
void port_Bits32_SetViaThunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Bits32_Set, self + LOCKON_FLAGS, LOCKON_FLAG_2);
    port_frame_leave(ctx, 0x10);
}

/** 8009CBEC PSO3_Bits32_Test_Thunk4 (12 instructions). Returns 1 when Bits32_Test(self+0x1c, 2) is zero. */
void port_Bits32_Test_Thunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 flag_set = guest_call(ctx, PSO3_Bits32_Test_8001968C, self + LOCKON_FLAGS_B, LOCKON_FLAG_2);
    /* cntlzw(flag_set) >> 5 == (flag_set == 0) */
    ctx->gpr[0] = (flag_set == 0) ? 32u : (u32)__builtin_clz(flag_set);
    ctx->gpr[3] = (ctx->gpr[0] >> 5) & 0xFFu;
    port_frame_leave(ctx, 0x10);
}

/** 8009CC1C PSO3_Flags_AndNotViaThunk10 (10 instructions). Clears flag bit 2 of the flags word at self+8. */
void port_Flags_AndNotViaThunk10(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + LOCKON_FLAGS, LOCKON_FLAG_2);
    port_frame_leave(ctx, 0x10);
}

/** 8009CF04 PSO3_TLockOnCursor_TestFlag1 (10 instructions). Returns Bits32_Test(self+8, 1). */
void port_TLockOnCursor_TestFlag1(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Bits32_Test_8001968C, self + LOCKON_FLAGS, LOCKON_FLAG_1);
    port_frame_leave(ctx, 0x10);
}

/** 8009D76C PSO3_TLockOnCursor_PaletteState_Ctor (12 instructions). Calls the reset-trade-slot init, returns self. */
void port_TLockOnCursor_PaletteState_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TLOC_Start_ResetTradeSlot, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B3A20 PSO3_FileCache_ReleaseByOwner_Thunk (13 instructions). Releases the cache owner at -0x56C4(r13) if set, then clears it. */
void port_FileCache_ReleaseByOwner_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, G_CHAT_SENSOR_HANDLE);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_FileCache_ReleaseByOwner, ctx->gpr[3]);
        ctx->gpr[0] = 0;
        g_w32(ctx, G_CHAT_SENSOR_HANDLE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800DD028 PSO3_Array16_InitFloatPairs (11 instructions). Writes 0 word, then 16 float pairs from the r2 pool constant. */
void port_Array16_InitFloatPairs(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    ctx->gpr[4] = 0;
    ctx->gpr[0] = 0x10;
    g_w32(ctx, p, 0);
    p += 4;
    /* f32 0.0 from the r2 pool: initial value of every float in the 16 pairs */
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x6944));
    for (int i = 0; i < 16; i++) {
        write_f32(ctx, p + 4, ctx->fpr[0]);
        write_f32(ctx, p, ctx->fpr[0]);
        p += 8;
    }
    ctx->gpr[3] = p;
}

/** 800DDF4C PSO3_TPlyOnCountOver_FreeToGameHeap (10 instructions). Frees self to the heap at -0x58B0(r13). */
void port_TPlyOnCountOver_FreeToGameHeap(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = self;
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(GAME_HEAP_SLOT));
    guest_call(ctx, PSO3_Heap_FreeTo, ctx->gpr[3], self);
    port_frame_leave(ctx, 0x10);
}

/** 800DDF74 PSO3_Heap_AllocFrom_Thunk2 (10 instructions). Allocates `size` bytes from the heap pointed to by the global. */
void port_Heap_AllocFrom_Thunk2(CPUState* ctx) {
    const u32 size = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = size;
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(GAME_HEAP_SLOT));
    guest_call(ctx, PSO3_Heap_AllocFrom_8009E8B4, ctx->gpr[3], size);
    port_frame_leave(ctx, 0x10);
}

/** 800ECACC PSO3_Object_ProcessB (12 instructions). Calls Clear2WordsF on self and returns self. */
void port_Object_ProcessB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Struct_Clear2WordsF, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800ECAFC PSO3_Record_Clear18 (11 instructions). Zeroes 0x18 bytes at self. */
void port_Record_Clear18(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 off = 0;
    ctx->gpr[5] = 0;
    for (int i = 0; i < 4; i++) {
        g_w32(ctx, self + off, 0);
        off += 4;
    }
    ctx->gpr[4] = off;
    ctx->gpr[0] = 0;
    g_w32(ctx, self + 0x10, 0);
    g_w32(ctx, self + 0x14, 0);
}

/** 800EF3B4 PSO3_GetClassBaseStats (13 instructions). Clamps the class index to 0..11 and returns the table entry. */
void port_GetClassBaseStats(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* class index 0..11 selects the word in the base-stats table */
    const s8 idx = (s8)guest_call(ctx, PSO3_TObjPlayer_ClampIndex0To11);
    const u32 base = 0x804511B8u; /* lis -0x7fbb; addi 0x11b8 */
    ctx->gpr[3] = g_u32(ctx, base + ((u32)(s32)idx << 2));
    port_frame_leave(ctx, 0x10);
}

/** 800F0348 PSO3_ByteSwap32InPlace_ThunkP (13 instructions). Byte-swaps the two words at self and self+4. */
void port_ByteSwap32InPlace_ThunkP(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap32InPlace, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F05CC PSO3_SlotData_Init_Thunk (13 instructions). Inits slot data at self+4, returns self. */
void port_SlotData_Init_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_SlotData_Init, self + 4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801281CC PSO3_SysInit_Table81d0_Init (10 instructions). Fills 4 words at 0x804A81D0 with -1. */
void port_SysInit_Table81d0_Init(CPUState* ctx) {
    const u32 base = 0x804A81D0u; /* lis -0x7fb5; addi -0x7e30 */
    u32 off = 0;
    ctx->gpr[0] = 4;
    ctx->gpr[4] = base;
    ctx->gpr[5] = 0xFFFFFFFFu;
    ctx->ctr = 4;
    while (ctx->ctr != 0) {
        g_w32(ctx, base + off, 0xFFFFFFFFu);
        off += 4;
        ctx->ctr--;
    }
    ctx->gpr[3] = off;
}

/** 8012A384 PSO3_TMedicalCenterMes_ClearSlotsA (10 instructions). Zeroes the four words at 0x804A8288. */
void port_TMedicalCenterMes_ClearSlotsA(CPUState* ctx) {
    const u32 base = G_MEDICAL_CENTER_MES_SLOTS; /* lis -0x7fb5; addi -0x7d78 */
    u32 off = 0;
    for (int i = 0; i < 4; i++) {
        g_w32(ctx, base + off, 0);
        off += 4;
    }
    ctx->gpr[0] = 4;
    ctx->gpr[3] = off;
    ctx->gpr[4] = base;
    ctx->gpr[5] = 0;
    ctx->ctr = 0;
}

/** 80131510 PSO3_Vis_SetPreRetraceCallback_Thunk (10 instructions). VISetPreRetraceCallback(0x8013181C). */
void port_Vis_SetPreRetraceCallback_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = PSO3_Stub_Nop_BN; /* lis -0x7fed; addi 0x181c */
    guest_call(ctx, SDK_VISetPreRetraceCallback, PSO3_Stub_Nop_BN);
    port_frame_leave(ctx, 0x10);
}

/** 801333E0 PSO3_SysInit_Table4aa048_Term (12 instructions). memset(0x804AA048, 0, 0x240). */
void port_SysInit_Table4aa048_Term(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, SDK_memset, G_TSWITCH_FLAG_TABLE /* lis -0x7fb5; addi -0x5fb8 */, 0, SYSINIT_TABLE_A_BYTES);
    port_frame_leave(ctx, 0x10);
}

/** 8014A2F8 PSO3_Window_CopyLayoutSlotO (12 instructions). Copies the 77E0 slot, then sets it to 3 and sets the r13-0x4FF0 flag to 1. */
void port_Window_CopyLayoutSlotO(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Copy77E0To77DC);
    /* slot = 3, then raise the flag */
    g_w32(ctx, SMALL_DATA(SLOT_77E0), 3);
    g_w32(ctx, SMALL_DATA(SLOT_4FF0), 1);
    ctx->gpr[3] = 3;
    ctx->gpr[0] = 1;
    port_frame_leave(ctx, 0x10);
}

/** 8014A750 PSO3_Copy77E0To77DC_D (12 instructions). Runs Copy77E0To77DC, then clears -0x77e0(r13) and sets -0x4ff0(r13)=1. */
void port_Copy77E0To77DC_D(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Copy77E0To77DC);
    /* slot = 0, then raise the flag */
    ctx->gpr[3] = 0;
    ctx->gpr[0] = 1;
    g_w32(ctx, SMALL_DATA(SLOT_77E0), 0);
    g_w32(ctx, SMALL_DATA(SLOT_4FF0), 1);
    port_frame_leave(ctx, 0x10);
}

/** 8014AC94 PSO3_InitTable_RunReverseViaThunk (11 instructions). Runs InitTable_RunReverse on a fixed table with count 0x38. */
void port_InitTable_RunReverseViaThunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_InitTable_RunReverse, G_SESSION_INITTAB_A /* lis -0x7fba; addi -0x6270 */, INITTABLE_COUNT_38);
    port_frame_leave(ctx, 0x10);
}

/** 8014ACC0 PSO3_InitTable_RunForwardViaThunk (11 instructions). Calls InitTable_RunForward(0x80459D90, 0x38). */
void port_InitTable_RunForwardViaThunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_InitTable_RunForward, G_SESSION_INITTAB_A /* lis -0x7fba; addi -0x6270 */, INITTABLE_COUNT_38);
    port_frame_leave(ctx, 0x10);
}

/** 8018F3A0 PSO3_TObjCMMainMenu_GetPad (12 instructions). Returns the pad word at table[index] (index from ReturnZeroB). */
void port_TObjCMMainMenu_GetPad(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 idx = guest_call(ctx, PSO3_TObjCMName_ReturnZeroB);
    const u32 table = G_BATTLE_SEAT_TABLE; /* lis -0x7fb6; addi 0x2ac8 */
    ctx->gpr[4] = G_TEXT_MARKUP_BUFFER_HI;
    ctx->gpr[0] = idx << 2;
    ctx->gpr[3] = g_u32(ctx, table + (idx << 2));
    port_frame_leave(ctx, 0x10);
}

/** 8018F868 PSO3_Struct18_InitFromTable (12 instructions). Calls Struct18_CopyWords2 with a destination and a source table. */
void port_Struct18_InitFromTable(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Struct18_CopyWords2, G_CMM_INPUT_STATE /* lis -0x7fb3; addi 0x4c38 */, G_CMM_INPUT_STATE_INIT /* lis -0x7fc0; addi 0x7e20 */);
    port_frame_leave(ctx, 0x10);
}

/** 8018F8CC PSO3_TObjCMMainMenu_SetHintPos (11 instructions). Copies the Vec2 at r3 into the hint position at 0x804657DC. */
void port_TObjCMMainMenu_SetHintPos(CPUState* ctx) {
    const u32 src = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[5] = G_SYSFREE_ARG_BLOCK; /* lis -0x7fba */
    guest_call(ctx, PSO3_Vec2_Copy_8002AE98, G_ICON_LAYOUT_TABLE /* lis -0x7fba; addi 0x57dc */, src);
    port_frame_leave(ctx, 0x10);
}

/** 8018F8F8 PSO3_TableD4c50_Init8x3 (10 instructions). Sets 7 words (stride 0xC) of the table to 1. */
void port_TableD4c50_Init8x3(CPUState* ctx) {
    u32 p = G_PROPORTION_TABLE; /* lis -0x7fb3; addi 0x4c50 */
    ctx->gpr[0] = 7;
    for (int i = 0; i < 7; i++) {
        g_w32(ctx, p, 1);
        p += 0xC;
    }
    ctx->gpr[4] = p;
    ctx->gpr[3] = 1;
}

/** 80196298 PSO3_StaticInit_Clear6B (10 instructions). Zeroes six words at a static table. */
void port_StaticInit_Clear6B(CPUState* ctx) {
    const u32 base = G_EFFECT_SLOTS; /* lis -0x7fb3; addi 0x4cc8 */
    u32 off = 0;
    int i;
    ctx->gpr[5] = 0;
    ctx->gpr[0] = 6;
    ctx->gpr[4] = base;
    for (i = 0; i < 6; i++) {
        g_w32(ctx, base + off, 0);
        off += 4;
    }
    ctx->gpr[3] = off;
    ctx->ctr = 0;
}

/** 801962C0 PSO3_StaticInit_Clear6 (11 instructions). Clears byte -0x4de4(r13) and six words at 0x804D4CC8. */
void port_StaticInit_Clear6(CPUState* ctx) {
    const u32 base = G_EFFECT_SLOTS; /* lis -0x7fb3; addi 0x4cc8 */
    u32 off = 0;
    g_w8(ctx, SMALL_DATA(-0x4DE4), 0);
    for (int i = 0; i < 6; i++) {
        g_w32(ctx, base + off, 0);
        off += 4;
    }
    ctx->gpr[5] = 0;
    ctx->gpr[4] = base;
    ctx->gpr[0] = 6;
    ctx->ctr = 0;
    ctx->gpr[3] = off;
}

/** 801AC858 PSO3_Mode_GetVariantKind (12 instructions). Returns 2 if Global_Get55c4() > 0 (signed), else 0. */
void port_Mode_GetVariantKind(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const s32 value_55c4 = (s32)guest_call(ctx, PSO3_Global_Get55c4);
    ctx->gpr[3] = (value_55c4 > 0) ? 2 : 0;
    port_frame_leave(ctx, 0x10);
}

/** 801D7368 PSO3_TempHeap_FreeTo (10 instructions). Calls Heap_FreeTo(heap at -0x58B0(r13), arg). */
void port_TempHeap_FreeTo(CPUState* ctx) {
    const u32 ptr = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = ptr;
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(GAME_HEAP_SLOT));
    guest_call(ctx, PSO3_Heap_FreeTo, ctx->gpr[3], ptr);
    port_frame_leave(ctx, 0x10);
}

/** 801D7390 PSO3_Heap_AllocGame58B0 (10 instructions). Allocates size bytes from the heap pointer at r13-0x58B0. */
void port_Heap_AllocGame58B0(CPUState* ctx) {
    const u32 size = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Heap_AllocFrom_8009E8B4, g_u32(ctx, SMALL_DATA(GAME_HEAP_SLOT)), size);
    port_frame_leave(ctx, 0x10);
}

/** 802353C4 PSO3_Mem_ZeroThunkN (10 instructions). memset(self, -1, 10). */
void port_Mem_ZeroThunkN(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, SDK_memset, self, 0xFFFFFFFFu, 0xA);
    port_frame_leave(ctx, 0x10);
}

/** 802905C0 PSO3_StaticInit_Clear8 (10 instructions). Zeroes 4 words at the static block (only the first blr-terminated routine). */
void port_StaticInit_Clear8(CPUState* ctx) {
    const u32 base = G_CCENTRY_CELL_TABLE; /* lis -0x7fb1; addi 0x2510 */
    u32 off = 0;
    ctx->gpr[5] = 0;
    ctx->gpr[4] = base;
    ctx->gpr[0] = 4;
    for (int i = 0; i < 4; i++) {
        g_w32(ctx, base + off, 0);
        off += 4;
    }
    ctx->gpr[3] = off;
}

/** 802998EC PSO3_StaticInit_Set4x2B (10 instructions). Sets four words at a static table to 2. */
void port_StaticInit_Set4x2B(CPUState* ctx) {
    const u32 base = G_SHOP_TRADE_MODE_BY_AREA; /* lis -0x7fb1; addi 0x2538 */
    u32 off = 0;
    int i;
    ctx->gpr[5] = 2;
    ctx->gpr[0] = 4;
    ctx->gpr[4] = base;
    for (i = 0; i < 4; i++) {
        g_w32(ctx, base + off, 2);
        off += 4;
    }
    ctx->gpr[3] = off;
    ctx->ctr = 0;
}

/** 802C99D4 PSO3_Object_CheckTime (11 instructions). Returns (Global_Get6978() == 0x18). */
void port_Object_CheckTime(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 value_6978 = guest_call(ctx, PSO3_Global_Get6978);
    ctx->gpr[3] = (value_6978 == 0x18) ? 1u : 0u;
    port_frame_leave(ctx, 0x10);
}

/** 802E4E50 PSO3_Counter_InitSelf (12 instructions). Clears the six shorts record and returns self. */
void port_Counter_InitSelf(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Record_ClearSixShorts, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802E4F64 PSO3_MemPool_FreeGlobal (11 instructions). Frees the global pool pointer via FreeAligned if non-null. */
void port_MemPool_FreeGlobal(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 pool = g_u32(ctx, G_BLOCK_FILE_HANDLE);
    ctx->gpr[3] = pool;
    if (pool) guest_call(ctx, PSO3_MemPool_FreeAligned, pool);
    port_frame_leave(ctx, 0x10);
}

/** 802FB6F8 PSO3_TObject_SetParent_Thunk2 (12 instructions). If self->0x20 is non-null, SetParent(that, self). */
void port_TObject_SetParent_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* parent (if any) gets self attached */
    ctx->gpr[4] = self;
    ctx->gpr[3] = g_u32(ctx, self + OBJ_PARENT);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_TObject_SetParent, ctx->gpr[3], self);
    port_frame_leave(ctx, 0x10);
}
