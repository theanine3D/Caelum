/* Hot-function batch136 (2026-11-28 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch136.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Offsets inside a battle player-state object ("self") used by the assist-card effects. */
enum {
    SESSION_PLAYER_ID   = 0x40,   /* s16 card id handed to PSO3_Player_IsAssistImmune */
    SESSION_TEAM       = 0x48,   /* u32 team / owner index */
    H136_G1_ST_ATK        = 0x4C,   /* s16 gauge A (swapped by code 15, capped at 9) */
    H136_G1_ST_ATK2       = 0x4E,   /* s16 gauge B */
    H136_G1_ST_ATK3       = 0x50,   /* s16 copy of gauge A after the swap */
    H136_G1_ST_BASECARD   = 0x6E,   /* s16 card id used when 0xCC == -1 */
    H136_G1_ST_OTHERCARD  = 0x70,   /* s16 other player's card (code 43) */
    SESSION_CARD_HANDLES       = 0x84,   /* u32 hand / card-handle object */
    H136_G1_ST_DECK       = 0x88,   /* s16[16] deck slots */
    SESSION_HAND      = 0x62,   /* s16[6] field slots */
    H136_G1_ST_CCARD      = 0xCC,   /* s16 effective card (-1 = resolve) */
    H136_G1_ST_CA         = 0xCA,   /* s16 cleared for assist codes 9..10 */
    SESSION_SLOT_CARDS  = 0x72,   /* s16[8] list walked by code 25 */
    SESSION_BYTE_24C       = 0x24C,  /* u8 phase / mode byte */
    SESSION_CARDS_LOST   = 0x1ECC, /* u32 attack-gauge amount (code 44) */
    SESSION_SERVER        = 0x1ED4,  /* u32 battle context */
    SESSION_TURN_TIMER    = 0xC8,   /* s8 turns the controlled card stays (here doubled / halved) */
    SESSION_CARD_SLOTS    = 0x20,   /* u32[8]: live card object per field slot */
    SERVER_ASSISTS        = 0x1B3C, /* server -> the assist list */
    SERVER_TEAM_LOSSES2   = 0x1B88, /* s32 per team: second loss counter */
    CARDREC_KIND          = 0x44,   /* s8 card record kind (2 / 3 checked by code 22) */
    RECORD_COST           = 0x45,   /* s8 card record cost */
    CARD_AP_STAT          = 0x1D8,  /* s16 the card's current AP */
    CARD_TP_STAT          = 0x1DA,  /* s16 the card's current TP */
    LIVECARD_DECK_WORD_B  = 0x1E8,  /* u32 loss word cleared with CARD_LOSS_SEEN */
    CARD_LOSS_SEEN        = 0x1F4,  /* s32 cards of its team lost while this card lived */
    CARD_STATUS           = 0xCC,   /* live card: 9 status slots of 0x10 bytes */
    STATUS_SLOT_SIZE      = 0x10,
    STATUS_SLOT_COUNT     = 9,
    SLOT_OPCODE           = 0x00,   /* s8, 0 = empty */
    SLOT_VALUE            = 0x01    /* s8 level / value */
};

/* UI / window objects (TObject-derived) and the agreement / warning window family. */
enum {
    TOBJECT_VTABLE        = 0x18,   /* u32 vtable pointer of TObject-derived UI objects */
    AG_STATE              = 0x1C,   /* current state of the agreement / warning window */
    AG_NEXT_STATE         = 0x24,   /* state to enter when the wait ends */
    AG_TIMER              = 0x28,   /* frames spent waiting */
    AG_WINDOW             = 0x2C,   /* the open dialog window (or 0) */
    LICAGREE_FIELD_34     = 0x34,   /* TAdLicAgreementGC: u32 cleared by the ctor */
    LICAGREE_SCROLL       = 0x38,   /* TAdLicAgreementGC: -> the 0x54-byte scroll window child (flag 0x10 set) */
    ONLREC_WINS           = 0x1148, /* u16 online record: wins (saturating) */
    ONLREC_LOSSES         = 0x114A, /* u16 online record: losses (saturating) */
    BATTLE_BOARD_FLAGS    = 0xE4    /* board: the card-status cell table */
};

/* Apply the immediate effect of one assist card (assist code = switch value) to the player-state object. */
/** Body of PSO3_Assist_ApplyImmediateEffect; returns the value the original leaves in r3. */
static u32 h136_g1_apply(CPUState* ctx, u32 self, u32 arg4) {
    const u32 bctx = SESSION_SERVER;
    u32 r3 = (u32)g_s16(ctx, self + H136_G1_ST_CCARD);
    if ((s32)r3 == -1) {
        r3 = guest_call(ctx, PSO3_Card_ResolveEffectiveCardId_8023FB7C, g_u32(ctx, self + bctx), (u32)g_s16(ctx, self + H136_G1_ST_BASECARD));
    }
    const s32 code = (s32)guest_call(ctx, PSO3_AssistCodeForCard_802691FC, r3);   /* assist code of the card */
    if (code < 0xB && code >= 9) g_w16(ctx, self + H136_G1_ST_CA, 0);
    r3 = g_u32(ctx, self + bctx);
    const u32 immune = guest_call(ctx, PSO3_Player_IsAssistImmune_80269288, g_u32(ctx, r3 + SERVER_ASSISTS), (u32)g_s16(ctx, self + SESSION_PLAYER_ID));
    r3 = immune;
    if (immune != 0) return r3;
    if ((u32)(code - 4) > 0x43u) return r3;
    r3 = G_SWITCHDATA_D_AE70;   /* lis -0x7fb8; addi -0x5190: the jump table base is left in r3 */

    switch (code) {
    case 4: {   /* put a hand card into the first free field slot */
        s32 slot = -1;
        u32 off = 0;
        for (int i = 0; i < 6; i++) {
            r3 = off;                  /* the original keeps 2*i in r3 */
            if (g_s16(ctx, self + SESSION_HAND + off) == -1) { slot = i; break; }
            off += 2;
            r3 = off;
        }
        if (slot < 0) return r3;       /* no free slot: r3 ran up to 2*6 */
        u32 deck = 0;
        for (s32 n = 0; n < 0x10; n++) {
            r3 = guest_call(ctx, PSO3_Hand_InsertCard, g_u32(ctx, self + SESSION_CARD_HANDLES),
                            (u32)g_s16(ctx, self + H136_G1_ST_DECK + deck));
            if (r3 != 0) {
                const u32 deckAddr = self + deck;
                const u32 card = (u32)g_s16(ctx, deckAddr + H136_G1_ST_DECK);
                r3 = self + ((u32)slot << 1);
                g_w16(ctx, r3 + SESSION_HAND, card);
                g_w16(ctx, deckAddr + H136_G1_ST_DECK, 0xFFFF);
                return r3;
            }
            deck += 2;
        }
        return r3;
    }
    case 12: {  /* mode byte 1 if the other player is on another team, else 2 */
        if (arg4 != 0) {
            r3 = g_u32(ctx, arg4 + SESSION_TEAM);
            if (r3 != g_u32(ctx, self + SESSION_TEAM)) { g_w8(ctx, self + SESSION_BYTE_24C, 1); return r3; }
        }
        g_w8(ctx, self + SESSION_BYTE_24C, 2);
        return r3;
    }
    case 15: {  /* rotate the three gauge fields and publish */
        const u32 a = (u32)g_s16(ctx, self + H136_G1_ST_ATK);
        const u32 b = (u32)g_s16(ctx, self + H136_G1_ST_ATK2);
        g_w16(ctx, self + H136_G1_ST_ATK, b);
        g_w16(ctx, self + H136_G1_ST_ATK2, a);
        g_w16(ctx, self + H136_G1_ST_ATK3, (u32)g_s16(ctx, self + H136_G1_ST_ATK));
        return guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
    }
    case 22: {  /* swap the last used field slot with the first deck card that is a type-2/3 record */
        s32 lastSlot = -1, deckPick = -1;
        {
            u32 off = 0xA;
            s32 idx = 5;
            for (int i = 0; i < 6; i++) {
                if (g_s16(ctx, self + SESSION_HAND + off) != -1) { lastSlot = idx; break; }
                idx--; off -= 2;
            }
        }
        s32 d = 0;
        u32 doff = 0;
        do {
            r3 = guest_call(ctx, PSO3_Card_GetRecordByIdResolved_8023FB58, g_u32(ctx, self + bctx), (u32)g_s16(ctx, self + H136_G1_ST_DECK + doff));
            if (r3 != 0) {
                const s32 kind = g_s8(ctx, r3 + CARDREC_KIND);
                if (kind == 2 || kind == 3) { deckPick = d; break; }
            }
            d++; doff += 2;
        } while (d < 0x10);
        if (lastSlot < 0) return r3;
        if (deckPick < 0) return r3;
        const u32 deckAddr = self + ((u32)deckPick << 1);
        r3 = guest_call(ctx, PSO3_Hand_InsertCard, g_u32(ctx, self + SESSION_CARD_HANDLES), (u32)g_s16(ctx, deckAddr + H136_G1_ST_DECK));
        if (r3 == 0) return r3;
        r3 = self + ((u32)lastSlot << 1);
        const u32 deckCard = (u32)g_s16(ctx, deckAddr + H136_G1_ST_DECK);
        const u32 slotCard = (u32)g_s16(ctx, r3 + SESSION_HAND);
        g_w16(ctx, r3 + SESSION_HAND, deckCard);
        r3 = guest_call(ctx, PSO3_CardHandle_GetSlotIndex_ThunkB, g_u32(ctx, self + SESSION_CARD_HANDLES), slotCard);
        g_w16(ctx, deckAddr + H136_G1_ST_DECK, slotCard);
        return r3;
    }
    case 25: {  /* discard the 8 cards of the field list, then add half their cost to gauge A (cap 9) */
        s32 sum = 0;
        s32 n = 7;
        u32 off30 = 0x1C, off29 = 0xE;
        do {
            const u32 obj = g_u32(ctx, self + SESSION_CARD_SLOTS + off30);
            if (obj != 0) {
                r3 = guest_call(ctx, PSO3_Card_GetDefRecord_80238D90, obj);
                const s32 cost = g_s8(ctx, r3 + RECORD_COST);
                r3 = guest_call(ctx, PSO3_Hand_DiscardCard_8023B230, self, (u32)g_s16(ctx, self + SESSION_SLOT_CARDS + off29), 0);
                if (r3 != 0) sum += cost;
            }
            n--; off30 -= 4; off29 -= 2;
        } while (n >= 0);
        guest_call(ctx, PSO3_CardSet_RemoveDestroyedAndReturn, self);
        const s32 half = sum / 2;      /* srawi + addze: truncating division */
        s32 value = g_s16(ctx, self + H136_G1_ST_ATK) + half;
        if (value >= 9) value = 9;
        g_w16(ctx, self + H136_G1_ST_ATK, (u32)value);
        guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
        return guest_call(ctx, PSO3_Battle_SendDemoCmd05, g_u32(ctx, self + bctx));
    }
    case 39: {  /* +1 to field 0x1D8 of every card of every player session */
        for (u32 p = 0; p < 4; p++) {
            r3 = guest_call(ctx, PSO3_Ctx_GetPlayerSession_80240D4C, g_u32(ctx, self + bctx), p);
            const u32 sess = r3;
            if (!sess) continue;
            for (u32 c = 0; c < 8; c++) {
                r3 = guest_call(ctx, PSO3_Session_GetCardAt_8023C014, sess, c);
                if (r3 != 0) {
                    const u32 card = r3;
                    const u32 old = (u32)g_s16(ctx, card + CARD_AP_STAT);
                    g_w16(ctx, card + CARD_AP_STAT, old + 1);
                    ctx->gpr[5] = old;
                    r3 = guest_call(ctx, PSO3_Card_ReplicateState_80237794, card, 0, old);
                }
            }
            r3 = guest_call(ctx, PSO3_Player_PublishState_8023BD98, sess, 0);
        }
        return r3;
    }
    case 40: {  /* swap fields 0x1D8 / 0x1DA of every card of every player session */
        for (u32 p = 0; p < 4; p++) {
            r3 = guest_call(ctx, PSO3_Ctx_GetPlayerSession_80240D4C, g_u32(ctx, self + bctx), p);
            const u32 sess = r3;
            if (!sess) continue;
            for (u32 c = 0; c < 8; c++) {
                r3 = guest_call(ctx, PSO3_Session_GetCardAt_8023C014, sess, c);
                if (r3 != 0) {
                    const u32 card = r3;
                    const u32 a = (u32)g_s16(ctx, card + CARD_AP_STAT);
                    const u32 b = (u32)g_s16(ctx, card + CARD_TP_STAT);
                    g_w16(ctx, card + CARD_AP_STAT, b);
                    g_w16(ctx, card + CARD_TP_STAT, a);
                    r3 = guest_call(ctx, PSO3_Card_ReplicateState_80237794, card, 0, a);
                }
            }
            r3 = guest_call(ctx, PSO3_Player_PublishState_8023BD98, sess, 0);
        }
        return r3;
    }
    case 41:    /* 0x802397FC: "god whim" effect */
        return guest_call(ctx, PSO3_Assist_GodWhim, self);
    case 43: {  /* hand the other player's card to its owner's session */
        r3 = (u32)g_s16(ctx, self + H136_G1_ST_OTHERCARD);
        if ((s32)r3 == -1) return r3;
        const u32 who = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, r3);
        const u32 sess = guest_call(ctx, PSO3_Ctx_GetPlayerSession_80240D4C, g_u32(ctx, self + bctx), (u32)g_s16(ctx, who));
        r3 = sess;
        if (sess == self) return r3;
        guest_call(ctx, PSO3_Hand_InsertCard, g_u32(ctx, sess + SESSION_CARD_HANDLES), (u32)g_s16(ctx, self + H136_G1_ST_OTHERCARD));
        return guest_call(ctx, PSO3_Player_SetCardFromHand, sess, (u32)g_s16(ctx, self + H136_G1_ST_OTHERCARD), 0xF, 0, who, 1);
    }
    case 44: {  /* convert the stored amount into attack gauge, then clear it for our team's cards */
        const u32 amount = g_u32(ctx, self + SESSION_CARDS_LOST);
        guest_call(ctx, PSO3_Battle_AddAtkGauge_8023E400, g_u32(ctx, self + bctx), g_u32(ctx, self + SESSION_TEAM), amount << 1);
        r3 = guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, g_u32(ctx, self + bctx), 0);
        g_w32(ctx, self + SESSION_CARDS_LOST, 0);
        g_w32(ctx, g_u32(ctx, self + bctx) + SERVER_TEAM_LOSSES2 + (g_u32(ctx, self + SESSION_TEAM) << 2), 0);
        for (u32 p = 0; p < 4; p++) {
            const u32 sess = guest_call(ctx, PSO3_Ctx_GetPlayerSession_80240D4C, g_u32(ctx, self + bctx), p);
            r3 = sess;
            if (!sess) continue;
            r3 = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, sess);
            if (g_u32(ctx, self + SESSION_TEAM) != r3) continue;
            r3 = guest_call(ctx, PSO3_Session_GetStoryCharacter_8023C03C, sess);
            if (r3 != 0) { g_w32(ctx, r3 + LIVECARD_DECK_WORD_B, 0); g_w32(ctx, r3 + CARD_LOSS_SEEN, 0); }
            for (u32 c = 0; c < 8; c++) {
                r3 = guest_call(ctx, PSO3_Session_GetCardAt_8023C014, sess, c);
                if (r3 != 0) { g_w32(ctx, r3 + LIVECARD_DECK_WORD_B, 0); g_w32(ctx, r3 + CARD_LOSS_SEEN, 0); }
            }
        }
        return r3;
    }
    case 47:    /* double the level fields (cap 9) of every player's story character and cards */
    case 48: {  /* halve them (round up) */
        const int dbl = (code == 47);
        for (u32 p = 0; p < 4; p++) {
            r3 = guest_call(ctx, PSO3_Ctx_GetPlayerSession_80240D4C, g_u32(ctx, self + bctx), p);
            const u32 sess = r3;
            if (!sess) continue;
            s32 lv = g_s8(ctx, sess + SESSION_TURN_TIMER);
            if (lv <= 9) {
                if (dbl) { s32 d2 = 2 * lv; lv = d2 < 9 ? d2 : 9; }
                else lv = (lv + 1) / 2;
                g_w8(ctx, sess + SESSION_TURN_TIMER, (u32)lv);
            }
            for (s32 c = -1; c < 8; c++) {
                r3 = (c == -1) ? guest_call(ctx, PSO3_Session_GetStoryCharacter_8023C03C, sess) : guest_call(ctx, PSO3_Session_GetCardAt_8023C014, sess, (u32)c);
                if (r3 == 0) continue;
                u32 off = 0;
                for (int k = 0; k < STATUS_SLOT_COUNT; k++) {
                    const u32 e = r3 + off + CARD_STATUS;
                    if (g_s8(ctx, e + SLOT_OPCODE) != 0) {
                        s32 v = g_s8(ctx, e + SLOT_VALUE);
                        if (v <= 9) {
                            if (dbl) { s32 d2 = 2 * v; v = d2 < 9 ? d2 : 9; }
                            else v = (v + 1) / 2;
                            g_w8(ctx, e + SLOT_VALUE, (u32)v);
                        }
                    }
                    off += STATUS_SLOT_SIZE;
                }
            }
            guest_call(ctx, PSO3_Player_PublishState_8023BD98, sess, 0);
            r3 = guest_call(ctx, PSO3_CardSet_ReplicateAll, sess, 0);
        }
        return r3;
    }
    case 68:    /* 0x802398B4: squeeze */
        return guest_call(ctx, PSO3_Assist_Squeeze, self);
    case 70:
        g_w8(ctx, self + SESSION_BYTE_24C, 6);
        return r3;
    case 71: {
        if (arg4 != 0) {
            r3 = g_u32(ctx, arg4 + SESSION_TEAM);
            if (r3 != g_u32(ctx, self + SESSION_TEAM)) { g_w8(ctx, self + SESSION_BYTE_24C, 5); return r3; }
        }
        g_w8(ctx, self + SESSION_BYTE_24C, 6);
        return r3;
    }
    case 17:
    case 19:
        g_w8(ctx, self + SESSION_BYTE_24C, 2);
        return r3;
    default:
        return r3;
    }
}


