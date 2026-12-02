/* Battle batch 2h: card/map list access, scene effects and render helpers.
 * PAL guest layout. Requires replay proof before staging. */
#include "port.h"
#include "leafops.h"
/* Entry of the card/map list (returned by port_CardList_GetEntry88, 0x220 bytes per row, 0x10 header). */
enum {
    CARDENT_SHORT_6 = 0x6,    /* s16: id handed to the download-state query */
    CARDENT_WORD_8 = 0x8,
    CARDENT_WORD_C = 0xC,
    CARDENT_WORD_10 = 0x10,
    CARDENT_WORD_14 = 0x14,
    CARDENT_HEADER_SIZE = 0x10,
    CARDENT_STRIDE = 0x220
};
/* Card list object fields. */
enum {
    CARDLIST_ARRAY_A = 0x20,    /* entry array used when the packed top bit is clear */
    CARDLIST_ROW_COUNT = 0x24,
    CARDLIST_ROWS = 0x28,       /* table of packed entry ids, one word per row */
    CARDLIST_CURRENT_ROW = 0x2C,
    CARDLIST_ARRAY_B = 0x60     /* entry array used when the packed top bit is set */
};
/* Packed entry id: low 28 bits index, flags in the top nibble. */
#define CARDLIST_INDEX_MASK 0x0FFFFFFFu
#define CARDLIST_PACKED_LABEL_A 0x10000000u   /* special label lookup, group 2 */
#define CARDLIST_PACKED_LABEL_B 0x40000000u   /* special label lookup, group index != 1 */
#define CARDLIST_PACKED_ARRAY_B 0x80000000u   /* select CARDLIST_ARRAY_B */
static void set_fpr_single(CPUState* ctx, unsigned reg, f64 value)
{ ctx->fpr[reg] = (f64)(f32)value; ctx->ps1[reg] = ctx->fpr[reg]; }
static u32 entry2h(CPUState* ctx)
{ return guest_call(ctx, PSO3_CardList_GetEntry88_Thunk, ctx->gpr[3], ctx->gpr[4]); }
/** 802BB6AC PSO3_CardList_GetEntry88_Thunk10 (13): nullable short6. */
void port_CardList_GetEntry88_Thunk10(CPUState* ctx)
{ u32 entry = entry2h(ctx); ctx->gpr[3] = entry ? (u32)(s32)g_s16(ctx, entry + CARDENT_SHORT_6) : 0; }
/** 802BB714 PSO3_CardList_GetEntry88_Thunk8 (13): nullable word10. */
void port_CardList_GetEntry88_Thunk8(CPUState* ctx)
{ u32 entry = entry2h(ctx); ctx->gpr[3] = entry ? g_u32(ctx, entry + CARDENT_WORD_10) : 0; }
/** 802BB748 PSO3_CardList_GetEntry88_Thunk7 (13): nullable word14. */
void port_CardList_GetEntry88_Thunk7(CPUState* ctx)
{ u32 entry = entry2h(ctx); ctx->gpr[3] = entry ? g_u32(ctx, entry + CARDENT_WORD_14) : 0; }
/** 802BB77C PSO3_CardList_GetEntry88_Thunk6 (13): nullable wordc. */
void port_CardList_GetEntry88_Thunk6(CPUState* ctx)
{ u32 entry = entry2h(ctx); ctx->gpr[3] = entry ? g_u32(ctx, entry + CARDENT_WORD_C) : 0; }
/** 802BB7B0 PSO3_CardList_GetEntry88_Thunk5 (13): nullable word8. */
void port_CardList_GetEntry88_Thunk5(CPUState* ctx)
{ u32 entry = entry2h(ctx); ctx->gpr[3] = entry ? g_u32(ctx, entry + CARDENT_WORD_8) : 0; }
/** 802BBDB0 PSO3_CardList_GetEntry88 (41): packed flags select special
 * label lookup or one of two bounds-checked 220-byte entry arrays. */
void port_CardList_GetEntry88(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], packed = ctx->gpr[4], index = packed & CARDLIST_INDEX_MASK;
    if (packed & CARDLIST_PACKED_LABEL_A) { guest_call(ctx, PSO3_Text_GetStringForLabel, 2, index, packed & CARDLIST_PACKED_ARRAY_B); return; }
    if (packed & CARDLIST_PACKED_LABEL_B) { guest_call(ctx, PSO3_Text_GetStringForLabel, index != 1, index, packed & CARDLIST_PACKED_ARRAY_B); return; }
    u32 list = g_u32(ctx, obj + ((packed & CARDLIST_PACKED_ARRAY_B) ? CARDLIST_ARRAY_B : CARDLIST_ARRAY_A));
    ctx->gpr[3] = list && (s32)index >= 0 && g_s32(ctx, list) > (s32)index ? list + index * CARDENT_STRIDE + CARDENT_HEADER_SIZE : 0;
}
/** 802BBE54 PSO3_CardList_GetEntry88_Thunk (24): negative index selects
 * current row without second bounds test, otherwise enforce row count. */
