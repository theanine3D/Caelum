/* rp2a.c - readable ports of region-specific functions (they differ between the PAL, USA and Japan discs;
 * these are the PAL bodies, offsets and constants from the PAL DOL).
 *
 *   0x8023946C  PSO3_Hand_InsertCardAndPublish                 put a card into a free hand slot, publish the player
 *   0x8023E4F8  PSO3_TCardServer_StartBattleSequence           copy the demo record, send decks, start the battle
 *   0x8024FA40  PSO3_Global_Get6ca8                            read one global word
 *   0x8029995C  PSO3_ByteSwap16At2And32Alt33                   stamp our slot into a packet header, byte-swap it
 *   0x8029A75C  PSO3_CardTrade_BuildMessage                    the card-trade "X got card Y" message text
 *   0x802A27CC  PSO3_TCCAdBattleResult_Team_SetTimeLimitText   the team result screen's time-limit text
 *   0x802A6908  PSO3_TCCAdBattleResult_Team_GetPlayerTeam_Thunk "player 0 is on team 0" (only in mode 2)
 *   0x802A8B70  PSO3_TCCAdBattleResult_Person_StateBrowse      the per-person result screen, browse state
 *   0x802A9978  PSO3_TWindowText_AllEntriesFinished_Thunk2     has the global text window finished printing
 *   0x802AB09C  PSO3_TCCAuction_Create2                        create the auction menu on the global parent
 *   0x802BE7D4  PSO3_TMovieCard_Update                         play a movie card to its end (blocking frame loop)
 *   0x802C2FBC  PSO3_Object_GetBit2_28                         bit 3 of the word at +0x28
 *   0x802C35B0  PSO3_TCCAdGetCard_StateRollDrop                the "get card" screen: roll the drop and show it
 */
#include "port.h"

void port_Hand_InsertCardAndPublish(CPUState* ctx);
void port_TCardServer_StartBattleSequence(CPUState* ctx);
void port_Global_Get6ca8(CPUState* ctx);
void port_ByteSwap16At2And32Alt33(CPUState* ctx);
void port_CardTrade_BuildMessage(CPUState* ctx);
void port_TCCAdBattleResult_Team_SetTimeLimitText(CPUState* ctx);
void port_TCCAdBattleResult_Team_GetPlayerTeam_Thunk(CPUState* ctx);
void port_TCCAdBattleResult_Person_StateBrowse(CPUState* ctx);
void port_TWindowText_AllEntriesFinished_Thunk2(CPUState* ctx);
void port_TCCAuction_Create2(CPUState* ctx);
void port_TMovieCard_Update(CPUState* ctx);
void port_Object_GetBit2_28(CPUState* ctx);
void port_TCCAdGetCard_StateRollDrop(CPUState* ctx);

#define CR1_EQ (1u << 25)   /* cr1.eq: set (crset) = float varargs in f1..f8, cleared (crclr) = none */
#define TEXT_GROUP_RESULT 0x29u   /* Text_GetString group of the battle-result / get-card screens */
#define BYTES_PERSON_TEXT 0x14u   /* size of the time-limit text buffer */
#define SNPRINTF_LIMIT_TIME 0x13u /* snprintf size for it (leaves room for the terminator) */
#define TEXT_BUF_SIZE 0xC8u       /* size of the get-card rate / swap text buffers */
#define SNPRINTF_LIMIT_TEXT 0xC7u /* snprintf size for them */
#define COLOR_ROLL_NONE 0xFF000000u  /* ARGB opaque black: the 'nothing' result text colour */
#define COLOR_ROLL_RARE 0xFF0000A0u  /* ARGB dark blue: the rare drop text colour */
#define COLOR_ROLL_SWAP 0xFF002244u  /* ARGB dark teal: the card-swap text colour */
#define MENU_STATE_NO_CARD 0xBu      /* get-card screen state after no card was won */
#define MENU_STATE_GOT_CARD 0xCu     /* get-card screen state after a card was won */

/* ---- small-data globals (r13 = 0x80581F20) ---- */
static const u32 G_Global6ca8        = G_GAME_AE_FRAME_DIVISOR;  /* u32 a global word (read by PSO3_Global_Get6ca8) */
static const u32 G_MySlot            = G_GAME_HUD_SEAT;  /* s32 our own lobby / battle slot */
static const u32 G_TextLanguage      = G_GAME_FONT_SINGLE_BYTE_OK;  /* s32 0 = card names at record +4, else at record +0xA0 */
static const u32 G_AuctionParent     = G_WEIGHT_OWNER_PTR;  /* u32 the parent object the auction menu is created on */
static const u32 G_ResultMode        = G_STORY_MODE_WORD_EZ;  /* s32 battle-result mode; 2 = team result */
static const u32 G_ResultTextWindow  = G_MESSAGE_PAGE_8057DD8C;  /* u32 -> the result screen's text window, or 0 */
static const u32 G_MovieBufferA      = G_NJ_XFB_A;  /* u32 movie output buffer (first argument) */
static const u32 G_MovieBufferB      = G_NJ_XFB_B;  /* u32 movie output buffer (second argument) */
/* PSO3_TCCAdGetCard_StateRollDrop's function-local statics, each with its "initialised" guard byte */
static const u32 G_RollDropGotRare   = SMALL_DATA(-0x40A4);  /* s32 1 = the rare (kind 2) drop came: play the fanfare */
static const u32 G_RollDropGotRareI  = SMALL_DATA(-0x40A0);  /* s8 guard of the above */
static const u32 G_RollDropGotCard   = SMALL_DATA(-0x409C);  /* s32 1 = a card was won: next state 0xC, else 0xB */
static const u32 G_RollDropGotCardI  = SMALL_DATA(-0x4098);  /* s8 guard of the above */
static const u32 G_RollDropText      = SMALL_DATA(-0x4094);  /* u32 -> the result text shown at state 0x6E */
static const u32 G_RollDropColor     = SMALL_DATA(-0x4090);  /* u32 its colour (0xFF000000 initially) */
static const u32 G_RollDropColorI    = SMALL_DATA(-0x408C);  /* s8 guard of the colour */
static const u32 G_RollDropColor2    = SMALL_DATA(-0x4088);  /* u32 a second colour static (only initialised here) */
static const u32 G_RollDropColor2I   = SMALL_DATA(-0x4084);  /* s8 guard of the second colour */