/* Saturating 16-bit increment of the counter at addr (min(value + 1, 0xFFFF)). */
static void h136_g2_bump16(CPUState* ctx, u32 addr) {
    const u32 next = g_u16(ctx, addr) + 1;
    g_w16(ctx, addr, next < 0xFFFFu ? next : 0xFFFFu);
}


/* fctiwz of a float/double value, stored as the 64-bit word pair at guest address `at` (the original's stfd to its
 * frame); the result double is left in f<fr>. Returns the low word (what the original reloads with lwz at+4). */
static u32 h136_g3_fctiwz(CPUState* ctx, unsigned fr, double value, u32 at) {
    u64 bits = 0;
    if (!ppc_fctiw(ctx, value, true, &bits)) port_branch("h136_g3: float conversion refused");
    { union { u64 u; double d; } x = { bits }; ctx->fpr[fr] = x.d; }
    g_w32(ctx, at, (u32)(bits >> 32));
    g_w32(ctx, at + 4, (u32)bits);
    return (u32)bits;
}

/* Scene init of the card-battle ("lupus") scene: logs, loads textures/HUD/windows/fog/light and spawns five figure events. */
/* body of 802340C8: returns early when the scene init was aborted */
static void h136_g5_lupus_body(CPUState* ctx) {
    guest_call(ctx, PSO3_DebugLog_FileLine, 0x80420000u - 0x5C18u);  /* lis -0x7fbe; addi -0x5c18 */
    guest_call(ctx, PSO3_InitTable_RunForward, G_CARDRULER_HI - 0x5500u, 0x40);  /* lis -0x7fb8; addi -0x5500 */
    guest_call(ctx, PSO3_DebugLog_FileLine, 0x80420000u - 0x5C00u);  /* lis -0x7fbe; addi -0x5c00 */
    guest_call(ctx, PSO3_Scene_CurrentSub_Call4ae38);
    guest_call(ctx, PSO3_DebugLog_FileLine, 0x80420000u - 0x5BE0u);  /* lis -0x7fbe; addi -0x5be0 */
    guest_call(ctx, PSO3_DebugLog_FileLine, 0x80420000u - 0x5BC0u);  /* lis -0x7fbe; addi -0x5bc0 */
    guest_call(ctx, PSO3_Tex_LoadCardWindow);
    guest_call(ctx, PSO3_DebugLog_FileLine, 0x80420000u - 0x5BA4u);  /* lis -0x7fbe; addi -0x5ba4 */
    guest_call(ctx, PSO3_Tex_LoadInfoDsp);
    guest_call(ctx, PSO3_DebugLog_FileLine, 0x80420000u - 0x5B84u);  /* lis -0x7fbe; addi -0x5b84 */
    guest_call(ctx, PSO3_BattleHud_Create);
    if (guest_call(ctx, PSO3_SceneInit_IsAborted) != 0) return;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x178);
    if (obj != 0) guest_call(ctx, PSO3_TCGame_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR));
    if (guest_call(ctx, PSO3_SceneInit_IsAborted) != 0) return;
    obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (obj != 0) guest_call(ctx, PSO3_TWindowCtrlMain_Ctor, obj);
    obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xEC);
    if (obj != 0) guest_call(ctx, PSO3_TWindowCtrl_Ctor, obj, g_u32(ctx, G_WINDOWCTRL_OWNER));
    for (u32 preset = 0; preset <= 3; preset++) {
        ctx->gpr[31] = preset;
        guest_call(ctx, PSO3_Window_ApplyDefaultPreset, preset);
    }
    guest_call(ctx, PSO3_DebugLog_FileLine, 0x80420000u - 0x5B68u);  /* lis -0x7fbe; addi -0x5b68 */
    guest_call(ctx, PSO3_Fog_LoadTable);
    guest_call(ctx, PSO3_Fog_InitForScene);
    guest_call(ctx, PSO3_Nop_8002e7b8);
    guest_call(ctx, PSO3_Light_ApplySceneEntry);
    guest_call(ctx, PSO3_TObjRainCtrl_Spawn);
    {
        /* five CFigureEvent_Spawn(id, 2, 0) with f1 = the constant at r2-0x40D0; id = 0x50000 + addi (lis 5) */
        static const u32 ids[5] = { 0x50000u - 0x6BFFu, 0x50000u - 0x6200u, 0x50000u - 0x4DFCu, 0x50000u - 0x6BFAu, 0x50000u - 0x61FBu };
        for (int i = 0; i < 5; i++) {
            set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x40D0));
            guest_call(ctx, PSO3_CFigureEvent_Spawn, ids[i], 2, 0);
        }
    }
}

/** 801B5C68 PSO3_TAdLicAgreementGC_Ctor (33 instructions). Constructs the license-agreement window: base ctor, own vtable, then a
 *  0x54-byte scroll window child stored at +0x38 and flagged 0x10. Argument r3 = object, r4 = pass-through. Returns the object. */
void port_TAdLicAgreementGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TAdAgreementBaseGC_Ctor, self, arg4, 1);            /* PSO3_TAdAgreementBaseGC_Ctor(self, r4, 1) */
    g_w32(ctx, self + TOBJECT_VTABLE, VTABLE_TAdLicAgreementGC);
    ctx->gpr[4] = g_u32(ctx, G_CLASSDESC_TADLICAGREEMENTGC);
    g_w32(ctx, self, ctx->gpr[4]);
    g_w32(ctx, self + LICAGREE_FIELD_34, 0);
    g_w32(ctx, self + LICAGREE_SCROLL, 0);
    u32 child = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x54);
    if (child != 0) child = guest_call(ctx, PSO3_TAdScrollWinGC_Ctor, child, self, 0, 0);
    g_w32(ctx, self + LICAGREE_SCROLL, child);
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, g_u32(ctx, self + LICAGREE_SCROLL));
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801B63D0 PSO3_TAdEnterBaseGC_FormatSerialDecimal (30 instructions). Scans the string in r3 with the format at 0x80413328 into a
 *  local word (zeroed first), clears the 0x40-byte buffer at 0x804D58C8 and, if a number was read, prints it there with the format at
 *  0x80413330. Returns the buffer address. */
void port_TAdEnterBaseGC_FormatSerialDecimal(CPUState* ctx) {
    const u32 text = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 buffer = 0x804D58C8u; /* lis -0x7fb3; addi 0x58c8 */
    g_w32(ctx, sp + 8, 0);
    ctx->cr &= ~0x02000000u;   /* crclr cr1eq: no float varargs */
    guest_call(ctx, 0x80346520u, text, G_STR_PCT_08_X /* lis -0x7fbf; addi 0x3328 */, sp + 8);
    guest_call(ctx, SDK_memset, buffer, 0, 0x40);
    const u32 number = g_u32(ctx, sp + 8);
    ctx->gpr[5] = number;
    if (number != 0) {
        ctx->cr &= ~0x02000000u;   /* crclr cr1eq */
        guest_call(ctx, SDK_sprintf, buffer, G_STR_PCT_010LU /* lis -0x7fbf; addi 0x3330 */, number);
    }
    ctx->gpr[3] = buffer;
    port_frame_leave(ctx, 0x10);
}

