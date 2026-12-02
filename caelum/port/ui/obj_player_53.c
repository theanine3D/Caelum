/* Batch53: text, ranking packets, item/status updates and geometry. */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value;
    if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value);
}

/* Globals (small-data area, r13-relative) used below. */
#define RANKING_DATA_PTR       G_RANKING_DATA_PTR   /* heap copy of the ranking data (0x1A84 bytes), 0 = none */
#define RANKING_SUMMARY_PTR    G_RANKING_SUMMARY_PTR   /* heap copy of the ranking summary (0x704 bytes), 0 = none */
#define AUTOREPLY_FLAGS        G_AUTOREPLY_FLAGS   /* bit 0 = auto-reply enabled */
#define DISCONNECT_FLAG        SMALL_DATA(-0x5AF8)   /* nonzero: the net session should be dropped */
#define SCENE_LIST_PTR         SMALL_DATA(-0x56C8)   /* scene list; node list head at +0x14 */
#define SCENE_LAYER_ID         G_SCENE_LAYER_ID   /* layer id compared by TObj_IsAliveInLayer */
#define SE_TABLE               G_SE_TABLE_803E71E8           /* u32[9]: sound-effect ids for SE_Play_Thunk3 */
#define ANGLE_UNITS_PER_RAD    G_ANGLE_UNITS_PER_RAD           /* f64 10430.38 = 65536 / (2 pi): radians -> 16-bit angle */
#define CAMERA_MODE_BYTE       G_CAM_MODE_BLOCK           /* the current camera mode (byte) */
#define F32_0_5                CONST_POOL_BELOW(0x769C)   /* f32 0.5 */
#define F32_1_2                CONST_POOL_BELOW(0x693C)   /* f32 1.2 */

/* Field offsets of the objects handled in this file. */
enum {
    TEXT_BUF = 0, TEXT_LEN = 4, TEXT_COUNT = 0x10,         /* text: u16 buffer ptr, length, char count */
    OBJ_VTABLE = 0x18,                                     /* every TObject: vtable pointer */
    VTBL_CAMERA_APPLY = 0x1C,                              /* camera vtable slot called by Camera_ApplyMode */
    VTBL_VALIDATE_SLOT = 0x90,                             /* item vtable slot: current stat total */
    ENEMY_POS = 0x38, ENEMY_HIT_CENTER = 0x2FC, ENEMY_HIT_CENTER_Y = 0x300, ENEMY_MODEL = 0x2B0,
    MODEL_HEIGHT = 0x10,                                   /* f32 at the model object */
    PLAYER_ACTION_ARG = 0x326, PLAYER_IDLE_FLAG = 0x33C, PLAYER_FLAGS_5EC = 0x5EC,
    PLAYER_B0_VALUE = 0xBC,
    ARMOR_BYTE_0 = 0x19A, ARMOR_BYTE_1 = 0x19B, ARMOR_BYTE_2 = 0x19C,
    FLAGS_ARRAY_PTR = 0x9C,
    RANK_REC_SIZE = 0xD4, RANK_DATA_END = 0x1A84,
    STK_PKT_HEADER = 8, STK_PKT_SEAT = 12, STK_PKT_BODY = 0x10,   /* GetEntry58_Thunk packet on the stack */
    STK_ANGLE_HI = 8, STK_ANGLE_LO = 12,                   /* AngleToPoint: fctiw result */
    CHAR_SPACE = 0x20,                                     /* UTF-16 space */
    STRBUF_TEXT = 4, STRBUF_TERMINATOR = 0x1A, STRBUF_MAX_CHARS = 0x16,   /* Str_CopyN12: char buffer inside the object */
    RANK_RECORDS = 4, RANK_REC_COUNT = 0x20, RANK_SUMMARY_SIZE = 0x704,   /* ranking data: header word, then 0x20 records */
    ARMOR_PKT_BYTE = 5,                                    /* WriteItemData: raw armor byte in the packet */
    GAMEDATA_FLAGS = 0x10,                                 /* game data: flag word */
    POINT_Z = 8,                                           /* vec3 f32 z */
    REC_KIND = 0, REC_SUBKIND = 1, REC_VALUE_BYTE = 5,     /* item/record header bytes */
    CAMANGLE_SECOND = 4,                                   /* second f32 angle */
    SCENELIST_NODE_HEAD = 0x14, NODE_NEXT = 0x0C,          /* scene list head -> node chain */
    OBJ_POS_X = 0x38, OBJ_POS_Y = 0x3C, OBJ_POS_Z = 0x40,  /* f32 position of a game object */
    EQUIP_HEIGHT = 0x10,                                   /* f32 equipment height */
    ENTRY58_BODY = 0x1C,                                   /* GetEntry58: data copied into the packet */
    PLAYER_INVENTORY = 0xD00,                              /* TObjPlayer: -> inventory object */
};