/* ---- float constants (r2 = 0x80587340) and DOL data ---- */
static const u32 C_Percent           = GUEST_R2 - 0x3658u;  /* f32 100.0 (rate -> percent) */
static const u32 D_IntToFloatBias    = G_BRES_BIAS_DOUBLE;   /* f64 0x4330000080000000 (the int -> float bias) */
static const u32 T_PersonElemIds     = 0x8041F304u;   /* u32[11] layout element ids 0x17C..0x186 (one per page) */
static const u32 T_PersonRowTextIds  = 0x8041F330u;   /* u32[21] text ids 0x36..0x4A (one per cursor row) */

/* ---- callees ---- */
static const u32 F_memset                    = SDK_memset;
static const u32 F_UIObject_MarkForDelete    = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 F_StrBuf_GetBase            = PSO3_StrBuf_GetBase;
static const u32 F_Disc_DrawStatusScreen     = PSO3_Disc_DrawStatusScreen;
static const u32 F_Text_GetString            = PSO3_Text_GetString_8008DBDC;
static const u32 F_TMovie_SetOutputBuffers   = PSO3_TMovie_SetOutputBuffers;
static const u32 F_TMovie_DecodeNextFrame    = PSO3_TMovie_DecodeNextFrame;
static const u32 F_Input_UpdateFrame         = PSO3_Input_UpdateFrame_800C9790;
static const u32 F_Pad_Update                = PSO3_Pad_Update_800C97E8;
static const u32 F_Frame_End                 = PSO3_Frame_End_800FC81C;
static const u32 F_SE_PlayKeyed              = PSO3_SE_PlayKeyed_80130424;
static const u32 F_SE_Play                   = PSO3_SE_Play_80130608;
static const u32 F_StrBuf_Reset              = PSO3_StrBuf_Reset;
static const u32 F_TObject_RenderChildren    = PSO3_TObject_RenderChildren_80134750;
static const u32 F_TObject_UpdateChildren    = PSO3_TObject_UpdateChildren_801347B0;
static const u32 F_TWindowText_AllFinished   = PSO3_TWindowText_AllEntriesFinished;
static const u32 F_LayoutElem_SetTextBoxed   = PSO3_LayoutElem_SetTextBoxed_80224D64;
static const u32 F_Battle_GetLocalPlayerIdx  = PSO3_Battle_GetLocalPlayerIndex;
static const u32 F_TCardDemo_CopyRecord      = PSO3_TCardDemo_CopyRecord;
static const u32 F_Hand_InsertCard           = PSO3_Hand_InsertCard;
static const u32 F_CardHandle_SlotIdxThunkB  = PSO3_CardHandle_GetSlotIndex_ThunkB;
static const u32 F_Player_PublishCardTable   = PSO3_Player_PublishCardTable;
static const u32 F_Player_PublishState       = PSO3_Player_PublishState_8023BD98;
static const u32 F_CardTable_GetRecordById   = PSO3_CardTable_GetRecordById_8023D5C8;
static const u32 F_TCardServer_StartBattle   = PSO3_TCardServer_StartBattle;
static const u32 F_TCardServer_CheckAllReady = PSO3_TCardServer_CheckAllReady;
static const u32 F_Battle_SendAllPlayerDecks = PSO3_Battle_SendAllPlayerDecks;
static const u32 F_LayoutElem_Clear          = PSO3_LayoutElem_Clear_8024EEE4;
static const u32 F_LayoutElem_SetKind2       = PSO3_LayoutElem_SetKind2_8024EFA4;
static const u32 F_LayoutElem_SetTextByIndex = PSO3_LayoutElem_SetTextByIndex_8024EFF0;
static const u32 F_Object_Set4Bit6           = PSO3_Object_Set4Bit6_8024F198;
static const u32 F_AeFlags4_Clear161         = PSO3_AeFlags4_Clear161;
static const u32 F_AeAnim_SetMode            = PSO3_AeAnim_SetMode_8024F1E4;
static const u32 F_CardObjFlags_Test80       = PSO3_CardObjFlags_Test80;
static const u32 F_MenuSeq_IsStateJustChanged = PSO3_TCCMenuSeqBase_IsStateJustChanged;
static const u32 F_CardRec_GetName           = PSO3_TCShopTradeSequence_CardRec_GetName;
static const u32 F_ByteSwap16At2And32Alt7    = PSO3_ByteSwap16At2And32Alt7;
static const u32 F_CardTrade_FireEvent       = PSO3_CardTrade_FireEvent;  /* (text id) -> the trade text string */
static const u32 F_Scene_IsOnlineOrOffline   = PSO3_Scene_IsOnlineOrOffline;
static const u32 F_RuleMenu_GetCardCount     = PSO3_RuleMenu_GetCardCountForChoice;
static const u32 F_Team_GetPlayerTeam        = PSO3_TCCAdBattleResult_Team_GetPlayerTeam;
static const u32 F_Table_SetBitGlobal2       = PSO3_Table_SetBitGlobal2;
static const u32 F_Person_DeleteLayers       = PSO3_TCCAdBattleResult_Person_DeleteLayers;
static const u32 F_Person_GetCursorRow       = PSO3_TCCAdBattleResult_Person_GetCursorRow;
static const u32 F_Person_BuildLayoutLarge   = PSO3_TCCAdBattleResult_Person_BuildLayoutLarge;
static const u32 F_Person_UpdateScroll       = PSO3_TCCAdBattleResult_Person_UpdateScroll;
static const u32 F_Person_HandleInput        = PSO3_TCCAdBattleResult_Person_HandleInput;
static const u32 F_MenuSeq_SetState          = PSO3_TCCMenuSeqBase_SetState;
static const u32 F_Trade_GetPartnerName      = PSO3_Trade_GetPartnerName;
static const u32 F_TMovieCard_DrawFrame      = PSO3_TMovieCard_DrawFrame;
static const u32 F_TMovieCard_IsFinished     = PSO3_TMovieCard_IsFinishedOrAborted;
static const u32 F_GetCard_RollDrop          = PSO3_GetCard_RollDrop;
static const u32 F_GetCard_GetDropRate       = PSO3_GetCard_GetDropRate;
static const u32 F_Card_PickRandomFromColl   = PSO3_Card_PickRandomFromCollection;
static const u32 F_GetCard_SetInfoText       = PSO3_TCCAdGetCard_SetInfoText;
static const u32 F_GetCard_GetPlayerSlot     = PSO3_TCCAdGetCard_GetPlayerSlot;
static const u32 F_PlayerBattleCtx_GetIfIdle = PSO3_PlayerBattleCtx_GetIfNotInBattle;
static const u32 F_PlayerBattleCtx_GetName   = PSO3_PlayerBattleCtx_GetName;
static const u32 F_TCCAuction_Create         = PSO3_TCCAuction_Create;
static const u32 F_Video_GetFrameStep        = PSO3_Video_GetFrameStep;
static const u32 F_GetS16IndexedByCount      = PSO3_GetS16IndexedByCountAt3c;  /* PSO3_GetS16IndexedByCountAt3c (reward, slot) */
static const u32 F_CardReward_SetSlot        = PSO3_CardReward_SetSlot;
static const u32 F_Nj_ApplyViewport          = PSO3_Nj_ApplyViewport_8038B558;
static const u32 F_sprintf                   = SDK_sprintf;
static const u32 F_snprintf                  = SDK_snprintf;