/** 801B6D18 PSO3_TAdEnterPasswordGC_SetPassword (20 instructions). Clears the 9-byte password buffer at 0x80469810 and copies
 *  the given string (r3) into it with strncpy. Returns strncpy's result. */
void port_TAdEnterPasswordGC_SetPassword(CPUState* ctx) {
    const u32 src = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = src;
    guest_call(ctx, SDK_memset, G_ENTER_PASSWORD_BUFFER /* lis -0x7fb9; addi -0x67f0 */, 0, 9);
    guest_call(ctx, SDK_strncpy, G_ENTER_PASSWORD_BUFFER /* lis -0x7fb9; addi -0x67f0 */, src, 9);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801B6D68 PSO3_TAdEnterPasswordGC_Dtor (22 instructions). Destructor of the password-entry dialog: installs its vtable, runs the
 *  base dialog destructor and, when the delete flag (signed halfword arg) is positive, frees the object. Returns the object. */
void port_TAdEnterPasswordGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + TOBJECT_VTABLE, VTABLE_TAdEnterPasswordGC);                /* vtable; lis -0x7fb9; addi -0x676c */
        guest_call(ctx, PSO3_TAdEnterBaseGC_Dtor, self, 0, 0x80470000u);  /* PSO3_TAdEnterBaseGC_Dtor(self, 0); r5 = lis -0x7fb9 left in r5 */
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801B6DC0 PSO3_TAdEnterPasswordGC_Ctor (47 instructions). Builds the enter-password window; if the save image holds a stored
 *  password it is copied in and the window deleted at once (layout slot H), otherwise the trade-result window and a title
 *  object (0x30 bytes) are created. Argument r3 = object, r4 = pass-through. Returns the object. */
void port_TAdEnterPasswordGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TAdEnterBaseGC_Ctor, self, arg4);
    g_w32(ctx, self + TOBJECT_VTABLE, VTABLE_TAdEnterPasswordGC);
    g_w32(ctx, self, g_u32(ctx, G_CLASSDESC_TADENTERPASSWORDGC));
    guest_call(ctx, PSO3_TAdEnterBaseGC_InitMembers, self, 2);
    g_w32(ctx, SMALL_DATA(-0x4BB4), 0);
    g_w32(ctx, self + 0x40, 0);
    u32 p = guest_call(ctx, PSO3_SaveImage_GetBase) + 0x20000;        /* PSO3_SaveImage_GetBase; addis 2 */
    if ((s8)g_u8(ctx, p - 0x6BF0) != 0) {
        p = guest_call(ctx, PSO3_SaveImage_GetBase) + 0x20000 - 0x6BF0;
        guest_call(ctx, PSO3_TAdEnterPasswordGC_SetPassword, p);                   /* SetPassword */
        guest_call(ctx, PSO3_Window_CopyLayoutSlotH);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else {
        guest_call(ctx, PSO3_TAdSelectCurGC_CreateWithTradeResult, self);
        const u32 title = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x30);
        if (title != 0) guest_call(ctx, PSO3_TCCAeTitle_Ctor, title, self, 2, 0x0A);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801B853C PSO3_TAdWarningBaseGC_Dtor (29 instructions). r3 = object (may be null), r4 = delete flag (signed 16 bit, >0 frees).
 *  Resets the vtable, deletes the child at +0x2C, runs the TObject destructor. Returns the object. */
void port_TAdWarningBaseGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + TOBJECT_VTABLE, VTABLE_TAdWarningBaseGC);
        const u32 child = g_u32(ctx, self + AG_WINDOW);
        if (child != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
            g_w32(ctx, self + AG_WINDOW, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801B85B0 PSO3_TAdWarningBaseGC_Ctor (30 instructions). Constructs the base object (parent = arg4), installs the
 * vtable and root-owner word, clears four fields and allocates a 0x34-byte helper object that is built with
 * CardTrade_SaveResult(helper, self, 0, 5). Returns self. */
void port_TAdWarningBaseGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);                    /* PSO3_TObject_Ctor(self, parent) */
    g_w32(ctx, self + TOBJECT_VTABLE, VTABLE_TAdWarningBaseGC);                        /* lis -0x7fb9; addi -0x6628: vtable */
    g_w32(ctx, self + 0x00, g_u32(ctx, G_CLASSDESC_TADWARNINGBASEGC));
    g_w32(ctx, self + AG_TIMER, 0);
    g_w32(ctx, self + AG_STATE, 0);
    g_w32(ctx, self + AG_NEXT_STATE, 0);
    g_w32(ctx, self + AG_WINDOW, 0);
    const u32 helper = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x34);
    if (helper) guest_call(ctx, PSO3_CardTrade_SaveResult, helper, self, 0, 5);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801BD6A4 PSO3_TAdEnterPPPPassGC_Dtor (22 instructions). r3 = object (may be null), r4 = delete flag (signed 16 bit, >0 frees).
 *  Resets the vtable, runs the TAdEnterBaseGC destructor. Returns the object. */
void port_TAdEnterPPPPassGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + TOBJECT_VTABLE, VTABLE_TAdEnterPPPPassGC);
        guest_call(ctx, PSO3_TAdEnterBaseGC_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801BD6FC PSO3_TAdEnterPPPPassGC_Ctor (67 instructions). Builds the PPP-password window: loads the net settings from the card;
 *  if that fails requests scene 0x13 and deletes itself; otherwise resets the net config and, depending on the EXI device /
 *  link state, either deletes itself (layout slot E) or creates the trade-result window. r3 = object, r4 = pass-through.
 *  Returns the object. */
void port_TAdEnterPPPPassGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_TAdEnterBaseGC_Ctor, self, arg4);
    g_w32(ctx, self + TOBJECT_VTABLE, VTABLE_TAdEnterPPPPassGC);
    g_w32(ctx, self, g_u32(ctx, G_CLASSDESC_TADENTERPPPPASSGC));
    guest_call(ctx, PSO3_TAdEnterBaseGC_InitMembers, self, 3);
    g_w32(ctx, SMALL_DATA(-0x4BB4), 0);
    g_w32(ctx, self + 0x40, 0);
    if (guest_call(ctx, PSO3_Net_LoadSettingsFromCard) == 0) {
        guest_call(ctx, PSO3_Scene_Request_8000EA98, 0x13);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else {
        guest_call(ctx, PSO3_NetConfig_ResetAll);
        u32 skip = 0;
        ctx->gpr[31] = 0;
        if (guest_call(ctx, PSO3_Exi_IsDeviceKind) != 0) {
            if (guest_call(ctx, PSO3_CheckDevicePresent) != 0) {
                const u32 table = guest_call(ctx, PSO3_Exi_GetDeviceTable);
                if ((s8)g_u8(ctx, table) != 0) skip = 1;
            } else {
                skip = 1;
            }
        } else if (guest_call(ctx, PSO3_Net_IsLinkStateUsable, 1) != 0) { /* PSO3_Net_IsLinkStateUsable(1) */
            const u32 addr = guest_call(ctx, PSO3_Global_GetAddr4616b4);
            if ((s8)g_u8(ctx, addr) != 0) skip = 1;
        }
        ctx->gpr[31] = skip;
        if (skip != 0) {
            guest_call(ctx, PSO3_Window_CopyLayoutSlotE);
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        } else {
            guest_call(ctx, PSO3_TAdSelectCurGC_CreateWithTradeResult, self);
        }
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801C0130 PSO3_TCheckMemoryCard_New (23 instructions). Allocates 0x250 bytes and, when that worked, runs
 * TCheckMemoryCard_Ctor(obj, a, b, c, 0) on it. Returns the object (the ctor's return) or 0. */
void port_TCheckMemoryCard_New(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = a; ctx->gpr[30] = b; ctx->gpr[31] = c;
    u32 result = 0;
    const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x250);
    if (obj) result = guest_call(ctx, PSO3_TCheckMemoryCard_Ctor, obj, a, b, c, 0);
    ctx->gpr[0] = result;
    ctx->gpr[3] = result;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801CB140 PSO3_SysInit_1cb130_Term (8 instructions). Calls Global_ClearPair (zeroes two small-data globals). */
void port_SysInit_1cb130_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    guest_call(ctx, PSO3_Global_ClearPair);
    port_frame_leave(ctx, 0x10);
}

/** 801D6AF8 PSO3_OperatorDelete_Thunk3 (14 instructions). Deletes the objects held in two small-data pointers, then clears both. */
void port_OperatorDelete_Thunk3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, G_SYS_WORD_TABLE_16));
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, G_SYS_BLOCK_2000));
    g_w32(ctx, G_SYS_WORD_TABLE_16, 0);
    g_w32(ctx, G_SYS_BLOCK_2000, 0);
    port_frame_leave(ctx, 0x10);
}

/** 801D6D70 PSO3_SysFree_ThunkAF (13 instructions). If the pointer in the small-data slot -0x4954(r13) is set, frees it with
 *  PSO3_SysFree and clears the slot. */
void port_SysFree_ThunkAF(CPUState* ctx) {
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, G_FIELD_ITEM_LIST);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_SysFree_8002C634, ctx->gpr[3]);
        ctx->gpr[0] = 0;
        g_w32(ctx, G_FIELD_ITEM_LIST, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801D727C PSO3_SysFree_ThunkAE (13 instructions). Frees the heap block stored in the small-data
 *  pointer at -0x4958(r13) and clears the pointer. Returns the pointer value (0) or SysFree's result. */
void port_SysFree_ThunkAE(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[3] = g_u32(ctx, G_GAME_MAG_FADE_STATE);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_SysFree_8002C634, ctx->gpr[3]);
        g_w32(ctx, G_GAME_MAG_FADE_STATE, 0);
    }
    port_frame_leave(ctx, 0x10);
}


/* The jump table of 8023A330 maps (assist code - 4) to a handler; every other code and every
 * unlisted table slot leaves the function (the table's default is the epilogue). */

/** 801E0EA8 PSO3_Object_DeleteAndSysFree2 (21 instructions). Destructor: deletes the two owned buffers at +0x3C and +0x40 and,
 *  when the delete flag (signed halfword arg) is positive, SysFrees the object itself. Returns the object. */
void port_Object_DeleteAndSysFree2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + 0x3C));
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + 0x40));
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801E186C PSO3_Vec3_Copy_ThunkY (20 instructions). Copies the vector at arg4 into self+4 (PSO3_Vec3_Copy), then stores the two
 *  float arguments f1/f2 at self+0x10 / self+0x14. Returns self+4 (Vec3_Copy leaves it in r3). */
void port_Vec3_Copy_ThunkY(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const double a = ctx->fpr[1], b = ctx->fpr[2];
    const u32 old31 = ctx->gpr[31];
    const double oldf30 = ctx->fpr[30], oldf31 = ctx->fpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->fpr[31] = b;
    ctx->fpr[30] = a;
    ctx->gpr[31] = self;
    const u32 r = guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + 4, src);   /* PSO3_Vec3_Copy(self+4, src) */
    write_f32(ctx, self + 0x10, a);
    write_f32(ctx, self + 0x14, b);
    ctx->gpr[3] = r;
    ctx->gpr[31] = old31;
    ctx->fpr[30] = oldf30;
    ctx->fpr[31] = oldf31;
    port_frame_leave(ctx, 0x20);
}

/* TVelocityComputer fields (named in readability round 3). */
enum {
    VELCOMP_CENTER_X = 0x4,   /* f32 centre x of the circle */
    VELCOMP_CENTER_Y = 0x8,   /* f32 centre y (unused by ComputeVelocity), 0.0 */
    VELCOMP_CENTER_Z = 0xC,   /* f32 centre z of the circle */
    VELCOMP_RADIUS = 0x10,   /* f32 radius: distance is divided by it */
    VELCOMP_Y_SPEED = 0x14,   /* f32 vertical speed written to the result y, scaled outside the radius */
};

/** 801E1914 PSO3_Vt8046d358_Ctor (22 instructions). Runs the base init, installs vtable 0x8046D358 and fills the
 * float fields +4/+8/+0xC/+0x14 with pool constant -0x4868 and +0x10 with pool constant -0x4870. Returns self. */