/** 800CEBDC PSO3_TObjPlayer_IsStoredOutsideAndFlagged (18 instructions). */
void port_TObjPlayer_IsStoredOutsideAndFlagged(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredSubOutsideList)) guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 8);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8002EB88 PSO3_Text_IsAllSpaces (18 instructions). Returns 1 if the text holds only spaces (or is null/empty), else 0. */
void port_Text_IsAllSpaces(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    u32 text = g_u32(ctx, ctx->gpr[3]);
    ctx->gpr[0] = text;
    if (text) {
        while ((ctx->gpr[0] = g_u16(ctx, text)) != 0) {
            text += 2;
            if (ctx->gpr[0] != CHAR_SPACE) { ctx->gpr[3] = 0; return; }
        }
    }
    ctx->gpr[3] = 1;
}

/** 8002579C PSO3_Str_CopyN12 (18 instructions). Copies up to 0x16 chars to self+4, terminates it at +0x1A and sets bit 0 of the flags word. */
void port_Str_CopyN12(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    guest_call(ctx, SDK_strncpy, self + STRBUF_TEXT, arg4, STRBUF_MAX_CHARS);
    g_w8(ctx, self + STRBUF_TERMINATOR, 0);
    g_w32(ctx, self, g_u32(ctx, self) | 1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80026148 PSO3_ConstructArray_Thunk20 (18 instructions). Constructs 0x20 elements of 0xD4 bytes at self+4; returns self. */
void port_ConstructArray_Thunk20(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    guest_call(ctx, SDK___construct_array, self + RANK_RECORDS, PSO3_ConstructArray_Thunk17, 0, RANK_REC_SIZE, RANK_REC_COUNT);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8005BC14 PSO3_TItem_GetIfKind2 (19 instructions). */
void port_TItem_GetIfKind2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 item = guest_call(ctx, PSO3_TItem_FindById);
    ctx->gpr[31] = item;
    ctx->gpr[3] = item && (s8)guest_call(ctx, PSO3_TItem_GetEquipState_8005BC60) == 2 ? item : 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80061088 PSO3_TItemDisconnectCtrl_Update (19 instructions). Outside scene 0x0F, when the disconnect flag is set: drops the net session and deletes this controller. */
void port_TItemDisconnectCtrl_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) != 0x0F && g_u32(ctx, DISCONNECT_FLAG)) {
        guest_call(ctx, PSO3_Net_DisconnectIfConnected);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80072AF8 PSO3_TItemProArmor_WriteItemData (19 instructions). Writes three armor bytes into the item-data packet at arg4 (one raw, two byte-swapped). */
void port_TItemProArmor_WriteItemData(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = ctx->gpr[3];
    ctx->gpr[31] = ctx->gpr[4];
    g_w8(ctx, arg4 + ARMOR_PKT_BYTE, g_u8(ctx, self + ARMOR_BYTE_0));
    guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk16, arg4, g_u8(ctx, self + ARMOR_BYTE_1));
    guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk26, arg4, g_u8(ctx, self + ARMOR_BYTE_2));
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E893C PSO3_TObjPlayer_CopySubHeaderRet_Thunk30 (19 instructions). */
void port_TObjPlayer_CopySubHeaderRet_Thunk30(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = ctx->gpr[3];
    ctx->gpr[31] = ctx->gpr[4];
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet);
    const u32 a = g_u32(ctx, arg4 + 4), b = g_u32(ctx, arg4 + 8);
    g_w32(ctx, self + 4, a); g_w32(ctx, self + 8, b);
    g_w32(ctx, self + 0x0C, g_u32(ctx, arg4 + 0x0C));
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E10D8 PSO3_TObjPlayer_CopySubHeaderRet_Thunk31 (19 instructions). */
void port_TObjPlayer_CopySubHeaderRet_Thunk31(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = ctx->gpr[3];
    ctx->gpr[31] = ctx->gpr[4];
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet);
    g_w16(ctx, self + 4, g_u16(ctx, arg4 + 4));
    g_w16(ctx, self + 6, g_u16(ctx, arg4 + 6));
    g_w32(ctx, self + 8, g_u32(ctx, arg4 + 8));
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80025B80 PSO3_SE_Play_Thunk3 (19 instructions). Plays sound effect number self (0-8) from the SE id table. */
void port_SE_Play_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if ((s32)self >= 0 && (s32)self < 9)
        guest_call(ctx, PSO3_SE_Play_80130608, g_u32(ctx, SE_TABLE + self * 4), 0, 0, 0);
    port_frame_leave(ctx, 0x10);
}