void port_CardList_GetEntry88_Thunk(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], index = ctx->gpr[4], rows = g_u32(ctx, obj + CARDLIST_ROWS);
    if (!rows) { ctx->gpr[3] = 0; return; }
    if ((s32)index < 0) index = g_u32(ctx, obj + CARDLIST_CURRENT_ROW);
    else if ((s32)index >= g_s32(ctx, obj + CARDLIST_ROW_COUNT)) { ctx->gpr[3] = 0; return; }
    guest_call(ctx, PSO3_CardList_GetEntry88, obj, g_u32(ctx, rows + index * 4), rows);
}
/** 802BC248 PSO3_CardList_GetEntry88_Thunk4 (18): query download state
 * for selected entry's short6, or zero for absent entry. */
void port_CardList_GetEntry88_Thunk4(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], entry = entry2h(ctx);
    if (entry) guest_call(ctx, PSO3_TMapListLoader_IsDownloadDone_Thunk2, obj, (s32)g_s16(ctx, entry + CARDENT_SHORT_6)); else ctx->gpr[3] = 0;
}
/* TObjCardSetColi fields (three f32 vectors) and temporaries. */
enum {
    COLI_ROT = 0x5C,        /* rotation angles fed to Nj_RotateXYZ */
    COLI_KIND = 0x84,       /* 0: normal from rotated vector, 1: fixed up vector */
    COLI_POS_SRC = 0x38,    /* origin copied from here */
    COLI_ORIGIN = 0xB0,
    COLI_NORMAL = 0xBC,     /* x, y, z at +0, +4, +8 */
    COLI_STK_OUT_VEC = 0x8  /* stack: transformed normal */
};
#define COLI_VEC3_BASE G_COLI_VEC3_BASE /* 3 f32: 0.0, 1.0, 0.0 (local up vector) */
/** 802BD690 PSO3_TObjCardSetColi_UpdateBounds (52): copy origin and
 * derive normal from either rotated constant or fixed up vector. */
void port_TObjCardSetColi_UpdateBounds(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], sp = port_frame_enter(ctx, 0x20);
    set_fpr_single(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3724 /* f32 0.0 */));
    for (u32 i = 0; i < 12; i += 4) g_w32(ctx, obj + COLI_NORMAL + i, lf_f32bits((f32)ctx->fpr[0]));
    for (u32 i = 0; i < 12; i += 4) {
        set_fpr_single(ctx, 0, g_f32(ctx, obj + COLI_POS_SRC + i)); g_w32(ctx, obj + COLI_ORIGIN + i, lf_f32bits((f32)ctx->fpr[0]));
    }
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4, obj); guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);
    u32 kind = g_u32(ctx, obj + COLI_KIND);
    if (!kind) {
        guest_call(ctx, PSO3_Nj_RotateXYZ_80388080, obj + COLI_ROT, 0); guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, COLI_VEC3_BASE, sp + COLI_STK_OUT_VEC);
        for (u32 i = 0; i < 12; i += 4) {
            set_fpr_single(ctx, 0, g_f32(ctx, sp + COLI_STK_OUT_VEC + i)); g_w32(ctx, obj + COLI_NORMAL + i, lf_f32bits((f32)ctx->fpr[0]));
        }
    } else if (kind == 1) {
        set_fpr_single(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3724 /* f32 0.0 */)); set_fpr_single(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3728 /* f32 1.0 */));
        g_w32(ctx, obj + COLI_NORMAL, lf_f32bits((f32)ctx->fpr[1])); g_w32(ctx, obj + COLI_NORMAL + 4, lf_f32bits((f32)ctx->fpr[0]));
        g_w32(ctx, obj + COLI_NORMAL + 8, lf_f32bits((f32)ctx->fpr[1]));
    }
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200); port_frame_leave(ctx, 0x20);
}
/** 802C1E90 PSO3_CardReward_IsCardDroppable_Thunk (9): r4 card thunk. */
void port_CardReward_IsCardDroppable_Thunk(CPUState* ctx) { guest_call(ctx, PSO3_CardReward_IsCardDroppable, ctx->gpr[4]); }
#define CARD_COUNT_MAX 1000 /* valid card ids are 0..999 */
#define CARD_OWNED_FLAG_TABLE G_CARD_OWNED_FLAG_TABLE /* u32 per kind: 2000, 3000 ... flag base */
/** 802CB4D4 PSO3_HasCard_ByKind (19): card0..999 plus table base flag. */
void port_HasCard_ByKind(CPUState* ctx)
{
    u32 card = ctx->gpr[3], kind = ctx->gpr[4];
    if ((s32)card < 0 || (s32)card >= CARD_COUNT_MAX) ctx->gpr[3] = 0;
    else guest_call(ctx, PSO3_GlobalFlag_TestBool, card + g_u32(ctx, CARD_OWNED_FLAG_TABLE + kind * 4), CARD_OWNED_FLAG_TABLE);
}
/** 802D1940 PSO3_ScriptStream_SkipValue (50): low tag byte selects
 * two/four-byte or signed-length value size. */