static f64 rp2a_f64_from_bits(u64 b) { union { u64 u; f64 d; } x; x.u = b; return x.d; }
static u64 rp2a_f64_to_bits(f64 d)   { union { u64 u; f64 d; } x; x.d = d; return x.u; }

/* =====================================================================================================
 * TPlayer hand: r3 = the battle player, r4 = a card handle (s16). The player keeps 6 hand slots at +0x62
 * (s16 each, -1 = empty) and 8 "owned / drawable" handles at +0x72; +0x84 is its card-state block.
 * ===================================================================================================== */
enum {
    PLAYER_HAND      = 0x62,   /* s16[6] the hand, -1 = empty slot */
    PLAYER_HAND_N    = 6,
    PLAYER_DECKSET   = 0x72,   /* s16[8] handles the player may take into the hand */
    PLAYER_DECKSET_N = 8,
    PLAYER_CARDSTATE = 0x84,   /* u32 -> the per-card state block (slot index / flags) */
};

/** Hand_InsertCardAndPublish(player, card): puts `card` into the first free hand slot. Refuses (returns 0)
 *  when the card is already in the hand, is not one of the player's 8 handles at +0x72, or the hand is full.
 *  Otherwise marks the card's slot state (CardHandle_GetSlotIndex_ThunkB), inserts it (Hand_InsertCard; 0 =
 *  failed, return 0), writes it into the hand slot and publishes the player's state and card table; returns 1.
 *  Original 0x8023946C PSO3_Hand_InsertCardAndPublish, 78 instructions. */
void port_Hand_InsertCardAndPublish(CPUState* ctx)
{
    const u32 player = ctx->gpr[3];
    const u32 card_arg = ctx->gpr[4];
    const s32 card = (s16)card_arg;

    for (u32 i = 0; i < PLAYER_HAND_N; i++)
        if (g_s16(ctx, player + PLAYER_HAND + 2 * i) == card) { ctx->gpr[3] = 0; return; }   /* already held */

    s32 owned = -1;
    for (u32 i = 0; i < PLAYER_DECKSET_N; i++)
        if (g_s16(ctx, player + PLAYER_DECKSET + 2 * i) == card) { owned = (s32)i; break; }
    if (owned < 0) { ctx->gpr[3] = 0; return; }

    s32 free_slot = -1;
    for (u32 i = 0; i < PLAYER_HAND_N; i++)
        if (g_s16(ctx, player + PLAYER_HAND + 2 * i) == -1) { free_slot = (s32)i; break; }
    if (free_slot < 0) { ctx->gpr[3] = 0; return; }

    guest_call(ctx, F_CardHandle_SlotIdxThunkB, g_u32(ctx, player + PLAYER_CARDSTATE), card_arg);
    if (guest_call(ctx, F_Hand_InsertCard, g_u32(ctx, player + PLAYER_CARDSTATE), card_arg) == 0) {
        ctx->gpr[3] = 0;
        return;
    }
    const u32 slot_base = player + 2 * (u32)free_slot;      /* the original leaves this in r5 for the next call */
    g_w16(ctx, slot_base + PLAYER_HAND, card_arg);
    guest_call(ctx, F_Player_PublishState, player, 0u, slot_base);
    guest_call(ctx, F_Player_PublishCardTable, player, 0u);
    ctx->gpr[3] = 1;
}

/* ===================================================================================================== */
enum { CARDSERVER_DEMO = 0xDDC };   /* u32 -> the battle setup / demo record block (PAL offset) */

/** TCardServer_StartBattleSequence(server): copies the demo record (block +0x158 -> +0x20, TCardDemo_CopyRecord),
 *  sends every player's deck, checks that everyone is ready and starts the battle. Returns StartBattle's r3.
 *  Original 0x8023E4F8 PSO3_TCardServer_StartBattleSequence, 20 instructions. */
void port_TCardServer_StartBattleSequence(CPUState* ctx)
{
    const u32 server = ctx->gpr[3];
    const u32 demo = g_u32(ctx, server + CARDSERVER_DEMO);
    guest_call(ctx, F_TCardDemo_CopyRecord, demo + 0x20, demo + 0x158);
    guest_call(ctx, F_Battle_SendAllPlayerDecks, server);
    guest_call(ctx, F_TCardServer_CheckAllReady, server);
    ctx->gpr[3] = guest_call(ctx, F_TCardServer_StartBattle, server);
}

/** Global_Get6ca8(): returns the global word at r13-0x6CA8. Original 0x8024FA40 PSO3_Global_Get6ca8, 2 instructions. */
void port_Global_Get6ca8(CPUState* ctx)
{
    ctx->gpr[3] = g_u32(ctx, G_Global6ca8);
}

/** ByteSwap16At2And32Alt33(packet): writes our slot number (low half of r13-0x5BB8) into the u16 at packet+2, then
 *  byte-swaps the header (ByteSwap16At2And32Alt7: u16 at +2, +4, +6, u32 at +8, +0xC). Returns the callee's r3.
 *  Original 0x8029995C PSO3_ByteSwap16At2And32Alt33, 10 instructions. */