void port_Vt8046d358_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Vt8046d36c_Init, self);
    const float f1 = g_f32(ctx, GUEST_R2 - 0x4868);
    const float f0 = g_f32(ctx, GUEST_R2 - 0x4870);
    set_fpr(ctx, 1, f1);
    set_fpr(ctx, 0, f0);
    ctx->gpr[0] = G_TVELOCITYCOMPUTER_VTABLE;                                   /* lis -0x7fb9; addi -0x2ca8 */
    g_w32(ctx, self + 0x00, G_TVELOCITYCOMPUTER_VTABLE);
    ctx->gpr[3] = self;
    write_f32(ctx, self + VELCOMP_CENTER_X, f1);
    write_f32(ctx, self + VELCOMP_CENTER_Y, f1);
    write_f32(ctx, self + VELCOMP_CENTER_Z, f1);
    write_f32(ctx, self + VELCOMP_RADIUS, f0);
    write_f32(ctx, self + VELCOMP_Y_SPEED, f1);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801E1A50 PSO3_Vec3_RotateYConst_Thunk (17 instructions). Constructor-like: initialises the vtable via PSO3_Vt8046d36c_Init,
 *  overwrites it with the vtable 0x8046D380, then calls PSO3_Vec3_RotateYConst(0). Returns the object (r3). */
void port_Vec3_RotateYConst_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Vt8046d36c_Init, self);
    ctx->gpr[4] = 0x8046D380u /* lis -0x7fb9; addi -0x2c80 */;
    g_w32(ctx, self, 0x8046D380u);
    guest_call(ctx, PSO3_Vec3_RotateYConst, 0);                       /* PSO3_Vec3_RotateYConst(0) */
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801F05F0 PSO3_OwnedTask_CreateFromActive (18 instructions). SysAllocs 0x24 bytes and, if that worked, constructs an owned
 *  task in it (PSO3_OwnedTask_Create5(task, arg)). Returns the task or 0. */
void port_OwnedTask_CreateFromActive(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = arg;
    const u32 task = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x24);
    u32 result = 0;
    if (task) result = guest_call(ctx, PSO3_OwnedTask_Create5, task, arg);
    ctx->gpr[3] = result;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* OwnedTask fields (named in readability round 3). */
enum {
    OWNEDTASK_VTABLE = 0x8,   /* vtable pointer */
};

/** 801F0754 PSO3_OwnedTask_Create5 (18 instructions). OwnedTask_Create(self, owner) then installs vtable 0x8046DCC8
 * at +8 and clears +0x1C / +0x20. Returns self. */
void port_OwnedTask_Create5(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_OwnedTask_Create, self, arg4);
    g_w32(ctx, self + OWNEDTASK_VTABLE, G_TCARDREQUESTIDLE_VTABLE);                        /* lis -0x7fb9; addi -0x2338 */
    g_w32(ctx, self + 0x1C, 0);
    g_w32(ctx, self + 0x20, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum { PLAYER_EQUIP_SLOTS = 0xD04 };   /* player object: the equipped item slots */

/** 801F49E4 PSO3_TObjPlayer_UseItemFromSlot (34 instructions). arg r3 = player, r4 = item kind (16-bit). For each of the 13 item
 *  slots (table at player+0xD04): if the slot holds an item whose kind equals the argument, use/consume it
 *  (UseOrConsumeItem(player, item->0xD8, 1)) and clear the slot (SetEquipSlot(table, i, 0)). */
void port_TObjPlayer_UseItemFromSlot(CPUState* ctx) {
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    const u32 player = ctx->gpr[3];
    const s32 kind = (s16)ctx->gpr[4];
    ctx->gpr[28] = player;
    ctx->gpr[31] = (u32)kind;
    for (u32 slot = 0; slot < 13; slot++) {
        ctx->gpr[30] = slot;
        const u32 item = guest_call(ctx, PSO3_ItemSlots_Get, player + PLAYER_EQUIP_SLOTS, slot);
        ctx->gpr[29] = item;
        if (item != 0) {
            const u32 itemKind = guest_call(ctx, PSO3_TItem_GetKind, item) & 0xFF;
            if (kind == (s32)itemKind) {
                const u32 d8 = guest_call(ctx, PSO3_TItem_Get_D8_8003BD0C, item);
                guest_call(ctx, PSO3_TObjPlayer_UseOrConsumeItem, player, d8, 1);
                guest_call(ctx, PSO3_TObjPlayer_SetEquipSlot, player + PLAYER_EQUIP_SLOTS, slot, 0);
            }
        }
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* Field offsets shared by the creature figures (TCFigureCreatureBase and subclasses). */
enum {
    FIG_VTABLE      = 0x18,   /* u32 vtable pointer */
    FIG_ANIM_STATE  = 0xB8,   /* s16 current motion index */
    FIG_TREE        = 0x34,   /* u32 model node tree copied from the resource record */
    FIG_POS         = 0x38,   /* f32[3] world position */
    FIG_YAW         = 0x188,  /* current heading */
    FIG_WALK_RATE   = 0x1FC,  /* f32 walk step speed */
    FIG_MOTION_RATE = 0x200,  /* f32 run step speed */
    FIGDATA_MODELS  = 0x430,  /* shared model: -> descriptor record */
    FIGDATA_MOTION  = 0x434,  /* shared model: motion data word given to TObjMotion_Set_DC */
    FIGDESC_NODE    = 8,      /* descriptor word copied to FIG_TREE */
    FIGDESC_WORD    = 0xC,    /* descriptor word copied to FIG_MODEL_WORD */
    FIG_MODEL_WORD  = 0xFC,   /* u32 second word copied from the resource record */
    FIG_EXTENT_A    = 0x208,  /* s16 size/extent (fctiwz of a float constant) */
    FIG_EXTENT_B    = 0x20A,  /* s16 size/extent (fctiwz of a float constant) */
    FIG_REACH       = 0x210   /* s16 reach (node max reach, or 15 for Claw/Lappy) */
};
/* Boma figure fields. */
enum { BOMA_VARIANT = 0x540, BOMA_TRACE_A = 0x544, BOMA_TRACE_B = 0x548 };
/* Claw figure fields. */
enum { CLAW_SUBOBJ = 0x53C, CLAW_FLAG_558 = 0x558 };
/* Lappy figure fields. */
enum { LAPPY_KIND = 0x550 };

/** 801F62E8 PSO3_TCFigureBoma_Ctor (107 instructions). Constructs the Boma card figure: base-class ctor, vtable, scale/size
 *  fields, then picks the Boma variant (+0x540 = 0..5 and the +0x1EC value) from the card id in the card slot's sub record,
 *  creates the two attack traces (+0x544, +0x548) and counts the instance (global counter and per-variant counter table). */
void port_TCFigureBoma_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8],
              a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCFigureCreatureBase_Ctor, a3, a4, a5, a6, a7, a8, a9, a10);   /* PSO3_TCFigureCreatureBase_Ctor (arguments pass straight through) */
    g_w32(ctx, self + FIG_VTABLE, VTABLE_TCFigureBoma);                           /* vtable; lis -0x7fb9; addi -0x1a18 */
    const float f2 = g_f32(ctx, GUEST_R2 - 0x473C), f1 = g_f32(ctx, GUEST_R2 - 0x4744), f0 = g_f32(ctx, GUEST_R2 - 0x474C);
    g_w32(ctx, self + 0, g_u32(ctx, G_TCFIGURE_BOMA_BASE_WORD));
    write_f32(ctx, self + FIG_WALK_RATE, f2);
    write_f32(ctx, self + FIG_MOTION_RATE, f1);
    g_w16(ctx, self + FIG_EXTENT_A, 0x12);
    g_w16(ctx, self + FIG_EXTENT_B, 0x28);
    g_w32(ctx, self + 0x538, 0x0D);
    write_f32(ctx, self + 0x53C, f0);
    g_w32(ctx, self + BOMA_TRACE_A, 0);
    g_w32(ctx, self + BOMA_TRACE_B, 0);
    set_fpr(ctx, 2, f2); set_fpr(ctx, 1, f1); set_fpr(ctx, 0, f0);         /* lfs f2/f1/f0 stay live across the callees (f1 is the exit leftover) */
    const u32 slotObj = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, self, 0xFFFFFFFFu, 0x0D, 0x28, 0x12);  /* PSO3_TCFigureCreatureBase_GetCardSlotObj(self, -1) */
    const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, slotObj);
    const s32 cardId = g_s16(ctx, sub + 6);
    u32 variant, motion;
    switch (cardId) {
    case 0x57:  variant = 1; motion = 0x0A; break;
    case 0x58:  variant = 2; motion = 0x0B; break;
    case 0x1C6: variant = 3; motion = 0x09; break;
    case 0x1C7: variant = 4; motion = 0x0A; break;
    case 0x1C8: variant = 5; motion = 0x0B; break;
    default:    variant = 0; motion = 0x09; break;
    }
    g_w32(ctx, self + BOMA_VARIANT, variant);
    guest_call(ctx, PSO3_TCFigureCreatureBase_Set_1EC, self, motion);
    u32 trace = guest_call(ctx, PSO3_TAttackTrace8_New, 0xA0303030u, 0xFF303030u);  /* PSO3_TAttackTrace8_New; lis -0x5fd0 / -0xd0, addi 0x3030 */
    g_w32(ctx, self + BOMA_TRACE_A, trace);
    trace = guest_call(ctx, PSO3_TAttackTrace8_New, 0xA0303030u, 0xFF303030u);
    g_w32(ctx, self + BOMA_TRACE_B, trace);
    g_w32(ctx, G_TCFIGURE_BOMA_COUNT, g_u32(ctx, G_TCFIGURE_BOMA_COUNT) + 1);      /* number of Boma figures alive */
    const u32 table = 0x804D6670u;                                   /* lis -0x7fb3; addi 0x6670: per-variant instance counts */
    const u32 slot = table + (g_u32(ctx, self + BOMA_VARIANT) << 2);
    g_w32(ctx, slot, g_u32(ctx, slot) + 1);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801F75FC PSO3_TCFigureCanadin_ReleaseAssets (60 instructions). Releases the shared Canadin model (global at r13-0x4868) and
 *  the four-entry tables at 0x804D66A0 (+0x00 models, +0x10 cleared, +0x20 / +0x30 objects deleted through their vtable). */
static u32 h136_g4_vcall_delete(CPUState* ctx, u32 obj) {
    const u32 method = g_u32(ctx, g_u32(ctx, obj + 0x0C) + 8);   /* vtable slot +8 (deleting destructor) */
    ctx->gpr[12] = method;
    ctx->ctr = method;
    return guest_call(ctx, method, obj, 1);
}
/* CanadinTable fields (named in readability round 3). */
enum {
    CANADIN_TBL_CLEARED = 0x10,   /* u32[4] entries zeroed on release */
    CANADIN_TBL_OBJ_B = 0x30,   /* u32[4] objects deleted through their vtable */
    CANADIN_TBL_OBJ_A = 0x20,   /* u32[4] objects deleted through their vtable */
};