void port_ScriptStream_SkipValue(CPUState* ctx)
{
    u32 stream = ctx->gpr[3], at = g_u32(ctx, stream), tag = g_u16(ctx, at) & 255;
    u32 bytes = tag == 255 || tag <= 3 || tag == 5 || tag == 4 ? 2 : tag == 8 ? 4 : ((u32)(s32)g_s16(ctx, at + 2) + 2) * 2;
    g_w32(ctx, stream, at + bytes);
}
enum { FIGEFF_AGE = 0x28, FIGEFF_BIRTH_TIME = 0x38 };
#define FIGEFF_LIFETIME 30 /* ticks the effect lives past its birth time */
/** 802D2748 PSO3_TCFigureEffect_Update (16): unsigned lifetime+30. */
void port_TCFigureEffect_Update(CPUState* ctx)
{
    u32 obj = ctx->gpr[3]; g_w32(ctx, obj + FIGEFF_AGE, g_u32(ctx, obj + FIGEFF_AGE) + 1);
    if (g_u32(ctx, obj + FIGEFF_BIRTH_TIME) + FIGEFF_LIFETIME < g_u32(ctx, obj + FIGEFF_AGE)) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
}
enum { MAPKEY_ID = 0, MAPKEY_SHORT2 = 2, MAPKEY_NAME = 4 };
/** 802E5988 PSO3_MapKey_Equals (31): matching short0 and either two
 * names or short2 when first key has no name, preserving asymmetric behavior. */
void port_MapKey_Equals(CPUState* ctx)
{
    u32 a = ctx->gpr[4], b = ctx->gpr[5];
    if (g_s16(ctx, a + MAPKEY_ID) != g_s16(ctx, b + MAPKEY_ID)) { ctx->gpr[3] = 0; return; }
    u32 name = g_u32(ctx, a + MAPKEY_NAME);
    if (name) { u32 other = g_u32(ctx, b + MAPKEY_NAME); ctx->gpr[3] = other && !guest_call(ctx, SDK_strcmp, name, other); }
    else ctx->gpr[3] = g_u16(ctx, a + MAPKEY_SHORT2) == g_u16(ctx, b + MAPKEY_SHORT2);
}
/* Battle HUD / layout object fields. */
enum {
    HUD_PANEL = 0x28,           /* panel object; its layout element list is at +HUD_ELEMS */
    HUD_ELEMS = 0x1C,
    HUDLAY_ID_A = 0x20, HUDLAY_ID_B = 0x24,    /* layout identifiers set to team callbacks */
    HUDLAY_SLOT_ELEM = 0x28, HUDLAY_TEXT_ELEM = 0x2C,
    HUDLAY_NAME_ELEM = 4,
    CARDSLOT_ID = 6, CARDSLOT_FLAGS = 0x28
};
#define CARDSLOT_FLAG_HIDDEN 0x40000000u /* draw the hidden-card marker */
static u32 panel2h(CPUState* ctx, u32 obj)
{ u32 p = g_u32(ctx, obj + HUD_PANEL); return p ? p + HUD_ELEMS : 0; }
/** 802F4698 PSO3_BattleHud_BuildCardSlotElementAlt2 (69): clear two
 * elements, find player slot and display card or hidden-card marker. */
void port_BattleHud_BuildCardSlotElementAlt2(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], enabled = ctx->gpr[4], layout = ctx->gpr[5], index = ctx->gpr[6];
    guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, obj + HUD_PANEL) + HUD_ELEMS, g_u32(ctx, layout + HUDLAY_SLOT_ELEM));
    guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, obj + HUD_PANEL) + HUD_ELEMS, g_u32(ctx, layout + HUDLAY_TEXT_ELEM));
    if (!enabled) return;
    u32 player = guest_call(ctx, PSO3_Table8046d298_Get8, 0); if (!player) return;
    u32 battle = guest_call(ctx, PSO3_Obj_GetA8, player); if (!battle) return;
    u32 entry = guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry_8021C940, battle, 15, index); if (!entry) return;
    u32 slot = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, entry); if (!slot) return;
    u32 rec = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, (s32)g_s16(ctx, slot + CARDSLOT_ID)); if (!rec) return;
    if (g_u32(ctx, slot + CARDSLOT_FLAGS) & CARDSLOT_FLAG_HIDDEN)
        guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, panel2h(ctx, obj), g_u32(ctx, layout + HUDLAY_SLOT_ELEM), 14, 0x1C1, 0);
    else guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, panel2h(ctx, obj), g_u32(ctx, layout + HUDLAY_SLOT_ELEM), 2, g_u32(ctx, rec), 0);
    guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, obj + HUD_PANEL) + HUD_ELEMS, g_u32(ctx, layout + HUDLAY_TEXT_ELEM), 0x18);
}
/** 802F47AC PSO3_Battle_SetPlayerTeamCallback (37): set positive layout
 * identifiers to team callbacks, using independent current panel lookups. */
void port_Battle_SetPlayerTeamCallback(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], player = ctx->gpr[4], layout = ctx->gpr[5], arg = ctx->gpr[6];
    if (!player) return;
    u32 team = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, player, arg);
    u32 id = g_u32(ctx, layout + HUDLAY_ID_A); if ((s32)id > 0) guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk2, panel2h(ctx, obj), id, team, 1);
    id = g_u32(ctx, layout + HUDLAY_ID_B); if ((s32)id > 0) guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk2, panel2h(ctx, obj), id, team, 0);
}
/** 802F4B8C PSO3_PlayerBattleCtx_GetPlayerAndName (38): battle context
 * name first, player virtual fallback; update layout if name is nonnull. */