/** 80025E6C PSO3_RankingBuffers_Free (19 instructions). Frees the ranking data and ranking summary heap buffers and clears their pointers. */
void port_RankingBuffers_Free(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, RANKING_DATA_PTR);
    if (ctx->gpr[3]) { guest_call(ctx, PSO3_SysFree_8002C634); g_w32(ctx, RANKING_DATA_PTR, 0); }
    ctx->gpr[3] = g_u32(ctx, RANKING_SUMMARY_PTR);
    if (ctx->gpr[3]) { guest_call(ctx, PSO3_SysFree_8002C634); g_w32(ctx, RANKING_SUMMARY_PTR, 0); }
    port_frame_leave(ctx, 0x10);
}

/** 8002EDE0 PSO3_Text_DeleteLast (19 instructions). Deletes the character at the current length position by shifting the tail left, and decrements the count. */
void port_Text_DeleteLast(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    ctx->gpr[4] = g_u32(ctx, self + TEXT_BUF);
    ctx->gpr[5] = ctx->gpr[4] + (g_u32(ctx, self + TEXT_LEN) << 1);
    ctx->gpr[0] = g_u16(ctx, ctx->gpr[5]);
    if (!ctx->gpr[0]) return;
    ctx->gpr[4] = ctx->gpr[5] + 2;
    do {
        ctx->gpr[0] = g_u16(ctx, ctx->gpr[4]);
        g_w16(ctx, ctx->gpr[5], ctx->gpr[0]);
        ctx->gpr[5] += 2;
        ctx->gpr[0] = g_u16(ctx, ctx->gpr[4]);
        ctx->gpr[4] += 2;
    } while (ctx->gpr[0]);
    ctx->gpr[4] = g_u32(ctx, self + TEXT_COUNT);
    ctx->gpr[0] = ctx->gpr[4] - 1;
    g_w32(ctx, self + TEXT_COUNT, ctx->gpr[0]);
}

/** 8002620C PSO3_RankingSummary_StoreFromPacket (19 instructions). Allocates the ranking summary buffer on first use, then copies the packet into it. */
void port_RankingSummary_StoreFromPacket(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (!g_u32(ctx, RANKING_SUMMARY_PTR))
        g_w32(ctx, RANKING_SUMMARY_PTR, guest_call(ctx, PSO3_SysAlloc_8002C654, RANK_SUMMARY_SIZE));
    guest_call(ctx, PSO3_RankingSummary_Copy, g_u32(ctx, RANKING_SUMMARY_PTR), self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F6BCC PSO3_ByteSwapMultiAlt (19 instructions). */
void port_ByteSwapMultiAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup);
    guest_call(ctx, PSO3_ByteSwap_U16At2_U32At4, self + 4);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x0C);
    guest_call(ctx, PSO3_ByteSwap16At2And32Alt12, self + 0x10);
    guest_call(ctx, PSO3_ByteSwapU16At2U32At4And32, self + 0x60);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800C8C54 PSO3_GameData_ModifyFlags10 (20 instructions). In the current game data: flags(+0x10) = (flags & arg5) | arg4. */