void port_ByteSwap16At2And32Alt33(CPUState* ctx)
{
    const u32 packet = ctx->gpr[3];
    g_w16(ctx, packet + 2, g_u32(ctx, G_MySlot));
    ctx->gpr[3] = guest_call(ctx, F_ByteSwap16At2And32Alt7, packet);
}

/* ===================================================================================================== */
enum { TRADE_PARTNER = 0x24 };   /* u32 -> the trade partner record (offline trade), or 0 */

/** CardTrade_BuildMessage(trade, slot, kind, card): the text of a card-trade notice.
 *   kind 2: returns trade text 0x25 (CardTrade_FireEvent).  kind 1: builds into the shared string buffer and returns it:
 *   online: "<player name of slot> ... <card>" (text 0x23; nothing when the slot's battle context is busy);
 *   offline, slot = our slot: text 0x22 with the card name; offline, other slot with a partner record: text 0x23 with
 *   the partner's name and the card name. An unknown card id returns 0; any other kind returns 0.
 *  Original 0x8029A75C PSO3_CardTrade_BuildMessage, 91 instructions. */
void port_CardTrade_BuildMessage(CPUState* ctx)
{
    const u32 trade = ctx->gpr[3];
    const u32 slot = ctx->gpr[4];
    const s32 kind = (s32)ctx->gpr[5];
    const u32 card_id = ctx->gpr[6];

    if (kind == 2) { ctx->gpr[3] = guest_call(ctx, F_CardTrade_FireEvent, 0x25u); return; }
    if (kind != 1) { ctx->gpr[3] = 0; return; }

    const u32 rec = guest_call(ctx, F_CardTable_GetRecordById, (u32)(s32)(s16)card_id);
    if (rec == 0) { ctx->gpr[3] = 0; return; }

    guest_call(ctx, F_StrBuf_Reset, rec);                    /* r3 = the record (unused by the callee) */
    if (guest_call(ctx, F_Scene_IsOnlineOrOffline) != 0) {  /* r3 = the buffer (unused) */
        const u32 pctx = guest_call(ctx, F_PlayerBattleCtx_GetIfIdle, slot);
        if (pctx != 0) {
            const u32 card_name = guest_call(ctx, F_CardRec_GetName, rec);
            const u32 player_name = guest_call(ctx, F_PlayerBattleCtx_GetName, pctx);
            const u32 fmt = guest_call(ctx, F_CardTrade_FireEvent, 0x23u);
            const u32 buf = guest_call(ctx, F_StrBuf_GetBase);
            ctx->cr &= ~CR1_EQ;
            guest_call(ctx, F_sprintf, buf, fmt, player_name, card_name);
        }
    } else if ((s32)slot == g_s32(ctx, G_MySlot)) {
        const u32 card_name = guest_call(ctx, F_CardRec_GetName, rec);
        const u32 fmt = guest_call(ctx, F_CardTrade_FireEvent, 0x22u);
        const u32 buf = guest_call(ctx, F_StrBuf_GetBase);
        ctx->cr &= ~CR1_EQ;
        guest_call(ctx, F_sprintf, buf, fmt, card_name);
    } else if (g_u32(ctx, trade + TRADE_PARTNER) != 0) {
        const u32 card_name = guest_call(ctx, F_CardRec_GetName, rec);
        const u32 partner_name = guest_call(ctx, F_Trade_GetPartnerName, g_u32(ctx, trade + TRADE_PARTNER));
        const u32 fmt = guest_call(ctx, F_CardTrade_FireEvent, 0x23u);
        const u32 buf = guest_call(ctx, F_StrBuf_GetBase);
        ctx->cr &= ~CR1_EQ;
        guest_call(ctx, F_sprintf, buf, fmt, partner_name, card_name);
    }
    ctx->gpr[3] = guest_call(ctx, F_StrBuf_GetBase);        /* the shared string buffer 0x804A9F48 */
}

/* =====================================================================================================
 * TCCAdBattleResult (team / person result screens) - a TCCMenuSeqBase: +0x30 flags, +0x34 state.
 * ===================================================================================================== */
enum {
    RESULT_STATE        = 0x34,   /* s32 menu state */
    TEAMRES_LAYER_A     = 0x64,   /* u32 -> layout layer used in state 0 */
    TEAMRES_LAYER_B     = 0x70,   /* u32 -> layout layer used in state 1 */
    TEAMRES_TEXT_PTR    = 0x124,  /* the text-pointer record handed to SetTextBoxed */
    TEAMRES_TIME_TEXT   = 0x174,  /* char[0x14] the time-limit text */
    LAYER_ELEMS         = 0x1C,   /* the element list inside a layout layer */
};
enum {
    TIMELIMIT_FRAME = 0x20,
    STK_CONV_HI     = 0x8,    /* int->float idiom double, high word 0x43300000 */
    STK_CONV_LO     = 0xC,    /* its low word: the signed int ^ 0x80000000 */
    STK_FCTIW       = 0x10,   /* the fctiwz result double */
    STK_FCTIW_LO    = 0x14,   /* its low word: the converted int */
};

/** Team_SetTimeLimitText(screen, frames): formats the time limit (frames, negative = 0, divided by the video frame
 *  step and truncated) with text 0x29/0x15 into screen+0x174 (snprintf, 0x13 bytes), then hands it to the layer of the
 *  current state (state 0: layer +0x64 element 0xDA; state 1: layer +0x70 element 0x8D) when that layer exists.
 *  Original 0x802A27CC PSO3_TCCAdBattleResult_Team_SetTimeLimitText, 62 instructions. */
