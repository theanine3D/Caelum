/* Hot-function batch131 (2026-11-27 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch131.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/* Player object (PSO3_Player_*) fields used by CommitAction. */
enum {
    PLAYER_SLOT = 0x40,              /* s16: player slot (battle side) number */
    PLAYER_BATTLE_CTX = 0x1ED4,      /* battle context pointer */
    PLAYER_STAT_TOTAL_ACTIONS = 0x1EE6, /* u16 counter: every counted target/card */
    PLAYER_STAT_ATTACK_A = 0x1EEA,   /* u16 counter: attack kinds 0x1E/0x22/0x23 */
    PLAYER_STAT_ATTACK_B = 0x1EEC,   /* u16 counter: attack kinds 0x20/0x21/0x24 */
    PLAYER_STAT_OWN_CARDS = 0x1EF0,  /* u16 counter: finalized card belongs to this player */
    PLAYER_STAT_OTHER_CARDS = 0x1EF2 /* u16 counter: finalized card belongs to another player */
};
/* Battle context field. */
enum { BATTLE_CTX_PLAN = 0x1B44 };   /* plan object whose cost pool is queried */
/* Card object fields. */
enum { CARD_FLAGS = 0x50, CARD_FLAG_ACTED = 0x100, CARD_ACTION_KIND = 0x56 };
/* Card record field. */
enum { RECORD_KIND = 0x96 };
/* Action record fields (r4 of CommitAction). */
enum {
    ACT_CARD_HANDLE = 4,             /* s16: handle of the acting card */
    ACT_COST_BYTE = 3,               /* u8: copied to the card at CARD_ACTION_KIND */
    ACT_END_VALUE = 6,               /* s16: copied into pool-1 packet */
    ACT_POOL1_HANDLES = 8,           /* s16 list (-1 terminated): pool-1 targets */
    ACT_HANDLES = 0x50               /* s16 list (-1 terminated): target / hand card handles */
};
/* Battle event packet layout (pool 2 at sp+0x24, pool 1 at sp+8). */
enum {
    STK_PKT_POOL1 = 8, STK_PKT_POOL1_SLOT = 0x10, STK_PKT_POOL1_FLAG = 0x11,
    STK_PKT_POOL1_VALUE = 0x12, STK_PKT_POOL1_END = 0x14,
    STK_PKT_POOL2 = 0x24, STK_PKT_POOL2_SLOT = 0x2C, STK_PKT_POOL2_COUNT = 0x2D, STK_PKT_POOL2_VALUE = 0x2E,
    PKT_POOL2_TARGETS = 0xC          /* u16 target list inside the pool-2 packet */
};

/** 8023AD94 PSO3_Player_CommitAction (167 instructions). r3 = player, r4 = action record. Marks the acting card, pays the
 *  cost, then depending on the cost pool (1 or 2) declares/finalizes the targets, counts statistics and sends a battle
 *  event packet; finally returns the hand cards listed in the record (handle in r4) to the deck and publishes the
 *  state. Returns 1. */