void port_GameData_ModifyFlags10(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = ctx->gpr[4];
    ctx->gpr[31] = ctx->gpr[5];
    const u32 data = guest_call(ctx, PSO3_GetCurrentGameData);
    if (data) {
        g_w32(ctx, data + GAMEDATA_FLAGS, g_u32(ctx, data + GAMEDATA_FLAGS) & arg5);
        g_w32(ctx, data + GAMEDATA_FLAGS, g_u32(ctx, data + GAMEDATA_FLAGS) | arg4);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009F4A4 PSO3_TObjPlayer_AngleToPoint (20 instructions). Returns atan2(dx, dz) from self to the point arg4 as a 16-bit angle (also left on the stack). */
void port_TObjPlayer_AngleToPoint(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 3, g_f32(ctx, arg4)); set_fpr(ctx, 1, g_f32(ctx, self));
    set_fpr(ctx, 2, g_f32(ctx, arg4 + POINT_Z)); set_fpr(ctx, 0, g_f32(ctx, self + POINT_Z));
    set_fpr(ctx, 1, (float)(ctx->fpr[3] - ctx->fpr[1]));
    set_fpr(ctx, 2, (float)(ctx->fpr[2] - ctx->fpr[0]));
    guest_call(ctx, PSO3_atan2f_8001594C);
    ctx->fpr[0] = read_f64(ctx, ANGLE_UNITS_PER_RAD) * ctx->fpr[1];
    u64 converted;
    if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
        union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
    }
    union {double d; u64 u;} bits = {ctx->fpr[0]};
    g_w32(ctx, sp + STK_ANGLE_HI, (u32)(bits.u >> 32)); g_w32(ctx, sp + STK_ANGLE_LO, (u32)bits.u);
    ctx->gpr[3] = (u32)bits.u;
    port_frame_leave(ctx, 0x10);
}

