/* assist.c - the assist list: four slots of assist cards, their codes and the sorted effect codes
 * (see port.h for the rules of a port, layout.h for the offsets).
 *
 * The assist list object (server+SERVER_ASSISTS) holds four parallel arrays indexed by slot
 * (stride 4): card records (ALIST_REC), codes (ALIST_CODE), card objects (ALIST_CARD) and team
 * objects (ALIST_TEAM).  RefreshCodes fills the code / card arrays from the records; Rebuild
 * filters the slots by scope and builds the sorted arrays; BuildEffectCodes sorts by priority
 * and copies the codes / cards into the effect arrays.  Codes 9 / 10 suppress the whole list.
 */
#include "port.h"
#include "layout.h"

/* Assist codes 9 and 10 are the "suppress" codes: while one is active in a slot the whole list is off. */
#define ASSIST_CODE_SUPPRESS_FIRST 9
#define ASSIST_CODE_SUPPRESS_END   0xB   /* first code past the suppress range */

/* Slots in the assist list (also the stride-4 array length). */
#define ASSIST_SLOTS 4

/* Virtual method offsets in the assist list object's vtable (read through ALIST_VT). */
enum {
    ALIST_VT_GET_CARD_ID = 0x18,   /* (self, record index) -> card id */
    ALIST_VT_GET_CARD    = 0x1C    /* (self, card id) -> card object */
};
/* PSO3_Player_IsAssistImmune(self, player) (original: 0x80269288): is any suppression assist
 * (code 9 / 10) scoped to this player?  Scopes: 3 = self (own slot only), 4 = team, 5 = all. */
void port_Player_IsAssistImmune(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 player = (s32)(s16)ctx->gpr[4];
    const u32 player_team = (u32)player * 4 + ALIST_TEAM;
    /* Look at every slot whose code is a suppression code and whose card object exists. */
    for (s32 i = 0; i < ASSIST_SLOTS; i++) {
        const u32 off = (u32)i * 4;
        const s32 code = (s32)g_u32(ctx, self + ALIST_CODE + off);
        if (code >= ASSIST_CODE_SUPPRESS_FIRST && code < ASSIST_CODE_SUPPRESS_END) {
            const u32 card = g_u32(ctx, self + ALIST_CARD + off);
            if (card) {
                const s32 scope = g_s8(ctx, card + ALIST_CARD_SCOPE);
                /* Scope "all" always applies; "team" needs the same team id; "self" needs this slot. */
                if (scope == ALIST_SCOPE_ALL) { ctx->gpr[3] = 1; return; }
                if (scope == ALIST_SCOPE_TEAM) {
                    const u32 player_team_obj = g_u32(ctx, self + player_team);
                    if (player_team_obj) {
                        const u32 slot_team_obj = g_u32(ctx, self + ALIST_TEAM + off);
                        if (slot_team_obj && g_u32(ctx, player_team_obj + ALIST_TEAM_ID) == g_u32(ctx, slot_team_obj + ALIST_TEAM_ID)) {
                            ctx->gpr[3] = 1; return;
                        }
                    }
                } else if (scope == ALIST_SCOPE_SELF && i == player) {
                    ctx->gpr[3] = 1; return;
                }
            }
        }
    }
    ctx->gpr[3] = 0;
}

/* PSO3_AssistCodeForCard(card_id) (original: 0x802691FC): card id -> assist code (0 = none),
 * from the table at DOL 0x8047DD90 (s16 id, s16 code pairs; count at r13-0x6C20). */
static s32 assist_code_for_card(CPUState* ctx, s32 id) {
    return (s32)guest_call(ctx, PSO3_AssistCodeForCard, (u32)id);
}

/* PSO3_AssistMgr_RefreshCodes(self) (original: 0x802696F4): for each of the four slots, clear
 * the code and card, then - if a record is present - look up the card id (the record's own id,
 * or - via the object's virtual vt+0x18 - the record index) and map it to an assist code.  A
 * non-zero code fetches the card object through vt+0x1C. */