void port_Player_CommitAction(CPUState* ctx) {
    const u32 self = ctx->gpr[3], act = ctx->gpr[4];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];  /* callee-saved r27-r31 */
    const u32 sp = port_frame_enter(ctx, 0x60);
    ctx->gpr[29] = self;
    ctx->gpr[30] = act;
    /* cost pool of the battle plan: 1 or 2 selects the packet flavour below */
    const u32 pool = guest_call(ctx, PSO3_Plan_GetCostPool, g_u32(ctx, g_u32(ctx, self + PLAYER_BATTLE_CTX) + BATTLE_CTX_PLAN));
    ctx->gpr[28] = pool;
    u32 card = guest_call(ctx, PSO3_Ctx_GetCardByHandle_8023FC50, g_u32(ctx, self + PLAYER_BATTLE_CTX), (u32)g_s16(ctx, act + ACT_CARD_HANDLE));
    /* mark the acting card as having acted, then pay the cost */
    if (card) g_w32(ctx, card + CARD_FLAGS, g_u32(ctx, card + CARD_FLAGS) | CARD_FLAG_ACTED);
    guest_call(ctx, PSO3_Session_TryPayCost, self, act, 1);

    /* pool 2: declare the targets of the attack and send one event packet */
    if (pool == 2) {
        const u32 pkt = sp + STK_PKT_POOL2;
        guest_call(ctx, PSO3_GetGlobalByte6CCC_Thunk, pkt);
        g_w8(ctx, sp + STK_PKT_POOL2_SLOT, (u32)g_s16(ctx, self + PLAYER_SLOT));
        const u32 v = guest_call(ctx, PSO3_Object_Get28B_80242B04, g_u32(ctx, self + PLAYER_BATTLE_CTX));
        g_w16(ctx, sp + STK_PKT_POOL2_VALUE, v);
        g_w8(ctx, sp + STK_PKT_POOL2_COUNT, 0);
        card = guest_call(ctx, PSO3_Ctx_GetCardByHandle_8023FC50, g_u32(ctx, self + PLAYER_BATTLE_CTX), (u32)g_s16(ctx, act + ACT_CARD_HANDLE));
        ctx->gpr[31] = card;
        if (card) {
            g_w8(ctx, card + CARD_ACTION_KIND, g_u8(ctx, act + ACT_COST_BYTE));
            u32 i = 0;                                      /* r28: byte index into the 16-bit target list */
            for (;;) {
                const u32 off = i + ACT_HANDLES;
                ctx->gpr[27] = off;
                ctx->gpr[28] = i;
                guest_call(ctx, PSO3_Attack_DeclareTargets, card, (u32)g_s16(ctx, self + PLAYER_SLOT), act, (u32)g_s16(ctx, act + off));
                guest_call(ctx, PSO3_Object_SetField62, card, (u32)g_s16(ctx, act + off));
                const s32 target = g_s16(ctx, act + off);
                if (target != -1) {
                    g_w16(ctx, pkt + i + PKT_POOL2_TARGETS, (u32)target);
                    g_w8(ctx, sp + STK_PKT_POOL2_COUNT, g_u8(ctx, sp + STK_PKT_POOL2_COUNT) + 1);
                }
                const u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved_8023FB58, g_u32(ctx, self + PLAYER_BATTLE_CTX), (u32)g_s16(ctx, act + off));
                if (rec) {
                    const s32 kind = g_s16(ctx, rec + RECORD_KIND);
                    if (kind == 0x1E || kind == 0x22 || kind == 0x23)
                        g_w16(ctx, self + PLAYER_STAT_ATTACK_A, g_u16(ctx, self + PLAYER_STAT_ATTACK_A) + 1);
                    else if (kind == 0x20 || kind == 0x21 || kind == 0x24)
                        g_w16(ctx, self + PLAYER_STAT_ATTACK_B, g_u16(ctx, self + PLAYER_STAT_ATTACK_B) + 1);
                    g_w16(ctx, self + PLAYER_STAT_TOTAL_ACTIONS, g_u16(ctx, self + PLAYER_STAT_TOTAL_ACTIONS) + 1);
                }
                i += 2;
                if (g_s16(ctx, act + i + ACT_HANDLES) == -1) break;
            }
            ctx->gpr[28] = i;
            if ((s8)g_u8(ctx, sp + STK_PKT_POOL2_COUNT) > 0) {
                guest_call(ctx, PSO3_ByteSwap16At2And16Alt10, pkt);
                guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, g_u32(ctx, self + PLAYER_BATTLE_CTX), pkt);   /* PSO3_Battle_SendEventPacket (network) */
            }
        }
    /* pool 1: finalize every card in the handle list, count statistics, send one event packet */
    } else if (pool == 1) {
        const u32 pkt = sp + STK_PKT_POOL1;
        guest_call(ctx, PSO3_GetGlobalByte6CCC_Thunk, pkt);
        g_w8(ctx, sp + STK_PKT_POOL1_SLOT, (u32)g_s16(ctx, self + PLAYER_SLOT));
        const u32 v = guest_call(ctx, PSO3_Object_Get28B_80242B04, g_u32(ctx, self + PLAYER_BATTLE_CTX));
        g_w16(ctx, sp + STK_PKT_POOL1_VALUE, v);
        u32 p = act + ACT_POOL1_HANDLES;                                    /* r27: walks the 16-bit handle list at act+8 */
        for (;;) {
            ctx->gpr[27] = p;
            const s32 handle = g_s16(ctx, p);
            if (handle == -1) break;
            const u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle_8023FC50, g_u32(ctx, self + PLAYER_BATTLE_CTX), (u32)handle);
            ctx->gpr[28] = c;
            if (c) {
                guest_call(ctx, PSO3_Attack_Finalize, c, (u32)g_s16(ctx, self + PLAYER_SLOT), act);
                const u32 slot = guest_call(ctx, PSO3_Card_GetPlayerSlot_80238D88, c);
                if (g_s16(ctx, self + PLAYER_SLOT) == (s16)slot)
                    g_w16(ctx, self + PLAYER_STAT_OWN_CARDS, g_u16(ctx, self + PLAYER_STAT_OWN_CARDS) + 1);
                else
                    g_w16(ctx, self + PLAYER_STAT_OTHER_CARDS, g_u16(ctx, self + PLAYER_STAT_OTHER_CARDS) + 1);
                g_w16(ctx, self + PLAYER_STAT_TOTAL_ACTIONS, g_u16(ctx, self + PLAYER_STAT_TOTAL_ACTIONS) + 1);
            }
            p += 2;
        }
        g_w16(ctx, sp + STK_PKT_POOL1_END, (u32)g_s16(ctx, act + ACT_END_VALUE));
        g_w8(ctx, sp + STK_PKT_POOL1_FLAG, 1);
        guest_call(ctx, PSO3_ByteSwap16At2And16Alt10, pkt);
        guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, g_u32(ctx, self + PLAYER_BATTLE_CTX), pkt);   /* PSO3_Battle_SendEventPacket (network) */
    }

    /* return every hand card listed at act+0x50.. to the deck: 8023b000 lhax r4 = the handle, passed in r4 */
    for (u32 k = 0;; k += 2) {
        ctx->gpr[31] = k;
        const s32 handle = g_s16(ctx, act + ACT_HANDLES + k);
        if (handle == -1) break;
        guest_call(ctx, PSO3_Player_ReturnHandCardToDeck_8023C4F0, self, (u32)handle);    /* PSO3_Player_ReturnHandCardToDeck(player, handle) */
    }
    guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
    ctx->gpr[3] = 1;
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x60);
}