void port_PlayerBattleCtx_GetPlayerAndName(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], index = ctx->gpr[4], layout = ctx->gpr[5], name = 0;
    u32 battle = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, index);
    if (battle) name = guest_call(ctx, PSO3_PlayerBattleCtx_GetName, battle);
    else {
        u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, index);
        if (player) name = guest_call(ctx, g_u32(ctx, g_u32(ctx, player + 0x18) + 0x30), player);
    }
    if (name) guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk10, panel2h(ctx, obj), g_u32(ctx, layout + HUDLAY_NAME_ELEM), name);
}
/** 802F65B0 PSO3_Table_GetFieldOrOne2 (19): positive global forces one. */
void port_Table_GetFieldOrOne2(CPUState* ctx)
{
    u32 index = ctx->gpr[3]; ctx->gpr[3] = (s32)guest_call(ctx, PSO3_Global_Get419c, index) > 0 ? 1 : g_u32(ctx, G_WORDS_F6AE8 + index * 4);
}
static void restore2h(CPUState* ctx, unsigned reg, f64 scalar, f64 paired)
{
    union { f32 f; u32 u; } p = {(f32)paired};
    if (!(p.u & 0x7F800000u) && (p.u & 0x7FFFFFu)) p.u = 0;
    ctx->fpr[reg] = scalar; ctx->ps1[reg] = p.f;
}
/* AeCardIcon_DrawInRect: stack slots, AE node record layout. */
enum {
    AEICON_STK_DRAW_PARAMS = 0x8,   /* TAeLayer draw params; +4 holds the node table, +8 the depth */
    AEICON_STK_NODE_TABLE = 0xC,
    AEICON_STK_DEPTH = 0x10,
    AEICON_STK_RGBA = 0x1C,
    AEICON_STK_SLOT_STATE = 0x68,   /* transient CardSlotState */
    AEICON_STATE_OWNER = 0,         /* byte */
    AEICON_STATE_CARD_ID = 6, AEICON_STATE_CARD_REF = 8,
    AEICON_OBJ_RECTS = 4, AEICON_OBJ_DEPTH = 8, AEICON_OBJ_RGBA = 0x14,
    AENODE_STRIDE = 0x3C, AENODE_WIDTH = 8, AENODE_HEIGHT = 0xC
};
/** 802F9724 PSO3_AeCardIcon_DrawInRect (92): fill transient card state,
 * derive rect scale and draw its AE node, restoring callee-saved float state. */
void port_AeCardIcon_DrawInRect(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], rect = ctx->gpr[4], packed = ctx->gpr[5], variant = packed >> 16;
    s32 card = (s16)packed; u32 sp = port_frame_enter(ctx, 0xF0);
    f64 s30 = ctx->fpr[30], p30 = ctx->ps1[30], s31 = ctx->fpr[31], p31 = ctx->ps1[31];
    u32 layer = guest_call(ctx, PSO3_Table_GetGlobalEntry, variant + 1); if (!layer) goto done;
    u32 battle = guest_call(ctx, PSO3_Table8046d298_Get8AndObjA8, layer); if (!battle) goto done;
    u32 entry = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, battle, card);
    if (entry) {
        u32 slot = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, entry); guest_call(ctx, PSO3_CardSlotState_Copy_801EDB50, sp + AEICON_STK_SLOT_STATE, slot);
    } else {
        guest_call(ctx, PSO3_CardSlotState_Init_801DEAC0, sp + AEICON_STK_SLOT_STATE);
        g_w8(ctx, sp + AEICON_STK_SLOT_STATE + AEICON_STATE_OWNER, guest_call(ctx, PSO3_CardHandle_GetSlotOwner_801E9B7C, card));
        g_w16(ctx, sp + AEICON_STK_SLOT_STATE + AEICON_STATE_CARD_ID, guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, card)); g_w16(ctx, sp + AEICON_STK_SLOT_STATE + AEICON_STATE_CARD_REF, card);
    }
    guest_call(ctx, PSO3_CardInfoPanel_Fill_8021F940, sp + AEICON_STK_SLOT_STATE, layer, variant, 0xFFFFFFFFu); guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    u32 node = guest_call(ctx, PSO3_TCAeFrm_Get8_8024ED20, layer); guest_call(ctx, PSO3_TAeLayer_GetDrawParams_8024F300, layer, sp + AEICON_STK_DRAW_PARAMS);
    u32 a = g_u32(ctx, obj + AEICON_OBJ_RECTS) + rect * AENODE_STRIDE, b = g_u32(ctx, sp + AEICON_STK_NODE_TABLE) + node * AENODE_STRIDE;
    set_fpr_single(ctx, 3, g_f32(ctx, a + AENODE_WIDTH)); set_fpr_single(ctx, 1, g_f32(ctx, a + AENODE_HEIGHT));
    set_fpr_single(ctx, 2, g_f32(ctx, b + AENODE_WIDTH)); set_fpr_single(ctx, 0, g_f32(ctx, b + AENODE_HEIGHT));
    set_fpr_single(ctx, 31, ctx->fpr[3] / ctx->fpr[2]); set_fpr_single(ctx, 30, ctx->fpr[1] / ctx->fpr[0]);
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, sp + AEICON_STK_RGBA, obj + AEICON_OBJ_RGBA, b);
    ctx->fpr[1] = ctx->fpr[31]; set_fpr_single(ctx, 3, g_f32(ctx, GUEST_R2 - 0x2FC8 /* f32 1.0: z scale */)); ctx->fpr[2] = ctx->fpr[30];
    guest_call(ctx, PSO3_Nj_Scale_803871E0, 0); set_fpr_single(ctx, 0, g_f32(ctx, obj + AEICON_OBJ_DEPTH)); g_w32(ctx, sp + AEICON_STK_DEPTH, lf_f32bits((f32)ctx->fpr[0]));
    u32 textures = guest_call(ctx, PSO3_Object_ProcessSub84_8024ED28, layer); guest_call(ctx, PSO3_Nj_SetTexList_80388E20, textures);
    node = guest_call(ctx, PSO3_TCAeFrm_Get8_8024ED20, layer); guest_call(ctx, PSO3_AeTimeline_DrawNode_80250564, sp + AEICON_STK_DRAW_PARAMS, (s32)(s16)node);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200); guest_call(ctx, PSO3_AeAnim_ResetChannelFrames_8024EEAC, layer);
