/* select.c - counting and collecting cards on the board for ability targets and conditions (see port.h for the rules of a port, layout.h for the offsets).
 *
 * "The board" is, for each of the four seats that has a player: that player's Story Character
 * and the up to eight cards it has set. The collectors write card pointers to a list and return
 * how many. Each function walks the seats in order; whether the Story Character comes before or
 * after the eight cards (or not at all) differs per function and is kept as in the original. */
#include "port.h"
#include "layout.h"

/* constants of the board and the card records used below */
#define BOARD_SEATS 4           /* seats (players) on the board */
#define SET_CARD_SLOTS 8        /* set cards a seat can hold (the Story Character is separate) */
#define CARDS_PER_SEAT 9        /* the set cards plus the Story Character */
#define RECORD_TYPE_CREATURE 3  /* record type 3 = a creature card (2 is an item, 0/1 Story Characters) */
#define BOARD_RANGE_DATA 0x20   /* offset in the board object of the data PSO3_Board_BuildRangeMask reads */
#define SIDE_ANY 0xFFFFFFFFu    /* side argument -1: cards of either side */
/* range ids for PSO3_Range_ResolveRangeId (meaning of each not known; named by value) */
#define RANGE_ID_D9 0xD9        /* the range of most "cards near the base card" modes */
#define RANGE_ID_9C 0x9C
#define RANGE_ID_ED 0xED        /* used by the post-pass filter */
/* Stack-frame slots of port_CardAbility_ResolveTargets (frame 0x670) that port_resolve_mode reaches from `pose`. */
enum { RT_FRAME_POSE = 0x08, RT_FRAME_COUNT = 0x0C };
/* Range mask / id list slots of the range modes. */
enum { RT_M03_MASK = 0x5D4, RT_M03_IDS = 0x58C, RT_M09_MASK = 0x538, RT_M09_IDS = 0x4F0,
       RT_M26_MASK = 0x190, RT_M26_IDS = 0x148, RT_M29_MASK = 0x58, RT_M29_IDS = 0x10,
       RT_M2E_MASK = 0x364, RT_M2E_IDS = 0x31C, RT_M31_MASK = 0xF4, RT_M31_IDS = 0xAC };
/* Frame slots of port_Select_KeepInRange (frame 0xD0). */
enum { KIR_IN_RANGE = 0x08, KIR_MASK = 0x50 };


static u32 session_at(CPUState* ctx, u32 rules, s32 seat) {
    return guest_call(ctx, PSO3_Ctx_GetPlayerSession, g_u32(ctx, rules + RULES_SERVER), (u32)seat);
}

static void add(CPUState* ctx, u32 out, s32* n, u32 card) {
    g_w32(ctx, out + (u32)*n * 4, card);
    (*n)++;
}

/* PSO3_Board_CountSameCardId(rules, card number, except this instance) (original: 0x8024D16C):
 * how many set cards (Story Characters are not looked at) are copies of that card. */
void port_Board_CountSameCardId(CPUState* ctx) {
    const u32 rules = ctx->gpr[3];
    const s32 number = (int16_t)ctx->gpr[4], except = (int16_t)ctx->gpr[5];
    s32 count = 0;
    port_frame_enter(ctx, 0x30);
    for (s32 seat = 0; seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        for (u32 i = 0; i < SET_CARD_SLOTS; i++) {
            u32 card = guest_call(ctx, PSO3_Session_GetCardAt, session, i);
            if (!card) continue;
            if (except == (int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, card)) continue;
            if (number == g_s32(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card))) count++;
        }
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = (u32)count;
}

/* PSO3_Board_MaxChannelValue(rules, out count or 0) (original: 0x8024D218): the largest attack
 * power waiting on any card of the board (0 if none), and how many cards have some waiting. */
void port_Board_MaxIncomingPower(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out_count = ctx->gpr[4];
    s32 max = 0, count = 0;
    port_frame_enter(ctx, 0x30);
    for (s32 seat = 0; seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        for (s32 i = -1; i < SET_CARD_SLOTS; i++) {
            u32 card = i < 0 ? guest_call(ctx, PSO3_Session_GetStoryCharacter, session)
                             : guest_call(ctx, PSO3_Session_GetCardAt, session, (u32)i);
            if (!card) continue;
            s32 power = g_s8(ctx, card + CARD_INCOMING_POWER);
            if (max < power) max = power;
            if (power > 0) count++;
        }
    }
    if (out_count) g_w32(ctx, out_count, (u32)count);
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = (u32)max;
}

/* one list of played cards: how many of them have an ability with this effect */
static s32 count_effect_in(CPUState* ctx, u32 rules, u32 ids, s32 n, u32 effect, s32 except) {
    s32 count = 0;
    for (s32 i = 0; i < n; i++) {
        s32 id = g_s16(ctx, ids + (u32)i * 2);
        if (id == except) continue;
        u32 record = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, g_u32(ctx, rules + RULES_SERVER), (u32)id);
        if (!record) continue;
        for (u32 k = 0; k < 3; k++) {
            u32 e = g_u8(ctx, record + RECORD_ABILITIES + k * 0x20 + ABILITY_EFFECT);
            if (e == 0) break;
            if (e == effect) {
                count++;
                break;
            }
        }
    }
    return count;
}

/* PSO3_CardCount_AttachedByAbilityOpcode(rules, card or 0, effect, except this instance)
 * (original: 0x8024D3B8): how many of the action cards and defense cards this card has played
 * carry an ability with that effect. */
void port_Card_CountPlayedWithEffect(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4], effect = ctx->gpr[5];
    const s32 except = (int16_t)ctx->gpr[6];
    s32 count = 0;
    port_frame_enter(ctx, 0x30);
    if (card) {
        count += count_effect_in(ctx, rules, card + ATK_ACTION_CARDS, g_s8(ctx, card + ATK_ACTION_COUNT), effect, except);
        count += count_effect_in(ctx, rules, card + CARD_DEF_CARD_ID, g_s8(ctx, card + CARD_DEF_COUNT), effect, except);
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = (u32)count;
}

/* PSO3_Board_CountMatchingAllPlayers(rules, effect, except this instance) (original:
 * 0x8024D308): the same count over the whole board. */
