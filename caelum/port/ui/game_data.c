/* Batch51: input, player state, ranking records and packet adapters. */
#include "port.h"

/* Field offsets of the game objects touched below. */
enum {
    ARMOR_FLAGS        = 0x198,  /* TItemProArmor u16: bit 0 = stats need re-applying to the owner */
    SLOT_PENDING_ENTRY = 0x14,   /* TLOC_Start: pending slot entry (copy destination) */
    SLOT_CURRENT_ENTRY = 0x0C,   /* TLOC_Start: current slot entry (copy source) */
    MAG_ITEM_RECORD    = 0x1A0,  /* TItemMag: item record that WriteItemData copies out */
    TEXT_ID_OFFSET     = 0x26,   /* object: text-id field passed to Text_GetString */
    OBJ_FLAGS          = 0x08,   /* generic object: flags word (bit 3 = flag 8) */
    BITS_FIELD_1C      = 0x1C,   /* object: 32-bit flag set tested by Bits32_Test */
    PLAYER_CURRENT_SUB = 0x3DC,  /* TObjPlayer: cached current sub-object */
    OBJ_CHILD_424      = 0x424,  /* object: child pointer, tested before Bits32_Test_Thunk5 */
    KBD_KEY_STATE      = 0x90,   /* keyboard: four words of key-down state (16 bytes) */
    SWAP_SECOND_FIELD  = 4,      /* packet: second swapped field after the first at +0 */
    SWAP_SECOND_U16    = 2,      /* packet: second 16-bit field */
    ARRAY_AT_70        = 0x70    /* object: embedded array constructed by ConstructArray_Thunk17 */
};

/* GameData_ModifyFlags10 keep-masks: each variant clears one bit of the flags
 * word (bit 24..19) and then ORs in (value << bit). */
#define FLAGS10_KEEP_MASK_BIT24 0xFEFFFFFFu
#define FLAGS10_KEEP_MASK_BIT23 0xFF7FFFFFu
#define FLAGS10_KEEP_MASK_BIT22 0xFFBFFFFFu
#define FLAGS10_KEEP_MASK_BIT21 0xFFDFFFFFu
#define FLAGS10_KEEP_MASK_BIT20 0xFFEFFFFFu
#define FLAGS10_KEEP_MASK_BIT19 0xFFF7FFFFu

/* Return values of GameData_TestFlags10ViaThunk2. */
#define TEST_RESULT_SET   0x20000
#define TEST_RESULT_CLEAR 0x10000
/* TNpcGroupA flag tested by TestFlag100. */
#define NPC_FLAG_100 0x100
/* Argument for GetCurrentGameData in AutoReply_GetText; the text lives 0xFF0 into the game data. */
#define GAMEDATA_ANY_SLOT   0xFFFF
#define GAMEDATA_AUTOREPLY_TEXT 0xFF0
/* Table of per-index words read by GetCurrentGameData_Thunk4. */
#define GAMEDATA_INDEX_TABLE G_GAMEDATA_INDEX_TABLE


/* Copy the initial word, then read each pair before writing either word.
 * Forward overlapping copies intentionally propagate data as the original does.
 * Ranking records end after the pairs; the small record has one trailing word. */
static void copy_record51(CPUState* ctx, unsigned pairs, int trailing) {
    const u32 dest = ctx->gpr[3];
    u32 src = ctx->gpr[4], dst = dest;
    ctx->gpr[5] = g_u32(ctx, src);
    g_w32(ctx, dst, ctx->gpr[5]);
    for (unsigned i = 0; i < pairs; i++) {
        const u32 first = g_u32(ctx, src + 4), second = g_u32(ctx, src + 8);
        g_w32(ctx, dst + 4, first);
        g_w32(ctx, dst + 8, second);
        ctx->gpr[5] = first;
        ctx->gpr[0] = second;
        src += 8;
        dst += 8;
    }
    if (trailing) {
        ctx->gpr[0] = g_u32(ctx, src + 4);
        g_w32(ctx, dst + 4, ctx->gpr[0]);
    }
    ctx->gpr[4] = src;
    ctx->gpr[6] = dst;
    ctx->ctr = 0;
}