void port_TCCAdBattleResult_Team_SetTimeLimitText(CPUState* ctx)
{
    const u32 screen = ctx->gpr[3];
    s32 frames = (s32)ctx->gpr[4];
    if (frames < 0) frames = 0;

    const u32 sp = port_frame_enter(ctx, TIMELIMIT_FRAME);
    guest_call(ctx, F_memset, screen + TEAMRES_TIME_TEXT, 0u, BYTES_PERSON_TEXT);
    guest_call(ctx, F_Video_GetFrameStep);                   /* f1 = frame step */

    /* the int -> float idiom: words 0x43300000, frames ^ 0x80000000 at sp+8, minus the bias double */
    g_w32(ctx, sp + STK_CONV_LO, (u32)frames ^ 0x80000000u);
    g_w32(ctx, sp + STK_CONV_HI, 0x43300000u);
    const f64 bias = rp2a_f64_from_bits(mem_read64(ctx, D_IntToFloatBias));
    const f64 as_float = (f64)(f32)(rp2a_f64_from_bits(mem_read64(ctx, sp + STK_CONV_HI)) - bias);
    const f64 quotient = (f64)(f32)(as_float / ctx->fpr[1]);
    f64 f0 = quotient;
    u64 conv;
    if (ppc_fctiw(ctx, quotient, true, &conv)) f0 = rp2a_f64_from_bits(conv);   /* fctiwz */
    mem_write64(ctx, sp + STK_FCTIW, rp2a_f64_to_bits(f0));
    const u32 seconds = g_u32(ctx, sp + STK_FCTIW_LO);
    ctx->fpr[2] = bias;
    ctx->fpr[0] = f0;

    const u32 fmt = guest_call(ctx, F_Text_GetString, TEXT_GROUP_RESULT, 0x15u);
    ctx->cr &= ~CR1_EQ;
    guest_call(ctx, F_snprintf, screen + TEAMRES_TIME_TEXT, SNPRINTF_LIMIT_TIME, fmt, seconds);

    const s32 state = g_s32(ctx, screen + RESULT_STATE);
    if (state == 0 || state == 1) {
        const u32 layer = g_u32(ctx, screen + (state == 0 ? TEAMRES_LAYER_A : TEAMRES_LAYER_B));
        ctx->gpr[3] = layer;                                 /* r3 when the layer is missing */
        if (layer != 0)
            guest_call(ctx, F_LayoutElem_SetTextBoxed, layer + LAYER_ELEMS, state == 0 ? 0xDAu : 0x8Du,
                       screen + TEAMRES_TEXT_PTR);
    }
    port_frame_leave(ctx, TIMELIMIT_FRAME);
}

/** Team_GetPlayerTeam_Thunk(): in result mode 2 (r13-0x440C), 1 when player 0 is on team 0 (Team_GetPlayerTeam(0) == 0),
 *  else 0; 0 in any other mode. Original 0x802A6908 PSO3_TCCAdBattleResult_Team_GetPlayerTeam_Thunk, 16 instructions. */
void port_TCCAdBattleResult_Team_GetPlayerTeam_Thunk(CPUState* ctx)
{
    if (g_s32(ctx, G_ResultMode) != 2) { ctx->gpr[3] = 0; return; }
    ctx->gpr[3] = guest_call(ctx, F_Team_GetPlayerTeam, 0u) == 0 ? 1u : 0u;
}

/* ===================================================================================================== */
enum {
    PERSON_LAYER     = 0x70,   /* u32 -> the large layout layer, or 0 */
    PERSON_PAGE      = 0x94,   /* s32 the page shown (index into T_PersonElemIds) */
    PERSON_ROW_TEXT  = 0xCC,   /* u32 -> the text of the cursor row (text-pointer record for SetTextBoxed) */
    PERSON_FLAGS     = 0xD4,   /* u32 flags; 0xC = text refresh pending */
    PERSON_TEXT_GEN  = 0xD8,   /* s32 bumped when the row text changes while 0xC is set */
    PERSON_PAGES     = 11,
    PERSON_ROWS      = 0x15,
    PERSON_ELEM_VALUE = 0x97,   /* value given to the current page's element (kind 2) */
    PERSON_ROW_ELEM   = 0x17B,  /* the element showing the cursor row's text */
    PERSON_FLAGS_TEXT_MASK = 0xC,
};

/** Person_StateBrowse(screen): on entering the state rebuilds the layout (DeleteLayers, BuildLayoutLarge); handles
 *  input; with a layer: clears the 11 page elements, shows the current page's element (kind 2, value 0x97), and for a
 *  cursor row 0..20 fetches the row's text (0x29 / table), stores it at +0xCC (bumping +0xD8 when flags 0xC are set) and
 *  shows it in element 0x17B; finally updates the scroll.
 *  Original 0x802A8B70 PSO3_TCCAdBattleResult_Person_StateBrowse, 71 instructions. */
void port_TCCAdBattleResult_Person_StateBrowse(CPUState* ctx)
{
    const u32 screen = ctx->gpr[3];

    if (guest_call(ctx, F_MenuSeq_IsStateJustChanged, screen) != 0) {
        guest_call(ctx, F_Person_DeleteLayers, screen);
        guest_call(ctx, F_Person_BuildLayoutLarge, screen);
    }
    guest_call(ctx, F_Person_HandleInput, screen);

    if (g_u32(ctx, screen + PERSON_LAYER) != 0) {
        for (u32 i = 0; i < PERSON_PAGES; i++)
            guest_call(ctx, F_LayoutElem_Clear, g_u32(ctx, screen + PERSON_LAYER) + LAYER_ELEMS,
                       g_u32(ctx, T_PersonElemIds + 4 * i));
        const u32 page = g_u32(ctx, screen + PERSON_PAGE);
        guest_call(ctx, F_LayoutElem_SetKind2, g_u32(ctx, screen + PERSON_LAYER) + LAYER_ELEMS,
                   g_u32(ctx, T_PersonElemIds + (page << 2)), PERSON_ELEM_VALUE);

        const s32 row = (s32)guest_call(ctx, F_Person_GetCursorRow, screen);
        if (row >= 0 && row < PERSON_ROWS) {
            const u32 text = guest_call(ctx, F_Text_GetString, TEXT_GROUP_RESULT, g_u32(ctx, T_PersonRowTextIds + 4 * (u32)row));
            g_w32(ctx, screen + PERSON_ROW_TEXT, text);
            if (g_u32(ctx, screen + PERSON_FLAGS) & PERSON_FLAGS_TEXT_MASK)
                g_w32(ctx, screen + PERSON_TEXT_GEN, g_u32(ctx, screen + PERSON_TEXT_GEN) + 1);
            const u32 layer = g_u32(ctx, screen + PERSON_LAYER);
            guest_call(ctx, F_LayoutElem_SetTextBoxed, layer != 0 ? layer + LAYER_ELEMS : 0u, PERSON_ROW_ELEM,
                       screen + PERSON_ROW_TEXT);
        }
    }
    guest_call(ctx, F_Person_UpdateScroll, screen);
}

