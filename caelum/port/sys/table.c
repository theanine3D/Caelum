/* p1h.c - readable ports of eleven tiny leaf functions (priority 1 of the builder plan). */
#include "port.h"

/* Field offsets of the objects these leaf functions read. */
enum {
    TABLE_SLOTS = 0xAC,            /* u32[4]: slot table */
    TABLE_SLOT_COUNT = 4,
    CARDREC_NAME_SMALL = 0x04,     /* card record name, shop layout flag == 0 */
    CARDREC_NAME_LARGE = 0xA0,     /* card record name, shop layout flag != 0 */
    UIOBJ_FLAGS = 0x04,            /* u16 flags */
    UIOBJ_FLAG_DELETE = 0x01,      /* bit 0: delete me */
    OBJ_CLEARED_U32 = 0x28,        /* u32 cleared by Object_Clear28 */
    TOBJPLAYER_DISPLAY_NAME = 0x85C, /* display name buffer */
    CARDREADY_U32_130 = 0x130      /* u32 returned by GetU32_130Slot18 */
};

/* r13 (small-data base) is 0x80581F20; the shop flag lives at r13 - 0x5A04 */
static const u32 K_ShopLayoutFlag = 0x80581F20u - 0x5A04u;

/* PSO3_Table_GetSlotAc (0x802A6948, 10 instr): reads entry `index` (r4, signed, 0..3) of the
 * u32 table at +0xAC of the object in r3. Out-of-range index returns 0. */
void port_Table_GetSlotAc(CPUState* ctx) {
    /* Slot index from r4; out of range (<0 or >=4) returns 0 in r3. */
    const s32 index = (s32)ctx->gpr[4];
    if (index < 0 || index >= TABLE_SLOT_COUNT) {
        ctx->gpr[3] = 0;
        return;
    }
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + TABLE_SLOTS + (u32)index * 4u);
}

/* PSO3_TCShopTradeSequence_CardRec_GetName (0x80299984, 7 instr): returns the address of the name
 * field of the card record in r3: +0x04 when the shop layout flag is 0, else +0xA0. */
void port_TCShopTradeSequence_CardRec_GetName(CPUState* ctx) {
    /* Pick the name offset by the shop layout flag (r13 - 0x5A04). */
    ctx->gpr[3] += (g_u32(ctx, K_ShopLayoutFlag) == 0) ? CARDREC_NAME_SMALL : CARDREC_NAME_LARGE;
}

/* PSO3_UIObject_MarkForDelete (0x80017B74, 4 instr): sets bit 0 (delete-me) of the u16 flags at
 * +4 of the UI object in r3. */
void port_UIObject_MarkForDelete(CPUState* ctx) {
    const u32 flags_at = ctx->gpr[3] + UIOBJ_FLAGS;
    g_w16(ctx, flags_at, g_u16(ctx, flags_at) | UIOBJ_FLAG_DELETE);
}

/* PSO3_Object_Clear28 (0x8021878C, 3 instr): clears the u32 at +0x28 of the object in r3. */
void port_Object_Clear28(CPUState* ctx) {
    g_w32(ctx, ctx->gpr[3] + OBJ_CLEARED_U32, 0);
}

/* PSO3_TObjPlayer_GetDisplayName (0x80052EA0, 2 instr): returns the address of the display name
 * buffer (+0x85C) inside the player object in r3. */
void port_TObjPlayer_GetDisplayName(CPUState* ctx) {
    ctx->gpr[3] += TOBJPLAYER_DISPLAY_NAME;
}

/* PSO3_TCardReadyFrame_GetU32_130Slot18 (0x802212E4, 2 instr): returns the u32 at +0x130 of the
 * card-ready frame object in r3. */
void port_TCardReadyFrame_GetU32_130Slot18(CPUState* ctx) {
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + CARDREADY_U32_130);
}

/* PSO3_SysInit_17bac_Term (0x80017B84, 1 instr): empty (blr). */
void port_SysInit_17bac_Term(CPUState* ctx) {
    (void)ctx;
}

/* PSO3_TWindowOptionCtrl_Render (0x80171FD8, 1 instr): empty (blr). */
void port_TWindowOptionCtrl_Render(CPUState* ctx) {
    (void)ctx;
}

/* PSO3_Stub_Nop_K (0x8027E048, blr; the next function starts at 0x8027E04C): empty. */
void port_Stub_Nop_K(CPUState* ctx) {
    (void)ctx;
}

/* PSO3_TCCAdBattleResult_Team_Render (0x802A36FC, 1 instr): empty (blr). */
void port_TCCAdBattleResult_Team_Render(CPUState* ctx) {
    (void)ctx;
}

/* PSO3_TWindowSubCardList_Render (0x80304F88, 1 instr): empty (blr). */
void port_TWindowSubCardList_Render(CPUState* ctx) {
    (void)ctx;
}