/** 800CAEF4 PSO3_TObjPlayer_IsModeFlag1 (11 instructions). */
void port_TObjPlayer_IsModeFlag1(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = guest_call(ctx, PSO3_Mode_StubbedModeFlag) == 1;
    port_frame_leave(ctx, 0x10);
}

/** 80072E0C PSO3_TItemProArmor_TickEquipped (11 instructions). */
void port_TItemProArmor_TickEquipped(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (g_u16(ctx, ctx->gpr[3] + ARMOR_FLAGS) & 1)
        guest_call(ctx, PSO3_TItemEquipBase_ReapplyOwnerStats);
    port_frame_leave(ctx, 0x10);
}

/** 80099C8C PSO3_TLOC_Start_ResetPendingSlot (11 instructions). */
void port_TLOC_Start_ResetPendingSlot(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TLOC_Start_CopySlotEntry, self + SLOT_PENDING_ENTRY, self + SLOT_CURRENT_ENTRY);
    port_frame_leave(ctx, 0x10);
}

/** 8006EBE0 PSO3_TItemMag_WriteItemData (11 instructions). */
void port_TItemMag_WriteItemData(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 self = ctx->gpr[3], dest = ctx->gpr[4];
    guest_call(ctx, PSO3_TItemMag_GetLevelAndCopyRecord, dest, self + MAG_ITEM_RECORD);
    port_frame_leave(ctx, 0x10);
}

/** 800C8B4C PSO3_GameData_SetFlags10VariantA (11 instructions). */
void port_GameData_SetFlags10VariantA(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GameData_ModifyFlags10, ctx->gpr[3], ctx->gpr[4] << 24, FLAGS10_KEEP_MASK_BIT24);
    port_frame_leave(ctx, 0x10);
}

/** 800C8B78 PSO3_GameData_SetFlags10VariantB (11 instructions). */
void port_GameData_SetFlags10VariantB(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GameData_ModifyFlags10, ctx->gpr[3], ctx->gpr[4] << 23, FLAGS10_KEEP_MASK_BIT23);
    port_frame_leave(ctx, 0x10);
}

/** 800C8BA4 PSO3_GameData_SetFlags10VariantC (11 instructions). */
void port_GameData_SetFlags10VariantC(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GameData_ModifyFlags10, ctx->gpr[3], ctx->gpr[4] << 22, FLAGS10_KEEP_MASK_BIT22);
    port_frame_leave(ctx, 0x10);
}

/** 800C8BD0 PSO3_GameData_SetFlags10VariantD (11 instructions). */
void port_GameData_SetFlags10VariantD(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GameData_ModifyFlags10, ctx->gpr[3], ctx->gpr[4] << 21, FLAGS10_KEEP_MASK_BIT21);
    port_frame_leave(ctx, 0x10);
}

/** 800C8BFC PSO3_GameData_SetFlags10VariantE (11 instructions). */
void port_GameData_SetFlags10VariantE(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GameData_ModifyFlags10, ctx->gpr[3], ctx->gpr[4] << 20, FLAGS10_KEEP_MASK_BIT20);
    port_frame_leave(ctx, 0x10);
}

/** 800C8C28 PSO3_GameData_SetFlags10VariantF (11 instructions). */
void port_GameData_SetFlags10VariantF(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GameData_ModifyFlags10, ctx->gpr[3], ctx->gpr[4] << 19, FLAGS10_KEEP_MASK_BIT19);
    port_frame_leave(ctx, 0x10);
}

/** 8008D68C PSO3_Text_GetStringViaThunk3 (11 instructions). */
void port_Text_GetStringViaThunk3(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Text_GetString_8008DBDC, 2, ctx->gpr[3] + TEXT_ID_OFFSET);
    port_frame_leave(ctx, 0x10);
}