void port_Board_CountPlayedWithEffect(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], effect = ctx->gpr[4], except = ctx->gpr[5];
    s32 count = 0;
    port_frame_enter(ctx, 0x30);
    for (s32 seat = 0; seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        for (s32 i = -1; i < SET_CARD_SLOTS; i++) {
            u32 card = i < 0 ? guest_call(ctx, PSO3_Session_GetStoryCharacter, session)
                             : guest_call(ctx, PSO3_Session_GetCardAt, session, (u32)i);
            count += (s32)guest_call(ctx, PSO3_CardCount_AttachedByAbilityOpcode, rules, card, effect, except);
        }
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = (u32)count;
}

/* PSO3_CardAbility_SelectAllBoardCards(rules, out) (original: 0x8024D4F0): every set card
 * (no Story Characters). */
void port_Select_AllSetCards(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[4];
    s32 n = 0;
    port_frame_enter(ctx, 0x30);
    for (s32 seat = 0; seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        for (u32 i = 0; i < SET_CARD_SLOTS; i++) {
            u32 card = guest_call(ctx, PSO3_Session_GetCardAt, session, i);
            if (card) add(ctx, out, &n, card);
        }
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = (u32)n;
}

/* PSO3_CardAbility_SelectDamagedThisAttack(rules, out or 0, total or 0, hits or 0) (original:
 * 0x8024D57C): the cards whose last hit did damage. The damage is added to *total and the
 * number of such cards to *hits; the return value counts only what went into the list. */
void port_Select_DamagedByLastHit(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[4], total = ctx->gpr[5], out_hits = ctx->gpr[6];
    s32 n = 0, hits = 0;
    port_frame_enter(ctx, 0x40);
    for (s32 seat = 0; seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        for (s32 i = -1; i < SET_CARD_SLOTS; i++) {
            u32 card = i < 0 ? guest_call(ctx, PSO3_Session_GetStoryCharacter, session)
                             : guest_call(ctx, PSO3_Session_GetCardAt, session, (u32)i);
            if (!card) continue;
            s32 damage = g_s16(ctx, card + CARD_LAST_DAMAGE);
            if (damage <= 0) continue;
            if (total) g_w32(ctx, total, g_u32(ctx, total) + (u32)damage);
            if (out) add(ctx, out, &n, card);
            hits++;
        }
    }
    if (out_hits) g_w32(ctx, out_hits, g_u32(ctx, out_hits) + (u32)hits);
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = (u32)n;
}

/* PSO3_CardAbility_SelectByHPRange(rules, lowest, highest, out) (original: 0x8024D6A0) */
void port_Select_ByHPRange(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[6];
    const s32 lowest = (s32)ctx->gpr[4], highest = (s32)ctx->gpr[5];
    s32 n = 0;
    port_frame_enter(ctx, 0x40);
    for (s32 seat = 0; seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        for (s32 i = -1; i < SET_CARD_SLOTS; i++) {
            u32 card = i < 0 ? guest_call(ctx, PSO3_Session_GetStoryCharacter, session)
                             : guest_call(ctx, PSO3_Session_GetCardAt, session, (u32)i);
            if (!card) continue;
            if ((s32)guest_call(ctx, PSO3_Card_GetHP, card) > highest) continue;
            if ((s32)guest_call(ctx, PSO3_Card_GetHP, card) < lowest) continue;
            add(ctx, out, &n, card);
        }
    }
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = (u32)n;
}

/* the eight set cards, then the Story Character */
static u32 card_then_sc(CPUState* ctx, u32 session, s32 i) {
    return i < SET_CARD_SLOTS ? guest_call(ctx, PSO3_Session_GetCardAt, session, (u32)i)
                 : guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
}

static void select_by_pass_through(CPUState* ctx, int wanted) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[4];
    s32 n = 0;
    port_frame_enter(ctx, 0x30);
    for (s32 seat = 0; seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        for (s32 i = 0; i < CARDS_PER_SEAT; i++) {
            u32 card = card_then_sc(ctx, session, i);
            if (!card) continue;
            u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
            u32 has = guest_call(ctx, PSO3_Card_HasPassThroughEffect, g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_COND_CTX), inst);
            if ((has != 0) == wanted) add(ctx, out, &n, card);
        }
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = (u32)n;
}

/* PSO3_CardAbility_SelectCardsWithoutPassThrough(rules, out) (original: 0x8024D78C) */
void port_Select_WithoutPassThrough(CPUState* ctx) { select_by_pass_through(ctx, 0); }

/* PSO3_CardAbility_SelectCardsWithPassThrough(rules, out) (original: 0x8024D874) */
void port_Select_WithPassThrough(CPUState* ctx) { select_by_pass_through(ctx, 1); }

/* PSO3_CardAbility_SelectByStatusEffect(rules, status wanted or -1 for any card, status
 * refused or 0, out, assist wanted, assist refused) (original: 0x8024D95C): the cards that have
 * the wanted status - or whose player is under the wanted assist (0x4C = any assist) - and
 * have neither the refused status nor the refused assist.
 * ORIGINAL BUG, kept: the "assist wanted" test only runs when "assist refused" is not 0. */
void port_Select_ByStatus(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[6];
    const s32 wanted = (s32)ctx->gpr[4], refused = (s32)ctx->gpr[5];
    const s32 assist_wanted = (s32)ctx->gpr[7], assist_refused = (s32)ctx->gpr[8];
    s32 n = 0;
    port_frame_enter(ctx, 0x50);
    for (s32 seat = 0; seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        for (s32 i = 0; i < CARDS_PER_SEAT; i++) {
            u32 card = card_then_sc(ctx, session, i);
            if (!card) continue;
            int has = 0, has_refused = 0;
            for (u32 s = 0; s < 9; s++) {
                s32 status = g_s8(ctx, card + CARD_STATUS + s * 0x10 + SLOT_OPCODE);
                if (status == wanted || wanted == -1) has = 1;
                if (status == refused && refused != 0) has_refused = 1;
            }
            u32 assists = g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_ASSISTS);
            s32 count = (s32)guest_call(ctx, PSO3_AssistList_Rebuild, assists, (u32)seat);
            for (s32 a = 0; a < count; a++) {
                assists = g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_ASSISTS);
                s32 code = (s32)guest_call(ctx, PSO3_AssistList_GetEffectCodeAt, assists, (u32)a);
                if (assist_refused != 0 && (assist_wanted == 0x4C || assist_wanted == code)) has = 1;
                if (assist_refused != 0 && assist_refused == code) has_refused = 1;
            }
            if (has && !has_refused) add(ctx, out, &n, card);
        }
    }
    port_frame_leave(ctx, 0x50);
    ctx->gpr[3] = (u32)n;
}