/** TWindowText_AllEntriesFinished_Thunk2(): 1 when there is no result text window (r13-0x4194), else whether that window
 *  has printed all its entries. Original 0x802A9978 PSO3_TWindowText_AllEntriesFinished_Thunk2, 13 instructions. */
void port_TWindowText_AllEntriesFinished_Thunk2(CPUState* ctx)
{
    const u32 window = g_u32(ctx, G_ResultTextWindow);
    ctx->gpr[3] = window == 0 ? 1u : guest_call(ctx, F_TWindowText_AllFinished, window);
}

/** TCCAuction_Create2(): creates the auction menu on the global parent (r13-0x5054); returns the new object.
 *  Original 0x802AB09C PSO3_TCCAuction_Create2, 9 instructions. */
void port_TCCAuction_Create2(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, F_TCCAuction_Create, g_u32(ctx, G_AuctionParent));
}

/* ===================================================================================================== */
enum {
    MOVIECARD_SOURCE = 0x1C,   /* u32 the movie source; 0 = nothing to play */
    MOVIECARD_MOVIE  = 0x20,   /* u32 -> the TMovie */
    MOVIE_SOUND      = 0x04,   /* u32 -> the movie's sound object (vtable at +0; slot +0x28 = pause(obj, on)) */
    VTABLE_SLOT_PAUSE = 0x28,  /* the sound object's vtable slot (obj, on) */
    MOVIE_FRAMES     = 0x58,   /* s32 decoded frame count; >= 2 = a frame can be drawn */
};

/** TMovieCard_Update(card): plays the movie card to its end in its own frame loop (blocking). Without a source or a movie
 *  it just deletes the card. Otherwise: two frame ends, set the movie output buffers, then every frame: when
 *  Disc_DrawStatusScreen returns nonzero (no disc error screen, presumably) stop when finished or aborted, else call the
 *  sound object's slot +0x28 with 0, viewport, pad, input, decode a frame, update children, and once 2+ frames are
 *  decoded draw the frame and render children; when it returns 0 call the slot with 1 instead; then a frame end.
 *  Finally deletes the card. Original 0x802BE7D4 PSO3_TMovieCard_Update, 69 instructions. */
void port_TMovieCard_Update(CPUState* ctx)
{
    const u32 card = ctx->gpr[3];

    if (g_u32(ctx, card + MOVIECARD_SOURCE) == 0 || g_u32(ctx, card + MOVIECARD_MOVIE) == 0) {
        guest_call(ctx, F_UIObject_MarkForDelete, card);
        return;
    }
    guest_call(ctx, F_Frame_End);                            /* r3 = card (unused) */
    guest_call(ctx, F_Frame_End);
    guest_call(ctx, F_TMovie_SetOutputBuffers, g_u32(ctx, G_MovieBufferA), g_u32(ctx, G_MovieBufferB));

    for (;;) {
        const bool play_frame = guest_call(ctx, F_Disc_DrawStatusScreen) != 0;
        if (play_frame && guest_call(ctx, F_TMovieCard_IsFinished, card) != 0)
            break;
        /* the movie's sound object, slot +0x28 (obj, flag): flag 0 on a played frame, 1 otherwise (pause, presumably) */
        const u32 sound = g_u32(ctx, g_u32(ctx, card + MOVIECARD_MOVIE) + MOVIE_SOUND);
        ctx->gpr[3] = sound;
        if (sound != 0) {
            const u32 vtable = g_u32(ctx, sound);
            const u32 fn = g_u32(ctx, vtable + VTABLE_SLOT_PAUSE);
            ctx->gpr[5] = vtable;
            ctx->gpr[12] = fn;
            guest_call(ctx, fn, sound, play_frame ? 0u : 1u);
        }
        if (play_frame) {
            guest_call(ctx, F_Nj_ApplyViewport);
            guest_call(ctx, F_Pad_Update);
            guest_call(ctx, F_Input_UpdateFrame);
            guest_call(ctx, F_TMovie_DecodeNextFrame, g_u32(ctx, card + MOVIECARD_MOVIE));
            guest_call(ctx, F_TObject_UpdateChildren, card);
            if (g_s32(ctx, g_u32(ctx, card + MOVIECARD_MOVIE) + MOVIE_FRAMES) >= 2) {
                guest_call(ctx, F_TMovieCard_DrawFrame, card);
                guest_call(ctx, F_TObject_RenderChildren, card);
            }
        }
        guest_call(ctx, F_Frame_End);
    }
    guest_call(ctx, F_UIObject_MarkForDelete, card);
}

enum { OBJ_FLAGS_28 = 0x28 };   /* u32 flag word of the object (bit 3 is tested here) */

/** Object_GetBit2_28(obj): bit 3 (mask 8) of the word at obj+0x28, as 0 / 1.
 *  Original 0x802C2FBC PSO3_Object_GetBit2_28, 3 instructions. */
void port_Object_GetBit2_28(CPUState* ctx)
{
    ctx->gpr[3] = (g_u32(ctx, ctx->gpr[3] + OBJ_FLAGS_28) >> 3) & 1u;
}

/* =====================================================================================================
 * TCCAdGetCard (the "get card" screen after a battle) - a TCCMenuSeqBase.
 * ===================================================================================================== */
enum {
    GETCARD_TIMER       = 0x48,   /* s32 frames in this state */
    GETCARD_OWNER       = 0x60,   /* u32 the owner / player record (GetPlayerSlot reads its +0x168) */
    GETCARD_CARD_A      = 0x80,   /* u32 -> card figure A (anim flags at +0x1C) */
    GETCARD_CARD_B      = 0x88,   /* u32 -> card figure B */
    GETCARD_SLOT_LAYERS = 0xA0,   /* u32[] -> layer of each reward slot */
    GETCARD_REWARD      = 0x168,  /* u32 -> the reward list (s16 card ids, count at +0x3C) */
    GETCARD_REWARD_SLOT = 0x174,  /* s32 the reward slot being rolled */
    GETCARD_RATE_TEXT   = 0x1A0,  /* char[0xC8] the drop-rate text */
    GETCARD_SWAP_TEXT   = 0x268,  /* char[0xC8] the "card A became card B" text */
    GETCARD_FLAGS       = 0x334,  /* u32 flags; 0x20 = the drop was rolled */
    GETCARD_FLAG_ROLLED = 0x20,
    GETCARD_TICK_RATES  = 0xF,    /* timer value: show the drop rates */
    GETCARD_TICK_ROLL   = 0x41,   /* timer value: roll the drop (the tick sound plays below it) */
    GETCARD_TICK_RESULT = 0x6E,   /* timer value: show the result text */
};
enum {
    ROLLDROP_FRAME = 0x40,
    STK_SAVE_F30   = 0x20,   /* f30 save slot (lfd / stfd) */
    STK_SAVE_F30_PS1 = 0x28, /* f30 ps1 half (psq) */
    STK_SAVE_F31   = 0x30,   /* f31 save slot */
    STK_SAVE_F31_PS1 = 0x38, /* f31 ps1 half */
};
static const u32 SE_RollTick   = 0x51465u;   /* sound while the roll runs (keyed to the screen) */
static const u32 SE_RollWin    = 0x51466u;   /* a card was won */
static const u32 SE_RollRare   = 0x51467u;   /* fanfare after the rare drop */

