/* card.c - the live card: accessors, HP, counters, resets (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"

/* Offsets and values used only here (the card's other fields are in layout.h). */
enum {
    CARD_FIELD_62 = 0x62,            /* s16 in the live card: the instance id (copied from CARD_INSTANCE unless given) */
    ENTRY_INSTANCE = 0x00,           /* card summary entry (0x10 bytes): s16 instance id */
    ENTRY_HP = 0x02,                 /* s16 current HP */
    ENTRY_FLAGS = 0x04,              /* u32 card flags */
    ENTRY_POS = 0x08,                /* 4 bytes board position (copied from CARD_POS_X) */
    ENTRY_MAX_HP = 0x0E,             /* u8 max HP */
    STK_FRAME_SMALL = 0x10,          /* stack frame size of the small wrappers */
    STK_FRAME_LOOP = 0x20,           /* stack frame size of the functions that loop over the sessions */
    BATTLE_PLAYERS = 4,              /* seats in a battle: the server's session list has 4 entries */
    SESSION_SET_SLOTS = 8,           /* set-card slots of a player's session (PSO3_Session_GetCardAt index) */
    RECORD_TYPE_HUNTER = 0,          /* record type 0 and 1 = Story Characters */
    RECORD_TYPE_ARKZ = 1,
    RECORD_TYPE_CREATURE = 3,        /* record type 3 = creature */
    SPECIES_15 = 0x15,               /* species tested by Card_IsSpecies15 (meaning not known) */
    HPRULE_SHARED_HP = 2,            /* HPRULE_OFFSET byte value: HP is shared in the team */
    ATTACK_DIR_NONE = 0xFF           /* CARD_FIELD_58 = -1: no attack declared */
};
#define CARD_FLAGS_ATTACK_BITS 0x700u            /* 0x100 | 0x200 (attacked) | 0x400: cleared by Card_ClearFlags700 */
#define CARD_FLAGS_KEPT_ON_RESET 0x8000FA7Fu     /* flags that survive CardState_ResetAndRef */


/* ---- one-line accessors (their names in the game's list are in port.c) ---- */
void port_Card_SetHPAndMax(CPUState* ctx) {         /* (card, value): HP and max HP both become value */
    g_w32(ctx, ctx->gpr[3] + CARD_HP, ctx->gpr[4]);
    g_w32(ctx, ctx->gpr[3] + CARD_MAX_HP, ctx->gpr[4]);
}

void port_Card_GetSide(CPUState* ctx) { ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + CARD_TEAM); }

void port_Card_GetSession(CPUState* ctx) { ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + CARD_SESSION); }

void port_Card_GetInstanceId(CPUState* ctx) { ctx->gpr[3] = (u32)g_s16(ctx, ctx->gpr[3] + CARD_INSTANCE); }

void port_Card_GetPlayerSlot(CPUState* ctx) { ctx->gpr[3] = (u32)g_s16(ctx, ctx->gpr[3] + CARD_OWNER_SLOT); }

void port_Card_GetDefRecord(CPUState* ctx) { ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + CARD_RECORD); }

void port_Card_GetMaxHP(CPUState* ctx) { ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + CARD_MAX_HP); }

void port_Card_GetHP(CPUState* ctx) { ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + CARD_HP); }

void port_Card_TestFlags(CPUState* ctx) { ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + CARD_FLAGS) & ctx->gpr[4]; }

void port_Card_ClearFlags700(CPUState* ctx) {       /* (card): flags 0x100, 0x200 (attacked), 0x400 off */
    g_w32(ctx, ctx->gpr[3] + CARD_FLAGS, g_u32(ctx, ctx->gpr[3] + CARD_FLAGS) & ~CARD_FLAGS_ATTACK_BITS);
}

void port_Card_IsSpecies15(CPUState* ctx) {
    ctx->gpr[3] = g_s16(ctx, g_u32(ctx, ctx->gpr[3] + CARD_RECORD) + RECORD_SPECIES) == SPECIES_15;
}

/* (card, instance): +0x62 = the instance, or the card's own when -1 is given */
void port_Card_SetField62(CPUState* ctx) {
    const u32 card = ctx->gpr[3];
    g_w16(ctx, card + CARD_FIELD_62, (int16_t)ctx->gpr[4] != -1 ? ctx->gpr[4] : (u32)g_s16(ctx, card + CARD_INSTANCE));
}

/* (card): record types 0, 1 (Story Characters) and 3 (creatures) fight; items (2) and 4+ do not */
void port_Card_IsCombatant(CPUState* ctx) {
    s32 type = g_s8(ctx, g_u32(ctx, ctx->gpr[3] + CARD_RECORD) + RECORD_TYPE);
    ctx->gpr[3] = type == RECORD_TYPE_HUNTER || type == RECORD_TYPE_ARKZ || type == RECORD_TYPE_CREATURE;
}