void port_AssistMgr_RefreshCodes(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* Fetch both virtual methods once, before the slot loop. */
    const u32 vt = g_u32(ctx, self + ALIST_VT);
    const u32 fn_get_id = g_u32(ctx, vt + ALIST_VT_GET_CARD_ID);
    const u32 fn_get_card = g_u32(ctx, vt + ALIST_VT_GET_CARD);
    for (s32 i = 0; i < ASSIST_SLOTS; i++) {
        const u32 off = (u32)i * 4;
        /* Clear the slot, then refill it from its record (if any). */
        g_w32(ctx, self + ALIST_CARD + off, 0);
        g_w32(ctx, self + ALIST_CODE + off, 0);
        const u32 rec = g_u32(ctx, self + ALIST_REC + off);
        if (!rec) continue;
        s32 id = (s32)g_s16(ctx, rec + ALIST_REC_ID);
        if (id == -1)
            id = (s32)guest_call(ctx, fn_get_id, self, (u32)(s32)g_s16(ctx, rec + ALIST_REC_INDEX));
        const s32 code = assist_code_for_card(ctx, id);
        g_w32(ctx, self + ALIST_CODE + off, (u32)code);
        if (code)
            g_w32(ctx, self + ALIST_CARD + off, guest_call(ctx, fn_get_card, self, (u32)id));
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_AssistList_Rebuild(self, player) (original: 0x802695A4): refresh the codes, then collect
 * the slots whose assist applies to this player (scope 5 = all, scope 4 = same team, scope 3 =
 * own slot) and whose record is not suppressed (+0x4F > 0).  Returns the active count. */
void port_AssistList_Rebuild(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 player = (s32)(s16)ctx->gpr[4];
    const u32 player_team = (u32)player * 4 + ALIST_TEAM;
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* Step 1: refresh codes, reset the active count. */
    guest_call(ctx, PSO3_AssistMgr_RefreshCodes, self);
    g_w32(ctx, self + ALIST_COUNT, 0);
    if (guest_call(ctx, PSO3_Player_IsAssistImmune, self, (u32)player)) {
        g_w32(ctx, self + ALIST_ECOUNT, 0);
        port_frame_leave(ctx, 0x10);
        ctx->gpr[3] = 0;
        return;
    }
    /* Step 2: collect the slots that apply to this player into the sorted-index array. */
    for (s32 i = 0; i < ASSIST_SLOTS; i++) {
        const u32 off = (u32)i * 4;
        const u32 card = g_u32(ctx, self + ALIST_CARD + off);
        if (!card) continue;
        const u32 rec = g_u32(ctx, self + ALIST_REC + off);
        if (rec && g_s8(ctx, rec + ALIST_CARD_SUPPRESS) > 0) continue;
        const s32 scope = g_s8(ctx, card + ALIST_CARD_SCOPE);
        s32 include = 0;
        if (scope == ALIST_SCOPE_TEAM) {
            const u32 player_team_obj = g_u32(ctx, self + player_team);
            if (player_team_obj) {
                const u32 slot_team_obj = g_u32(ctx, self + ALIST_TEAM + off);
                if (slot_team_obj && g_u32(ctx, player_team_obj + ALIST_TEAM_ID) == g_u32(ctx, slot_team_obj + ALIST_TEAM_ID))
                    include = 1;
            }
        } else if (scope == ALIST_SCOPE_ALL) {
            include = 1;
        } else if (scope == ALIST_SCOPE_SELF && i == player) {
            include = 1;
        }
        if (include) {
            const u32 n = g_u32(ctx, self + ALIST_COUNT);
            g_w32(ctx, self + ALIST_SORTED + n * 4, (u32)i);
            g_w32(ctx, self + ALIST_COUNT, n + 1);
        }
    }
    /* Step 3: sort the collected slots into the effect arrays. */
    guest_call(ctx, PSO3_AssistList_BuildEffectCodes, self);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, self + ALIST_COUNT);
}

/* PSO3_AssistList_BuildEffectCodes(self) (original: 0x80269354): clear the effect arrays; if any
 * active slot carries a suppression code (9 / 10) the list is suppressed (effect count stays 0).
 * Otherwise bubble-sort the slot indices by the card record's priority (ascending) and copy the
 * sorted codes / card objects into the effect arrays. */
void port_AssistList_BuildEffectCodes(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    for (s32 i = 0; i < ASSIST_SLOTS; i++) {
        g_w32(ctx, self + ALIST_ECODE + (u32)i * 4, 0);
        g_w32(ctx, self + ALIST_ECARD + (u32)i * 4, 0);
    }
    g_w32(ctx, self + ALIST_ECOUNT, 0);
    const u32 count = g_u32(ctx, self + ALIST_COUNT);
    if (!count) return;
    /* A suppression code among the active slots leaves the effect list empty. */
    for (u32 i = 0; i < count; i++) {
        const u32 slot = g_u32(ctx, self + ALIST_SORTED + i * 4);
        const s32 code = (s32)g_u32(ctx, self + ALIST_CODE + slot * 4);
        if (code >= ASSIST_CODE_SUPPRESS_FIRST && code < ASSIST_CODE_SUPPRESS_END) return;
    }
    /* Bubble-sort the slot indices by record priority, ascending. */
    for (u32 i = 0; i + 1 < count; i++) {
        for (u32 j = i + 1; j < count; j++) {
            const u32 si = g_u32(ctx, self + ALIST_SORTED + i * 4);
            const u32 sj = g_u32(ctx, self + ALIST_SORTED + j * 4);
            const u32 ri = g_u32(ctx, self + ALIST_REC + si * 4);
            const u32 rj = g_u32(ctx, self + ALIST_REC + sj * 4);
            if (g_s16(ctx, ri + ALIST_REC_PRIO) > g_s16(ctx, rj + ALIST_REC_PRIO)) {
                g_w32(ctx, self + ALIST_SORTED + i * 4, sj);
                g_w32(ctx, self + ALIST_SORTED + j * 4, si);
            }
        }
    }
    /* Copy the sorted codes / card objects into the effect arrays. */
    g_w32(ctx, self + ALIST_ECOUNT, count);
    for (u32 i = 0; i < count; i++) {
        const u32 slot = g_u32(ctx, self + ALIST_SORTED + i * 4);
        g_w32(ctx, self + ALIST_ECODE + i * 4, g_u32(ctx, self + ALIST_CODE + slot * 4));
        g_w32(ctx, self + ALIST_ECARD + i * 4, g_u32(ctx, self + ALIST_CARD + slot * 4));
    }
}

/* PSO3_AssistList_GetEffectCodeAt(self, index) (original: 0x8026925C): the effect code at a
 * sorted position (0 = out of range). */
void port_AssistList_GetEffectCodeAt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 index = (s32)ctx->gpr[4];
    if (index < 0 || (u32)index >= g_u32(ctx, self + ALIST_ECOUNT))
        ctx->gpr[3] = 0;
    else
        ctx->gpr[3] = g_u32(ctx, self + ALIST_ECODE + (u32)index * 4);
}