/** 8001FF04 PSO3_Camera_ApplyMode (20 instructions). Stores the camera mode and calls the apply method of that mode's camera object. */
void port_Camera_ApplyMode(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 camera = g_u32(ctx, G_CAM_OBJ_TABLE + ((self << 2) & 0x3FC));
    g_w8(ctx, CAMERA_MODE_BYTE, self);
    if (camera) {
        const u32 method = g_u32(ctx, g_u32(ctx, camera + OBJ_VTABLE) + VTBL_CAMERA_APPLY);
        ctx->gpr[12] = method; ctx->ctr = method; guest_call(ctx, method, camera);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800F01BC PSO3_ByteSwap32InPlace_ThunkD (20 instructions). */
void port_ByteSwap32InPlace_ThunkD(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = ctx->gpr[3];
    guest_call(ctx, PSO3_ByteSwap32InPlace);
    ctx->gpr[30] = ctx->gpr[31] = 0;
    for (u32 i = 0; i < 5; i++) {
        guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk9, self + ctx->gpr[31] + 4);
        ctx->gpr[30]++; ctx->gpr[31] += 4;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800256A0 PSO3_ByteSwap32And16Alt3 (20 instructions). */
void port_ByteSwap32And16Alt3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = ctx->gpr[3];
    guest_call(ctx, PSO3_ByteSwap32InPlace);
    ctx->gpr[30] = ctx->gpr[31] = 0;
    for (u32 i = 0; i < 4; i++) {
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + ctx->gpr[31] + 4);
        ctx->gpr[30]++; ctx->gpr[31] += 2;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800F389C PSO3_ByteSwapU16At2U32At4And32 (20 instructions). */
void port_ByteSwapU16At2U32At4And32(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = ctx->gpr[3];
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    for (u32 i = 0; i < 8; i++) {
        guest_call(ctx, PSO3_ByteSwap_U16At2_U32At4, self + ctx->gpr[31]);
        ctx->gpr[30]++; ctx->gpr[31] += 8;
    }
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x40);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8004A8F8 PSO3_TObjEnemy_UpdateHitCenter (21 instructions). Copies the position to the hit center and raises its Y by 0.5 * model height. */
void port_TObjEnemy_UpdateHitCenter(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + ENEMY_HIT_CENTER, self + ENEMY_POS);
    ctx->gpr[3] = g_u32(ctx, self + ENEMY_MODEL);
    if (ctx->gpr[3]) {
        set_fpr(ctx, 2, g_f32(ctx, F32_0_5));
        set_fpr(ctx, 1, g_f32(ctx, ctx->gpr[3] + MODEL_HEIGHT));
        set_fpr(ctx, 0, g_f32(ctx, self + ENEMY_HIT_CENTER_Y));
        fmadds_to_fpr(ctx, 0, 2, 1, 0); write_f32(ctx, self + ENEMY_HIT_CENTER_Y, ctx->fpr[0]);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006A044 PSO3_UpdateByte5IfState (21 instructions). */
void port_UpdateByte5IfState(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = ctx->gpr[3];
    ctx->gpr[31] = ctx->gpr[4];
    if (guest_call(ctx, PSO3_Record_IsValidKindPair)) g_w8(ctx, self + REC_VALUE_BYTE, arg4);
    else if (g_u8(ctx, self + REC_KIND) == 3) g_w8(ctx, self + REC_VALUE_BYTE, 0);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800710D4 PSO3_TItemObject_ValidateStats (21 instructions). If the item stat total exceeds the stored item-record value, runs the local-slot check. */
void port_TItemObject_ValidateStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = ctx->gpr[3];
    ctx->gpr[31] = guest_call(ctx, PSO3_TItem_BuildItemRecordAndStars);
    const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VTBL_VALIDATE_SLOT);
    ctx->gpr[12] = method; ctx->ctr = method;
    if ((s32)guest_call(ctx, method, self) > (s32)ctx->gpr[31])
        guest_call(ctx, PSO3_Object_CheckLocalSlot, self);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CE954 PSO3_TObjPlayer_TickStatus03 (21 instructions). */
void port_TObjPlayer_TickStatus03(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredSubOutsideList) && !guest_call(ctx, PSO3_TObjPlayer_IsFlag30_2000000, self))
        guest_call(ctx, PSO3_TNpcGroupA_TickStatus03, self);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CE9A8 PSO3_TObjPlayer_TickStatus02 (21 instructions). */
void port_TObjPlayer_TickStatus02(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredSubOutsideList) && !guest_call(ctx, PSO3_TObjPlayer_IsFlag30_2000000, self))
        guest_call(ctx, PSO3_TNpcGroupA_TickStatus02, self);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CE9FC PSO3_TObjPlayer_TickStatus12 (21 instructions). */
void port_TObjPlayer_TickStatus12(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredSubOutsideList) && !guest_call(ctx, PSO3_TObjPlayer_IsFlag30_2000000, self))
        guest_call(ctx, PSO3_TNpcGroupA_TickStatus12, self);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CEA50 PSO3_TObjPlayer_TickStatus11 (21 instructions). */
void port_TObjPlayer_TickStatus11(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredSubOutsideList) && !guest_call(ctx, PSO3_TObjPlayer_IsFlag30_2000000, self))
        guest_call(ctx, PSO3_TNpcGroupA_TickStatus11, self);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CEAA4 PSO3_TObjPlayer_TickStatus10 (21 instructions). */
void port_TObjPlayer_TickStatus10(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredSubOutsideList) && !guest_call(ctx, PSO3_TObjPlayer_IsFlag30_2000000, self))
        guest_call(ctx, PSO3_TNpcGroupA_TickStatus10, self);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EADFC PSO3_TObj_IsAliveInLayer (21 instructions). Returns 1 if the object is in the current layer and its alive chain check passes. */