/** TCCAdGetCard_StateRollDrop(screen): one frame of the drop roll.
 *   On entering the state: clear the result statics and flags 0x161 of both card figures.
 *   Frame 0xF: show the drop rates (rate kind 0 and 1 of the slot's card, as percentages, text 0x29/0x18).
 *   Frames < 0x41: play the roll tick sound.
 *   Frame 0x41: roll. Kind 2 (rare) won: mark the slot (element 0x52 = 0x40), set our global table bit, play the win
 *     sound, text 0x29/0x1A in colour 0xFF0000A0. Else kind 1 won: pick a random card of the collection (stored in
 *     the reward slot with the win sound when >= 0), text 0x29/0x19 "A -> B" in colour 0xFF002244. Else text 0x29/0x1B
 *     in colour 0xFF000000. Sets flag 0x20.
 *   Frame 0x6E: show the result text. When both card figures finished (flag 0x80): stop them, play the fanfare after a
 *     rare win and go to state 0xC (card won) or 0xB.
 *  Original 0x802C35B0 PSO3_TCCAdGetCard_StateRollDrop, 300 instructions. f30 / f31 saved (hold the two rates). */
void port_TCCAdGetCard_StateRollDrop(CPUState* ctx)
{
    const u32 screen = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, ROLLDROP_FRAME);
    port_save_fpr(ctx, sp + STK_SAVE_F31, 31);
    port_save_fpr(ctx, sp + STK_SAVE_F30, 30);

    /* function-local statics, initialised on first use */
    if (g_s8(ctx, G_RollDropGotRareI) == 0) { g_w32(ctx, G_RollDropGotRare, 0); g_w8(ctx, G_RollDropGotRareI, 1); }
    if (g_s8(ctx, G_RollDropGotCardI) == 0) { g_w32(ctx, G_RollDropGotCard, 0); g_w8(ctx, G_RollDropGotCardI, 1); }
    if (g_s8(ctx, G_RollDropColorI) == 0)   { g_w32(ctx, G_RollDropColor, COLOR_ROLL_NONE); g_w8(ctx, G_RollDropColorI, 1); }
    if (g_s8(ctx, G_RollDropColor2I) == 0)  { g_w32(ctx, G_RollDropColor2, COLOR_ROLL_NONE); g_w8(ctx, G_RollDropColor2I, 1); }

    if (guest_call(ctx, F_MenuSeq_IsStateJustChanged, screen) != 0) {
        g_w32(ctx, G_RollDropGotRare, 0);
        g_w32(ctx, G_RollDropGotCard, 0);
        g_w32(ctx, G_RollDropText, 0);
        guest_call(ctx, F_AeFlags4_Clear161, g_u32(ctx, screen + GETCARD_CARD_A) + LAYER_ELEMS);
        guest_call(ctx, F_AeFlags4_Clear161, g_u32(ctx, screen + GETCARD_CARD_B) + LAYER_ELEMS);
    }

    if (g_s32(ctx, screen + GETCARD_TIMER) == GETCARD_TICK_RATES) {
        const u32 slot = guest_call(ctx, F_GetCard_GetPlayerSlot, g_u32(ctx, screen + GETCARD_OWNER));
        const u32 card = (u32)(s32)(s16)guest_call(ctx, F_GetS16IndexedByCount, g_u32(ctx, screen + GETCARD_REWARD),
                                                   g_u32(ctx, screen + GETCARD_REWARD_SLOT));
        const u32 count = guest_call(ctx, F_RuleMenu_GetCardCount, slot, card);
        guest_call(ctx, F_GetCard_GetDropRate, slot, 0u, card, count);
        ctx->fpr[30] = ctx->fpr[1];                         /* fmr f30, f1 */
        guest_call(ctx, F_GetCard_GetDropRate, slot, 1u, card, count);
        ctx->fpr[31] = ctx->fpr[1];                         /* fmr f31, f1 */
        guest_call(ctx, F_memset, screen + GETCARD_RATE_TEXT, 0u, TEXT_BUF_SIZE);
        const u32 fmt = guest_call(ctx, F_Text_GetString, TEXT_GROUP_RESULT, 0x18u);
        /* f1 = 100 * rate0 * rate1, f2 = 100 * rate1 (single precision, passed as float varargs) */
        const f64 both = (f64)(f32)(ctx->fpr[30] * ctx->fpr[31]);
        const f64 percent = (f64)g_f32(ctx, C_Percent);
        const f64 f2 = (f64)(f32)(percent * ctx->fpr[31]);
        const f64 f1 = (f64)(f32)(percent * both);
        ctx->fpr[0] = both; ctx->ps1[0] = both;
        ctx->fpr[2] = f2;   ctx->ps1[2] = f2;
        ctx->fpr[1] = f1;   ctx->ps1[1] = f1;
        ctx->cr |= CR1_EQ;                                   /* crset: float varargs */
        guest_call(ctx, F_snprintf, screen + GETCARD_RATE_TEXT, SNPRINTF_LIMIT_TEXT, fmt);
        guest_call(ctx, F_GetCard_SetInfoText, screen, 6u, screen + GETCARD_RATE_TEXT, 0xFFFFFFFFu);
    }

    if (g_s32(ctx, screen + GETCARD_TIMER) < GETCARD_TICK_ROLL)
        guest_call(ctx, F_SE_PlayKeyed, SE_RollTick, screen, 0u, 0u, 0u);

    if (g_s32(ctx, screen + GETCARD_TIMER) == GETCARD_TICK_ROLL) {
        const u32 slot = guest_call(ctx, F_GetCard_GetPlayerSlot, g_u32(ctx, screen + GETCARD_OWNER));
        const u32 card = (u32)(s32)(s16)guest_call(ctx, F_GetS16IndexedByCount, g_u32(ctx, screen + GETCARD_REWARD),
                                                   g_u32(ctx, screen + GETCARD_REWARD_SLOT));
        const u32 count = guest_call(ctx, F_RuleMenu_GetCardCount, slot, card);

        if (guest_call(ctx, F_GetCard_RollDrop, slot, 2u, card, count) != 0) {
            /* the rare drop */
            const u32 layer = g_u32(ctx, screen + GETCARD_SLOT_LAYERS + (g_u32(ctx, screen + GETCARD_REWARD_SLOT) << 2));
            guest_call(ctx, F_LayoutElem_SetTextByIndex, layer + LAYER_ELEMS, 0x52u, 0x40u);
            const u32 me = guest_call(ctx, F_Battle_GetLocalPlayerIdx);
            guest_call(ctx, F_Table_SetBitGlobal2, (u32)(s32)(s16)me);
            g_w32(ctx, G_RollDropGotRare, 1);
            g_w32(ctx, G_RollDropGotCard, 1);
            guest_call(ctx, F_SE_Play, SE_RollWin, 0u, 0u, 0u);
            g_w32(ctx, G_RollDropText, guest_call(ctx, F_Text_GetString, TEXT_GROUP_RESULT, 0x1Au));
            g_w32(ctx, G_RollDropColor, COLOR_ROLL_RARE);
        } else if (guest_call(ctx, F_GetCard_RollDrop, slot, 1u, card, count) != 0) {
            /* a normal drop: a random card of the collection replaces the slot's card */
            const u32 won = guest_call(ctx, F_Card_PickRandomFromColl, g_u32(ctx, screen + GETCARD_OWNER), slot, card);
            if ((s16)won >= 0) {
                guest_call(ctx, F_CardReward_SetSlot, g_u32(ctx, screen + GETCARD_REWARD),
                           g_u32(ctx, screen + GETCARD_REWARD_SLOT), won);
                guest_call(ctx, F_SE_Play, SE_RollWin, 0u, 0u, 0u);
            }
            g_w32(ctx, G_RollDropGotCard, 1);
            const u32 rec_old = guest_call(ctx, F_CardTable_GetRecordById, card);
            const u32 rec_new = guest_call(ctx, F_CardTable_GetRecordById, won);
            if (rec_old != 0 && rec_new != 0) {
                guest_call(ctx, F_memset, screen + GETCARD_SWAP_TEXT, 0u, TEXT_BUF_SIZE);
                const u32 name_off = g_s32(ctx, G_TextLanguage) == 0 ? 4u : 0xA0u;
                const u32 fmt = guest_call(ctx, F_Text_GetString, TEXT_GROUP_RESULT, 0x19u);
                ctx->cr &= ~CR1_EQ;
                guest_call(ctx, F_snprintf, screen + GETCARD_SWAP_TEXT, SNPRINTF_LIMIT_TEXT, fmt, rec_old + name_off, rec_new + name_off);
                g_w32(ctx, G_RollDropText, screen + GETCARD_SWAP_TEXT);
                g_w32(ctx, G_RollDropColor, COLOR_ROLL_SWAP);
            }
        } else {
            /* nothing */
            g_w32(ctx, G_RollDropText, guest_call(ctx, F_Text_GetString, TEXT_GROUP_RESULT, 0x1Bu));
            g_w32(ctx, G_RollDropColor, COLOR_ROLL_NONE);
        }
        g_w32(ctx, screen + GETCARD_FLAGS, g_u32(ctx, screen + GETCARD_FLAGS) | GETCARD_FLAG_ROLLED);
    }

    if (g_s32(ctx, screen + GETCARD_TIMER) == GETCARD_TICK_RESULT)
        guest_call(ctx, F_GetCard_SetInfoText, screen, 6u, g_u32(ctx, G_RollDropText), g_u32(ctx, G_RollDropColor));

    if (guest_call(ctx, F_CardObjFlags_Test80, g_u32(ctx, screen + GETCARD_CARD_A) + LAYER_ELEMS) != 0 &&
        guest_call(ctx, F_CardObjFlags_Test80, g_u32(ctx, screen + GETCARD_CARD_B) + LAYER_ELEMS) != 0) {
        guest_call(ctx, F_Object_Set4Bit6, g_u32(ctx, screen + GETCARD_CARD_A) + LAYER_ELEMS);
        guest_call(ctx, F_Object_Set4Bit6, g_u32(ctx, screen + GETCARD_CARD_B) + LAYER_ELEMS);
        guest_call(ctx, F_AeAnim_SetMode, g_u32(ctx, screen + GETCARD_CARD_A) + LAYER_ELEMS, 0u);
        guest_call(ctx, F_AeAnim_SetMode, g_u32(ctx, screen + GETCARD_CARD_B) + LAYER_ELEMS, 0u);
        if (g_s32(ctx, G_RollDropGotRare) != 0)
            guest_call(ctx, F_SE_Play, SE_RollRare, 0u, 0u, 0u);
        guest_call(ctx, F_MenuSeq_SetState, screen, g_s32(ctx, G_RollDropGotCard) != 0 ? MENU_STATE_GOT_CARD : MENU_STATE_NO_CARD);
    }

    /* the epilogue: psq_l then lfd of f31 and f30 from the save area */
    ppc_psq_load(ctx, 31u, sp + STK_SAVE_F31_PS1, false, 0u, false, 0x802C3A3Cu);
    ctx->fpr[31] = rp2a_f64_from_bits(mem_read64(ctx, sp + STK_SAVE_F31));
    ppc_psq_load(ctx, 30u, sp + STK_SAVE_F30_PS1, false, 0u, false, 0x802C3A44u);
    ctx->fpr[30] = rp2a_f64_from_bits(mem_read64(ctx, sp + STK_SAVE_F30));
    port_frame_leave(ctx, ROLLDROP_FRAME);
}