/* PSO3_CardAbility_SelectWoundedCards(rules, amount, out) (original: 0x8024DBAC): the cards
 * that are at least `amount` HP below their maximum. */
void port_Select_Wounded(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[5];
    const u32 amount = ctx->gpr[4];
    s32 n = 0;
    port_frame_enter(ctx, 0x40);
    for (s32 seat = 0; seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        for (s32 i = 0; i < CARDS_PER_SEAT; i++) {
            u32 card = card_then_sc(ctx, session, i);
            if (!card) continue;
            s32 max_hp = (s32)guest_call(ctx, PSO3_Card_GetMaxHP, card);
            s32 hp = (s32)guest_call(ctx, PSO3_Card_GetHP, card);
            if ((s32)(amount + (u32)hp) <= max_hp) add(ctx, out, &n, card);
        }
    }
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = (u32)n;
}

/* PSO3_CardAbility_SelectAlliedCreatures(rules, player, out) (original: 0x8024DC98): the set
 * cards of that player's whole team (no Story Characters). */
void port_Select_TeamSetCards(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[5];
    s32 n = 0;
    port_frame_enter(ctx, 0x30);
    const u32 me = session_at(ctx, rules, (int16_t)ctx->gpr[4]);
    for (s32 seat = 0; me && seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex, session);
        if (guest_call(ctx, PSO3_Session_GetTeamIndex, me) != team) continue;
        for (u32 i = 0; i < SET_CARD_SLOTS; i++) {
            u32 card = guest_call(ctx, PSO3_Session_GetCardAt, session, i);
            if (card) add(ctx, out, &n, card);
        }
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = (u32)n;
}

/* PSO3_CardAbility_SelectTeamCards(rules, player, out, own team) (original: 0x8024DD58): every
 * card (Story Characters first) of that player's team, or - with own team = 0 - of the other
 * team. A player without a team is in neither. */
void port_Select_TeamCards(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[5], own_team = ctx->gpr[6];
    s32 n = 0;
    port_frame_enter(ctx, 0x30);
    const u32 me = session_at(ctx, rules, (int16_t)ctx->gpr[4]);
    for (s32 seat = 0; me && seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        if (own_team) {
            u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex, session);
            if (guest_call(ctx, PSO3_Session_GetTeamIndex, me) != team) continue;
        } else {
            if (guest_call(ctx, PSO3_Session_GetTeamIndex, session) == 0xFFFFFFFFu) continue;
            u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex, session);
            if (guest_call(ctx, PSO3_Session_GetTeamIndex, me) == team) continue;
        }
        for (s32 i = -1; i < SET_CARD_SLOTS; i++) {
            u32 card = i < 0 ? guest_call(ctx, PSO3_Session_GetStoryCharacter, session)
                             : guest_call(ctx, PSO3_Session_GetCardAt, session, (u32)i);
            if (card) add(ctx, out, &n, card);
        }
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = (u32)n;
}

/* PSO3_CardAbility_SelectBySpecies(rules, species, out, side or -1, not the destroyed)
 * (original: 0x8024DE74): Story Characters first. */
void port_Select_BySpecies(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[5], alive_only = ctx->gpr[7];
    const s32 species = (int16_t)ctx->gpr[4], side = (s32)ctx->gpr[6];
    s32 n = 0;
    port_frame_enter(ctx, 0x40);
    for (s32 seat = 0; seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        for (s32 i = -1; i < SET_CARD_SLOTS; i++) {
            u32 card = i < 0 ? guest_call(ctx, PSO3_Session_GetStoryCharacter, session)
                             : guest_call(ctx, PSO3_Session_GetCardAt, session, (u32)i);
            if (!card) continue;
            if (alive_only && (g_u32(ctx, card + CARD_FLAGS) & CARD_FLAG_DESTROYED)) continue;
            if (species != g_s16(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_SPECIES)) continue;
            if (side != -1 && side != (s32)guest_call(ctx, PSO3_Card_GetSide, card)) continue;
            add(ctx, out, &n, card);
        }
    }
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = (u32)n;
}

/* PSO3_CardAbility_SelectSCsBySpecies(rules, species, out) (original: 0x8024DFB4) */
void port_Select_StoryCharactersBySpecies(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[5];
    const s32 species = (int16_t)ctx->gpr[4];
    s32 n = 0;
    port_frame_enter(ctx, 0x30);
    for (s32 seat = 0; seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
        if (!sc) continue;
        if (species == g_s16(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, sc) + RECORD_SPECIES)) add(ctx, out, &n, sc);
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = (u32)n;
}

/* PSO3_CardAbility_SelectPlayerSC(rules, player, out) (original: 0x8024E03C): that player's
 * Story Character. A seated player always counts as one entry, even if the pointer is 0. */
void port_Select_PlayerStoryCharacter(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[5];
    u32 n = 0;
    port_frame_enter(ctx, 0x10);
    u32 session = session_at(ctx, rules, (int16_t)ctx->gpr[4]);
    if (session) {
        g_w32(ctx, out, guest_call(ctx, PSO3_Session_GetStoryCharacter, session));
        n = 1;
    }
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = n;
}

/* the card an action record is about: its source, or for a defense record the attacker */
static u32 action_card(CPUState* ctx, u32 rules, u32 action) {
    s32 inst = g_s16(ctx, action + ACTION_SOURCE);
    if (inst == -1) inst = g_s16(ctx, action + ACTION_FIELD_62);
    return guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, rules + RULES_SERVER), (u32)inst);
}

/* PSO3_CardAbility_SelectTargetIfActionOrAssist(rules, action record, out) (original:
 * 0x8024E090): the action's card, if its record type is 2 or 3 (2 is an item; 3 is taken to be
 * a creature - not checked against the card list). The name in the list does not fit. */