/** 8004D834 PSO3_ADXF_Close_Thunk (11 instructions). */
void port_ADXF_Close_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, SDK_ADXF_Close, g_u32(ctx, G_SCRB_FS_HANDLE));
    g_w32(ctx, G_SCRB_FS_HANDLE, 0);
    port_frame_leave(ctx, 0x10);
}

/** 8001A834 PSO3_AutoReply_GetText (11 instructions). */
void port_AutoReply_GetText(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = guest_call(ctx, PSO3_GetCurrentGameData, GAMEDATA_ANY_SLOT) + GAMEDATA_AUTOREPLY_TEXT;
    port_frame_leave(ctx, 0x10);
}

/** 8002611C PSO3_RankingData_Copy (11 instructions). */
void port_RankingData_Copy(CPUState* ctx) {
    copy_record51(ctx, 0x350, 0);
}

/** 80026258 PSO3_RankingSummary_Copy (11 instructions). */
void port_RankingSummary_Copy(CPUState* ctx) {
    copy_record51(ctx, 0xE0, 0);
}

/** 800D43C0 PSO3_Object_SetFlag8 (12 instructions). */
void port_Object_SetFlag8(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    g_w32(ctx, self + OBJ_FLAGS, guest_call(ctx, PSO3_Field_Load_Thunk));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009BE34 PSO3_Bits32_Test_Thunk5 (12 instructions). */
void port_Bits32_Test_Thunk5(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = guest_call(ctx, PSO3_Bits32_Test_8001968C, ctx->gpr[3] + BITS_FIELD_1C, 1) == 0;
    port_frame_leave(ctx, 0x10);
}

/** 800D2FB0 PSO3_GameData_TestFlags10ViaThunk2 (12 instructions). */
void port_GameData_TestFlags10ViaThunk2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = guest_call(ctx, PSO3_GameData_TestFlags10_Thunk) ? TEST_RESULT_SET : TEST_RESULT_CLEAR;
    port_frame_leave(ctx, 0x10);
}

/** 800BEAF8 PSO3_TQuestColCtrl_Update (12 instructions). */
void port_TQuestColCtrl_Update(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TQuestColCtrl_ClearGlobal5634);
    ctx->gpr[3] = g_u32(ctx, G_SD_QUESTCOL_CTRL);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_TObject_UpdateChildren_801347B0);
    port_frame_leave(ctx, 0x10);
}

/** 800C8A24 PSO3_GetCurrentGameData_Thunk4 (12 instructions). */
void port_GetCurrentGameData_Thunk4(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 index = guest_call(ctx, PSO3_GetCurrentGameData_Thunk2);
    ctx->gpr[3] = g_u32(ctx, GAMEDATA_INDEX_TABLE + (index << 2));
    port_frame_leave(ctx, 0x10);
}

/** 800CB958 PSO3_TObjPlayer_SubHeader_CopyRet (12 instructions). */
void port_TObjPlayer_SubHeader_CopyRet(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_Copy);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CC08C PSO3_TObjPlayer_StoreCurrentSub (12 instructions). */
void port_TObjPlayer_StoreCurrentSub(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    g_w32(ctx, self + PLAYER_CURRENT_SUB, guest_call(ctx, PSO3_TObjPlayer_GetCurrentSub));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8001A960 PSO3_AutoReply_GetText_Thunk (12 instructions). */
void port_AutoReply_GetText_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 text = guest_call(ctx, PSO3_AutoReply_GetText);
    ctx->gpr[3] = g_s8(ctx, text) != 0;
    port_frame_leave(ctx, 0x10);
}

/** 8000F040 PSO3_TNpcGroupA_TestFlag100 (13 instructions). */
void port_TNpcGroupA_TestFlag100(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, ctx->gpr[3], NPC_FLAG_100);
    port_frame_leave(ctx, 0x10);
}

