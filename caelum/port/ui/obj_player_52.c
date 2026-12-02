/* Batch52: input, player state, table queries and packet conversion. */
#include "port.h"

/* Field offsets and constants used by the functions below. */
enum {
    DOOR_SE_POS = 0x38,            /* TObjCardCityDoor: position passed to the SE call */
    GAMEDATA_FLAGS = 0x10,         /* game data: bit field, bits 10..12 = value read by Thunk2 */
    GAMEDATA_PLAYERS_58 = 0x540,   /* game data: array of 0x58-byte entries */
    GAMEDATA_ENTRIES_54 = 0x960,   /* game data: array of 0x54-byte entries */
    CAMEDIT_FLAGS = 0x74,          /* TCameraEditor: u16 flags, bit 1 = confirm flag */
    CAMEDIT_WIDGET = 0x90,         /* TCameraEditor: widget to refresh */
    CTRL_OWNER = 0x40C,            /* TObjPlayer controller: owner object pointer */
    OWNER_VTABLE = 8,              /* owner: vtable pointer */
    VF_SLOT_0x78 = 0x78,           /* vtable offset of the called virtual method */
    PLAYER_PAD_MASK = 0x48,        /* pad-hold object: button mask */
    FLAG_TABLE_SLOTS = 0x28,       /* table: 12 signed-byte slots, stride 4, -1 = free */
    FLAG_TABLE_USED = 0x20,        /* table: 4 u16 slots, low byte 0xFF = unused */
    PLAYER_OBJ_REF_424 = 0x424,    /* player: non-zero when the bit-test object exists */
    OBJREF_TARGET = 0x1C,          /* object reference: pointer to the referenced object */
    SEPLAY_PACKED = 0x1C,          /* SE object: bits 5..8 hold the sound index */
    CINE_STATE = 0x28,             /* TCineCtrl: 1 = letterbox in, 2 = letterbox out */
    ALIVE_COUNTER_2C = 0x2C,       /* object: s16 counter, 0 = idle */
    STRBUF_DEST = 0x20,            /* string holder: text buffer */
    STRBUF_TERMINATOR = 0x8B,      /* string holder: last byte of the buffer, forced to 0 */
    EMBEDDED_OBJ_4C = 0x4C,        /* object: embedded sub-object cleared by Flags_AndNot */
    HDR_BYTE_1 = 1, HDR_BYTE_4 = 4 /* TextLine-style header bytes set by GlobalByte6CC8 */
};
#define DOOR_OPEN_SE 0x40049401u   /* sound id: door opens */
#define DOOR_CLOSE_SE 0x40049402u  /* sound id: door closes */
#define MASK_KEYS_80450784 G_KBD_PAD_KEYS /* 6 u32 keys compared by Table_OrMasksByKey */
#define MASK_VALUES_8045076C G_KBD_PAD_MASKS /* 6 u32 masks OR'd into the destination */


/* Copies a 0x34-byte record from r4 to r3 in 8-byte steps, mirroring the game loop. */
static void copy_record52(CPUState* ctx) {
    const u32 dest = ctx->gpr[3], src = ctx->gpr[4];
    g_w32(ctx, dest, g_u32(ctx, src));
    ctx->gpr[7] = g_u32(ctx, src + 4);
    ctx->gpr[4] = g_u32(ctx, src + 8);
    g_w32(ctx, dest + 4, ctx->gpr[7]);
    g_w32(ctx, dest + 8, ctx->gpr[4]);
    u32 from = src + 8, to = dest + 8;
    for (unsigned i = 0; i < 6; i++) {
        const u32 a = g_u32(ctx, from + 4), b = g_u32(ctx, from + 8);
        g_w32(ctx, to + 4, a); g_w32(ctx, to + 8, b);
        ctx->gpr[4] = a; ctx->gpr[0] = b;
        from += 8; to += 8;
    }
    ctx->gpr[5] = from; ctx->gpr[6] = to; ctx->ctr = 0;
}