done:
    restore2h(ctx, 31, s31, p31); restore2h(ctx, 30, s30, p30); port_frame_leave(ctx, 0xF0);
}
/** 802F9D88 PSO3_CardInfo_DrawAbilityScrollList_ThunkA (9): kind3 list. */
void port_CardInfo_DrawAbilityScrollList_ThunkA(CPUState* ctx)
{ guest_call(ctx, PSO3_CardInfo_DrawAbilityScrollList, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], 3); }
/** 802F9DAC PSO3_CardInfo_DrawAbilityScrollList_ThunkB (9): kind2 list. */
void port_CardInfo_DrawAbilityScrollList_ThunkB(CPUState* ctx)
{ guest_call(ctx, PSO3_CardInfo_DrawAbilityScrollList, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], 2); }
/** 802F9E18 PSO3_TCAeLayDiceCharge_Draw_ThunkA (9): layer4 gauge. */
void port_TCAeLayDiceCharge_Draw_ThunkA(CPUState* ctx)
{ guest_call(ctx, PSO3_TCAeLayDiceCharge_Draw, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], 4); }
/** 802F9E3C PSO3_TCAeLayDiceCharge_Draw_ThunkB (9): layer5 gauge. */
void port_TCAeLayDiceCharge_Draw_ThunkB(CPUState* ctx)
{ guest_call(ctx, PSO3_TCAeLayDiceCharge_Draw, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], 5); }
/** 802F9E60 PSO3_TCAeLayDiceCharge_Draw (36): update gauge, draw its
 * AE node with caller depth and reset channel frames after drawing. */
void port_TCAeLayDiceCharge_Draw(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], value = ctx->gpr[5], index = ctx->gpr[6], sp = port_frame_enter(ctx, 0x80);
    u32 layer = guest_call(ctx, PSO3_Table_GetGlobalEntry, index);
    if (layer) {
        guest_call(ctx, PSO3_TCAeLayDiceCharge_UpdateGauge_802BCA4C, layer, value, 0xFFFFFFFFu, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4); guest_call(ctx, PSO3_TAeLayer_GetDrawParams_8024F300, layer, sp + AEICON_STK_DRAW_PARAMS);
        set_fpr_single(ctx, 0, g_f32(ctx, obj + AEICON_OBJ_DEPTH)); g_w32(ctx, sp + AEICON_STK_DEPTH, lf_f32bits((f32)ctx->fpr[0]));
        u32 textures = guest_call(ctx, PSO3_Object_ProcessSub84_8024ED28, layer); guest_call(ctx, PSO3_Nj_SetTexList_80388E20, textures);
        u32 node = guest_call(ctx, PSO3_TCAeFrm_Get8_8024ED20, layer); guest_call(ctx, PSO3_AeTimeline_DrawNode_80250564, sp + AEICON_STK_DRAW_PARAMS, (s32)(s16)node);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200); guest_call(ctx, PSO3_AeAnim_ResetChannelFrames_8024EEAC, layer);
    }
    port_frame_leave(ctx, 0x80);
}
/* TCamCardAutoElliLink fields; the segment table has 0x18-byte records (two 12-byte time/mode/value triples). */
enum {
    ELLI_CHILD = 0x20,          /* current child object (0 = none) */
    ELLI_SEGMENT = 0x28,        /* index into the segment table */
    ELLI_ELAPSED = 0x2C,        /* ticks since the segment started */
    ELLI_DELAY = 0x30,          /* start-up delay counter */
    ELLI_BASE_TIME = 0x58,
    ELLI_SEGMENTS = 0x8C,
    ELLI_DONE = 0x90,
    ELLI_SEG_STRIDE = 0x18,
    ELLI_STK_SEG = 0x8,         /* stack copy of the current segment record */
    ELLI_STK_START_MODE = 0xC, ELLI_STK_START_TIME = 0x10,
    ELLI_STK_END_MODE = 0x14, ELLI_STK_END_TIME = 0x18,
    ELLI_STK_CONV = 0x20        /* int-to-double conversion scratch */
};
#define ELLI_START_DELAY 10         /* ticks to wait before the first segment */
#define INT_TO_DOUBLE_BIAS G_INT_TO_DOUBLE_BIAS_8042CFD0 /* f64 2^52+2^31 (0x4330000080000000): s32 -> f64 magic */
static f64 read_f64(CPUState* ctx, u32 at)
{ return lf_f64(((u64)g_u32(ctx, at) << 32) | g_u32(ctx, at + 4)); }
static void convert2h(CPUState* ctx, u32 sp, u32 value, u32 bias)
{
    g_w32(ctx, sp + ELLI_STK_CONV, 0x43300000); g_w32(ctx, sp + ELLI_STK_CONV + 4, value ^ 0x80000000u);
    ctx->fpr[1] = read_f64(ctx, bias); ctx->fpr[0] = read_f64(ctx, sp + ELLI_STK_CONV);
    set_fpr_single(ctx, 2, ctx->fpr[0] - ctx->fpr[1]);
}
/** 80307804 PSO3_TCamCardAutoElliLink_Update (113): delay ten ticks,
 * copy segment parameters and signal/advance child at elapsed thresholds. */