/* PSO3_Card_SetHP(card, hp, sync the team, clamp to max) (original: 0x80236A64).
 * Never below 0. With `clamp` the value is cut at the card's max HP; without it a larger value
 * RAISES the max HP. The owner's state is published; `sync` passes the value on to the team
 * (PSO3_Team_SyncSharedHP). */
void port_Card_SetHP(CPUState* ctx) {
    const u32 card = ctx->gpr[3], sync = ctx->gpr[5], clamp = ctx->gpr[6];
    s32 hp = (s32)ctx->gpr[4];
    port_frame_enter(ctx, STK_FRAME_SMALL);
    if (hp < 0) hp = 0;
    if (clamp) {
        if (hp > g_s32(ctx, card + CARD_MAX_HP)) { port_branch("SetHP: cut at max HP"); hp = g_s32(ctx, card + CARD_MAX_HP); }
    } else if (g_s32(ctx, card + CARD_MAX_HP) < hp) {
        port_branch("SetHP: raises max HP");
        g_w32(ctx, card + CARD_MAX_HP, (u32)hp);
    }
    g_w32(ctx, card + CARD_HP, (u32)hp);
    guest_call(ctx, PSO3_Player_PublishState, g_u32(ctx, card + CARD_SESSION), 0);
    if (sync) guest_call(ctx, PSO3_Team_SyncSharedHP, card);
    port_frame_leave(ctx, STK_FRAME_SMALL);
}

/* PSO3_Team_SyncSharedHP(card) (original: 0x802369AC).
 * Under the shared-HP rule (rule byte == 2), when `card` is a Story Character, every other
 * seated player of the same team gets its Story Character's HP set to this card's HP. */
void port_Team_SyncSharedHP(CPUState* ctx) {
    const u32 card = ctx->gpr[3];
    port_frame_enter(ctx, STK_FRAME_LOOP);
    /* the card's record type: 0/1 = Story Character */
    s32 type = g_s8(ctx, g_u32(ctx, card + CARD_RECORD) + RECORD_TYPE);
    /* only under the shared-HP rule, and only when this card is a Story Character */
    if (g_u8(ctx, g_u32(ctx, card + CARD_FIELD_1D4) + HPRULE_OFFSET) == HPRULE_SHARED_HP && (type == RECORD_TYPE_HUNTER || type == RECORD_TYPE_ARKZ)) {
        port_branch("SyncSharedHP: shared-HP rule is on");
        for (s32 player = 0; player < BATTLE_PLAYERS; player++) {
            if (player == g_s16(ctx, card + CARD_OWNER_SLOT)) continue;
            /* the seat's session; skip empty seats and players of the other team */
            u32 session = g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_SESSIONS + (u32)player * 4);
            if (!session) continue;
            if (g_s32(ctx, card + CARD_TEAM) != (s32)guest_call(ctx, PSO3_Session_GetTeamIndex, session)) continue;
            u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
            guest_call(ctx, PSO3_Card_SetHP, sc, g_u32(ctx, card + CARD_HP), 0, 1);
        }
    }
    port_frame_leave(ctx, STK_FRAME_LOOP);
}

/* PSO3_Card_RecordLossCounters(card) (original: 0x802361D0): a card is lost - its player's and
 * its team's counters go up, and so does the "losses seen" counter of every card of that team. */
void port_Card_RecordLossCounters(CPUState* ctx) {
    const u32 card = ctx->gpr[3];
    port_frame_enter(ctx, STK_FRAME_LOOP);
    /* the player's cards-lost counter */
    u32 a = g_u32(ctx, card + CARD_SESSION) + SESSION_CARDS_LOST;
    g_w32(ctx, a, g_u32(ctx, a) + 1);
    /* the team's two loss counters */
    a = g_u32(ctx, card + CARD_SERVER) + SERVER_TEAM_LOSSES + g_u32(ctx, card + CARD_TEAM) * 4;
    g_w32(ctx, a, g_u32(ctx, a) + 1);
    a = g_u32(ctx, card + CARD_SERVER) + SERVER_TEAM_LOSSES2 + g_u32(ctx, card + CARD_TEAM) * 4;
    g_w32(ctx, a, g_u32(ctx, a) + 1);
    /* every seated player of the team: its Story Character and its set cards see the loss */
    for (u32 player = 0; player < BATTLE_PLAYERS; player++) {
        u32 session = g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_SESSIONS + player * 4);
        if (!session) continue;
        if (g_s32(ctx, card + CARD_TEAM) != (s32)guest_call(ctx, PSO3_Session_GetTeamIndex, session)) continue;
        u32 c = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
        if (c) g_w32(ctx, c + CARD_LOSS_SEEN, g_u32(ctx, c + CARD_LOSS_SEEN) + 1);
        for (u32 n = 0; n < SESSION_SET_SLOTS; n++) {
            c = guest_call(ctx, PSO3_Session_GetCardAt, session, n);
            if (c) g_w32(ctx, c + CARD_LOSS_SEEN, g_u32(ctx, c + CARD_LOSS_SEEN) + 1);
        }
    }
    port_frame_leave(ctx, STK_FRAME_LOOP);
}