/** 800F55AC PSO3_Nop_Thunk7 (13 instructions). */
void port_Nop_Thunk7(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Call the no-op constructor on the sub-object at +4. */
    guest_call(ctx, PSO3_Nop_80026208, self + 4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D2894 PSO3_Object_ProcessEntry (14 instructions). */
void port_Object_ProcessEntry(CPUState* ctx) {
    const u32 index = ctx->gpr[5], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = index;
    /* Pick the entry table, then test the entry at [index]. */
    const u32 entries = guest_call(ctx, PSO3_Object_SelectSub4Or14);
    guest_call(ctx, PSO3_Record_TestNotBit2, entries + (index << 2));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800C8A54 PSO3_GetCurrentGameData_Thunk2 (14 instructions). */
void port_GetCurrentGameData_Thunk2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* Returns bits 10..12 of the game data flags, or 0 without game data. */
    const u32 data = guest_call(ctx, PSO3_GetCurrentGameData);
    ctx->gpr[3] = data ? (g_u32(ctx, data + GAMEDATA_FLAGS) >> 10) & 7 : 0;
    port_frame_leave(ctx, 0x10);
}

/** 800E3A30 PSO3_TObjPlayer_GetBySlot_Thunk8 (14 instructions). */
void port_TObjPlayer_GetBySlot_Thunk8(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* Without the small-data object the result is the "no slot" id 0xFFFF. */
    ctx->gpr[3] = g_u32(ctx, G_SLOT_OBJ_ARRAY_4X18);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_TObjPlayer_GetBySlot_Thunk);
    else ctx->gpr[3] = 0xFFFF;
    port_frame_leave(ctx, 0x10);
}

/** 80025848 PSO3_Table_CountFree12 (14 instructions). */
void port_Table_CountFree12(CPUState* ctx) {
    const u32 table = ctx->gpr[3];
    /* Count the slots whose signed byte is -1 (free). */
    ctx->gpr[5] = 0;
    for (u32 i = 0; i < 12; i++) {
        ctx->gpr[0] = (u32)g_s8(ctx, table + FLAG_TABLE_SLOTS + i * 4);
        if ((s32)ctx->gpr[0] == -1) ctx->gpr[5]++;
    }
    ctx->gpr[4] = 48; ctx->ctr = 0; ctx->gpr[3] = ctx->gpr[5];
}

/** 800E864C PSO3_PlayerAct_Walk_End (14 instructions). */
void port_PlayerAct_Walk_End(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* End of walk: stop moving, then clear motion flag 0x100. */
    guest_call(ctx, PSO3_TObjPlayer_ClearVelocity);
    guest_call(ctx, PSO3_TObjMotion_ClearFlagsB0_80042A50, self, 0x100);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E7D64 PSO3_PlayerAct_Run_End (14 instructions). */
void port_PlayerAct_Run_End(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* End of run: clear motion flag 0x100, then stop moving. */
    guest_call(ctx, PSO3_TObjMotion_ClearFlagsB0_80042A50, self, 0x100);
    guest_call(ctx, PSO3_TObjPlayer_ClearVelocity, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800292B4 PSO3_ByteSwap_U16At2_U32At4 (14 instructions). */
void port_ByteSwap_U16At2_U32At4(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Network packet byte swap: u32 at +4, then u16 at +2. */
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 2);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E0EBC PSO3_PlayerAct_AnimState_End (14 instructions). */
void port_PlayerAct_AnimState_End(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* End of the anim state: clear flag 0x10000, then stop moving. */
    guest_call(ctx, PSO3_TObjMotion_ClearFlags30, self, 0x10000);
    guest_call(ctx, PSO3_TObjPlayer_ClearVelocity, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80025880 PSO3_Table_CountUsed4 (14 instructions). */
void port_Table_CountUsed4(CPUState* ctx) {
    const u32 table = ctx->gpr[3];
    /* Count the u16 slots whose low byte is not 0xFF (used). */
    ctx->gpr[5] = 0;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[0] = g_u16(ctx, table + FLAG_TABLE_USED + i * 2) & 0xFF;
        if (ctx->gpr[0] != 0xFF) ctx->gpr[5]++;
    }
    ctx->gpr[4] = 8; ctx->ctr = 0; ctx->gpr[3] = ctx->gpr[5];
}

/** 800B9240 PSO3_TObjCardCityDoor_PlayOpenSE (14 instructions). */
void port_TObjCardCityDoor_PlayOpenSE(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_SE_Play_80130608, DOOR_OPEN_SE, ctx->gpr[3] + DOOR_SE_POS, 0, 0);
    port_frame_leave(ctx, 0x10);
}

/** 800B9278 PSO3_TObjCardCityDoor_PlayCloseSE (14 instructions). */
void port_TObjCardCityDoor_PlayCloseSE(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_SE_Play_80130608, DOOR_CLOSE_SE, ctx->gpr[3] + DOOR_SE_POS, 0, 0);
    port_frame_leave(ctx, 0x10);
}

/** 800D2AD8 PSO3_Object_GetByteIndexed (15 instructions). */
void port_Object_GetByteIndexed(CPUState* ctx) {
    const u32 index = ctx->gpr[5], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = index;
    const u32 entries = guest_call(ctx, PSO3_Object_SelectSub4Or14);
    /* Read byte 0x1D of the entry at [index]. */
    ctx->gpr[3] = guest_call(ctx, PSO3_Object_GetByte1D, entries + (index << 2)) & 0xFF;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D2B70 PSO3_GetByte0_8009a5ccViaThunk (15 instructions). */
void port_GetByte0_8009a5ccViaThunk(CPUState* ctx) {
    const u32 index = ctx->gpr[5], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = index;
    const u32 entries = guest_call(ctx, PSO3_Object_SelectSub4Or14);
    ctx->gpr[3] = guest_call(ctx, PSO3_GetByte0_8009a5cc, entries + (index << 2)) & 0xFF;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006A7DC PSO3_Bits32_SetAndTest3_Thunk (15 instructions). */
void port_Bits32_SetAndTest3_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, G_TITEMLOAD_TEX_CACHE_A);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_Bits32_SetAndTest3);
    ctx->gpr[3] = g_u32(ctx, G_TITEMLOAD_TEX_CACHE_B);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_Bits32_SetAndTest3);
    port_frame_leave(ctx, 0x10);
}

/** 800E0EF4 PSO3_PlayerAct_AnimState_Update (15 instructions). */
void port_PlayerAct_AnimState_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Move with collision; if that did not move, fall back to plain velocity. */
    if (!guest_call(ctx, PSO3_TObjPlayer_TryMoveWithCollision)) guest_call(ctx, PSO3_TObjPlayer_ApplyVelocity, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800215E4 PSO3_TCameraEditor_ClearConfirmFlagAndRefresh (15 instructions). */
void port_TCameraEditor_ClearConfirmFlagAndRefresh(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 editor = ctx->gpr[3];
    g_w16(ctx, editor + CAMEDIT_FLAGS, g_u16(ctx, editor + CAMEDIT_FLAGS) & ~2u);
    ctx->gpr[3] = g_u32(ctx, editor + CAMEDIT_WIDGET);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_Widget_SetByte18AndRefresh, ctx->gpr[3], 1);
    port_frame_leave(ctx, 0x10);
}

/** 800AD334 PSO3_TNpcPlayer_ByteSwapSub40 (15 instructions). */
void port_TNpcPlayer_ByteSwapSub40(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2);
    guest_call(ctx, PSO3_TItem_ByteSwapVec2, self + 4);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x0C);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CDB7C PSO3_TObjPlayer_Controller_Vf78 (15 instructions). */