void port_TCamCardAutoElliLink_Update(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], sp = port_frame_enter(ctx, 0x30);
    if (!g_u32(ctx, obj + ELLI_SEGMENTS) || g_u32(ctx, obj + ELLI_DONE) == 1) goto done;
    s32 delay = g_s32(ctx, obj + ELLI_DELAY); g_w32(ctx, obj + ELLI_DELAY, (u32)delay + 1); if (delay < ELLI_START_DELAY) goto done;
    if (!g_u32(ctx, obj + ELLI_CHILD)) g_w32(ctx, obj + ELLI_CHILD, guest_call(ctx, PSO3_TCamCardAutoElliLink_StartNextSegment, obj));
    if (!g_u32(ctx, obj + ELLI_CHILD)) { g_w32(ctx, obj + ELLI_DONE, 1); goto done; }
    g_w32(ctx, obj + ELLI_ELAPSED, g_u32(ctx, obj + ELLI_ELAPSED) + 1);
    u32 src = g_u32(ctx, obj + ELLI_SEGMENTS) + g_u32(ctx, obj + ELLI_SEGMENT) * ELLI_SEG_STRIDE;
    for (u32 i = 0; i < 24; i += 8) { u32 a = g_u32(ctx, src + i), b = g_u32(ctx, src + i + 4); g_w32(ctx, sp + ELLI_STK_SEG + i, a); g_w32(ctx, sp + ELLI_STK_SEG + 4 + i, b); }
    if (g_u32(ctx, sp + ELLI_STK_SEG) == 0xFFFFFFFFu) goto done;
    u32 mode = g_u32(ctx, sp + ELLI_STK_START_MODE);
    if (mode) {
        convert2h(ctx, sp, g_u32(ctx, obj + ELLI_ELAPSED), INT_TO_DOUBLE_BIAS);
        if (mode == 1) set_fpr_single(ctx, 0, g_f32(ctx, sp + ELLI_STK_START_TIME));
        else { set_fpr_single(ctx, 1, g_f32(ctx, obj + ELLI_BASE_TIME)); set_fpr_single(ctx, 0, g_f32(ctx, sp + ELLI_STK_START_TIME)); set_fpr_single(ctx, 0, ctx->fpr[1] + ctx->fpr[0]); }
        if (ctx->fpr[2] >= ctx->fpr[0]) { u32 child = g_u32(ctx, obj + ELLI_CHILD); if (child) guest_call(ctx, PSO3_TObjControl_SetFlag8, child); }
    }
    mode = g_u32(ctx, sp + ELLI_STK_END_MODE);
    if (mode) {
        convert2h(ctx, sp, g_u32(ctx, obj + ELLI_ELAPSED), INT_TO_DOUBLE_BIAS);
        if (mode == 1) set_fpr_single(ctx, 0, g_f32(ctx, sp + ELLI_STK_END_TIME));
        else { set_fpr_single(ctx, 1, g_f32(ctx, obj + ELLI_BASE_TIME)); set_fpr_single(ctx, 0, g_f32(ctx, sp + ELLI_STK_END_TIME)); set_fpr_single(ctx, 0, ctx->fpr[1] + ctx->fpr[0]); }
        if (ctx->fpr[2] >= ctx->fpr[0]) {
            u32 child = g_u32(ctx, obj + ELLI_CHILD);
            if (child) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child); g_w32(ctx, obj + ELLI_CHILD, 0); }
            child = guest_call(ctx, PSO3_TCamCardAutoElliLink_StartNextSegment, obj); g_w32(ctx, obj + ELLI_CHILD, child);
            if (!child) g_w32(ctx, obj + ELLI_DONE, 1);
        }
    }