/* TWindowTradeCtrl fields. */
enum {
    TRADECTRL_VTABLE = 0x18, TRADECTRL_FLAG_1C = 0x1C, TRADECTRL_FIELD_1E = 0x1E, TRADECTRL_FIELD_20 = 0x20,
    TRADECTRL_PRESET = 0x24,         /* ctor arg5: window preset id */
    TRADECTRL_ARG6 = 0x28,           /* ctor arg6 */
    TRADECTRL_OWNER = 0x2C,          /* ctor arg4: owner object */
    TRADECTRL_WIN_30 = 0x30, TRADECTRL_WIN_34 = 0x34, TRADECTRL_OBJ_38 = 0x38, TRADECTRL_WIN_3C = 0x3C,
    TRADECTRL_WIN_40 = 0x40, TRADECTRL_WIN_44 = 0x44, TRADECTRL_WIN_48 = 0x48,
    TRADECTRL_OBJ_4C = 0x4C          /* UI object marked for delete in the dtor */
};
#define TRADECTRL_CLASS_ID_PTR (0x80581F20u - 0x6AA8u) /* small-data word stored at self+0 by the ctor */

/** 8029FEC8 PSO3_TWindowTradeCtrl_Dtor (82 instructions). Trade-window controller destructor: releases its child
 *  windows/objects (fields 0x2C..0x4C), resets the window presets, runs the TObject destructor and frees the object when
 *  the delete flag (arg4, signed 16-bit) is positive. Returns the object pointer. */