void port_TCFigureCanadin_ReleaseAssets(CPUState* ctx) {
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30],
              old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 base = 0x804D66A0u;                                  /* lis -0x7fb3; addi 0x66a0 */
    ctx->gpr[29] = base;
    u32 r3 = g_u32(ctx, G_TCFIGURE_CANADIN_MODEL);
    if (r3) {
        guest_call(ctx, PSO3_TBinModel_Release, r3, 1);
        g_w32(ctx, G_TCFIGURE_CANADIN_MODEL, 0);
    }
    ctx->gpr[30] = 0;
    ctx->gpr[28] = base;
    g_w32(ctx, SMALL_DATA(-0x4864), 0);
    ctx->gpr[31] = base + CANADIN_TBL_CLEARED;
    ctx->gpr[27] = base + CANADIN_TBL_OBJ_B;
    ctx->gpr[29] = base + CANADIN_TBL_OBJ_A;
    ctx->gpr[26] = 0;
    for (u32 i = 0; i < 4; i++) {
        const u32 off = i * 4;
        ctx->gpr[26] = i;
        ctx->gpr[30] = off;
        r3 = g_u32(ctx, base + off);
        if (r3) {
            guest_call(ctx, PSO3_TBinModel_Release, r3, 1);
            g_w32(ctx, base + off, 0);
        }
        r3 = g_u32(ctx, base + CANADIN_TBL_OBJ_B + off);
        g_w32(ctx, base + CANADIN_TBL_CLEARED + off, 0);
        if (r3) {
            r3 = h136_g4_vcall_delete(ctx, r3);
            g_w32(ctx, base + CANADIN_TBL_OBJ_B + off, 0);
        }
        r3 = g_u32(ctx, base + CANADIN_TBL_OBJ_A + off);
        if (r3) {
            r3 = h136_g4_vcall_delete(ctx, r3);
            g_w32(ctx, base + CANADIN_TBL_OBJ_A + off, 0);
        }
    }
    ctx->gpr[26] = 4;
    ctx->gpr[30] = 16;
    ctx->gpr[3] = r3;
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801F7ED4 PSO3_TCFigureClaw_Create (20 instructions). Allocates 0x55C bytes and constructs a TCFigureClaw in it
 * with (a, b). Returns the object (the ctor's return) or 0. */
void port_TCFigureClaw_Create(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = a; ctx->gpr[31] = b;
    u32 result = 0;
    const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x55C);
    if (obj) result = guest_call(ctx, PSO3_TCFigureClaw_Ctor, obj, a, b);
    ctx->gpr[0] = result;
    ctx->gpr[3] = result;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801F82D8 PSO3_TCFigureClaw_InitModel (45 instructions). Sets the motion tables (+0xD8 = 0x8046EEC4, +0xDC from
 * the claw resource record), motion 0, copies two words of the resource (+0x34 node, +0xFC), sets +0x1EC = 0x26,
 * clears +0x538 and stores the node's maximum reach (fctiwz) as a halfword at +0x210. */
void port_TCFigureClaw_InitModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjMotion_Set_D8, self, G_TCFIGURECLAW_MOTION_DATA);             /* TObjMotion_Set_D8; lis -0x7fb9; addi -0x113c */
    u32 res = g_u32(ctx, G_GLOBAL_CLAW_MODEL);
    guest_call(ctx, PSO3_TObjMotion_Set_DC, self, g_u32(ctx, res + FIGDATA_MOTION)); /* TObjMotion_Set_DC */
    g_w16(ctx, self + FIG_ANIM_STATE, 0);
    guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, (u32)g_s16(ctx, self + FIG_ANIM_STATE));   /* TObjMotion_SetMotionImmediate */
    guest_call(ctx, PSO3_TObjMotion_Set16_B8, self, (u32)g_s16(ctx, self + FIG_ANIM_STATE));   /* TObjMotion_Set16_B8 */
    res = g_u32(ctx, g_u32(ctx, G_GLOBAL_CLAW_MODEL) + FIGDATA_MODELS);
    g_w32(ctx, self + FIG_TREE, g_u32(ctx, res + FIGDESC_NODE));
    res = g_u32(ctx, g_u32(ctx, G_GLOBAL_CLAW_MODEL) + FIGDATA_MODELS);
    g_w32(ctx, self + FIG_MODEL_WORD, g_u32(ctx, res + FIGDESC_WORD));
    guest_call(ctx, PSO3_TCFigureCreatureBase_Set_1EC, self, 0x26);                    /* TCFigureCreatureBase_Set_1EC */
    g_w32(ctx, self + 0x538, 0);
    guest_call(ctx, PSO3_NjNode_MaxReach_8020CA20, g_u32(ctx, self + FIG_TREE), 1);    /* PSO3_NjNode_MaxReach(node, 1) -> f1 */
    const u32 reach = h136_g3_fctiwz(ctx, 0, ctx->fpr[1], sp + 8);
    ctx->gpr[0] = reach;
    g_w16(ctx, self + FIG_REACH, reach);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801F838C PSO3_TCFigureClaw_LoadModels (43 instructions). Lazily loads the Claw figure's bin model (small-data -0x4838) and, when
 *  its flag bit is set, patches table entry at 0x80470000-0x11E0+0x34: stores the first word of the model entry's sub-record
 *  into the table. Returns 1 if the bit was set, else 0. */
void port_TCFigureClaw_LoadModels(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    u32 table = 0x80470000u - 0x11E0u;  /* lis -0x7fb9; addi -0x11e0 */
    ctx->gpr[31] = table;
    u32 model = g_u32(ctx, G_GLOBAL_CLAW_MODEL);
    ctx->gpr[0] = model;
    if (model == 0) {
        model = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
        ctx->gpr[0] = model;
        if (model != 0) {
            ctx->gpr[0] = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 2, table + 0x24, 0, 0, 0, table + 0x114);
        }
        g_w32(ctx, G_GLOBAL_CLAW_MODEL, ctx->gpr[0]);
    }
    if (guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, G_GLOBAL_CLAW_MODEL)) != 0) {
        table += 0x34;
        ctx->gpr[31] = table;
        const u32 entry = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_GLOBAL_CLAW_MODEL), (u32)g_s16(ctx, table + 4));
        const u32 tree = guest_call(ctx, PSO3_Tree_ResetAndDestroy, entry, (u32)g_s16(ctx, table + 6));
        const u32 sub = g_u32(ctx, tree + 4);
        g_w32(ctx, table, g_u32(ctx, sub + 4));
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801F8438 PSO3_TCFigureClaw_Ctor (36 instructions). Constructs the Claw card figure: base ctor, vtable, the sub-object at
 *  +0x53C, the two halfword sizes (+0x208/+0x20A) converted from float globals with fctiwz, +0x558 = 13, +0x210 = 15, and
 *  counts the instance (r13-0x483C). Returns the object. */
static void h136_g4_fctiwz_stfd(CPUState* ctx, double value, u32 at) {
    u64 bits = 0;
    if (!ppc_fctiw(ctx, value, true, &bits)) { union { double d; u64 u; } x = { value }; bits = x.u; }
    g_w32(ctx, at, (u32)(bits >> 32));
    g_w32(ctx, at + 4, (u32)bits);
}
void port_TCFigureClaw_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8],
              a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCFigureCreatureBase_Ctor, a3, a4, a5, a6, a7, a8, a9, a10);   /* PSO3_TCFigureCreatureBase_Ctor (arguments pass straight through) */
    g_w32(ctx, self + FIG_VTABLE, VTABLE_TCFigureClaw);                           /* vtable; lis -0x7fb9; addi -0x10ac */
    guest_call(ctx, PSO3_Vt80436b80_Ctor, self + CLAW_SUBOBJ);
    g_w32(ctx, self + 0, g_u32(ctx, G_TCFIGURE_CLAW_BASE_WORD));
    h136_g4_fctiwz_stfd(ctx, g_f32(ctx, G_TCFIGURE_CLAW_EXTENT_A_F32), sp + 8);
    g_w16(ctx, self + FIG_EXTENT_A, g_u32(ctx, sp + 0xC));
    h136_g4_fctiwz_stfd(ctx, g_f32(ctx, G_TCFIGURE_CLAW_EXTENT_B_F32), sp + 0x10);
    g_w16(ctx, self + FIG_EXTENT_B, g_u32(ctx, sp + 0x14));
    g_w32(ctx, self + CLAW_FLAG_558, 0x0D);
    g_w16(ctx, self + FIG_REACH, 0x0F);
    g_w32(ctx, G_TCFIGURE_CLAW_COUNT, g_u32(ctx, G_TCFIGURE_CLAW_COUNT) + 1);      /* number of Claw figures alive */
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801F9D64 PSO3_TCFigureDarkGunner_ClassShutdown (21 instructions). Releases the Dark Gunner bin model (small-data -0x47EC, if
 *  loaded), clears the model and five other cached small-data words, then calls Global_Clear5ca8. */
void port_TCFigureDarkGunner_ClassShutdown(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 model = g_u32(ctx, G_SD_DARKGUNNER_FIGDATA);
    ctx->gpr[3] = model;
    if (model != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, model, 1);
        g_w32(ctx, G_SD_DARKGUNNER_FIGDATA, 0);
    }
    g_w32(ctx, G_SD_DG_GUN_MODEL, 0);
    g_w32(ctx, G_SD_DG_TEXLIST_LIGHT, 0);
    g_w32(ctx, G_SD_DG_TEXLIST_DARK, 0);
    g_w32(ctx, G_DGUNNER_GROUP_A, 0);
    g_w32(ctx, G_DGUNNER_GROUP_B, 0);
    guest_call(ctx, PSO3_Global_Clear5ca8);
    port_frame_leave(ctx, 0x10);
}

/** 801FD084 PSO3_TCFigureDimedian_ReleaseAssets (52 instructions). Releases the Dimedian bin model (small-data -0x4748), clears
 *  -0x4744, then for the six entries of the tables at 0x804D6930 (bin models, +0x00), +0x60 and +0x78 (owned pointers) releases and
 *  zeroes each non-null pointer and zeroes the word at +0x18. */
void port_TCFigureDimedian_ReleaseAssets(CPUState* ctx) {
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    const u32 base = 0x804D0000u + 0x6930u;  /* lis -0x7fb3; addi 0x6930 */
    u32 p = g_u32(ctx, G_TCFIGURE_DIMEDIAN_MODEL);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, p, 1);
        g_w32(ctx, G_TCFIGURE_DIMEDIAN_MODEL, 0);
    }
    g_w32(ctx, SMALL_DATA(-0x4744), 0);
    ctx->gpr[29] = base; ctx->gpr[28] = base + 0x60; ctx->gpr[27] = base + 0x78; ctx->gpr[31] = base + 0x18;
    for (u32 i = 0; i < 6; i++) {
        const u32 off = i * 4;
        ctx->gpr[26] = i; ctx->gpr[30] = off;
        p = g_u32(ctx, base + off);
        ctx->gpr[3] = p;
        if (p != 0) {
            guest_call(ctx, PSO3_TBinModel_Release, p, 1);
            g_w32(ctx, base + off, 0);
        }
        p = g_u32(ctx, base + 0x60 + off);
        ctx->gpr[3] = p;
        if (p != 0) {
            guest_call(ctx, PSO3_OwnedPtr_Dtor, p, 1);
            g_w32(ctx, base + 0x60 + off, 0);
        }
        p = g_u32(ctx, base + 0x78 + off);
        ctx->gpr[3] = p;
        if (p != 0) {
            guest_call(ctx, PSO3_OwnedPtr_Dtor, p, 1);
            g_w32(ctx, base + 0x78 + off, 0);
        }
        g_w32(ctx, base + 0x18 + off, 0);
    }
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80201388 PSO3_TCFigureLappy_Create (20 instructions). arg r3, r4 = constructor arguments. Allocates 0x554 bytes from the game
 *  heap and, if that worked, constructs a Lappy figure in it. Returns the object or 0. */
void port_TCFigureLappy_Create(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    ctx->gpr[30] = arg3; ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x554);
    if (obj != 0) obj = guest_call(ctx, PSO3_TCFigureLappy_Ctor, obj, arg3, arg4);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80201960 PSO3_TCFigureLappy_InitModel (39 instructions). Sets the Lappy figure's motion fields (+0xD8 = 0x80470F94, +0xDC from
 *  the global object at r13-0x46B0, motion 0 immediately), then copies two words of the model record
 *  (table 0x804D69F8, indexed by +0x550) into +0x34 and +0xFC. Returns the model-record pointer of the last lookup. */
void port_TCFigureLappy_InitModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjMotion_Set_D8, self, G_TCFIGURELAPPY_MOTION_DATA);                 /* PSO3_TObjMotion_Set_D8; lis -0x7fb9; addi 0xf94 */
    guest_call(ctx, PSO3_TObjMotion_Set_DC, self, g_u32(ctx, g_u32(ctx, G_GLOBAL_LAPPY_MODEL) + FIGDATA_MOTION));
    g_w16(ctx, self + FIG_ANIM_STATE, 0);
    guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, (u32)g_s16(ctx, self + FIG_ANIM_STATE));   /* PSO3_TObjMotion_SetMotionImmediate(self, motion) */
    guest_call(ctx, PSO3_TObjMotion_Set16_B8, self, (u32)g_s16(ctx, self + FIG_ANIM_STATE));
    const u32 table = G_LAPPY_MODEL_TABLE;                                   /* lis -0x7fb3; addi 0x69f8 */
    u32 rec = g_u32(ctx, g_u32(ctx, table + (g_u32(ctx, self + LAPPY_KIND) << 2)) + FIGDATA_MODELS);
    g_w32(ctx, self + FIG_TREE, g_u32(ctx, rec + FIGDESC_NODE));
    rec = g_u32(ctx, g_u32(ctx, table + (g_u32(ctx, self + LAPPY_KIND) << 2)) + FIGDATA_MODELS);
    g_w32(ctx, self + FIG_MODEL_WORD, g_u32(ctx, rec + FIGDESC_WORD));
    ctx->gpr[3] = rec;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TCFigureLappy fields (named in readability round 3). */
enum {
    LAPPY_BOARD = 0x538,   /* -> the board object */
    LAPPY_BOARD_ANGLE = 0x54C,   /* Y rotation of the board point */
};