void port_Select_ActionCardIfType2or3(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], action = ctx->gpr[4], out = ctx->gpr[5];
    u32 n = 0;
    port_frame_enter(ctx, 0x20);
    u32 card = action_card(ctx, rules, action);
    if (card) {
        s32 type = g_s8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_TYPE);
        if (type == RECORD_TYPE_ITEM || type == RECORD_TYPE_CREATURE) {
            g_w32(ctx, out, card);
            n = 1;
        }
    }
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = n;
}

/* PSO3_CardAbility_SelectTargetPlusOwnerSC(rules, action record, out) (original: 0x8024E110):
 * the action's card; an item brings the Story Character that holds it along, in front. */
void port_Select_ActionCardWithHolder(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], action = ctx->gpr[4], out = ctx->gpr[5];
    s32 n = 0;
    port_frame_enter(ctx, 0x20);
    u32 card = action_card(ctx, rules, action);
    if (card) {
        s32 type = g_s8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_TYPE);
        if (type == RECORD_TYPE_ITEM) {
            u32 session = guest_call(ctx, PSO3_Card_GetSession, card);
            if (session) add(ctx, out, &n, guest_call(ctx, PSO3_Session_GetStoryCharacter, session));
            add(ctx, out, &n, card);
        } else if (type >= 0 && type < 4) {
            add(ctx, out, &n, card);
        }
    }
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = (u32)n;
}

/* PSO3_CardAbility_SelectByCostRange(rules, lowest, highest, out) (original: 0x8024E1CC): set
 * cards only. */
void port_Select_ByCostRange(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[6];
    const s32 lowest = (s32)ctx->gpr[4], highest = (s32)ctx->gpr[5];
    s32 n = 0;
    port_frame_enter(ctx, 0x30);
    for (s32 seat = 0; seat < BOARD_SEATS; seat++) {
        u32 session = session_at(ctx, rules, seat);
        if (!session) continue;
        for (u32 i = 0; i < SET_CARD_SLOTS; i++) {
            u32 card = guest_call(ctx, PSO3_Session_GetCardAt, session, i);
            if (!card) continue;
            u32 record = guest_call(ctx, PSO3_Card_GetDefRecord, card);
            if (!record) continue;
            s32 cost = g_s8(ctx, record + RECORD_COST);
            if (cost <= highest && cost >= lowest) add(ctx, out, &n, card);
        }
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = (u32)n;
}

/* PSO3_CardAbility_FilterTargetsPostPass(rules, list, in/out count, card, pose, range argument)
 * (original: 0x8024E284): keeps only the cards of the list that lie in the card's range 0xED
 * (as resolved for this card), seen from that pose. */
void port_Select_KeepInRange(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], list = ctx->gpr[4], count = ctx->gpr[5], card = ctx->gpr[6],
              pose = ctx->gpr[7], range_arg = ctx->gpr[8];
    const u32 f = port_frame_enter(ctx, 0xD0);
    const u32 in_range = f + KIR_IN_RANGE, mask = f + KIR_MASK;
    u32 session;
    if (card && list && count && (session = guest_call(ctx, PSO3_Card_GetSession, card)) != 0) {
        u32 range = guest_call(ctx, PSO3_Range_ResolveRangeId, rules, card, RANGE_ID_ED, range_arg);
        guest_call(ctx, PSO3_Board_BuildRangeMask, mask, range, pose, g_u32(ctx, rules + RULES_BOARD) + BOARD_RANGE_DATA);
        s32 found = (s32)guest_call(ctx, PSO3_Board_CollectPlayerCardsInRange_Thunk, session, in_range, mask, pose, 2);
        s32 kept = 0;
        for (s32 i = 0; i < g_s32(ctx, count); i++) {
            u32 c = g_u32(ctx, list + (u32)i * 4);
            if (!c) continue;
            s32 inst = (int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, c);
            if (inst == -1) continue;
            int inside = 0;
            for (s32 k = 0; k < found && !inside; k++) inside = g_s16(ctx, in_range + (u32)k * 2) == inst;
            if (inside) g_w32(ctx, list + (u32)kept++ * 4, g_u32(ctx, list + (u32)i * 4));
        }
        g_w32(ctx, count, (u32)kept);
    }
    port_frame_leave(ctx, 0xD0);
}

/* PSO3_SC_LookupAffinityPair(a, b, which, out index or 0) (original: 0x8024E3C4): looks the pair
 * up in a table of 4-byte entries { s16 id, s8, s8 }, ended by id -1. An entry with both
 * bytes -1 opens the group of that id; the entries after it are that group's partners. Among
 * the entries (group a, partner b) the one with the highest byte wins (the first byte if
 * `which`, else the second; the last one on a tie). Returns its address or 0; the index counts
 * partner entries only. What the bytes mean is not known yet. */
void port_SC_LookupAffinityPair(CPUState* ctx) {
    const s32 a = (int16_t)ctx->gpr[3], b = (int16_t)ctx->gpr[4];
    const u32 which = ctx->gpr[5], out_index = ctx->gpr[6];
    u32 found = 0, index = 0;
    s32 group = -1, best = -1;
    for (u32 e = PSO3_AFFINITY_TABLE; g_s16(ctx, e) != -1; e += 4) {
        s32 id = g_s16(ctx, e);
        if (g_s8(ctx, e + 2) == -1 && g_s8(ctx, e + 3) == -1) {
            group = id;
            continue;
        }
        if (a == (int16_t)group && id == b) {
            s32 value = which ? g_s8(ctx, e + 2) : g_s8(ctx, e + 3);
            if (value >= (int8_t)best) {
                if (out_index) g_w32(ctx, out_index, index);
                found = e;
                best = value;
            }
        }
        index++;
    }
    ctx->gpr[3] = found;
}

/* append one card pointer to a list and bump its count */
static void rt_add(CPUState* ctx, u32 out, u32 count_p, u32 c) {
    if (!c) return;
    g_w32(ctx, out + g_u32(ctx, count_p) * 4, c);
    g_w32(ctx, count_p, g_u32(ctx, count_p) + 1);
}