void port_TObj_IsAliveInLayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = ctx->gpr[3];
    ctx->gpr[31] = 0;
    ctx->gpr[3] = guest_call(ctx, PSO3_Field0_Equals, self, g_u32(ctx, SCENE_LAYER_ID)) &&
        guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, self) ? 1 : 0;
    ctx->gpr[31] = ctx->gpr[3];
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80053D30 PSO3_Camera_IsEitherAngleActive (21 instructions). Returns 1 if either of the two camera angles (self+0, self+4) is inf/NaN. */
void port_Camera_IsEitherAngleActive(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = ctx->gpr[3];
    ctx->gpr[31] = 0;
    set_fpr(ctx, 1, g_f32(ctx, self));
    u32 bad = guest_call(ctx, PSO3_TCameraCtrl_IsInfOrNan);
    if (!bad) { set_fpr(ctx, 1, g_f32(ctx, self + CAMANGLE_SECOND)); bad = guest_call(ctx, PSO3_TCameraCtrl_IsInfOrNan); }
    ctx->gpr[31] = bad ? 1 : 0; ctx->gpr[3] = ctx->gpr[31];
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D3300 PSO3_TObjPlayer_TestFlagB0_4_Thunk (21 instructions). */
void port_TObjPlayer_TestFlagB0_4_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = ctx->gpr[3];
    ctx->gpr[31] = ctx->gpr[4];
    ctx->gpr[3] = guest_call(ctx, PSO3_TObjPlayer_TestFlagB0_4_8007958C) && g_s16(ctx, self + PLAYER_B0_VALUE) == (s16)arg4 ? 1 : 0;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8002F2FC PSO3_DeleteAndFree (21 instructions). Deletes the owned object and frees self when arg4 > 0 (compiler delete-with-size thunk); returns self. */
void port_DeleteAndFree(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = ctx->gpr[4];
    if (self) {
        ctx->gpr[3] = g_u32(ctx, self);
        if (ctx->gpr[3]) guest_call(ctx, PSO3_OperatorDelete_800A546C);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B3948 PSO3_QuestThread_CreateForScene_Thunk (21 instructions). */
void port_QuestThread_CreateForScene_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = ctx->gpr[3];
    const u32 scenes = g_u32(ctx, SCENE_LIST_PTR);
    if (scenes) {
        ctx->gpr[31] = g_u32(ctx, scenes + SCENELIST_NODE_HEAD);
        while (ctx->gpr[31]) {
            const u32 node = ctx->gpr[31];
            guest_call(ctx, PSO3_QuestThread_CreateForScene, node, self);
            ctx->gpr[31] = g_u32(ctx, node + NODE_NEXT);
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DCE6C PSO3_ItemEquip_Get2B0_Thunk (22 instructions). Writes the position triple: y gets 1.2 * equip height added. */
void port_ItemEquip_Get2B0_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[4];
    ctx->gpr[30] = ctx->gpr[3];
    const u32 equip = guest_call(ctx, PSO3_ItemEquip_Get2B0, arg4);
    set_fpr(ctx, 2, g_f32(ctx, equip + EQUIP_HEIGHT));
    set_fpr(ctx, 0, g_f32(ctx, arg4 + OBJ_POS_X));
    set_fpr(ctx, 1, g_f32(ctx, F32_1_2));
    write_f32(ctx, self, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, arg4 + OBJ_POS_Y));
    fmadds_to_fpr(ctx, 0, 1, 2, 0); write_f32(ctx, self + 4, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, arg4 + OBJ_POS_Z)); write_f32(ctx, self + 8, ctx->fpr[0]);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B0118 PSO3_Flags_AndNot_Thunk16 (22 instructions). Clears bit (arg5 & 63) in the flag word array element arg4. */
void port_Flags_AndNot_Thunk16(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = ctx->gpr[3];
    ctx->gpr[30] = ctx->gpr[4];
    ctx->gpr[31] = ctx->gpr[5];
    if (guest_call(ctx, PSO3_Mask_TestSubset)) {
        const u32 shift = (arg5 & 0xFFFF) & 63;
        guest_call(ctx, PSO3_Flags_AndNot_8001967C, g_u32(ctx, self + FLAGS_ARRAY_PTR) + (arg4 << 2), shift < 32 ? 1u << shift : 0);
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800E356C PSO3_TObjPlayer_IsDownAndNotPbCharge (22 instructions). Returns 1 if flag 0x100 is set and flag 0x04000000 is not. */
void port_TObjPlayer_IsDownAndNotPbCharge(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x100) &&
        !guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x04000000) ? 1 : 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800356A4 PSO3_TParticleCtrl_Dtor (22 instructions). Destructor: sets the vtable, destroys the base object, frees the memory when arg4 > 0. */
void port_TParticleCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TParticleCtrl);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E817C PSO3_PlayerAct_Run_Stop (22 instructions). */
void port_PlayerAct_Run_Stop(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + PLAYER_FLAGS_5EC, 4)) {
        guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + PLAYER_FLAGS_5EC, 4);
        guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 1, 5);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8001A908 PSO3_AutoReply_IsEnabled_Thunk (22 instructions). Sets or clears the auto-reply bit; returns 1 if it changed, 0 if already in that state. */
void port_AutoReply_IsEnabled_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (guest_call(ctx, PSO3_AutoReply_IsEnabled) == self) ctx->gpr[3] = 0;
    else {
        const u32 flags = g_u32(ctx, AUTOREPLY_FLAGS);
        g_w32(ctx, AUTOREPLY_FLAGS, self ? flags | 1 : flags & ~1u);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800256F0 PSO3_GameData_GetEntry58_Thunk (22 instructions). Builds a kind-7 packet (seat + entry data) on the stack and sends it. */
void port_GameData_GetEntry58_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    ctx->gpr[31] = ctx->gpr[3];
    guest_call(ctx, PSO3_Record_InitKind7, sp + STK_PKT_HEADER);
    const u32 entry = guest_call(ctx, PSO3_GameData_GetEntry58, g_u32(ctx, self));
    g_w32(ctx, sp + STK_PKT_SEAT, g_u32(ctx, G_GAME_HUD_SEAT));
    guest_call(ctx, PSO3_Struct34_CopyB, sp + STK_PKT_BODY, entry + ENTRY58_BODY);
    guest_call(ctx, PSO3_TNpcPlayer_SendOrLoopbackSubSwapped, sp + STK_PKT_HEADER);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/** 8006F820 PSO3_TItemMag_Stats_GetLevel (23 instructions). Returns the sum of the mag POW, DEF, MIND and DEX levels as a signed 16-bit value. */
void port_TItemMag_Stats_GetLevel(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = ctx->gpr[3];
    ctx->gpr[31] = guest_call(ctx, PSO3_MagStats_GetPowLevel);
    ctx->gpr[30] = guest_call(ctx, PSO3_MagStats_GetDefLevel, self);
    ctx->gpr[31] += guest_call(ctx, PSO3_MagStats_GetMindLevel, self);
    const u32 dex = guest_call(ctx, PSO3_MagStats_GetDexLevel, self);
    ctx->gpr[3] = (u32)(s32)(s16)(ctx->gpr[30] + ctx->gpr[31] + dex);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800285A4 PSO3_csnCheckPluralVectorPolyBuff (23 instructions). */
void port_csnCheckPluralVectorPolyBuff(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    guest_call(ctx, PSO3_Stub_Nop_FO);
    ctx->gpr[31] = G_CSN_PLURAL_TABLE;
    if (!guest_call(ctx, PSO3_Math_AbsFloat, self, G_CSN_PLURAL_TABLE)) ctx->gpr[31] = 0;
    guest_call(ctx, PSO3_Stub_Nop_FP, G_STR_CSN_CHECK_PLURAL_VECTOR_POLY_BUFF);
    ctx->gpr[3] = ctx->gpr[31];
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D1624 PSO3_TObj_GetU16_1C_Thunk7 (23 instructions). */
void port_TObj_GetU16_1C_Thunk7(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (!guest_call(ctx, PSO3_Word_CheckPositive, g_u32(ctx, self + PLAYER_INVENTORY) + 0x20) &&
        guest_call(ctx, PSO3_Object_Get334Bit0, self)) {
        guest_call(ctx, PSO3_Object_Clear334Bit0, self); guest_call(ctx, PSO3_TObj_GetU16_1C_Thunk3, self);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80022850 PSO3_Angle_StepTowardIfFar (23 instructions). Returns the target angle when closer than arg5*0x7F, else steps self toward it. */
void port_Angle_StepTowardIfFar(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = ctx->gpr[3];
    ctx->gpr[30] = ctx->gpr[4];
    ctx->gpr[31] = ctx->gpr[5];
    const u32 diff = guest_call(ctx, PSO3_S16_AbsDiff, arg4, self);
    const u32 threshold = arg5 * 0x7Fu;
    ctx->gpr[5] = threshold;
    if ((s32)diff < (s32)threshold) ctx->gpr[3] = arg4;
    else guest_call(ctx, PSO3_S16_StepToward, self, arg4);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80025BCC PSO3_Text_GetGroup2_Thunk (23 instructions). */
void port_Text_GetGroup2_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (!guest_call(ctx, PSO3_Object_GetStateBits)) guest_call(ctx, PSO3_Text_GetGroup2, 0xF0);
    else if (!g_u8(ctx, self + 4)) guest_call(ctx, PSO3_Text_GetGroup2, 0xF1);
    else ctx->gpr[3] = self + 4;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E8EC0 PSO3_PlayerAct_Idle_Begin (23 instructions). Starts the idle action: sets the flag, performs the action, resets state and sets the weapon-motion action. */
void port_PlayerAct_Idle_Begin(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    g_w32(ctx, self + PLAYER_IDLE_FLAG, 1);
    guest_call(ctx, PSO3_TObjPlayer_DoAction, self, (u32)g_s16(ctx, self + PLAYER_ACTION_ARG), 6);
    guest_call(ctx, PSO3_TObjPlayer_ResetActionState, self);
    const u32 motion = guest_call(ctx, PSO3_TObjPlayer_GetWeaponMotionKind, self);
    guest_call(ctx, PSO3_TObjPlayer_SetAction, self, 1, motion);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F6624 PSO3_Rec8_CopyAndCopy (23 instructions). */
void port_Rec8_CopyAndCopy(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = ctx->gpr[3];
    ctx->gpr[31] = ctx->gpr[4];
    g_w32(ctx, self, g_u32(ctx, arg4));
    guest_call(ctx, PSO3_Rec8_Copy_b, self + 4, arg4 + 4);
    guest_call(ctx, SDK___copy, self + 0x0C, arg4 + 0x0C, 0x1FF);
    g_w8(ctx, self + 0x20B, g_u8(ctx, arg4 + 0x20B));
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800260C0 PSO3_RankingData_StoreFromPacket (23 instructions). Allocates and constructs the ranking data buffer on first use, then copies the packet into it. */
void port_RankingData_StoreFromPacket(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (!g_u32(ctx, RANKING_DATA_PTR)) {
        u32 data = guest_call(ctx, PSO3_SysAlloc_8002C654, RANK_DATA_END);
        if (data) data = guest_call(ctx, PSO3_ConstructArray_Thunk20);
        g_w32(ctx, RANKING_DATA_PTR, data);
    }
    guest_call(ctx, PSO3_RankingData_Copy, g_u32(ctx, RANKING_DATA_PTR), self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F4380 PSO3_Rec8_Copy_bViaThunk15 (23 instructions). Copies the header word and then every 0xD4-byte record up to +0x1A84. */
void port_Rec8_Copy_bViaThunk15(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = ctx->gpr[3];
    ctx->gpr[30] = self + 4; ctx->gpr[29] = arg4 + 4; ctx->gpr[31] = self + RANK_DATA_END;
    g_w32(ctx, self, g_u32(ctx, arg4));   /* header word */
    do {
        guest_call(ctx, PSO3_Rec8_Copy_b_Thunk15, ctx->gpr[30], ctx->gpr[29]);
        ctx->gpr[30] += RANK_REC_SIZE; ctx->gpr[29] += RANK_REC_SIZE;
    } while (ctx->gpr[30] < ctx->gpr[31]);
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800681F8 PSO3_Record_GetTypeValue (24 instructions). Returns 1 for an invalid kind pair, 0x63 for kind 3 / sub 0x10, else 10. */
void port_Record_GetTypeValue(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = ctx->gpr[3];
    if (!guest_call(ctx, PSO3_Record_IsValidKindPair)) ctx->gpr[3] = 1;
    else ctx->gpr[3] = g_u8(ctx, self + REC_KIND) == 3 && g_u8(ctx, self + REC_SUBKIND) == 0x10 ? 0x63 : 10;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