/** 80201B58 PSO3_TCFigureLappy_Ctor (133 instructions). Constructs the creature base, installs the Lappy vtable
 * (0x804710E0), sets the two halfword extents (+0x208/+0x20A from float constants, fctiwz) and the defaults
 * (+0x538 = 0, +0x548 = 0xD, +0x54C = 0, +0x210 = 0xF). The card's id (halfword +6 of the card slot's sub record)
 * then selects the Lappy kind written to +0x550 and the model index handed to Set_1EC; the instance counters
 * SD(-0x46AC) and table 0x804D6A20[kind] are incremented. Returns self. */
void port_TCFigureLappy_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCFigureCreatureBase_Ctor, self, arg4, arg5);
    g_w32(ctx, self + FIG_VTABLE, VTABLE_TCFigureLappy);                        /* lis -0x7fb9; addi 0x10e0 */
    g_w32(ctx, self + 0x00, g_u32(ctx, G_VTABLE_PTR_TCFIGURE_LAPPY));
    u32 v = h136_g3_fctiwz(ctx, 0, (double)g_f32(ctx, SMALL_DATA(-0x6EFC)), sp + 8);
    g_w16(ctx, self + FIG_EXTENT_A, v);
    v = h136_g3_fctiwz(ctx, 0, (double)g_f32(ctx, G_TCFIGURE_LAPPY_EXTENT_B_F32), sp + 0x10);
    g_w16(ctx, self + FIG_EXTENT_B, v);
    g_w32(ctx, self + LAPPY_BOARD, 0);
    g_w32(ctx, self + 0x548, 0xD);
    g_w32(ctx, self + LAPPY_BOARD_ANGLE, 0);
    g_w16(ctx, self + FIG_REACH, 0xF);
    const u32 slot = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, self, 0xFFFFFFFFu, 0xD, 0);   /* GetCardSlotObj(self, -1) */
    const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, slot);                          /* CardSlot_GetSubD8 */
    const s32 card = g_s16(ctx, sub + 6);
    u32 kind, model = 0;
    int setModel = 1;
    switch (card) {
    case 0x1E4: kind = 4; model = 0x33; break;
    case 0x1FA: kind = 5; model = 0x51; break;
    case 0x37: case 0x1F9: kind = 6; model = 0x50; break;
    case 0x1F8: kind = 7; model = 0x4F; break;
    case 0x1C9: kind = 2; model = 5; break;
    case 0x1CA: kind = 3; model = 6; break;
    case 0x5B: case 0x31: kind = 0; model = 5; break;
    case 0x2BD: kind = 9; setModel = 0; break;
    case 0x2BC: kind = 8; setModel = 0; break;
    default: kind = 1; model = 6; break;
    }
    g_w32(ctx, self + LAPPY_KIND, kind);
    if (setModel) guest_call(ctx, PSO3_TCFigureCreatureBase_Set_1EC, self, model);     /* TCFigureCreatureBase_Set_1EC */
    g_w32(ctx, G_GLOBAL_LAPPY_46AC, g_u32(ctx, G_GLOBAL_LAPPY_46AC) + 1);
    const u32 table = G_LAPPY_CLEAR_TABLE;                               /* lis -0x7fb3; addi 0x6a20 */
    const u32 k = g_u32(ctx, self + LAPPY_KIND);
    g_w32(ctx, table + k * 4, g_u32(ctx, table + k * 4) + 1);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* RiRi figure fields (on top of the FIG_ creature fields). */
enum {
    RIRI_LIFT_COUNT     = 2,       /* number of position copies kept at RIRI_POS_A / RIRI_POS_B */
    RIRI_TYPE_WORD      = 0x538,   /* u32 type word (13) */
    RIRI_SLOT_OBJ       = 0x53C,   /* u32 copy of the field at +0x188 */
    RIRI_SCALE          = 0x540,   /* f32 (0.0 from the constant pool) */
    RIRI_VARIANT        = 0x544,   /* u32 variant 0..4 chosen from the card id */
    RIRI_FIELD_548      = 0x548,   /* u32 cleared by the ctor */
    RIRI_FIELD_54C      = 0x54C,   /* u32 cleared by the ctor */
    RIRI_POS_A          = 0x550,   /* vec3 copy of the position (+0x38) with Y raised */
    RIRI_POS_A_Y        = 0x554    /* Y of RIRI_POS_A (RIRI_POS_B = +0xC) */
};
/* Shark figure fields. */
enum {
    SHARK_UI_OBJ        = 0x544,   /* u32[2] UI objects marked for deletion by the dtor */
    SHARK_VARIANT       = 0x540    /* u32 variant index into the per-variant tables */
};
/* Battle player-state / object fields used below. */
enum {
    PLAYER_HANDLE_6E    = 0x6E,    /* s16 controlled-card handle (set to -1 on release) */
    PLAYER_FIELD_70     = 0x70,    /* s16 set to -1 on release */
    PLAYER_CONTROLLED   = 0xCC,    /* s16 controlled-card handle (-1 = none) */
    PLAYER_ASSIST_FLAGS = 0x248,   /* u32 assist flags recomputed per session */
    BATTLE_STATE        = 0x38,    /* u8 battle state byte (4 = rules broadcast pending) */
    BATTLE_FLAG_1C      = 0x1C     /* u32 set to 1 by CanLocalControl_Thunk */
};

/** 80205174 PSO3_TCFigureRiRi_Create (20 instructions). Allocates 0x568 bytes and constructs a TCFigureRiRi(r3, r4) in it.
 *  Returns the object or 0 when the allocation fails. */
void port_TCFigureRiRi_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x568);
    if (obj != 0) obj = guest_call(ctx, PSO3_TCFigureRiRi_Ctor, obj, arg3, arg4);
    ctx->gpr[0] = obj;
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80205384 PSO3_TCFigureRiRi_ReleaseAssets (35 instructions). Releases the RiRi model at SD(-0x45F8) (clearing the
 * pointer), clears SD(-0x45F4), then for 5 entries releases the models of table 0x804D6A88 (clearing each pointer)
 * and zeroes the matching words of table 0x804D6A9C. */
void port_TCFigureRiRi_ReleaseAssets(CPUState* ctx) {
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    /* shared RiRi model: release and clear the pointer */
    u32 r3 = g_u32(ctx, G_GLOBAL_FIG_45F8);
    ctx->gpr[3] = r3;
    if (r3) {
        guest_call(ctx, PSO3_TBinModel_Release, r3, 1);
        g_w32(ctx, G_GLOBAL_FIG_45F8, 0);
    }
    /* clear the instance counter */
    g_w32(ctx, G_GLOBAL_FIG_45F4, 0);
    const u32 models = G_FIG_TABLE_6A88;                              /* lis -0x7fb3; addi 0x6a88 */
    const u32 flags = G_FIG_TABLE_6A9C;                               /* lis -0x7fb3; addi 0x6a9c */
    /* five variants: release each model, clear its pointer and its instance count */
    for (u32 i = 0; i < 5; i++) {
        r3 = g_u32(ctx, models + i * 4);
        ctx->gpr[3] = r3;
        if (r3) {
            guest_call(ctx, PSO3_TBinModel_Release, r3, 1);
            g_w32(ctx, models + i * 4, 0);
        }
        g_w32(ctx, flags + i * 4, 0);
    }
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80205828 PSO3_TCFigureRiRi_InitModel (39 instructions). Sets model/motion fields of a figure object: +0xD8 = 0x80472108,
 *  +0xDC from the global at -0x45F8(r13)+0x434, motion id 2 (+0xB8), then copies two fields of the model descriptor chosen by
 *  +0x544 (table 0x804D6A88) into +0x34 and +0xFC. Returns the descriptor pointer (r3). */
void port_TCFigureRiRi_InitModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* set the two model words, then start motion 2 */
    guest_call(ctx, PSO3_TObjMotion_Set_D8, self, G_TCFIGURERIRI_MOTION_DATA /* lis -0x7fb9; addi 0x2108 */);
    guest_call(ctx, PSO3_TObjMotion_Set_DC, self, g_u32(ctx, g_u32(ctx, G_GLOBAL_FIG_45F8) + FIGDATA_MOTION));   /* Set_DC */
    g_w16(ctx, self + FIG_ANIM_STATE, 2);
    guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, (u32)g_s16(ctx, self + FIG_ANIM_STATE));   /* SetMotionImmediate */
    guest_call(ctx, PSO3_TObjMotion_Set16_B8, self, (u32)g_s16(ctx, self + FIG_ANIM_STATE));   /* Set16_B8 */
    /* copy the node and model word of the variant's model descriptor into the figure */
    const u32 table = G_FIG_TABLE_6A88 /* lis -0x7fb3; addi 0x6a88 */;
    u32 desc = g_u32(ctx, table + g_u32(ctx, self + RIRI_VARIANT) * 4);
    desc = g_u32(ctx, desc + FIGDATA_MODELS);
    g_w32(ctx, self + FIG_TREE, g_u32(ctx, desc + FIGDESC_NODE));
    desc = g_u32(ctx, table + g_u32(ctx, self + RIRI_VARIANT) * 4);
    desc = g_u32(ctx, desc + FIGDATA_MODELS);
    g_w32(ctx, self + FIG_MODEL_WORD, g_u32(ctx, desc + FIGDESC_WORD));
    ctx->gpr[4] = table;
    ctx->gpr[3] = desc;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802059DC PSO3_TCFigureRiRi_Ctor (106 instructions). arg r3 = the figure object. Runs the creature-base constructor, sets the
 *  vtable (0x804721F8), type words and sizes, two copies of the position (+0x38) at +0x550 and +0x55C with the Y component raised
 *  by a constant, picks a variant (0..4, field 0x544) and animation index (field 0x1EC) from the card's id (sub-record +6), and
 *  counts the new figure in two counters (small-data -0x45F4 and the table at 0x804D6A9C). Returns the object. */
void port_TCFigureRiRi_Ctor(CPUState* ctx) {
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const double oldF31 = ctx->fpr[31], oldP31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30); (void)sp;
    const u32 self = ctx->gpr[3];
    ctx->gpr[31] = self;
    /* base ctor, then the RiRi vtable */
    guest_call(ctx, PSO3_TCFigureCreatureBase_Ctor, self);
    g_w32(ctx, self + FIG_VTABLE, 0x80470000u + 0x21F8u);  /* lis -0x7fb9; addi 0x21f8 */
    const float f0 = g_f32(ctx, GUEST_R2 - 0x450C);   /* f32 0.0: scale */
    const u32 vtbl = g_u32(ctx, G_VTABLE_PTR_TCFIGURE_RIRI);
    const float lift = g_f32(ctx, GUEST_R2 - 0x44FC);   /* f32 15.0: Y lift of the position copies */
    set_fpr(ctx, 31, lift);
    ctx->gpr[30] = 0; ctx->gpr[29] = 0;
    g_w32(ctx, self, vtbl);
    /* size fields, type word, scale and reach */
    g_w16(ctx, self + FIG_EXTENT_A, 0x19);
    g_w16(ctx, self + FIG_EXTENT_B, 0x25);
    g_w32(ctx, self + RIRI_TYPE_WORD, 0xD);
    g_w32(ctx, self + RIRI_SLOT_OBJ, g_u32(ctx, self + FIG_YAW));
    write_f32(ctx, self + RIRI_SCALE, f0);
    g_w16(ctx, self + FIG_REACH, 0xF);
    g_w32(ctx, self + RIRI_FIELD_548, 0);
    g_w32(ctx, self + RIRI_FIELD_54C, 0);
    /* two copies of the position (+0x38), Y raised by the lift */
    for (u32 i = 0, off = 0; i < 2; ) {
        ctx->gpr[29] = i; ctx->gpr[30] = off;
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + off + RIRI_POS_A, self + FIG_POS);
        const float y = g_f32(ctx, self + off + RIRI_POS_A_Y);
        i++; off += 0xC;
        ctx->gpr[29] = i; ctx->gpr[30] = off;
        write_f32(ctx, self + (off - 0xC) + RIRI_POS_A_Y, (float)(y + lift));
    }
    /* variant and animation from the card id of the card slot */
    const u32 slotObj = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, self, 0xFFFFFFFFu);
    const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, slotObj);
    const s32 cardId = g_s16(ctx, sub + 6);
    u32 variant, anim;
    if (cardId == 0x1D5)      { variant = 3; anim = 0xD; }
    else if (cardId == 0x1FD) { variant = 4; anim = 0x53; }
    else if (cardId == 0x1D4) { variant = 2; anim = 0xE; }
    else if (cardId == 0x65)  { variant = 1; anim = 0xE; }
    else                      { variant = 0; anim = 0xD; }
    g_w32(ctx, self + RIRI_VARIANT, variant);
    guest_call(ctx, PSO3_TCFigureCreatureBase_Set_1EC, self, anim);
    /* count the new figure: global counter and per-variant counter */
    const u32 counter = g_u32(ctx, G_GLOBAL_FIG_45F4);
    g_w32(ctx, G_GLOBAL_FIG_45F4, counter + 1);
    const u32 table = 0x804D0000u + 0x6A9Cu;  /* lis -0x7fb3; addi 0x6a9c */
    const u32 slot = g_u32(ctx, self + RIRI_VARIANT) << 2;
    g_w32(ctx, table + slot, g_u32(ctx, table + slot) + 1);
    ctx->gpr[3] = self;
    ctx->fpr[31] = oldF31; ctx->ps1[31] = (double)(float)oldP31;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/* TCFigureShark fields (named in readability round 3). */