/* the LLIST used by the range modes: collect card pointers from an instance-id list */
static void rt_add_ids(CPUState* ctx, u32 server, u32 out, u32 count_p, u32 ids, s32 n) {
    for (s32 i = 0; i < n; i++)
        rt_add(ctx, out, count_p, guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, ids + (u32)i * 2)));
}

/* append a session's 8 set cards that are ITEMs, skipping any already in the list */
static void rt_mode_29_items(CPUState* ctx, u32 session, u32 base, u32 out, u32 count_p) {
    for (s32 i = 0; i < SET_CARD_SLOTS; i++) {
        u32 c = guest_call(ctx, PSO3_Session_GetCardAt, session, (u32)i);
        if (!c || c == base) continue;
        u32 rec = guest_call(ctx, PSO3_Card_GetDefRecord, c);
        if ((s32)g_s8(ctx, rec + RECORD_TYPE) != RECORD_TYPE_ITEM) continue;
        int dup = 0;
        for (s32 k = 0; k < g_s32(ctx, count_p); k++)
            if (g_u32(ctx, out + (u32)k * 4) == c) { dup = 1; break; }
        if (!dup) rt_add(ctx, out, count_p, c);
    }
}

/* the card id a range mode passes to PSO3_Range_ResolveRangeId: the original loads the
 * record's first WORD and sign-extends its LOW half (lwz + extsh), i.e. the s16 at rec+2 */
static u32 rt_record_range_id(CPUState* ctx, u32 rec) {
    return (u32)(s32)(s16)(g_u32(ctx, rec) & 0xFFFF);
}

/* PSO3_CardAbility_ResolveTargets' 50 target-collection modes (see the caller). `pose` is the
 * 3-byte board pose; the range modes use masks and id-lists at the frame offsets the original
 * put them (checked against the jump table 0x8047B7C4 and each case's disassembly). */