/** 800D2B14 PSO3_Bits32_Test_Thunk15 (13 instructions). */
void port_Bits32_Test_Thunk15(CPUState* ctx) {
    const u32 saved_r4 = ctx->gpr[4], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = saved_r4;
    guest_call(ctx, PSO3_Bits32_Test_Thunk13);
    guest_call(ctx, PSO3_Object_GetByteIndexedVia, ctx->gpr[3], saved_r4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D2BAC PSO3_Bits32_Test_Thunk14 (13 instructions). */
void port_Bits32_Test_Thunk14(CPUState* ctx) {
    const u32 saved_r4 = ctx->gpr[4], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = saved_r4;
    guest_call(ctx, PSO3_Bits32_Test_Thunk13);
    guest_call(ctx, PSO3_GetByte0_8009a5ccViaThunk2, ctx->gpr[3], saved_r4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D15C8 PSO3_Object_ToggleFlag8 (13 instructions). */
void port_Object_ToggleFlag8(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    const u32 mask = guest_call(ctx, PSO3_Field_Load_Thunk);
    ctx->gpr[3] = g_u32(ctx, self + OBJ_FLAGS) ^ mask;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D290C PSO3_Bits32_Test_Thunk16 (13 instructions). */
void port_Bits32_Test_Thunk16(CPUState* ctx) {
    const u32 saved_r4 = ctx->gpr[4], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = saved_r4;
    guest_call(ctx, PSO3_Bits32_Test_Thunk13);
    guest_call(ctx, PSO3_Object_ProcessEntryVia, ctx->gpr[3], saved_r4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EEA9C PSO3_TPlyPKEditor_ActionEntry_IsValidForPlayer (13 instructions). */
void port_TPlyPKEditor_ActionEntry_IsValidForPlayer(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 entry = ctx->gpr[3], player = ctx->gpr[4];
    guest_call(ctx, PSO3_TPlyPKEditor_ActionEntry_IsValid, player, g_u8(ctx, entry), g_u8(ctx, entry + 1));
    port_frame_leave(ctx, 0x10);
}

/** 8008D06C PSO3_Kbd_AnyKeyDown (13 instructions). */
void port_Kbd_AnyKeyDown(CPUState* ctx) {
    const u32 keyboard = ctx->gpr[3];
    ctx->ctr = 4;
    for (u32 offset = 0; offset < 16; offset += 4) {
        ctx->gpr[4] = offset;
        ctx->gpr[0] = g_u32(ctx, keyboard + KBD_KEY_STATE + offset);
        if (ctx->gpr[0]) { ctx->gpr[3] = 1; return; }
        ctx->gpr[4] += 4;
        ctx->ctr--;
    }
    ctx->gpr[3] = 0;
}

/** 800D2940 PSO3_TPlyPKEditor_ActionPalette_Refresh_Thunk (13 instructions). */
void port_TPlyPKEditor_ActionPalette_Refresh_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Bits32_Test_Thunk13);
    guest_call(ctx, PSO3_TPlyPKEditor_ActionPalette_RefreshAvailability, ctx->gpr[3], self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D2638 PSO3_Bits32_Test_Thunk17 (13 instructions). */
void port_Bits32_Test_Thunk17(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + OBJ_CHILD_424);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_Bits32_Test_Thunk5);
    port_frame_leave(ctx, 0x10);
}

/** 8005DA98 PSO3_TItem_ByteSwapVec2 (13 instructions). */
void port_TItem_ByteSwapVec2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap32InPlace);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + SWAP_SECOND_FIELD);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F020C PSO3_ByteSwap16InPlace_Thunk9 (13 instructions). */
void port_ByteSwap16InPlace_Thunk9(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16InPlace);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 2);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800AD22C PSO3_TNpcPlayer_ByteSwapSub42 (13 instructions). */
void port_TNpcPlayer_ByteSwapSub42(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2);
    guest_call(ctx, PSO3_TItem_ByteSwapVec2, self + SWAP_SECOND_FIELD);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80026190 PSO3_ConstructArray_Thunk17 (13 instructions). */
void port_ConstructArray_Thunk17(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ConstructArray_Thunk9, self + ARRAY_AT_70);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DD77C PSO3_TPlyOnCountOver_MoveSpeed_ResetAndSet (13 instructions). */
void port_TPlyOnCountOver_MoveSpeed_ResetAndSet(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TPlyOnCountOver_MoveSpeed_ComputeDefault);
    guest_call(ctx, PSO3_TPlyOnCountOver_SetFloat0, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800AD300 PSO3_TNpcPlayer_SendSub40_Inner (13 instructions). */
void port_TNpcPlayer_SendSub40_Inner(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TNpcPlayer_ByteSwapSub40);
    guest_call(ctx, PSO3_TNpcPlayer_SendOrLoopbackSub, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800AD1F8 PSO3_TNpcPlayer_SendSub42_Inner (13 instructions). */
void port_TNpcPlayer_SendSub42_Inner(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TNpcPlayer_ByteSwapSub42);
    guest_call(ctx, PSO3_TNpcPlayer_SendOrLoopbackSub, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DD740 PSO3_TPlyOnCountOver_MoveSpeed_ApplyAndSet (13 instructions). */
void port_TPlyOnCountOver_MoveSpeed_ApplyAndSet(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TPlyOnCountOver_MoveSpeed_Compute);
    guest_call(ctx, PSO3_TPlyOnCountOver_SetFloat0, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800A615C PSO3_TObjNpcBase_SendTalkPacket (13 instructions). */
void port_TObjNpcBase_SendTalkPacket(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjNpcBase_ByteSwapTalkPacket);
    guest_call(ctx, PSO3_Net_SendViaDispatch, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D9748 PSO3_TObjPlayer_SendSub3F (13 instructions). */
void port_TObjPlayer_SendSub3F(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSub3F);
    guest_call(ctx, PSO3_Net_SendViaDispatch, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F62B4 PSO3_ByteSwapU16At2U32At4Alt3 (13 instructions). */
void port_ByteSwapU16At2U32At4Alt3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup);
    guest_call(ctx, PSO3_ByteSwap_U16At2_U32At4, self + SWAP_SECOND_FIELD);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F04CC PSO3_Struct1c_CopyWords2 (13 instructions). */
void port_Struct1c_CopyWords2(CPUState* ctx) {
    copy_record51(ctx, 2, 1);
}

/** 800F45D0 PSO3_ByteSwap16At2And32Alt23 (13 instructions). */
void port_ByteSwap16At2And32Alt23(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup);
    guest_call(ctx, PSO3_ByteSwap32InPlace_ThunkD, self + SWAP_SECOND_FIELD);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80029260 PSO3_ByteSwapU16At2U32At4AndCopy (13 instructions). */
void port_ByteSwapU16At2U32At4AndCopy(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2);
    guest_call(ctx, PSO3_ByteSwapU16At2U32At4Alt14, self + SWAP_SECOND_FIELD);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F62E8 PSO3_Nop_Thunk2 (13 instructions). */
void port_Nop_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nop_80026208, self + SWAP_SECOND_FIELD);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80025438 PSO3_GameData_GetEntry54ViaThunk (13 instructions). */
void port_GameData_GetEntry54ViaThunk(CPUState* ctx) {
    const u32 saved_r4 = ctx->gpr[4], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = saved_r4;
    guest_call(ctx, PSO3_GameData_GetEntry54);
    guest_call(ctx, PSO3_Struct50_CopyRows, ctx->gpr[3], saved_r4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80025748 PSO3_TNpcPlayer_SendOrLoopbackSubSwapped (13 instructions). */
void port_TNpcPlayer_SendOrLoopbackSubSwapped(CPUState* ctx) {
    const u32 self = ctx->gpr[3], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* The original keeps self in r31 across the nested calls. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16At2And32Alt42);
    guest_call(ctx, PSO3_TNpcPlayer_SendOrLoopbackSub, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80025F98 PSO3_RankingData_Free (13 instructions). */
void port_RankingData_Free(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, G_RANKING_DATA_PTR);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_SysFree_8002C634);
        g_w32(ctx, G_RANKING_DATA_PTR, 0);
    }
    port_frame_leave(ctx, 0x10);
}