void port_TWindowTradeCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        /* restore the class vtable, then release children in reverse creation order */
        g_w32(ctx, self + TRADECTRL_VTABLE, VTABLE_TWindowTradeCtrl);
        if (g_u32(ctx, self + TRADECTRL_OWNER)) {
            guest_call(ctx, PSO3_Object_ClearField2c, g_u32(ctx, self + TRADECTRL_OWNER), self);
            g_w32(ctx, self + TRADECTRL_OWNER, 0);
        }
        if (g_u32(ctx, self + TRADECTRL_OBJ_4C)) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_Thunk, g_u32(ctx, self + TRADECTRL_OBJ_4C));
            g_w32(ctx, self + TRADECTRL_OBJ_4C, 0);
        }
        if (g_u32(ctx, self + TRADECTRL_WIN_48)) {
            guest_call(ctx, PSO3_Window_Close, g_u32(ctx, self + TRADECTRL_WIN_48));
            g_w32(ctx, self + TRADECTRL_WIN_48, 0);
        }
        if (g_u32(ctx, self + TRADECTRL_WIN_44)) {
            guest_call(ctx, PSO3_Window_Close, g_u32(ctx, self + TRADECTRL_WIN_44));
            g_w32(ctx, self + TRADECTRL_WIN_44, 0);
        }
        if (g_u32(ctx, self + TRADECTRL_WIN_40)) {
            guest_call(ctx, PSO3_Window_Close, g_u32(ctx, self + TRADECTRL_WIN_40));
            g_w32(ctx, self + TRADECTRL_WIN_40, 0);
        }
        if (g_u32(ctx, self + TRADECTRL_WIN_3C)) {
            guest_call(ctx, PSO3_Window_Close, g_u32(ctx, self + TRADECTRL_WIN_3C));
            g_w32(ctx, self + TRADECTRL_WIN_3C, 0);
        }
        if (g_u32(ctx, self + TRADECTRL_OBJ_38)) {
            guest_call(ctx, PSO3_UIObject_DeleteWrap, g_u32(ctx, self + TRADECTRL_OBJ_38));
            g_w32(ctx, self + TRADECTRL_OBJ_38, 0);
        }
        if (g_u32(ctx, self + TRADECTRL_WIN_34)) {
            guest_call(ctx, PSO3_Window_Close, g_u32(ctx, self + TRADECTRL_WIN_34));
            g_w32(ctx, self + TRADECTRL_WIN_34, 0);
        }
        if (g_u32(ctx, self + TRADECTRL_WIN_30)) {
            guest_call(ctx, PSO3_Window_Close, g_u32(ctx, self + TRADECTRL_WIN_30));
            g_w32(ctx, self + TRADECTRL_WIN_30, 0);
        }
        /* reset the window presets, run the base destructor and free when flag > 0 */
        guest_call(ctx, PSO3_Window_ApplyPreset_ThunkC, g_u32(ctx, self + TRADECTRL_PRESET));
        guest_call(ctx, PSO3_Window_ApplyPreset_ThunkJ, g_u32(ctx, self + TRADECTRL_PRESET));
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802A0010 PSO3_TWindowTradeCtrl_Ctor (48 instructions). Trade-window controller constructor: TObject ctor, vtable
 *  and fields (0x24 = arg5, 0x28 = arg6, 0x2C = arg4 owner), applies the window presets, then registers with the owner
 *  (or marks itself for delete when there is none). Returns the object pointer. */