static void port_resolve_mode(CPUState* ctx, u32 rules, u32 server, u32 handle, u32 arg2,
                              u32 arg3, u32 action, u32 mode, u32 out, u32 count_p, u32 pose,
                              u32 card, u32 sc, u32 base, s16 player, s32 mode75) {
    const u32 f = pose - RT_FRAME_POSE;
    u32 rec, session;
    s32 n;
    (void)arg2;
    { static const char* tag[0x32] = {
        "m00","m01","m02","m03","m04","m05","m06","m07","m08","m09","m10","m11","m12","m13","m14","m15",
        "m16","m17","m18","m19","m20","m21","m22","m23","m24","m25","m26","m27","m28","m29","m30","m31",
        "m32","m33","m34","m35","m36","m37","m38","m39","m40","m41","m42","m43","m44","m45","m46","m47",
        "m48","m49" };
      if (mode < 0x32) port_branch(tag[mode]); }

    switch (mode) {
    case 0x00: break;  /* no targets */

    case 0x01: case 0x05:
        rt_add(ctx, out, count_p, guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, arg3));
        break;

    case 0x02:
        if ((s16)g_u16(ctx, action + ACTION_FIELD_62) == -1) {
            for (u32 p = action + ACTION_TARGETS; (s16)g_u16(ctx, p) != -1; p += 2)
                rt_add(ctx, out, count_p, guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, p)));
        } else {
            rt_add(ctx, out, count_p, sc);
        }
        break;

    case 0x03:
        if (base) {
            rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, handle);
            session = guest_call(ctx, PSO3_Card_GetSession, base);
            if (rec && session) {
                u32 mask = f + RT_M03_MASK, ids = f + RT_M03_IDS;
                u32 range = guest_call(ctx, PSO3_Range_ResolveRangeId, rules, base, rt_record_range_id(ctx, rec), sc);
                guest_call(ctx, PSO3_Board_BuildRangeMask, mask, range, pose, g_u32(ctx, rules + RULES_BOARD) + BOARD_RANGE_DATA);
                n = (s32)guest_call(ctx, PSO3_Board_CollectPlayerCardsInRange_Thunk, session, ids, mask, pose, 2);
                rt_add_ids(ctx, server, out, count_p, ids, n);
            }
        }
        break;

    case 0x04:
        {
            u32 p = action + ACTION_CARDS;
            while ((s16)g_u16(ctx, p) != -1 && (s16)g_u16(ctx, p) != (s16)handle) p += 2;
            for (; (s16)g_u16(ctx, p) != -1; p += 2)
                rt_add(ctx, out, count_p, guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, p)));
        }
        break;

    case 0x06: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectTargetPlusOwnerSC, rules, action, out)); break;
    case 0x07: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectTargetIfActionOrAssist, rules, action, out)); break;
    case 0x08: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectPlayerSC, rules, (u32)(s32)player, out)); break;

    case 0x09:
        if (base) {
            rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, handle);
            session = guest_call(ctx, PSO3_Card_GetSession, base);
            if (rec && session) {
                u32 mask = f + RT_M09_MASK, ids = f + RT_M09_IDS;
                u32 range = guest_call(ctx, PSO3_Range_ResolveRangeId, rules, base, rt_record_range_id(ctx, rec), sc);
                guest_call(ctx, PSO3_Board_BuildRangeMask, mask, range, pose, g_u32(ctx, rules + RULES_BOARD) + BOARD_RANGE_DATA);
                n = (s32)guest_call(ctx, PSO3_Board_QueryCardsInRange, session, ids, mask, pose, guest_call(ctx, PSO3_Card_GetSide, base));
                rt_add_ids(ctx, server, out, count_p, ids, n);
            }
        }
        break;

    case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x0E: case 0x0F: case 0x10:
        {
            u32 v = mode - 0x0A;
            /* 0x0A team(own) 0x0B allied 0x0C no-pass 0x0D status1c 0x0E hp-1000,3 0x0F all 0x10 hp8,1000 */
            switch (v) {
            case 0: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectTeamCards, rules, (u32)(s32)player, out, 1)); break;
            case 1: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectAlliedCreatures, rules, (u32)(s32)player, out)); break;
            case 2: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectCardsWithoutPassThrough, rules, out)); break;
            case 3: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectByStatusEffect, rules, 0x1C, 0, out, 0, 0)); break;
            case 4: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectByHPRange, rules, 0xFFFFFC18u, 3, out)); break;
            case 5: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectAllBoardCards, rules, out)); break;
            case 6: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectByHPRange, rules, 8, 1000, out)); break;
            }
            guest_call(ctx, PSO3_CardAbility_FilterTargetsPostPass, rules, out, count_p, base, pose, sc);
        }
        break;

    case 0x11: rt_add(ctx, out, count_p, card); break;  /* the ability's own card */
    case 0x12: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectPlayerSC, rules, (u32)(s32)player, out)); break;
    case 0x13: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectSCsBySpecies, rules, 0, out)); break;
    case 0x14: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectSCsBySpecies, rules, 1, out)); break;
    case 0x15: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectSCsBySpecies, rules, 2, out)); break;
    case 0x16: case 0x17:
        /* range 0xD9; 0x16 by side excluding base (+ base at end), 0x17 all non-item */
        if (base) {
            rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, handle);
            session = guest_call(ctx, PSO3_Card_GetSession, base);
            if (rec && session) {
                u32 mask = f + (mode == 0x16 ? 0x49C : 0x400);
                u32 ids = f + (mode == 0x16 ? 0x454 : 0x3B8);
                u32 range = guest_call(ctx, PSO3_Range_ResolveRangeId, rules, base, RANGE_ID_D9, sc);
                guest_call(ctx, PSO3_Board_BuildRangeMask, mask, range, pose, g_u32(ctx, rules + RULES_BOARD) + BOARD_RANGE_DATA);
                u32 side = (u32)(mode == 0x16 ? (s32)guest_call(ctx, PSO3_Card_GetSide, base) : -1);
                n = (s32)guest_call(ctx, PSO3_Board_QueryCardsInRange, session, ids, mask, pose, side);
                for (s32 i = 0; i < n; i++) {
                    u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, ids + (u32)i * 2));
                    if (!c) continue;
                    rec = guest_call(ctx, PSO3_Card_GetDefRecord, c);
                    if ((s32)g_s8(ctx, rec + RECORD_TYPE) == RECORD_TYPE_ITEM) continue;
                    if (mode == 0x16 && c == base) continue;
                    rt_add(ctx, out, count_p, c);
                }
                if (mode == 0x16) rt_add(ctx, out, count_p, base);
            }
        }
        break;
    case 0x18: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectByStatusEffect, rules, 0xB, 0, out, 0, 0)); break;
    case 0x19: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectCardsWithPassThrough, rules, out)); break;
    case 0x1A: g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectWoundedCards, rules, 1, out)); break;
    case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: case 0x20: case 0x21:
        {
            static const s32 sp[7] = { 10, 0xB, 0xC, 0xD, 0x18, 0x19, 0x1A };
            g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectBySpecies, rules, (u32)sp[mode - 0x1B], out, SIDE_ANY, 0));
        }
        break;

    case 0x22:
        /* action targets that are NOT a Story Character (record type 0/1 rejected) */
        if ((s16)g_u16(ctx, action + ACTION_FIELD_62) == -1) {
            for (u32 p = action + ACTION_TARGETS; (s16)g_u16(ctx, p) != -1; p += 2) {
                u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, p));
                if (!c) continue;
                rec = guest_call(ctx, PSO3_Card_GetDefRecord, c);
                s32 t = (s32)g_s8(ctx, rec + RECORD_TYPE);
                if (rec && (t != 0 && t != 1)) rt_add(ctx, out, count_p, c);
            }
        } else if (sc) {
            rec = guest_call(ctx, PSO3_Card_GetDefRecord, sc);
            s32 t = (s32)g_s8(ctx, rec + RECORD_TYPE);
            if (rec && (t != 0 && t != 1)) rt_add(ctx, out, count_p, sc);
        }
        break;

    case 0x23: case 0x30:
        /* range 0xD9; a Story Character is kept only when no other SC of the same player is in
         * range; 0x30 also appends the arg3 card */
        if (base) {
            rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, handle);
            session = guest_call(ctx, PSO3_Card_GetSession, base);
            if (rec && session) {
                u32 mask = f + (mode == 0x30 ? 0x22C : 0x2C8);
                u32 ids = f + (mode == 0x30 ? 0x1E4 : 0x280);
                u32 range = guest_call(ctx, PSO3_Range_ResolveRangeId, rules, base, RANGE_ID_D9, sc);
                guest_call(ctx, PSO3_Board_BuildRangeMask, mask, range, pose, g_u32(ctx, rules + RULES_BOARD) + BOARD_RANGE_DATA);
                n = (s32)guest_call(ctx, PSO3_Board_QueryCardsInRange, session, ids, mask, pose, SIDE_ANY);
                for (s32 i = 0; i < n; i++) {
                    u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, ids + (u32)i * 2));
                    if (!c) continue;
                    rec = guest_call(ctx, PSO3_Card_GetDefRecord, c);
                    if ((s32)g_s8(ctx, rec + RECORD_TYPE) != 0) { rt_add(ctx, out, count_p, c); continue; }
                    int dup = 0;
                    for (s32 k = 0; k < n; k++) {
                        if (g_s16(ctx, ids + (u32)k * 2) != g_s16(ctx, ids + (u32)i * 2)) {
                            if ((s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, (u32)(s32)g_s16(ctx, ids + (u32)k * 2))
                                == (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, (u32)(s32)g_s16(ctx, ids + (u32)i * 2))) {
                                dup = 1; break;
                            }
                        }
                    }
                    if (!dup) rt_add(ctx, out, count_p, c);
                }
            }
            /* 0x30: only with a base card (a missing record / session still appends it) */
            if (mode == 0x30) rt_add(ctx, out, count_p, guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, arg3));
        }
        break;

    case 0x24:
        /* action targets that ARE a Story Character */
        if ((s16)g_u16(ctx, action + ACTION_FIELD_62) == -1) {
            for (u32 p = action + ACTION_TARGETS; (s16)g_u16(ctx, p) != -1; p += 2) {
                u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, p));
                if (!c) continue;
                rec = guest_call(ctx, PSO3_Card_GetDefRecord, c);
                s32 t = (s32)g_s8(ctx, rec + RECORD_TYPE);
                if (rec && (t == 0 || t == 1)) rt_add(ctx, out, count_p, c);
            }
        } else if (sc) {
            rec = guest_call(ctx, PSO3_Card_GetDefRecord, sc);
            s32 t = (s32)g_s8(ctx, rec + RECORD_TYPE);
            if (rec && (t == 0 || t == 1)) rt_add(ctx, out, count_p, sc);
        }
        break;

    case 0x25:
        g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectTeamCards, rules, (u32)(s32)player, out, 0));
        guest_call(ctx, PSO3_CardAbility_FilterTargetsPostPass, rules, out, count_p, base, pose, sc);
        break;

    case 0x26:
        if (base) {
            rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, handle);
            session = guest_call(ctx, PSO3_Card_GetSession, base);
            if (rec && session) {
                u32 mask = f + RT_M26_MASK, ids = f + RT_M26_IDS;
                u32 range = guest_call(ctx, PSO3_Range_ResolveRangeId, rules, base, RANGE_ID_D9, sc);
                guest_call(ctx, PSO3_Board_BuildRangeMask, mask, range, pose, g_u32(ctx, rules + RULES_BOARD) + BOARD_RANGE_DATA);
                n = (s32)guest_call(ctx, PSO3_Board_QueryCardsInRange, session, ids, mask, pose, guest_call(ctx, PSO3_Card_GetSide, base));
                for (s32 i = 0; i < n; i++) {
                    u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, ids + (u32)i * 2));
                    if (!c) continue;
                    rec = guest_call(ctx, PSO3_Card_GetDefRecord, c);
                    if ((s32)g_s8(ctx, rec + RECORD_TYPE) == RECORD_TYPE_ITEM) continue;
                    if ((s16)handle == (s16)guest_call(ctx, PSO3_Card_GetInstanceId, c)) continue;
                    rt_add(ctx, out, count_p, c);
                }
            }
        }
        break;

    case 0x27:  /* set cards of cost 4 to 99, then the post-pass filter */
        g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectByCostRange, rules, 4, 99, out));
        guest_call(ctx, PSO3_CardAbility_FilterTargetsPostPass, rules, out, count_p, base, pose, sc);
        break;
    case 0x28:  /* set cards of cost 0 to 3, then the post-pass filter */
        g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectByCostRange, rules, 0, 3, out));
        guest_call(ctx, PSO3_CardAbility_FilterTargetsPostPass, rules, out, count_p, base, pose, sc);
        break;

    case 0x29:  /* player's session: range 0xD9 (candidate creatures), then its ITEM set cards */
        if (base && (session = guest_call(ctx, PSO3_Card_GetSession, base)) != 0) {
            u32 mask = f + RT_M29_MASK, ids = f + RT_M29_IDS;
            u32 range = guest_call(ctx, PSO3_Range_ResolveRangeId, rules, base, RANGE_ID_D9, sc);
            guest_call(ctx, PSO3_Board_BuildRangeMask, mask, range, pose, g_u32(ctx, rules + RULES_BOARD) + BOARD_RANGE_DATA);
            n = (s32)guest_call(ctx, PSO3_Board_QueryCardsInRange, session, ids, mask, pose, SIDE_ANY);
            for (s32 i = 0; i < n; i++) {
                u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, ids + (u32)i * 2));
                if (!c || c == base) continue;
                if ((s16)handle == (s16)guest_call(ctx, PSO3_Card_GetInstanceId, c)) continue;
                rec = guest_call(ctx, PSO3_Card_GetDefRecord, c);
                s32 t = (s32)g_s8(ctx, rec + RECORD_TYPE);
                if (t == RECORD_TYPE_CREATURE || t == RECORD_TYPE_ITEM) rt_add(ctx, out, count_p, c);
            }
            rt_mode_29_items(ctx, session, base, out, count_p);
        }
        break;

    case 0x2A:  /* action targets (+ their owner SC when not an SC) */
        if ((s16)g_u16(ctx, action + ACTION_FIELD_62) == -1) {
            for (u32 p = action + ACTION_TARGETS; (s16)g_u16(ctx, p) != -1; p += 2) {
                u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, p));
                if (!c) continue;
                rt_add(ctx, out, count_p, c);
                rec = guest_call(ctx, PSO3_Card_GetDefRecord, c);
                if ((s32)g_s8(ctx, rec + RECORD_TYPE) == RECORD_TYPE_ITEM) {
                    session = guest_call(ctx, PSO3_Card_GetSession, c);
                    if (session) {
                        u32 owner = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
                        if (owner) rt_add(ctx, out, count_p, owner);
                    }
                }
            }
        } else if (sc) {
            rt_add(ctx, out, count_p, sc);
            rec = guest_call(ctx, PSO3_Card_GetDefRecord, sc);
            if ((s32)g_s8(ctx, rec + RECORD_TYPE) == RECORD_TYPE_ITEM) {
                session = guest_call(ctx, PSO3_Card_GetSession, sc);
                if (session) {
                    u32 owner = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
                    if (owner) rt_add(ctx, out, count_p, owner);
                }
            }
        }
        break;

    case 0x2B:  /* action targets: non-SC, damaged-flag, non-item -> owner's SC */
        /* (see case 0x2B below - the decompiler's 0x2b body) */
        for (u32 p = action + ACTION_TARGETS; (s16)g_u16(ctx, p) != -1; p += 2) {
            u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, p));
            if (!c) continue;
            rec = guest_call(ctx, PSO3_Card_GetDefRecord, c);
            if (!rec) continue;
            s32 t = (s32)g_s8(ctx, rec + RECORD_TYPE);
            if (t == 0 || t == 1) continue;
            if (!guest_call(ctx, PSO3_Object_Mask50, c, 2)) continue;
            session = guest_call(ctx, PSO3_Card_GetSession, c);
            if (!session) continue;
            u32 owner = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
            if (owner) rt_add(ctx, out, count_p, owner);
        }
        break;

    case 0x2C:  /* a player's 8 set cards then the post-pass filter */
        session = guest_call(ctx, PSO3_Ctx_GetPlayerSession, server, (u32)(s32)player);
        if (session) {
            for (s32 i = 0; i < SET_CARD_SLOTS; i++)
                rt_add(ctx, out, count_p, guest_call(ctx, PSO3_Session_GetCardAt, session, (u32)i));
            guest_call(ctx, PSO3_CardAbility_FilterTargetsPostPass, rules, out, count_p, base, pose, sc);
        }
        break;

    case 0x2D:
        g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectDamagedThisAttack, rules, out, 0, 0));
        guest_call(ctx, PSO3_CardAbility_FilterTargetsPostPass, rules, out, count_p, base, pose, sc);
        break;

    case 0x2E:
        if (base) {
            rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, handle);
            session = guest_call(ctx, PSO3_Card_GetSession, base);
            if (rec && session) {
                u32 mask = f + RT_M2E_MASK, ids = f + RT_M2E_IDS;
                u32 range = guest_call(ctx, PSO3_Range_ResolveRangeId, rules, base, RANGE_ID_9C, sc);
                guest_call(ctx, PSO3_Board_BuildRangeMask, mask, range, pose, g_u32(ctx, rules + RULES_BOARD) + BOARD_RANGE_DATA);
                n = (s32)guest_call(ctx, PSO3_Board_QueryCardsInRange, session, ids, mask, pose, SIDE_ANY);
                for (s32 i = 0; i < n; i++) {
                    u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, ids + (u32)i * 2));
                    if (!c) continue;
                    rec = guest_call(ctx, PSO3_Card_GetDefRecord, c);
                    if ((s32)g_s8(ctx, rec + RECORD_TYPE) != RECORD_TYPE_ITEM) rt_add(ctx, out, count_p, c);
                }
            }
        }
        break;

    case 0x2F:  /* the player of the action's actor's SC */
        {
            s16 hp = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, (u32)(s32)(s16)g_u16(ctx, action + ACTION_FIELD_62));
            if (hp == -1) g_w32(ctx, count_p, 0);
            else g_w32(ctx, count_p, guest_call(ctx, PSO3_CardAbility_SelectPlayerSC, rules, (u32)(s32)hp, out));
        }
        break;

    case 0x31:  /* range 0xD9 by side (multi-hit, !=base !=instance), then ITEM set cards */
        if (base && (session = guest_call(ctx, PSO3_Card_GetSession, base)) != 0) {
            u32 mask = f + RT_M31_MASK, ids = f + RT_M31_IDS;
            u32 range = guest_call(ctx, PSO3_Range_ResolveRangeId, rules, base, RANGE_ID_D9, sc);
            guest_call(ctx, PSO3_Board_BuildRangeMask, mask, range, pose, g_u32(ctx, rules + RULES_BOARD) + BOARD_RANGE_DATA);
            n = (s32)guest_call(ctx, PSO3_Board_QueryCardsInRange, session, ids, mask, pose, guest_call(ctx, PSO3_Card_GetSide, base));
            for (s32 i = 0; i < n; i++) {
                u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, ids + (u32)i * 2));
                if (!c || c == base) continue;
                if ((s16)handle == (s16)guest_call(ctx, PSO3_Card_GetInstanceId, c)) continue;
                rec = guest_call(ctx, PSO3_Card_GetDefRecord, c);
                s32 t = (s32)g_s8(ctx, rec + RECORD_TYPE);
                if (t == RECORD_TYPE_CREATURE || t == RECORD_TYPE_ITEM) rt_add(ctx, out, count_p, c);
            }
            rt_mode_29_items(ctx, session, base, out, count_p);
        }
        break;

    default: break;
    }
    (void)mode75;
}