done:
    port_frame_leave(ctx, 0x30);
}
enum { SCROLLWIN_CHILD = 0x1C };
#define SCROLL_DELTA_ADDR G_SCROLL_DELTA_ADDR /* s16 scroll delta (runtime data) */
#define SCROLL_DEADZONE 25            /* delta magnitude ignored in each direction */
#define INT_TO_DOUBLE_BIAS_B G_INT_TO_DOUBLE_BIAS_B_8042D0C8 /* f64 2^52+2^31, same magic as INT_TO_DOUBLE_BIAS */
static void scroll2h(CPUState* ctx, u32 sp, u32 obj, s32 amount, u32 function)
{
    g_w32(ctx, sp + 0xC, (u32)amount ^ 0x80000000u); g_w32(ctx, sp + 8, 0x43300000);
    ctx->fpr[1] = read_f64(ctx, INT_TO_DOUBLE_BIAS_B); set_fpr_single(ctx, 2, g_f32(ctx, GUEST_R2 - 0x2CB0 /* f32 0.3: scroll speed */));
    ctx->fpr[0] = read_f64(ctx, sp + 8); set_fpr_single(ctx, 0, ctx->fpr[0] - ctx->fpr[1]);
    set_fpr_single(ctx, 1, ctx->fpr[2] * ctx->fpr[0]); guest_call(ctx, function, obj);
}
/** 803092FC PSO3_TDeckNonselWarnMsgScrollWin_Update (53): shortcut
 * suppresses signed scroll delta; original negative/positive paths may both run. */
void port_TDeckNonselWarnMsgScrollWin_Update(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], sp = port_frame_enter(ctx, 0x20);
    s32 delta = guest_call(ctx, PSO3_ShortCut_IsActive_Thunk, obj) ? 0 : g_s16(ctx, SCROLL_DELTA_ADDR);
    if (delta < 0) { delta += SCROLL_DEADZONE; u32 child = g_u32(ctx, obj + SCROLLWIN_CHILD); if (child) scroll2h(ctx, sp, child, delta, PSO3_Object_AddFloat98); }
    if (delta > 0) { u32 child = g_u32(ctx, obj + SCROLLWIN_CHILD); if (child) scroll2h(ctx, sp, child, delta - SCROLL_DEADZONE, PSO3_Object_AddFloat98Alt); }
    port_frame_leave(ctx, 0x20);
}
enum {
    CARDREC_LEADER_TYPE = 0x44,   /* s8: 0 / 1 = leader side, others are not leaders */
    DECKEDIT_SLOT_IDS = 0x59E0,   /* 24 s16 card ids in the deck being edited */
    DECK_ERR_NO_RECORD = 2, DECK_ERR_NOT_LEADER = 0x200
};
/* Result flags collected by Deck_ValidateCharacter. */
#define DECK_FLAG_NOT_OWNED 0x400
#define DECK_FLAG_NOT_OWNED_ALT 0x100000
#define DECK_FLAG_WRONG_SIDE_1 0x1000
#define DECK_FLAG_WRONG_SIDE_0 0x2000
#define DECK_FLAG_LOCKED 0x4000
#define DECK_EDIT_SLOTS 24
/** 8030B248 PSO3_Deck_ValidateCharacter (118): validate leader type,
 * story side/ownership/unlocks and editor exclusions, collecting original flags. */
void port_Deck_ValidateCharacter(CPUState* ctx)
{
    u32 card = ctx->gpr[3], player = ctx->gpr[4], mode = ctx->gpr[5], policy = ctx->gpr[6], flags = 0, sp = port_frame_enter(ctx, 0x30);
    u32 rec = guest_call(ctx, PSO3_CardTable_GetRecordById_8023D5C8, card);
    if (!rec) { ctx->gpr[3] = DECK_ERR_NO_RECORD; goto done; }
    s32 kind = (s8)g_u8(ctx, rec + CARDREC_LEADER_TYPE);
    if (kind != 0 && kind != 1) { ctx->gpr[3] = DECK_ERR_NOT_LEADER; goto done; }
    if (mode == 2) { ctx->gpr[3] = 0; goto done; }
    u32 check = 1;
    if (g_u32(ctx, G_STORY_MODE_WORD_EZ) == 2) {
        u32 side = g_u32(ctx, G_STORY_SIDE_WORD);
        if (!side && kind == 1) { if (policy & 1) flags |= DECK_FLAG_WRONG_SIDE_0; check = 0; }
        if (side == 1 && !kind) { if (policy & 1) flags |= DECK_FLAG_WRONG_SIDE_1; check = 0; }
    }
    if (check) {
        if (!(policy & 2) && !guest_call(ctx, PSO3_BattleStats_GetCardCount, player, card)) flags |= mode == 0 ? DECK_FLAG_NOT_OWNED : DECK_FLAG_NOT_OWNED_ALT;
        if (g_u32(ctx, G_STORY_MODE_WORD_EZ) == 2) {
            s32 count = (s32)guest_call(ctx, PSO3_Scenario_ListUnlockedMaps, sp + 8); u32 found = 0;
            for (s32 i = 0; i < count; ++i) {
                u32 id = g_u32(ctx, g_u32(ctx, sp + 8) + i * 4);
                if ((s16)guest_call(ctx, PSO3_Table42_GetShort, id) == (s16)card) { found = 1; break; }
            }
            if (!found) flags |= DECK_FLAG_LOCKED;
        }
    }
    u32 editor = guest_call(ctx, PSO3_GetGlobal4150);
    if (editor && guest_call(ctx, PSO3_TCDeckEdit_Get5A44, editor)) {
        for (u32 i = 0; i < DECK_EDIT_SLOTS; ++i)
            if ((s16)guest_call(ctx, PSO3_Table42_GetShort, (s32)g_s16(ctx, editor + DECKEDIT_SLOT_IDS + i * 2)) == (s16)card) flags |= DECK_FLAG_LOCKED;
    }
    ctx->gpr[3] = flags;
done:
    port_frame_leave(ctx, 0x30);
}
enum { CITYMOJI_UV_COUNTER = 0xAC };
#define CITYMOJI_MESH_TABLE G_CITYMOJI_MESH_TABLE /* 2 mesh pointers */
/** 8030E884 PSO3_TObjCityMoji_ScrollUv (40): clamp mesh index to0/1
 * and offset selected UV component by signed-short object counter. */