/* PSO3_Card_ResetAttackState(card) (original: 0x802362CC): +0x58 = -1, then the card's abilities run */
void port_Card_ResetAttackState(CPUState* ctx) {
    const u32 card = ctx->gpr[3];
    port_frame_enter(ctx, STK_FRAME_SMALL);
    /* no attack declared any more */
    g_w8(ctx, card + CARD_FIELD_58, ATTACK_DIR_NONE);
    /* run the card's abilities through the rules object */
    u32 r = guest_call(ctx, PSO3_CardAbility_Execute, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), card);
    port_frame_leave(ctx, STK_FRAME_SMALL);
    ctx->gpr[3] = r;
}

/* (card) (original: 0x80236300): the card's attack state is reset, then its turn abilities run */
void port_Card_BeginTurn(CPUState* ctx) {
    const u32 card = ctx->gpr[3];
    port_frame_enter(ctx, STK_FRAME_SMALL);
    /* reset the attack/defense state first */
    guest_call(ctx, PSO3_CardState_ResetAndRef, card);
    u32 r = guest_call(ctx, PSO3_CardAbility_ExecuteForTurnPlayer, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), card);
    port_frame_leave(ctx, STK_FRAME_SMALL);
    ctx->gpr[3] = r;
}

/* (card) (original: 0x8023633C): PSO3_CardAbility_PrepareAndApply(rules, card, server) */
void port_Card_PrepareAndApply(CPUState* ctx) {
    const u32 card = ctx->gpr[3];
    port_frame_enter(ctx, STK_FRAME_SMALL);
    u32 server = g_u32(ctx, card + CARD_SERVER);
    u32 r = guest_call(ctx, PSO3_CardAbility_PrepareAndApply, g_u32(ctx, server + SERVER_RULES), card, server);
    port_frame_leave(ctx, STK_FRAME_SMALL);
    ctx->gpr[3] = r;
}

/* PSO3_CardState_ResetAndRef(card) (original: 0x80238A58): keeps only flags 0x8000FA7F, resets
 * the attack state (+0x5C) and the defense state (+0x15C) and puts the card's own instance
 * into both. */
void port_CardState_ResetAndRef(CPUState* ctx) {
    const u32 card = ctx->gpr[3];
    port_frame_enter(ctx, STK_FRAME_SMALL);
    /* keep only the flags that survive a reset */
    g_w32(ctx, card + CARD_FLAGS, g_u32(ctx, card + CARD_FLAGS) & CARD_FLAGS_KEPT_ON_RESET);
    guest_call(ctx, PSO3_CardState_Reset, card + STATUS_BASE);
    g_w16(ctx, card + STATUS_BASE + 4, (u32)g_s16(ctx, card + CARD_INSTANCE));
    guest_call(ctx, PSO3_CardRef_Reset, card + CARD_GUARD_BITS);
    g_w16(ctx, card + CARD_GUARD_BITS, (u32)g_s16(ctx, card + CARD_INSTANCE));
    port_frame_leave(ctx, STK_FRAME_SMALL);
}

/* PSO3_LiveCard_FillCardEntry(card, entry) (original: 0x80238CF0): a 0x10-byte summary of the
 * card - +0 instance, +2 HP, +4 flags, +8 position (4 bytes), +0xE max HP. An item first takes
 * its Story Character's position. */
void port_LiveCard_FillCardEntry(CPUState* ctx) {
    const u32 card = ctx->gpr[3], entry = ctx->gpr[4];
    port_frame_enter(ctx, STK_FRAME_SMALL);
    if (entry) {
        /* start from an empty entry */
        guest_call(ctx, PSO3_Record_InitSentinels, entry);
        if (g_u8(ctx, g_u32(ctx, card + CARD_RECORD) + RECORD_TYPE) == RECORD_TYPE_ITEM) {
            /* an item takes its Story Character's position */
            u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, g_u32(ctx, card + CARD_SESSION));
            guest_call(ctx, PSO3_Copy4Bytes, card + CARD_POS_X, sc + CARD_POS_X);
        }
        /* instance, HP, max HP, flags, position */
        g_w16(ctx, entry + ENTRY_INSTANCE, (u32)g_s16(ctx, card + CARD_INSTANCE));
        g_w16(ctx, entry + ENTRY_HP, g_u32(ctx, card + CARD_HP));
        g_w8(ctx, entry + ENTRY_MAX_HP, g_u32(ctx, card + CARD_MAX_HP));
        g_w32(ctx, entry + ENTRY_FLAGS, g_u32(ctx, card + CARD_FLAGS));
        guest_call(ctx, PSO3_Copy4Bytes, entry + ENTRY_POS, card + CARD_POS_X);
    }
    port_frame_leave(ctx, STK_FRAME_SMALL);
}