/* PSO3_CardAbility_ResolveTargets(rules, card handle, arg2, arg3, action record, mode, out list,
 * filter flag) (original: 0x8024B608): the ability TARGET resolver.
 * arg3=param_4 (r6), action=param_5 (r7), filter=param_8 (r8) - the original's own order. */
void port_CardAbility_ResolveTargets(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], handle = ctx->gpr[4], arg2 = ctx->gpr[5], arg3 = ctx->gpr[6];
    const u32 action = ctx->gpr[7], mode = ctx->gpr[8], out = ctx->gpr[9], filter = ctx->gpr[10];
    const u32 server = g_u32(ctx, rules + RULES_SERVER);
    const u32 f = port_frame_enter(ctx, 0x670);
    const u32 count_p = f + RT_FRAME_COUNT, pose = f + RT_FRAME_POSE;
    u32 card, sc, base, session;
    s16 player;
    s32 mode75;

    g_w32(ctx, count_p, 0);

    card = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, handle);
    {
        s32 inst = (s16)g_u16(ctx, action + ACTION_SOURCE);
        if (inst == -1) inst = (s16)g_u16(ctx, action + ACTION_FIELD_62);
        sc = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)inst);
    }
    player = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, handle);
    base = card;
    if (!card) base = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, arg3);
    if (!base) { g_w8(ctx, pose + 0, 0); g_w8(ctx, pose + 1, 0); g_w8(ctx, pose + 2, 0); }
    else guest_call(ctx, PSO3_Card_GetBoardPose, rules, pose, base, action, sc);
    mode75 = sc ? (s32)g_s8(ctx, sc + ATK_ACTION_KIND) : 0;

    port_resolve_mode(ctx, rules, server, handle, arg2, arg3, action, mode, out, count_p, pose,
                      card, sc, base, player, mode75);

    /* the optional per-target condition filter (0x802788F0):
     * EvalConditionByHandles(cond_ctx, handle, arg3, instance, arg2, mode75) - note arg3 (r6)
     * goes second and arg2 (r5) fourth (0x8024CB18-0x8024CB24) */
    if (filter) {
        s32 n = g_s32(ctx, count_p), kept = 0;
        for (s32 i = 0, o = 0; i < n; i++, o += 4) {
            u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, g_u32(ctx, out + (u32)o));
            if (guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles,
                           g_u32(ctx, server + SERVER_COND_CTX), handle, arg3, inst, arg2, (u32)mode75)) {
                g_w32(ctx, out + (u32)kept * 4, g_u32(ctx, out + (u32)o));
                kept++;
            }
        }
        g_w32(ctx, count_p, (u32)kept);
    }
    port_frame_leave(ctx, 0x670);
    ctx->gpr[3] = g_u32(ctx, count_p);
}