enum {
    SHARK_TAB_COUNTS = 0x48,   /* in SHARK_TABLES: per-variant instance counts (u32 each) */
    SHARK_TAB_MODELS = 0x30,   /* in SHARK_TABLES: per-variant TBinModel pointers */
    SHARK_TAB_GRID1 = 0x18,   /* in SHARK_TABLES: per-variant owned object table 1 */
};

/** 80206128 PSO3_TCFigureShark_Dtor (95 instructions). Destructor of the Shark card figure: vtable, marks the two UI objects at
 *  +0x544/+0x548 for deletion, drops the shared model reference, and when the per-variant (+0x540) instance count reaches zero
 *  releases that variant's model and deletes its two owned objects; then the base dtor and (flag > 0) Heap_Free. Returns the object. */
void port_TCFigureShark_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old25 = ctx->gpr[25], old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29],
              old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    const u32 tab = G_SHARK_TABLES;                                     /* lis -0x7fb3; addi 0x6ab0 */
    ctx->gpr[29] = self;
    ctx->gpr[30] = flag;
    ctx->gpr[31] = tab;
    if (self) {
        g_w32(ctx, self + FIG_VTABLE, VTABLE_TCFigureShark);                        /* vtable; lis -0x7fb9; addi 0x24f0 */
        /* mark both UI objects for deletion and clear the pointers */
        ctx->gpr[28] = 0;
        ctx->gpr[25] = 0;
        ctx->gpr[27] = 0;
        for (u32 i = 0; i < 2; i++) {
            ctx->gpr[26] = SHARK_UI_OBJ + 4 * i;
            ctx->gpr[25] = i;
            ctx->gpr[28] = 4 * i;
            const u32 obj = g_u32(ctx, self + SHARK_UI_OBJ + 4 * i);
            if (obj) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
                g_w32(ctx, self + SHARK_UI_OBJ + 4 * i, 0);
            }
        }
        ctx->gpr[25] = 2;
        ctx->gpr[28] = 8;
        /* drop the shared model reference; release the model when it was the last */
        const u32 shared = g_u32(ctx, G_GLOBAL_SHARK_45CC) - 1;           /* shared-model reference count */
        g_w32(ctx, G_GLOBAL_SHARK_45CC, shared);
        if (shared == 0) {
            const u32 model = g_u32(ctx, G_SHARK_SHARED_MODEL);
            if (model) {
                guest_call(ctx, PSO3_TBinModel_Release, model, 1);
                g_w32(ctx, G_SHARK_SHARED_MODEL, 0);
            }
        }
        /* per-variant instance count; at zero release the variant's model and owned objects */
        const u32 counts = tab + SHARK_TAB_COUNTS;                               /* per-variant instance counts */
        const u32 countSlot = counts + (g_u32(ctx, self + SHARK_VARIANT) << 2);
        const u32 count = g_u32(ctx, countSlot) - 1;
        g_w32(ctx, countSlot, count);
        if (count == 0) {
            u32 slot = tab + SHARK_TAB_MODELS + (g_u32(ctx, self + SHARK_VARIANT) << 2);          /* per-variant model */
            u32 obj = g_u32(ctx, slot);
            if (obj) {
                guest_call(ctx, PSO3_TBinModel_Release, obj, 1);
                slot = tab + SHARK_TAB_MODELS + (g_u32(ctx, self + SHARK_VARIANT) << 2);
                g_w32(ctx, slot, 0);
            }
            slot = tab + SHARK_TAB_GRID1 + (g_u32(ctx, self + SHARK_VARIANT) << 2);              /* per-variant owned object A */
            obj = g_u32(ctx, slot);
            if (obj) {
                guest_call(ctx, PSO3_OwnedPtr_Dtor, obj, 1);
                slot = tab + SHARK_TAB_GRID1 + (g_u32(ctx, self + SHARK_VARIANT) << 2);
                g_w32(ctx, slot, 0);
            }
            slot = tab + (g_u32(ctx, self + SHARK_VARIANT) << 2);                     /* per-variant owned object B */
            obj = g_u32(ctx, slot);
            if (obj) {
                guest_call(ctx, PSO3_OwnedPtr_Dtor, obj, 1);
                slot = tab + (g_u32(ctx, self + SHARK_VARIANT) << 2);
                g_w32(ctx, slot, 0);
            }
        }
        /* base dtor, then free when requested */
        guest_call(ctx, PSO3_TCFigureCreatureBase_Dtor, self, 0);                       /* PSO3_TCFigureCreatureBase_Dtor(self, 0) */
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[25] = old25; ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 80224CD8 PSO3_LayoutElem_SetDrawCallback_Thunk8 (11 instructions). Tail helper: LayoutElem_SetDrawCallback(a, b,
 * callback 0x80222E38, argument = the caller's third argument). */
void port_LayoutElem_SetDrawCallback_Thunk8(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[7] = 0x80220000u;
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, a, b, PSO3_CardText_DrawFormattedInScissorAlt, c);          /* lis -0x7fde; addi 0x2e38 */
    port_frame_leave(ctx, 0x10);
}

/* CardClient fields (named in readability round 3). */
enum {
    PLAYER_RANK_KEY = 0x10,   /* s32 player rank/team key (-1 = unranked) */
};

/** 8022AE80 PSO3_Battle_ApplyEndRatingsAndRecord (162 instructions). At the end of a battle: finds the first player slot
 *  (block flag 4) whose card-client field +0x10 gives the reference value, then (a) in the 0E-scene mode updates every
 *  non-spectating player's rating (stats, delta, win/loss counters +0x1148 / +0x114A, saturating at 0xFFFF), or (b) in
 *  single mode updates the counters of the local slot (-0x5BB8(r13)), reverts the pending delta (-0x43FC) in card battles,
 *  applies the new rating delta, updates the identity rating field and sends the local rating. Finally clears -0x43FC(r13).
 *  Host-side effect: PSO3_Battle_SendLocalRating (network send). Returns whatever the last callee left in r3. */
void port_Battle_ApplyEndRatingsAndRecord(CPUState* ctx) {
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x20);
    /* reference value: field +0x10 of the first flagged player's card client */
    u32 ref = 0;                                           /* r31: field +0x10 of the first flagged client */
    ctx->gpr[31] = 0;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[29] = i;
        const u32 block = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, i);
        if (block != 0 && (g_u32(ctx, block + 8) & 4) != 0) {
            const u32 client = guest_call(ctx, PSO3_CardClient_GetField18C, i);
            if (client != 0) {
                ref = g_u32(ctx, client + PLAYER_RANK_KEY);
                ctx->gpr[31] = ref;
                break;
            }
        }
    }
    /* 0E-scene mode: update the rating of every non-spectating player */
    if (guest_call(ctx, PSO3_Battle_IsScene0EAnd440CIs1) != 0) {
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[30] = i;
            const u32 client = guest_call(ctx, PSO3_CardClient_GetField18C, i);
            ctx->gpr[29] = client;
            if (client == 0 || g_u32(ctx, client + PLAYER_RANK_KEY) == 0xFFFFFFFFu) continue;
            const u32 block = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, i);
            if ((s8)g_u8(ctx, block + 7) != 0) continue;
            const u32 stats = guest_call(ctx, PSO3_GetBattleStats, i);
            ctx->gpr[28] = stats;
            const u32 delta = guest_call(ctx, PSO3_RatingDelta_Calculate, i);
            guest_call(ctx, PSO3_Rating_Update, stats, delta);
            const u32 data = guest_call(ctx, PSO3_GetCurrentGameData, i);
            if (data == 0) continue;
            if (g_u32(ctx, client + PLAYER_RANK_KEY) == ref) h136_g2_bump16(ctx, data + ONLREC_WINS);
            else h136_g2_bump16(ctx, data + ONLREC_LOSSES);
        }
        g_w32(ctx, G_BATTLE_PENDING_RATING_DELTA, 0);
    } else if (g_s32(ctx, G_GAME_HUD_SEAT) >= 0 && g_s32(ctx, G_GAME_HUD_SEAT) < 4) {   /* single mode: local slot in range */
        /* win/loss counter of the local slot */
        const s32 slot = g_s32(ctx, G_GAME_HUD_SEAT);
        const u32 client = guest_call(ctx, PSO3_CardClient_GetField18C, (u32)slot);
        ctx->gpr[30] = client;
        const u32 data = guest_call(ctx, PSO3_GetCurrentGameData, 0xFFFFu);
        if (client != 0 && data != 0) {
            if (g_u32(ctx, client + PLAYER_RANK_KEY) == ref) h136_g2_bump16(ctx, data + ONLREC_WINS);
            else h136_g2_bump16(ctx, data + ONLREC_LOSSES);
        }
        /* rating of the local player: revert the pending delta in card battles, then apply the new one */
        const u32 stats0 = guest_call(ctx, PSO3_GetBattleStats, 0);              /* PSO3_GetBattleStats(0) */
        ctx->gpr[30] = stats0;
        const u32 block = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, g_u32(ctx, G_GAME_HUD_SEAT));   /* GetPlayerBlock38 */
        if (stats0 != 0 && (s8)g_u8(ctx, block + 7) == 0) {
            const u32 stats = guest_call(ctx, PSO3_GetBattleStats, 0);           /* PSO3_GetBattleStats(0) */
            ctx->gpr[28] = stats;
            if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
                const u32 pending = g_u32(ctx, G_BATTLE_PENDING_RATING_DELTA);
                guest_call(ctx, PSO3_Rating_Update, stats, 0u - pending);       /* PSO3_Rating_Update: undo pending delta */
                g_w32(ctx, G_BATTLE_PENDING_RATING_DELTA, 0);
                u32 x = (guest_call(ctx, PSO3_Global_GetHalf1150) & 0xFFFFu) - 1;
                const u32 neg = 0u - x;
                u32 mask = (neg & ~x);
                mask = (u32)((s32)mask >> 31);
                x &= mask;                                               /* max(value - 1, 0) as the original computes it */
                guest_call(ctx, PSO3_Global_SetHalf1150, x & 0xFFFFu);
            }
            const u32 delta = guest_call(ctx, PSO3_RatingDelta_Calculate, g_u32(ctx, G_GAME_HUD_SEAT));   /* RatingDelta_Calculate */
            guest_call(ctx, PSO3_Rating_Update, stats, delta);
            if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) guest_call(ctx, PSO3_Identity_UpdateRatingField);
        }
        /* send the local rating and clear the pending delta */
        guest_call(ctx, PSO3_Battle_SendLocalRating);                      /* PSO3_Battle_SendLocalRating (network send) */
        g_w32(ctx, G_BATTLE_PENDING_RATING_DELTA, 0);
    }
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8022CA8C PSO3_Battle_AllocSeqId_Thunk (27 instructions). args r3 = object (16-bit at +0x1C is sent), r4, r5 = two 16-bit
 *  values. Builds a battle packet (type 0x0F) with a freshly allocated sequence id and SENDS it. Returns the sequence id. */
void port_Battle_AllocSeqId_Thunk(CPUState* ctx) {
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40); (void)sp;
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    ctx->gpr[28] = self; ctx->gpr[29] = arg4; ctx->gpr[30] = arg5;
    /* build the packet on the stack: header, fresh sequence id, the 16-bit fields */
    guest_call(ctx, PSO3_Stub_Nop_AC, self);
    guest_call(ctx, PSO3_Packet_Init_Thunk, sp + 8);
    const u32 seq = guest_call(ctx, PSO3_Battle_AllocSeqId4430);
    ctx->gpr[31] = seq;
    g_w32(ctx, sp + 0x10, seq);
    const u32 field = g_u16(ctx, self + 0x1C);
    g_w16(ctx, sp + 0x18, field);
    g_w16(ctx, sp + 0x1A, arg4);
    g_w16(ctx, sp + 0x1E, arg5);
    g_w16(ctx, sp + 0x1C, 0xF);
    /* send it */
    ctx->gpr[4] = (u32)g_s16(ctx, self + 0x1C);
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt11_Send, sp + 8, ctx->gpr[4]);
    ctx->gpr[3] = seq;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/** 80234088 PSO3_CardMode03_LupusSilva2_End (16 instructions). Ends the Lupus Silva 2 card mode: stops all ADX streams, releases
 *  the info-display and card-window textures, destroys the battle HUD, runs the current scene sub-object's destroy-chain call,
 *  then runs the init table at 0x8047AB00 (0x40 bytes) in reverse. Sound (ADX stop) is the only host-side effect. */
