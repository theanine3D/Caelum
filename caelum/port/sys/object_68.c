/* Batch68 readable ports: small destructors, clamped byte setters, thunks, memory card helpers (temp/audit_1108/b68) (pso_ep3_ports_batch68.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/* Field offsets, small-data (r13-relative) slots and flags used by the functions below. */
enum {
    TABLE_SLOTS = 0x110,          /* u16[3] slot table in the Table_Process3 object */
    TASK_FLAG_PENDING = 0x200,    /* flag OR-ed into every task's flags word */
    TASK_NEXT = 0x38,             /* next task in the task list */
    SD_TASK_LIST = -0x5C00,       /* head of the task list */
    CAMDATA_BITS = 0x10,          /* word holding the 3-bit field read by GetCurrentGameData_Thunk3 */
    SD_ZERO_BUF = -0x55E0,        /* buffer cleared for 0x10000 bytes */
    SD_ZERO_WORD_A = -0x55DC,
    SD_ZERO_WORD_B = -0x55D8,
    SD_ZERO_DONE = -0x55D4,       /* set to 1 once the buffer is cleared */
    SD_UI_OBJECT_12 = -0x548C,    /* object marked for delete by MarkForDelete_Thunk12 */
    SD_CARD_ARG_A = -0x53E4,      /* memory card write: stored arg */
    SD_CARD_ARG_B = -0x53D4,      /* memory card write: 3rd file arg */
    SD_CARD_ARG_C = -0x53E0,      /* memory card write: 4th file arg */
    SD_CARD_BUSY = -0x5ECC,       /* busy flag set before the write */
    SD_CARD_CLOSE_OK = -0x53C8,   /* 1 when the system file closed with result 0 */
    SD_FREE_PTR = -0x5270,        /* pointer freed and cleared */
    SD_FREE_PTR_AUX = -0x526C,    /* companion word cleared with SD_FREE_PTR */
    SD_LOBBY_OBJ = -0x49B8,       /* TObjLobby created by Heap_AllocThunk17 */
    SD_UI_OBJECT_18 = -0x4150,    /* global object whose member is marked for delete */
    CARDMAP_UI_OBJ = 0x5A18,   /* member passed to MarkForDelete */
    IDENT_BYTE_3A0 = 0x3A0,       /* signed byte tested by GetCurrentIdentity_Thunk2 */
    TABLE_ENTRY_STRIDE = 0x14,    /* bytes per table entry in TableStride20_FindShort */
    STK_SEL_INDEX = 8,            /* stack slot: in/out index for Table_SelectByThreshold */
    STK_SEL_TABLE = 0xC,          /* stack slot: out table pointer */
    OBJ_INDEXED_BASE = 0x2CC,     /* word array indexed by the signed half at +0x40 */
    OBJ_INDEX_HALF = 0x40,
    OBJ_FLAGS_3C = 0x3C,          /* flags word, bit 0 set by Flags4_ClearBit1_Thunk */
    OBJ_SUB_24 = 0x24,            /* sub-object whose Flags4 bit is cleared */
    VEC2_DST_34 = 0x34,           /* Vec2 copied into by Vec2_Copy_Thunk10 */
    VEC2_MODE_54 = 0x54,          /* mode word set to 3 after the copy */
    VT_FIELD_10 = 0x10,           /* vtable slot of the Vt80446c9c object */
    VT_FIELD_8 = 8,               /* vtable slot of the Vt804863c0 object */
    PKEDIT_BYTE10 = 0xA,          /* TPlyPKEditor setting bytes continue the series of ply_pkeditor.c */
    PKEDIT_BYTE11 = 0xB,
    PKEDIT_BYTE12 = 0xC,
    PKEDIT_BYTE13 = 0xD,
    PKEDIT_BYTE14 = 0xE
};