void port_TWindowTradeCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4], preset = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[28] = self;
    ctx->gpr[29] = owner;
    ctx->gpr[30] = preset;
    ctx->gpr[31] = arg6;
    /* base ctor, vtable, then clear every child slot */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, owner, preset, arg6);
    g_w32(ctx, self + TRADECTRL_VTABLE, VTABLE_TWindowTradeCtrl);
    g_w32(ctx, self + 0x00, g_u32(ctx, TRADECTRL_CLASS_ID_PTR));
    g_w8(ctx, self + TRADECTRL_FLAG_1C, 0);
    g_w32(ctx, self + TRADECTRL_FIELD_20, 0);
    g_w32(ctx, self + TRADECTRL_PRESET, preset);
    g_w32(ctx, self + TRADECTRL_ARG6, arg6);
    g_w32(ctx, self + TRADECTRL_OWNER, owner);
    g_w32(ctx, self + TRADECTRL_WIN_30, 0);
    g_w32(ctx, self + TRADECTRL_WIN_34, 0);
    g_w32(ctx, self + TRADECTRL_OBJ_38, 0);
    g_w32(ctx, self + TRADECTRL_WIN_3C, 0);
    g_w32(ctx, self + TRADECTRL_WIN_40, 0);
    g_w32(ctx, self + TRADECTRL_WIN_44, 0);
    g_w32(ctx, self + TRADECTRL_WIN_48, 0);
    g_w32(ctx, self + TRADECTRL_OBJ_4C, 0);
    g_w16(ctx, self + TRADECTRL_FIELD_1E, 0xFFFF);
    /* apply the window presets, then register with the owner or mark for delete */
    guest_call(ctx, PSO3_Window_ApplyPreset_ThunkK, g_u32(ctx, self + TRADECTRL_PRESET));
    guest_call(ctx, PSO3_Window_ApplyDefaultPreset, g_u32(ctx, self + TRADECTRL_PRESET));
    if (g_u32(ctx, self + TRADECTRL_OWNER)) guest_call(ctx, PSO3_Object_SetField2c, g_u32(ctx, self + TRADECTRL_OWNER), self);
    else guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    ctx->gpr[3] = self;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* Table of 9 {s16 threshold, s16 value} entries (see port_Table9_GetThresholdValue). */
#define THRESHOLD_TABLE G_THRESHOLD_TABLE
enum { THRESHOLD_ENTRIES = 9, THRESHOLD_NONE = 0x3E7, THRESHOLD_LAST_VALUE = 0x26 };

/** 802A0DF4 PSO3_Table9_GetThresholdValue (21 instructions). Looks through a table of 9 {threshold, value} s16 pairs at
 *  0x804F2548 (lis -0x7fb1; addi 0x2548): returns the value of the first entry whose threshold is below 999 and not
 *  above arg3 (signed); if none matches, the value of the last entry (offset 0x26). */
void port_Table9_GetThresholdValue(CPUState* ctx) {
    const s32 key = (s32)ctx->gpr[3];
    const u32 table = THRESHOLD_TABLE;   /* lis -0x7fb1; addi 0x2548 */
    /* first entry with a real threshold (< 999) that key reaches wins */
    for (u32 i = 0; i < THRESHOLD_ENTRIES; i++) {
        const s32 threshold = g_s16(ctx, table + i * 4);
        if (threshold < THRESHOLD_NONE && key >= threshold) {
            ctx->gpr[3] = (u32)g_s16(ctx, table + i * 4 + 2);
            return;
        }
    }
    /* no match: the last entry's value */
    ctx->gpr[3] = (u32)g_s16(ctx, table + THRESHOLD_LAST_VALUE);
}

/* TCCAdBattleResult_Team fields. */
enum { RESULT_NAMES = 0x190, RESULT_NAME_PLAYER_STRIDE = 0xA0, RESULT_NAME_SLOT_STRIDE = 0x14 };

/** 802A291C PSO3_TCCAdBattleResult_Team_CreatePlayerPanel (45 instructions). Fetches the player info and name for
 *  player arg6 (name written into self + 0x190 + arg7*0xA0 + arg4*0x14), then creates / gets the status panel for the
 *  player's block card unless it is a base character id. Returns the panel or 0. */