void port_CardMode03_LupusSilva2_End(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* stop sound, release textures, destroy the HUD, then run the init table in reverse */
    guest_call(ctx, PSO3_Adx_StopAll);
    guest_call(ctx, PSO3_Tex_ReleaseInfoDsp);
    guest_call(ctx, PSO3_Tex_ReleaseCardWindow);
    guest_call(ctx, PSO3_BattleHud_Destroy);
    guest_call(ctx, PSO3_Scene_CurrentSub_Call4adbc);
    ctx->gpr[3] = guest_call(ctx, PSO3_InitTable_RunReverse, G_PTR_CARD_MODULE_WEAPON_RANDOM_START_AB00, 0x40 /* table size in bytes */);   /* PSO3_InitTable_RunReverse; lis -0x7fb8; addi -0x5500 */
    port_frame_leave(ctx, 0x10);
}

/** 802340C8 PSO3_CardMode03_LupusSilva2_Start (102 instructions). Scene start of the Lupus Silva 2 card-battle mode: debug log
 *  lines, init table, card-window and info-display textures, battle HUD; unless the scene init is aborted creates the game object
 *  (TCGame, 0x178 bytes) and the window controllers (0x1C and 0xEC bytes), applies the default window presets 0..3, loads fog and
 *  light, spawns the rain controller and five CFigureEvents. Returns the last callee's r3 (the abort flag if it aborted). */
void port_CardMode03_LupusSilva2_Start(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    h136_g5_lupus_body(ctx);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802342A0 PSO3_CardMode04_MolaeVenti_Start (71 instructions). Scene start of the Molae Venti card mode: logs each
 * stage, runs the 0x48-byte init table, loads the card-window and info-display textures, creates the battle HUD and
 * (unless the scene init was aborted) the TCGame, window controllers and four default window presets, then the fog
 * and light setup. Returns the last callee's r3 (or 1 when aborted). Host effects: OSReport log lines. */
void port_CardMode04_MolaeVenti_Start(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* log, run the init table, load textures, create the HUD */
    guest_call(ctx, PSO3_DebugLog_FileLine, G_STR_MAP_SET_CARD_BATTLE_TOP_A4B8);                   /* DebugLog_FileLine; lis -0x7fbe; addi -0x5b48 */
    guest_call(ctx, PSO3_InitTable_RunForward, G_PTR_CARD_MODULE_WEAPON_RANDOM_START_AB40, 0x48);             /* InitTable_RunForward; lis -0x7fb8; addi -0x54c0 */
    guest_call(ctx, PSO3_DebugLog_FileLine, G_STR_MAP_SET_CARD_BATTLE_AFTER_TABLE_A4D0);                   /* lis -0x7fbe; addi -0x5b30 */
    guest_call(ctx, PSO3_Scene_CurrentSub_Call4ae38);
    guest_call(ctx, PSO3_DebugLog_FileLine, G_STR_MAP_SET_CARD_BATTLE_AFTER_ENEMY_A4F0);                   /* lis -0x7fbe; addi -0x5b10 */
    guest_call(ctx, PSO3_DebugLog_FileLine, G_STR_MAP_SET_CARD_BATTLE_AFTER_ITEM_A510);                   /* lis -0x7fbe; addi -0x5af0 */
    guest_call(ctx, PSO3_Tex_LoadCardWindow);
    guest_call(ctx, PSO3_DebugLog_FileLine, G_STR_MAP_SET_CARD_BATTLE_AFTER_WINDOW_A52C);                   /* lis -0x7fbe; addi -0x5ad4 */
    guest_call(ctx, PSO3_Tex_LoadInfoDsp);
    guest_call(ctx, PSO3_DebugLog_FileLine, G_STR_MAP_SET_CARD_BATTLE_AFTER_DSP_A54C);                   /* lis -0x7fbe; addi -0x5ab4 */
    guest_call(ctx, PSO3_BattleHud_Create);
    if (guest_call(ctx, PSO3_SceneInit_IsAborted) == 0) {
        /* game object (TCGame, 0x178 bytes) */
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x178);
        if (obj) guest_call(ctx, PSO3_TCGame_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR));
        if (guest_call(ctx, PSO3_SceneInit_IsAborted) == 0) {
            /* window controllers (0x1C and 0xEC bytes) */
            obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
            if (obj) guest_call(ctx, PSO3_TWindowCtrlMain_Ctor, obj);
            obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xEC);
            if (obj) guest_call(ctx, PSO3_TWindowCtrl_Ctor, obj, g_u32(ctx, G_WINDOWCTRL_OWNER));
            /* default window presets 0..3 */
            for (u32 i = 0; i <= 3; i++) {
                ctx->gpr[31] = i;
                guest_call(ctx, PSO3_Window_ApplyDefaultPreset, i);
            }
            ctx->gpr[31] = 4;
            guest_call(ctx, PSO3_DebugLog_FileLine, G_STR_MAP_SET_CARD_BATTLE_AFTER_ALL_A568);           /* lis -0x7fbe; addi -0x5a98 */
            /* fog and light setup */
            guest_call(ctx, PSO3_Fog_LoadTable);
            guest_call(ctx, PSO3_Fog_InitForScene);
            guest_call(ctx, PSO3_Nop_8002e7b8);
            guest_call(ctx, PSO3_Light_ApplySceneEntry);
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8023A330 PSO3_Assist_ApplyImmediateEffect (465 instructions). Applies the immediate effect of the
 *  assist card of player-state `r3` (`r4` = the opposing state, may be 0): resolves the assist code
 *  and dispatches through a 68-entry jump table (codes 4..71); returns whatever the last step left in r3. */
void port_Assist_ApplyImmediateEffect(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[3] = h136_g1_apply(ctx, self, arg4);
    port_frame_leave(ctx, 0x20);
}

/** 8023ACBC PSO3_Player_ReleaseControlledCard (54 instructions). Clears the controlled-card handle (+0xCC = -1),
 * releases its slot in the owner's deck (slot index via the handle at +0x6E, which is then -1), resets +0x70 = -1 and
 * +0xC8 = 0, publishes this player's state, refreshes the assist codes, recomputes the assist flags of all four
 * player sessions (re-publishing any whose flags changed) and finally destroys the story card. Host effects:
 * PublishState / DestroyStoryCardAndPublish send battle packets. */
void port_Player_ReleaseControlledCard(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    /* clear the controlled-card handle and release its slot in the owner's deck */
    g_w16(ctx, self + PLAYER_CONTROLLED, 0xFFFF);
    const u32 playerIdx = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (u32)g_s16(ctx, self + PLAYER_HANDLE_6E));   /* CardHandle_GetPlayerIndex */
    u32 session = guest_call(ctx, PSO3_Ctx_GetPlayerSession_80240D4C, g_u32(ctx, self + SESSION_SERVER), (u32)(s32)(s16)playerIdx);  /* Ctx_GetPlayerSession */
    if (session) {
        const u32 deck = guest_call(ctx, PSO3_Player_GetDeck, session);                          /* Player_GetDeck */
        guest_call(ctx, PSO3_CardHandle_GetSlotIndex_ThunkB, deck, (u32)g_s16(ctx, self + PLAYER_HANDLE_6E));                /* CardHandle_GetSlotIndex_ThunkB */
        g_w16(ctx, self + PLAYER_HANDLE_6E, 0xFFFF);
    }
    /* reset the remaining fields and publish this player's state */
    g_w16(ctx, self + PLAYER_FIELD_70, 0xFFFF);
    g_w8(ctx, self + SESSION_TURN_TIMER, 0);
    guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);                                               /* Player_PublishState */
    guest_call(ctx, PSO3_AssistMgr_RefreshCodes_802696F4, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_ASSISTS));        /* AssistMgr_RefreshCodes */
    /* recompute the assist flags of all four sessions; re-publish those that changed */
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[31] = i;
        session = guest_call(ctx, PSO3_Ctx_GetPlayerSession_80240D4C, g_u32(ctx, self + SESSION_SERVER), i);
        ctx->gpr[30] = session;
        if (session) {
            const u32 before = g_u32(ctx, session + PLAYER_ASSIST_FLAGS);
            ctx->gpr[29] = before;
            guest_call(ctx, PSO3_Player_RecomputeAssistFlags, session);                                       /* Player_RecomputeAssistFlags */
            if (before != g_u32(ctx, session + PLAYER_ASSIST_FLAGS)) guest_call(ctx, PSO3_Player_PublishState_8023BD98, session, 0);
        }
    }
    /* finally destroy the story card */
    guest_call(ctx, PSO3_Battle_DestroyStoryCardAndPublish, g_u32(ctx, self + SESSION_SERVER));    /* Battle_DestroyStoryCardAndPublish */
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8023E0F4 PSO3_Battle_BroadcastRulesIfChanged (16 instructions). Sets the battle state byte +0x38 = 4, sends all
 * player summaries, then CardServer_BroadcastRulesIfChanged(self, 0). Host effects: network packets. */
void port_Battle_BroadcastRulesIfChanged(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* mark the state, send all player summaries, broadcast the rules if they changed */
    g_w8(ctx, self + BATTLE_STATE, 4);
    guest_call(ctx, PSO3_Battle_SendAllPlayerSummaries_8023E610, self);
    guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8023FF1C PSO3_Battle_CanLocalControl_Thunk (18 instructions). arg r3 = object. If Battle_CanLocalControl() says yes and the
 *  object's byte at +0x38 is 4, sets the word at +0x1C to 1. Returns the CanLocalControl result. */
void port_Battle_CanLocalControl_Thunk(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 self = ctx->gpr[3];
    ctx->gpr[31] = self;
    /* when local control is allowed and the state byte is 4, set the flag word */
    if (guest_call(ctx, PSO3_Battle_CanLocalControl, self) != 0 && g_u8(ctx, self + BATTLE_STATE) == 4) g_w32(ctx, self + BATTLE_FLAG_1C, 1);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80257910 PSO3_Board_IsValidSquare_Thunk2 (32 instructions). Takes a board (arg3) and a square record (arg4). A record whose
 *  halfword +0 is -1 is empty: returns 0. Otherwise, if the square (signed bytes +8/+9) is valid on the board, clears flag bits in
 *  that card-status cell (CardStatus_ClearFlagBits), then resets the record to its sentinel state; returns 1. */
void port_Board_IsValidSquare_Thunk2(CPUState* ctx) {
    const u32 board = ctx->gpr[3], rec = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = rec;
    ctx->gpr[30] = board;
    /* empty record (-1): nothing to do */
    if (g_s16(ctx, rec + 0) == -1) {
        ctx->gpr[3] = 0;
    } else {
        /* clear the flag bits of the record's square when it is valid, then reset the record */
        const u32 x = (u32)g_s8(ctx, rec + 8), y = (u32)g_s8(ctx, rec + 9);
        if (guest_call(ctx, PSO3_Board_IsValidSquare_Thunk, board, x, y) != 0) {        /* PSO3_Board_IsValidSquare_Thunk(board, x, y) */
            const u32 cells = g_u32(ctx, board + BATTLE_BOARD_FLAGS);
            guest_call(ctx, PSO3_CardStatus_ClearFlagBits, cells, x, y);               /* PSO3_CardStatus_ClearFlagBits(cells, x, y) */
        }
        guest_call(ctx, PSO3_Record_InitSentinels_8022EEF8, rec);                           /* PSO3_Record_InitSentinels(rec) */
        ctx->gpr[3] = 1;
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80260248 PSO3_ByteSwap16At2And32Alt55 (13 instructions). Byte-swaps the halfword at +2 and the word at +0x10 of the record
 *  in place (PSO3_ByteSwap16AtPlus2, PSO3_ByteSwap32InPlace). r3 is left as the callee left it (record + 0x10). */
void port_ByteSwap16At2And32Alt55(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* swap the halfword at +2, then the word at +0x10 */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    ctx->gpr[3] = guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x10);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