/** 80014EE4 PSO3_Table_Process3 (15 instructions). Copy 2 bytes (r5) into table slot r4 at self+0x110 when r4 < 3. */
void port_Table_Process3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Only slots 0..2 exist; copy the 2-byte value into the slot. */
    if ((s32)arg4 < 3) {
        guest_call(ctx, PSO3_Struct_Copy2Bytes, self + (arg4 << 1) + TABLE_SLOTS, arg5);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8004D9AC PSO3_Frame_RunForeverAndFlagTasks (16 instructions). Runs frame loop, then ORs 0x200 into every task in the list at -0x5c00(r13) (next at +0x38). */
void port_Frame_RunForeverAndFlagTasks(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Run the frame loop first, then flag every queued task as pending. */
    guest_call(ctx, PSO3_Frame_RunForever);
    u32 task = g_u32(ctx, SMALL_DATA(SD_TASK_LIST));
    ctx->gpr[3] = task;
    while (task != 0) {
        g_w32(ctx, task, g_u32(ctx, task) | TASK_FLAG_PENDING);
        task = g_u32(ctx, task + TASK_NEXT);
        ctx->gpr[3] = task;
    }
    port_frame_leave(ctx, 0x10);
}

/** 80067C40 PSO3_ByteSwap32InPlace_ThunkM (14 instructions). Byte-swap the u32 at self+0x10, then at self+0xC. */
void port_ByteSwap32InPlace_ThunkM(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x10);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0xC);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80093BE8 PSO3_SysFree_ThunkAC (15 instructions). Frees self via PSO3_SysFree when self != 0 and (s16)arg4 > 0; returns self. */
void port_SysFree_ThunkAC(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0 && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Record fields (named in readability round 3). */
enum {
    RECORD_SECOND_BLOCK = 0x24,   /* second nine-field block (first block is at +0) */
};

/** 80093D8C PSO3_Record_CopyTwoBlocks (16 instructions). Copy two nine-field blocks (offset 0 and 0x24) from src to self; returns self. */
void port_Record_CopyTwoBlocks(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = src;
    guest_call(ctx, PSO3_Record_CopyNineFields, self, src);
    guest_call(ctx, PSO3_Record_CopyNineFields, self + RECORD_SECOND_BLOCK, src + RECORD_SECOND_BLOCK);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80099848 PSO3_TLOC_ListClear_FreeBuffer (15 instructions). Frees self via PSO3_SysFree when self is nonnull and (s16)arg4 > 0; returns self. */
void port_TLOC_ListClear_FreeBuffer(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009A668 PSO3_Object_CompareIndex (16 instructions). Returns 1 when low 16 bits of GetHalf4(self) equal low 16 bits of arg4, else 0. */
void port_Object_CompareIndex(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg4;
    const u32 half = guest_call(ctx, PSO3_Object_GetHalf4, self, arg4) & 0xFFFFu;
    ctx->gpr[3] = (half == (arg4 & 0xFFFFu)) ? 1u : 0u;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009AF18 PSO3_TMainCursor_Color_Ctor (14 instructions). Runs ProcessD and SetCardId thunk on self; returns self. */
void port_TMainCursor_Color_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Object_ProcessD, self);
    guest_call(ctx, PSO3_TLOC_Start_SetCardId_Thunk, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009AF98 PSO3_Vt80446c9c_Ctor (15 instructions). Stores vtable 0x80446C9C at +0x10, runs Struct_Init4Floats2, returns self. */
void port_Vt80446c9c_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    ctx->gpr[4] = 0x80440000u; /* lis -0x7fbc */
    ctx->gpr[0] = G_VTABLE_TMAINCURSOR_SUB; /* lis -0x7fbc; addi 0x6c9c */
    g_w32(ctx, self + VT_FIELD_10, G_VTABLE_TMAINCURSOR_SUB);
    guest_call(ctx, PSO3_Struct_Init4Floats2, self, 0x80440000u);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009D438 PSO3_TLockOnCursor_Sub_Dtor (15 instructions). Frees self when non-null and (s16)flags > 0; returns self. */
void port_TLockOnCursor_Sub_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0 && (s16)arg4 > 0) {
        guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009D474 PSO3_TLockOnCursor_Sub_Dtor_b (15 instructions). Frees self via PSO3_SysFree when self != 0 and (s16)arg4 > 0; returns self. */
void port_TLockOnCursor_Sub_Dtor_b(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0 && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009D568 PSO3_TLockOnCursor_CandidateSub_Dtor (15 instructions). Frees self via PSO3_SysFree when self is nonnull and (s16)arg4 > 0; returns self. */
void port_TLockOnCursor_CandidateSub_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009E570 PSO3_Array200_RemoveByLookup (15 instructions). Looks up element for arg4 then removes it by value. */
void port_Array200_RemoveByLookup(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 value = guest_call(ctx, PSO3_Object_GetAtAc, arg4);
    guest_call(ctx, PSO3_Array200_RemoveByValue, self, value);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800A1AC8 PSO3_TMovie_WaitForDisc (15 instructions). Loops: DVDCheckDisk; if 0 draw disc status screen; if 0 end frame; repeat. */
void port_TMovie_WaitForDisc(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    for (;;) {
        if (guest_call(ctx, SDK_DVDCheckDisk) != 0) break;
        if (guest_call(ctx, PSO3_Disc_DrawStatusScreen) != 0) break;
        guest_call(ctx, PSO3_Frame_End_800FC81C);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800C89EC PSO3_GetCurrentGameData_Thunk3 (14 instructions). Returns bits 13..15 of word 0x10 of the current game data, or 0. */
void port_GetCurrentGameData_Thunk3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Extract bits 13..15 of the game data word, 0 when there is no game data. */
    const u32 data = guest_call(ctx, PSO3_GetCurrentGameData);
    if (data == 0) ctx->gpr[3] = 0;
    else ctx->gpr[3] = (g_u32(ctx, data + CAMDATA_BITS) >> 13) & 7;
    port_frame_leave(ctx, 0x10);
}

/** 800C8DBC PSO3_Mem_ZeroThunkW (16 instructions). Zeroes two small-data words, memsets the buffer at -0x55E0(r13) for 0x10000 bytes, sets flag -0x55D4(r13)=1. */
void port_Mem_ZeroThunkW(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Reset the two counters, clear the buffer (0x10000 bytes), mark it ready. */
    const u32 buf = g_u32(ctx, SMALL_DATA(SD_ZERO_BUF));
    g_w32(ctx, SMALL_DATA(SD_ZERO_WORD_A), 0);
    g_w32(ctx, SMALL_DATA(SD_ZERO_WORD_B), 0);
    guest_call(ctx, SDK_memset, buf, 0, 0x10000);
    g_w32(ctx, SMALL_DATA(SD_ZERO_DONE), 1);
    port_frame_leave(ctx, 0x10);
}

/** 800D2A98 PSO3_Object_SetByteIndexed (16 instructions). Selects sub-record, sets byte (arg6) at index arg5. */
void port_Object_SetByteIndexed(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = arg5;
    ctx->gpr[31] = arg6;
    /* Pick the sub-record, then store the byte at its slot arg5. */
    const u32 base = guest_call(ctx, PSO3_Object_SelectSub4Or14, self, arg4);
    ctx->gpr[0] = arg5 << 2;
    guest_call(ctx, PSO3_Record_SetByte0, base + (arg5 << 2), arg6 & 0xFFu);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB578 PSO3_Object_InitTwoSubs (14 instructions). Init3Floats on self and self+0xC, returns self. */
void port_Object_InitTwoSubs(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Struct_Init3Floats, self);
    guest_call(ctx, PSO3_Struct_Init3Floats, self + 0xC);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DD880 PSO3_TPlyOnCountOver_MoveSpeed_Init (15 instructions). SetFloat0(self, const), then SetU32At4(self, 0). */
void port_TPlyOnCountOver_MoveSpeed_Init(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x6950));
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TPlyOnCountOver_SetFloat0, self);
    guest_call(ctx, PSO3_TPlyOnCountOver_SetU32At4, self, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E9D54 PSO3_SysFree_Thunk32 (15 instructions). Frees self via PSO3_SysFree when self != 0 and (s16)arg4 > 0; returns self. */
void port_SysFree_Thunk32(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0 && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED4A8 PSO3_Object_SetByteE (16 instructions). Stores byte arg at +0xE; if arg&0xFF >= 2 uses stub 800ED154 result instead. */
void port_Object_SetByteE(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 value = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((value & 0xFF) >= 2) {
        value = guest_call(ctx, PSO3_Stub_Return0_C, self);
        ctx->gpr[4] = value;
    }
    g_w8(ctx, self + PKEDIT_BYTE14, (u8)value);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED4E8 PSO3_TPlyPKEditor_SetClampedByteAtD (16 instructions). Store byte r4 at self+0xD; if (u8)r4 >= 2 store Stub_Return0_D() result instead. */
void port_TPlyPKEditor_SetClampedByteAtD(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 value = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[0] = value & 0xFF;
    ctx->gpr[31] = self;
    if ((value & 0xFF) >= 2) {
        value = guest_call(ctx, PSO3_Stub_Return0_D, self, value);
    }
    g_w8(ctx, self + PKEDIT_BYTE13, (u8)value);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED528 PSO3_TPlyPKEditor_SetClampedByteAtC (16 instructions). Stores byte arg4 at self+0xC; if (arg4 & 0xFF) >= 3 stores the Return0_E result instead. */
void port_TPlyPKEditor_SetClampedByteAtC(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 value = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((value & 0xFFu) >= 3u) {
        value = guest_call(ctx, PSO3_Stub_Return0_E, self, value);
        ctx->gpr[4] = value;
    }
    g_w8(ctx, self + PKEDIT_BYTE12, (u8)value);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED568 PSO3_TPlyPKEditor_SetClampedByteAtB (16 instructions). Stores byte arg4 at self+0xB; if (arg4 & 0xFF) >= 2 stores PSO3_Stub_Return0_F result instead. */
void port_TPlyPKEditor_SetClampedByteAtB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 val = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((val & 0xFF) >= 2) {
        val = guest_call(ctx, PSO3_Stub_Return0_F, self);
        ctx->gpr[4] = val;
    }
    g_w8(ctx, self + PKEDIT_BYTE11, (u8)val);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED5A8 PSO3_TPlyPKEditor_SetClampedByteAtA (16 instructions). Stores byte at +0xA; values >= 2 are replaced by the stub's result. */
void port_TPlyPKEditor_SetClampedByteAtA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 value = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[0] = value & 0xFFu;
    ctx->gpr[31] = self;
    if ((value & 0xFFu) >= 2u) {
        value = guest_call(ctx, PSO3_Stub_Return0_G, self);
        ctx->gpr[4] = value;
    }
    g_w8(ctx, self + PKEDIT_BYTE10, (u8)value);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800ED5E8 PSO3_TPlyPKEditor_SetClampedByteAt9 (16 instructions). Stores byte arg at +9; if arg&0xFF >= 2 uses stub 800ED280 result instead. */
void port_TPlyPKEditor_SetClampedByteAt9(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 value = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((value & 0xFF) >= 2) {
        value = guest_call(ctx, PSO3_Stub_Return0_H, self);
        ctx->gpr[4] = value;
    }
    g_w8(ctx, self + 9, (u8)value);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F4180 PSO3_ByteSwapU16At2U32At4Alt9 (13 instructions). Byte-swaps U16@+2/U32@+4 then U32 at +8. */
void port_ByteSwapU16At2U32At4Alt9(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap_U16At2_U32At4, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F4210 PSO3_Rec8_Copy_b_Thunk6 (15 instructions). Calls PSO3_Rec8_Copy_b(self, src), then copies word at +8; returns self. */
void port_Rec8_Copy_b_Thunk6(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = src;
    guest_call(ctx, PSO3_Rec8_Copy_b, self, src);
    g_w32(ctx, self + 8, g_u32(ctx, src + 8));
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F5670 PSO3_ByteSwapU16At2U32At4Alt7 (13 instructions). Swaps U16 at +2 (800EFF00) then U16At2/U32At4 on self+4. */
void port_ByteSwapU16At2U32At4Alt7(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    guest_call(ctx, PSO3_ByteSwap_U16At2_U32At4, self + 4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F56A4 PSO3_Nop_Thunk6 (13 instructions). Calls Nop_80026208(self+4); returns self. */
void port_Nop_Thunk6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nop_80026208, self + 4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8010D514 PSO3_Object_MarkForDelete_Thunk12 (13 instructions). Marks the object in -0x548C(r13) for delete and clears the slot. */
void port_Object_MarkForDelete_Thunk12(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, SMALL_DATA(SD_UI_OBJECT_12));
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        ctx->gpr[0] = 0;
        g_w32(ctx, SMALL_DATA(SD_UI_OBJECT_12), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8011592C PSO3_MemCard_WriteSystemFile (15 instructions). Stores arg3 to SD, sets busy flag, tail-calls MemCard_WriteFile. */
void port_MemCard_WriteSystemFile(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[4] = G_STR_CARD_SYSTEM; /* lis -0x7fbb; addi 0x52e4 */
    ctx->gpr[0] = 1;
    g_w32(ctx, SMALL_DATA(SD_CARD_ARG_A), arg3);
    const u32 r5 = g_u32(ctx, SMALL_DATA(SD_CARD_ARG_B));
    g_w32(ctx, SMALL_DATA(SD_CARD_BUSY), 1);
    const u32 r6 = g_u32(ctx, SMALL_DATA(SD_CARD_ARG_C));
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    guest_call(ctx, PSO3_MemCard_WriteFile, arg3, G_STR_CARD_SYSTEM, r5, r6);
    port_frame_leave(ctx, 0x10);
}

/** 801174CC PSO3_MemCard_CloseSystemFile_Thunk (15 instructions). Closes system file (arg 0); sets flag -0x53c8(r13) = 1 if it returned 0 else 0. */
void port_MemCard_CloseSystemFile_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* The flag ends up 1 only when the close succeeded (returned 0). */
    const u32 result = guest_call(ctx, PSO3_MemCard_CloseSystemFile, 0);
    g_w32(ctx, SMALL_DATA(SD_CARD_CLOSE_OK), 0);
    if (result == 0) g_w32(ctx, SMALL_DATA(SD_CARD_CLOSE_OK), 1);
    port_frame_leave(ctx, 0x10);
}

/** 80123674 PSO3_SysFreeIfNotNull_Thunk3 (14 instructions). If ptr at -0x5270(r13) non-null: free it, clear it and -0x526c(r13). */
void port_SysFreeIfNotNull_Thunk3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 ptr = g_u32(ctx, SMALL_DATA(SD_FREE_PTR));
    ctx->gpr[3] = ptr;
    if (ptr != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, ptr);
        g_w32(ctx, SMALL_DATA(SD_FREE_PTR), 0);
        g_w32(ctx, SMALL_DATA(SD_FREE_PTR_AUX), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8014E914 PSO3_Vec2_Copy_Thunk10 (14 instructions). Vec2_Copy(self+0x34, r4), then store 3 at self+0x54. */
void port_Vec2_Copy_Thunk10(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Vec2_Copy_8002AE98, self + VEC2_DST_34, arg4);
    ctx->gpr[0] = 3;
    g_w32(ctx, self + VEC2_MODE_54, 3);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801863EC PSO3_GetCurrentIdentity_Thunk2 (15 instructions). Returns 1 when (s8)GetCurrentIdentity(0xFFFF)->byte[0x3A0] == -1, else 0. */
void port_GetCurrentIdentity_Thunk2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, 0x0000FFFFu /* lis 1; addi -1 */);
    const s32 b = (s32)(s8)g_u8(ctx, ident + IDENT_BYTE_3A0);
    const u32 diff = (u32)(-1 - b);
    ctx->gpr[0] = diff ? 0 : 1;
    ctx->gpr[3] = diff ? 0 : 1;
    port_frame_leave(ctx, 0x10);
}

/** 801896F0 PSO3_TableStride20_FindShort (15 instructions). Select table entry by threshold, returns signed short at entry*0x14. */
void port_TableStride20_FindShort(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + STK_SEL_INDEX, arg3);
    guest_call(ctx, PSO3_Table_SelectByThreshold, sp + STK_SEL_TABLE, sp + STK_SEL_INDEX);
    const u32 index = g_u32(ctx, sp + STK_SEL_INDEX);
    const u32 table = g_u32(ctx, sp + STK_SEL_TABLE);
    ctx->gpr[0] = index * TABLE_ENTRY_STRIDE;
    ctx->gpr[3] = (u32)(s32)g_s16(ctx, table + index * TABLE_ENTRY_STRIDE);
    port_frame_leave(ctx, 0x10);
}

/** 80195A18 PSO3_Vt804863c0_Ctor (15 instructions). Sets vtable 0x804663C0 at self+8, calls PSO3_Struct_Clear2WordsD(self); returns self. */
void port_Vt804863c0_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self + VT_FIELD_8, G_VTABLE_TPLY_MOTION_SET_IFACE_BASE /* lis -0x7fba; addi 0x63c0 */);
    guest_call(ctx, PSO3_Struct_Clear2WordsD, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801ABEB0 PSO3_TObj_GetU16_1C_Thunk6 (15 instructions). SetHalf0C(self, GetU16_1C(arg4)). */
void port_TObj_GetU16_1C_Thunk6(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 half = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, arg4);
    guest_call(ctx, PSO3_Object_SetHalf0C, self, half);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AC1BC PSO3_SysFree_Thunk28 (15 instructions). If self non-null and (s16)arg4 > 0: SysFree(self, arg4). Returns self. */
void port_SysFree_Thunk28(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0 && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AC1F8 PSO3_Object_InitZeroPair (15 instructions). Calls Stub_Nop_AX(self), zeroes self[0] and self[4]; returns self. */
void port_Object_InitZeroPair(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Stub_Nop_AX, self);
    ctx->gpr[0] = 0;
    ctx->gpr[3] = self;
    g_w32(ctx, self, 0);
    g_w32(ctx, self + 4, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801BA2D0 PSO3_Object_GetIndexed2cc (15 instructions). Returns word at self + 0x2CC + 4*GetSignedHalf2(self+0x40). */
void port_Object_GetIndexed2cc(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 idx = guest_call(ctx, PSO3_Object_GetSignedHalf2, self + OBJ_INDEX_HALF);
    ctx->gpr[0] = idx << 2;
    ctx->gpr[3] = g_u32(ctx, self + (idx << 2) + OBJ_INDEXED_BASE);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801BAF34 PSO3_Flags4_ClearBit1_Thunk (14 instructions). Sets bit 0 of self+0x3C, then calls Flags4_ClearBit1 on the object at self+0x24 if non-null. */
void port_Flags4_ClearBit1_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 flags = g_u32(ctx, self + OBJ_FLAGS_3C) | 1u;
    ctx->gpr[0] = flags;
    g_w32(ctx, self + OBJ_FLAGS_3C, flags);
    const u32 sub = g_u32(ctx, self + OBJ_SUB_24);
    ctx->gpr[3] = sub;
    if (sub != 0) guest_call(ctx, PSO3_Flags4_ClearBit1, sub);
    port_frame_leave(ctx, 0x10);
}

/** 801BF570 PSO3_MemCard_OpenByName_Thunk3 (13 instructions). Calls PSO3_MemCard_OpenByName(r3, name 0x804552E4, 1); returns (result == 0). */
void port_MemCard_OpenByName_Thunk3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 r = guest_call(ctx, PSO3_MemCard_OpenByName, ctx->gpr[3], G_STR_CARD_SYSTEM /* lis -0x7fbb; addi 0x52e4 */, 1);
    ctx->gpr[3] = (r == 0) ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/** 801D08A4 PSO3_SysFree_Thunk27 (15 instructions). Frees self via PSO3_SysFree when self is nonnull and (s16)arg4 > 0; returns self. */
void port_SysFree_Thunk27(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801D0A7C PSO3_Heap_AllocThunk17 (14 instructions). Allocates 0x24 bytes, runs BaseCtorFromMode on it if nonnull, stores the result at -0x49B8(r13). */
void port_Heap_AllocThunk17(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x24);
    if (obj) obj = guest_call(ctx, PSO3_TObjLobby_BaseCtorFromMode, obj);
    g_w32(ctx, SMALL_DATA(SD_LOBBY_OBJ), obj);
    port_frame_leave(ctx, 0x10);
}

/** 801D22AC PSO3_Bits32_Clear_Thunk5 (13 instructions). Bits32_Clear(self) then zero the word at +4. */
void port_Bits32_Clear_Thunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, self);
    ctx->gpr[0] = 0;
    g_w32(ctx, self + 4, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801D4B78 PSO3_SysFree_Thunk25 (15 instructions). Frees self via SysFree when non-null and (s16)arg4 > 0; returns self. */
void port_SysFree_Thunk25(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (self != 0 && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B6C58 PSO3_Object_MarkForDelete_Thunk18 (14 instructions). If the global object (SD -0x4150) exists, mark member +0x5A18 for delete and clear the global. */
void port_Object_MarkForDelete_Thunk18(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 obj = g_u32(ctx, SMALL_DATA(SD_UI_OBJECT_18));
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj + CARDMAP_UI_OBJ);
        ctx->gpr[0] = 0;
        g_w32(ctx, SMALL_DATA(SD_UI_OBJECT_18), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802EA90C PSO3_SysFree_Thunk20 (15 instructions). If self non-null and (s16)arg4 > 0: SysFree(self, arg4). Returns self. */
void port_SysFree_Thunk20(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0 && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