void port_TObjPlayer_Controller_Vf78(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* Forward to virtual method 0x78 of the owner; result is sign-extended s16. */
    const u32 owner = g_u32(ctx, ctx->gpr[3] + CTRL_OWNER);
    const u32 method = g_u32(ctx, g_u32(ctx, owner + OWNER_VTABLE) + VF_SLOT_0x78);
    ctx->gpr[12] = method; ctx->ctr = method;
    ctx->gpr[3] = (u32)(s32)(s16)guest_call(ctx, method, owner);
    port_frame_leave(ctx, 0x10);
}

/** 80025664 PSO3_ByteSwap16At2And32Alt42 (15 instructions). */
void port_ByteSwap16At2And32Alt42(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap32And16Alt3, self + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F4DF0 PSO3_ByteSwap16At2And32Alt17 (15 instructions). */
void port_ByteSwap16At2And32Alt17(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup);
    guest_call(ctx, PSO3_ByteSwap_U16At2_U32At4, self + 4);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x1C);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800FF018 PSO3_QuestThread_CreateAndCopy (15 instructions). */
void port_QuestThread_CreateAndCopy(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_QuestThread_CreateForScene_Thunk);
    /* Copy the HUD seat string into the thread. */
    guest_call(ctx, PSO3_Str_CopyN3, g_u32(ctx, G_GAME_HUD_SEAT) & 0xFFFF, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80029694 PSO3_Str_CopyN8 (15 instructions). */
void port_Str_CopyN8(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Copy at most 0x6B chars and force the terminator. */
    guest_call(ctx, SDK_strncpy, self + STRBUF_DEST, ctx->gpr[4], 0x6B);
    g_w8(ctx, self + STRBUF_TERMINATOR, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F5570 PSO3_ByteSwap16At2And32Alt15 (15 instructions). */
void port_ByteSwap16At2And32Alt15(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup);
    guest_call(ctx, PSO3_ByteSwap_U16At2_U32At4, self + 4);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x0C);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F6C18 PSO3_ByteSwap16At2And32Alt12 (15 instructions). */
void port_ByteSwap16At2And32Alt12(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D2A58 PSO3_Object_SetByteIndexed2 (16 instructions). */
void port_Object_SetByteIndexed2(CPUState* ctx) {
    const u32 index = ctx->gpr[5], saved_r30 = ctx->gpr[30];
    const u32 value = ctx->gpr[6], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = index;
    ctx->gpr[31] = value;
    const u32 entries = guest_call(ctx, PSO3_Object_SelectSub4Or14);
    guest_call(ctx, PSO3_Record_SetByte1, entries + (index << 2), value & 0xFF);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CA69C PSO3_Pad_IsHeldWithStick (16 instructions). */
void port_Pad_IsHeldWithStick(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* True when any button of the held mask is in the pad mask incl. stick. */
    const u32 mask = guest_call(ctx, PSO3_Pad_MaskWithStick);
    ctx->gpr[3] = (g_u32(ctx, self + PLAYER_PAD_MASK) & mask) != 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80025C6C PSO3_GameData_GetEntry58 (16 instructions). */
void port_GameData_GetEntry58(CPUState* ctx) {
    const u32 index = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = index;
    ctx->gpr[3] = guest_call(ctx, PSO3_GetCurrentGameData, 0xFFFF) + index * 0x58u + GAMEDATA_PLAYERS_58;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8002F350 PSO3_TextLine_Alloc_Thunk (16 instructions). */
void port_TextLine_Alloc_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Clear the first word, then allocate the text line. */
    g_w32(ctx, self, 0);
    guest_call(ctx, PSO3_TextLine_Alloc, self, 0, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800254FC PSO3_GameData_GetEntry54 (16 instructions). */
void port_GameData_GetEntry54(CPUState* ctx) {
    const u32 index = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = index;
    ctx->gpr[3] = guest_call(ctx, PSO3_GetCurrentGameData, 0xFFFF) + index * 0x54u + GAMEDATA_ENTRIES_54;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CD398 PSO3_TObjPlayer_SetFlag30_2000000AndNotify (16 instructions). */
void port_TObjPlayer_SetFlag30_2000000AndNotify(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Set flag 0x02000000 and clear the volume flags. */
    guest_call(ctx, PSO3_TObjFieldBase_OrFlags30, self, 0x02000000);
    guest_call(ctx, PSO3_TObjFieldBase_ClearVolumeFlags, self, 0, 1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009451C PSO3_GetGlobalByte6CC8ViaThunk (16 instructions). */
void port_GetGlobalByte6CC8ViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CC8);
    g_w8(ctx, self + HDR_BYTE_4, 0x3C); g_w8(ctx, self + HDR_BYTE_1, 3);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8002561C PSO3_Struct34_CopyB (16 instructions). */
void port_Struct34_CopyB(CPUState* ctx) {
    copy_record52(ctx);
}

/** 80025B34 PSO3_SE_Play_Thunk4 (16 instructions). */
void port_SE_Play_Thunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Play the sound with index = bits 5..8 of the packed field when bit 0 is set. */
    if (guest_call(ctx, PSO3_Object_Get0Bit0))
        guest_call(ctx, PSO3_SE_Play_Thunk3, (g_u32(ctx, self + SEPLAY_PACKED) >> 5) & 15);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CE8CC PSO3_TObjPlayer_TickDefenseBuff (17 instructions). */
void port_TObjPlayer_TickDefenseBuff(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Tick the defense buff only when the stored sub is outside the list. */
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredSubOutsideList)) guest_call(ctx, PSO3_TNpcGroupA_TickDefenseBuff, self);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D2A14 PSO3_Object_ProcessTwoSteps (17 instructions). */
void port_Object_ProcessTwoSteps(CPUState* ctx) {
    const u32 arg_r5 = ctx->gpr[5], saved_r29 = ctx->gpr[29];
    const u32 arg_r6 = ctx->gpr[6], saved_r30 = ctx->gpr[30];
    const u32 arg_r7 = ctx->gpr[7], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = arg_r5;
    ctx->gpr[30] = arg_r6;
    ctx->gpr[31] = arg_r7;
    /* Dispatch, then set byte [r5] to r6 on the returned object. */
    guest_call(ctx, PSO3_Object_DispatchFlag);
    guest_call(ctx, PSO3_Object_SetByteIndexed2, ctx->gpr[3], arg_r5, arg_r6, arg_r7);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800DDF08 PSO3_TLOC_Start_GetOwnerSlotThunk (17 instructions). */
void port_TLOC_Start_GetOwnerSlotThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Look up the owner player by slot and cache it at +4. */
    const u32 slot = guest_call(ctx, PSO3_TLOC_Start_GetOwnerSlot) & 0xFFFF;
    const u32 owner = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
    g_w32(ctx, self + 4, owner); ctx->gpr[3] = owner != 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EBDF4 PSO3_ObjRef1C_GetIfAlive (17 instructions). */
void port_ObjRef1C_GetIfAlive(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, g_u32(ctx, self + OBJREF_TARGET)) ? g_u32(ctx, self + OBJREF_TARGET) : 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80099CB8 PSO3_TLOC_Start_CopySlotEntry (17 instructions). */
void port_TLOC_Start_CopySlotEntry(CPUState* ctx) {
    const u32 dest = ctx->gpr[3], saved_r30 = ctx->gpr[30];
    const u32 src = ctx->gpr[4], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = dest;
    ctx->gpr[31] = src;
    /* Copy the card item, then the two u16 fields at +4 and +6. */
    guest_call(ctx, PSO3_LobbyPlayerEntry_CopyCardItem);
    g_w16(ctx, dest + 4, g_u16(ctx, src + 4));
    g_w16(ctx, dest + 6, g_u16(ctx, src + 6));
    ctx->gpr[3] = dest;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CA220 PSO3_Table_OrMasksByKey (17 instructions). */
void port_Table_OrMasksByKey(CPUState* ctx) {
    const u32 key = ctx->gpr[3], dest = ctx->gpr[4];
    /* OR every mask whose key matches into *dest. */
    ctx->gpr[8] = MASK_KEYS_80450784; ctx->gpr[6] = MASK_VALUES_8045076C;
    for (u32 i = 0; i < 6; i++) {
        ctx->gpr[0] = g_u32(ctx, MASK_KEYS_80450784 + i * 4);
        if (ctx->gpr[0] == key) {
            ctx->gpr[7] = g_u32(ctx, dest);
            ctx->gpr[0] = ctx->gpr[7] | g_u32(ctx, MASK_VALUES_8045076C + i * 4);
            g_w32(ctx, dest, ctx->gpr[0]);
        }
    }
    ctx->gpr[5] = 24; ctx->ctr = 0;
}

/** 800261C4 PSO3_ConstructArray_Thunk9 (17 instructions). */
void port_ConstructArray_Thunk9(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, SDK___construct_array, self, PSO3_Nop_80026208, 0, 8, 8);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E1094 PSO3_ByteSwap16And32At2Alt (17 instructions). */
void port_ByteSwap16And32At2Alt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 6);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E806C PSO3_TObjPlayer_CopySubHeaderRet_Thunk6 (17 instructions). */
void port_TObjPlayer_CopySubHeaderRet_Thunk6(CPUState* ctx) {
    const u32 dest = ctx->gpr[3], saved_r30 = ctx->gpr[30];
    const u32 src = ctx->gpr[4], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = dest;
    ctx->gpr[31] = src;
    /* Copy the sub header, then the two words at +4 and +8. */
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet);
    const u32 a = g_u32(ctx, src + 4), b = g_u32(ctx, src + 8);
    g_w32(ctx, dest + 4, a); g_w32(ctx, dest + 8, b);
    ctx->gpr[3] = dest;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D2850 PSO3_Bits32_TestViaThunk15 (17 instructions). */
void port_Bits32_TestViaThunk15(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, ctx->gpr[3] + PLAYER_OBJ_REF_424))
        ctx->gpr[3] = (guest_call(ctx, PSO3_Bits32_Test_Thunk15, ctx->gpr[3], 0) & 0xFFFF) != 0;
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 80029380 PSO3_Nop_Thunk16 (17 instructions). */
void port_Nop_Thunk16(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Init the sub-object, then set the header bytes (6, 0x25). */
    guest_call(ctx, PSO3_Nop_Thunk15, self + 4);
    g_w8(ctx, self, 6); g_w8(ctx, self + 1, 0x25);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80026678 PSO3_TCineCtrl_Update (18 instructions). */
void port_TCineCtrl_Update(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* Step the letterbox in or out depending on the state. */
    const s32 state = g_s32(ctx, ctx->gpr[3] + CINE_STATE);
    if (state == 1) guest_call(ctx, PSO3_TCineCtrl_StepLetterboxIn);
    else if (state == 2) guest_call(ctx, PSO3_TCineCtrl_StepLetterboxOut);
    port_frame_leave(ctx, 0x10);
}

/** 800EC45C PSO3_Flags_AndNotViaThunk2 (18 instructions). */
void port_Flags_AndNotViaThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Reset the embedded object (bytes 0x0D and 0x4D), then clear flags. */
    guest_call(ctx, PSO3_Object_Set0D, self + EMBEDDED_OBJ_4C, 0);
    guest_call(ctx, PSO3_Object_Set4D, self + EMBEDDED_OBJ_4C, 0);
    guest_call(ctx, PSO3_Flags_AndNot_Thunk5, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80026F88 PSO3_TObject_IsAliveChainViaThunk (18 instructions). */
void port_TObject_IsAliveChainViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C) ? g_s16(ctx, self + ALIVE_COUNTER_2C) == 0 : 1;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80068A6C PSO3_ByteSwap16InPlace_Thunk21 (18 instructions). */
void port_ByteSwap16InPlace_Thunk21(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 6);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 8);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 0x0A);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8001E5E4 PSO3_GetGlobal5DA4OrZeroA (18 instructions). */
void port_GetGlobal5DA4OrZeroA(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* Choose the f32 constant: default unless split screen is active and global != 2. */
    u32 constant = GUEST_R2 - 0x7E3C;
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) && guest_call(ctx, PSO3_GetGlobal5DA4_8001E1CC) != 2) constant = GUEST_R2 - 0x7E28;
    ctx->fpr[1] = ctx->ps1[1] = g_f32(ctx, constant);
    port_frame_leave(ctx, 0x10);
}