void port_TObjCityMoji_ScrollUv(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], index = ctx->gpr[4]; if ((s32)index < 0 || (s32)index >= 2) index = 0;
    u32 mesh = g_u32(ctx, CITYMOJI_MESH_TABLE + index * 4);
    if (mesh) { u32 amount = (s32)(s16)g_u32(ctx, obj + CITYMOJI_UV_COUNTER); guest_call(ctx, PSO3_Mesh_OffsetUVArrays_801B37F8, mesh, index ? amount : 0, index ? 0 : amount); }
}
enum { VIEWCARD_PANEL = 0x24, VIEWCARD_SLOT = 0x1C };
#define VIEWCARD_ELEM_TABLE G_VIEWCARD_ELEM_TABLE /* 4 layout ids: 260, 259, 258, 257 */
#define VIEWCARD_TEX_FIRST 0x61
#define VIEWCARD_TEX_LAST 0x64
/** 80313248 PSO3_TAeViewCardImage_Render (56): populate four image
 * slots and queue four texture requests when resources are ready. */
void port_TAeViewCardImage_Render(CPUState* ctx)
{
    u32 obj = ctx->gpr[3]; if (!guest_call(ctx, PSO3_TAeViewCardImage_AreResourcesReady, obj)) return;
    for (u32 i = 0; i < 4; ++i) {
        u32 panel = g_u32(ctx, obj + VIEWCARD_PANEL); if (panel) panel += HUD_ELEMS;
        u32 offset = guest_call(ctx, PSO3_TAeViewCardImage_GetSlotOffset, obj, (s32)g_s16(ctx, obj + VIEWCARD_SLOT), i);
        guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, panel, g_u32(ctx, VIEWCARD_ELEM_TABLE + i * 4), 5, offset + 1, 0);
    }
    for (u32 i = VIEWCARD_TEX_FIRST; i <= VIEWCARD_TEX_LAST; ++i) guest_call(ctx, PSO3_CardModTex_GetTexture_802272B0, 5, i, 1, 0);
}
enum { LOGO_STATE = 0x1C, LOGO_AGE = 0x20, LOGO_DONE = 0x24, LOGO_FADE = 0x28 };
#define LOGO_STATE_FADE_IN 0
#define LOGO_STATE_HOLD 1
#define LOGO_STATE_FADE_OUT 2
#define LOGO_HOLD_TICKS 60    /* auto-advance after this many ticks */
#define LOGO_FADE_TICKS 20
/** 8031531C PSO3_TCardLogo_Update (62): wait for fade, start fade-out
 * on either button or after sixty ticks, then set completion after fade. */
void port_TCardLogo_Update(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], state = g_u32(ctx, obj + LOGO_STATE);
    if (state == LOGO_STATE_FADE_IN) {
        if (!guest_call(ctx, PSO3_Field20_IsZero, g_u32(ctx, obj + LOGO_FADE))) g_w32(ctx, obj + LOGO_STATE, LOGO_STATE_HOLD);
    } else if (state == LOGO_STATE_HOLD) {
        u32 pressed = guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_STATE, 4) || guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_STATE, 8);
        if (!pressed) {
            u32 age = g_u32(ctx, obj + LOGO_AGE) + 1; g_w32(ctx, obj + LOGO_AGE, age); if ((s32)age <= LOGO_HOLD_TICKS) return;
        }
        guest_call(ctx, PSO3_UiFade_Start, g_u32(ctx, obj + LOGO_FADE), 0, LOGO_FADE_TICKS); g_w32(ctx, obj + LOGO_STATE, LOGO_STATE_FADE_OUT);
    } else if (state == LOGO_STATE_FADE_OUT) {
        if (!guest_call(ctx, PSO3_Field20_IsZero, g_u32(ctx, obj + LOGO_FADE))) g_w32(ctx, obj + LOGO_DONE, 1);
    }
}