void port_TCCAdBattleResult_Team_CreatePlayerPanel(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[27] = self; ctx->gpr[28] = arg4; ctx->gpr[29] = arg5; ctx->gpr[30] = arg6; ctx->gpr[31] = arg7;
    /* fetch the player info and write the player name into the name table */
    guest_call(ctx, PSO3_Battle_GetPlayerInfo54, (u32)(s32)(s16)arg6);
    guest_call(ctx, PSO3_BattleResult_GetPlayerName, arg6, self + (arg7 * RESULT_NAME_PLAYER_STRIDE + arg4 * RESULT_NAME_SLOT_STRIDE + RESULT_NAMES));
    /* player block -> its card id; base characters get no panel */
    const u32 block = guest_call(ctx, PSO3_Battle_GetPlayerBlock8C, (u32)(s32)(s16)arg6);
    if (block == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 cardRef = (u32)g_s16(ctx, block);
        const u32 cardId = (u32)(s32)(s16)guest_call(ctx, PSO3_CardRef_ToDeckCardId, cardRef);
        ctx->gpr[31] = cardId;
        if (guest_call(ctx, PSO3_Card_IsBaseCharId29b_Thunk, cardId) != 0) ctx->gpr[3] = 0;
        else guest_call(ctx, PSO3_AdStatusPanel_GetOrCreate, self, 7, 0, arg6, arg5, cardId);
    }
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* FUN_802a4258 object fields. */
enum {
    H131_FLAGS = 0x1C, H131_STATE = 0x24, H131_FIRST_A = 0x2C, H131_SECOND_A = 0x30,
    H131_FIRST_B = 0x34, H131_SECOND_B = 0x38, H131_SRC_FIRST = 8, H131_SRC_SECOND = 0xC
};
#define H131_KEY_PTR (0x80581F20u - 0x5BB8u)   /* small-data word compared against the copied values */

/** 802A4258 FUN_802a4258 (35 instructions). Leaf: copies the two values at arg4+8 / arg4+0xC into self+0x2C/0x34 and
 *  0x30/0x38; if either equals the small-data word at r13-0x5BB8, maps self+0x24 through a jump table (states 0,2,4,10
 *  -> 2; states 1,3,6,7 -> 7; others and values > 10 unchanged); finally sets bit 0 of self+0x1C. */
void port_h131_802A4258(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 first = g_u32(ctx, src + H131_SRC_FIRST), second = g_u32(ctx, src + H131_SRC_SECOND);
    g_w32(ctx, self + H131_FIRST_A, first);
    g_w32(ctx, self + H131_FIRST_B, first);
    g_w32(ctx, self + H131_SECOND_A, second);
    g_w32(ctx, self + H131_SECOND_B, second);
    const u32 key = g_u32(ctx, H131_KEY_PTR);
    if (first == key || second == key) {
        const u32 state = g_u32(ctx, self + H131_STATE);
        if (state <= 10) {
            /* jump table at 0x8047FE20 (lis -0x7fb8; addi -0x1e0): A = set 2, B = set 7, skip = unchanged */
            static const u8 kind[11] = { 'A', 'B', 'A', 'B', 'A', 0, 'B', 'B', 0, 0, 'A' };
            if (kind[state] == 'A') g_w32(ctx, self + H131_STATE, 2);
            else if (kind[state] == 'B') g_w32(ctx, self + H131_STATE, 7);
        }
    }
    g_w32(ctx, self + H131_FLAGS, g_u32(ctx, self + H131_FLAGS) | 1);
}

/* Object with a notify value at 0x110. */
enum { NOTIFY_VALUE = 0x110 };

/** 802A62B8 PSO3_Object_Set110AndNotify (16 instructions). Stores arg4 at self+0x110, then if the global object from
 *  0x801A5A84 exists passes it the new value (0x801A5A8C). */
void port_Object_Set110AndNotify(CPUState* ctx) {
    const u32 self = ctx->gpr[3], value = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    g_w32(ctx, self + NOTIFY_VALUE, value);
    const u32 global = guest_call(ctx, PSO3_Global_Get4ad0);
    if (global) guest_call(ctx, PSO3_Global_Set4ac4, global, g_u32(ctx, self + NOTIFY_VALUE));
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
