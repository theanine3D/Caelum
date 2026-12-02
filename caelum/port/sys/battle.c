/* Hot-function batch114 (2026-11-25 recordings audit): next 50 most-called unported functions (pso_ep3_ports_batch114.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Layout object of a menu (MF_LAYOUT_OBJ) and the layout element embedded LAYOUT_ELEM_OFFSET bytes into it. */
enum { MF_LAYOUT_OBJ = 0x6C, LAYOUT_ELEM_OFFSET = 0x1C };

/* Vtable slots of the card ruler / request objects and the active action list (called through obj+8 or the vtable pointer). */
enum { SETCARD_VT_NOTIFY = 0x24, SETCARD_VT_GET_ACTION = 0x58, SETCARD_VT_ACTIVE_UPDATE = 0x74 };

/* helper from draft 1 */
/* the layout element of the menu (+0x6C) shifted by 0x1C, or 0 when the menu has no layout */
static u32 h114_g1_Elem(CPUState* ctx, u32 self) {
    const u32 layout = g_u32(ctx, self + MF_LAYOUT_OBJ);
    return layout ? layout + LAYOUT_ELEM_OFFSET : 0;
}

/* helper from draft 2 */
/* mirror a callee-saved register the original keeps a value in, and return the value */
static u32 h114_g2_m(CPUState* ctx, unsigned reg, u32 value) { ctx->gpr[reg] = value; return value; }

/* Fields of the CardReq_Defense request object (self). */
enum {
    DEFREQ_STATE        = 0x14,   /* s32: state of the request (0 pick defender, 1 choose defense, 3/5/6/7 = next steps) */
    DEFREQ_DELAY        = 0x18,   /* s32: wait before the next step (0x3C = 60 frames when a defense is still possible) */
    DEFREQ_CHOSEN_SLOT  = 0x24,   /* s16: owner slot (hand card +0x18) of the chosen defense card, -1 = none */
    DEFREQ_FIELD_26     = 0x26,   /* s16: pool card id handed to CanUseDefense in state 1, -1 = none */
    DEFREQ_DEFENDER_ID  = 0x28,   /* s16: card id of the defender picked in state 0, -1 = none */
    DEFREQ_FIELD_1C     = 0x1C    /* embedded record handed to CanUseDefense */
};
/* Fields of a card in the team hand list. */
enum {
    HANDCARD_ID         = 0x00,   /* s16: card id, -1 = none */
    HANDCARD_OWNER_IDX  = 0x18,   /* s16: index used with FindSlotByIdOffset220 */
    HANDCARD_FIELD_1A   = 0x1A    /* s16: -1 = still usable */
};
/* Fields of a card slot found with FindSlotByIdOffset220. */
enum {
    DEFSLOT_SEAT        = 0x00,   /* s8: seat index of the owner */
    DEFSLOT_KIND        = 0x04,   /* s16: kind, 0 and 1 score best */
    DEFSLOT_COST        = 0x1C,   /* s8: counts against the score (x3) */
    DEFSLOT_FLAGS       = 0x28    /* u32: bit 8 = cannot defend */
};
enum { POOLCARD_ID = 0x08 };
enum { SETCARD_POOL_ARG = 0x14 };   /* field of the SetCard request (see below): handed to ActionPool_FindCard */
enum { ENTRY_SLOT_BLOCK = 0x220 };   /* active list entry: card slot lookup block passed to CanUseDefense */      /* s16: card id of an action-pool entry */
/* Stack slots of the two CardReq_Defense states. */
enum {
    STK_DEF_OUT         = 0x08,   /* out parameter of CanUseDefense */
    STK_CANDIDATES      = 0x0C,   /* s16[]: candidate owner slots */
    STK_SCORES          = 0x54,   /* s32[]: their scores */
    STK_BIAS_HI         = 0xE8,   /* int-to-float bias double: high word 0x43300000 */
    STK_BIAS_LO         = 0xEC,   /* low word: random value ^ 0x80000000 */
    STK_FCTIW_HI        = 0xF0,
    STK_FCTIW_LO        = 0xF4    /* the integer result of fctiw */
};
#define SCORE_INITIAL_BEST  (-100000)   /* lis -2; addi 0x7960 */
#define F32_255_0           (GUEST_R2 - 0x47F8)  /* f32 255.0: random range */
#define F32_RAND_SCALE      (GUEST_R2 - 0x47F4)  /* f32 2^-15 (3.0517578125e-05): scales the 15-bit rand() to 0..1 */

/* CardReq_Defense state 0: pick the defender card of the acting team's hand that can use a defense.
 * Returns the r3 the original leaves on the way out. */
static u32 h114_g2_pick_defender(CPUState* ctx, u32 sp, u32 self) {
    u32 list = guest_call(ctx, PSO3_ActionList_FindActive, self);
    const s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, list);                    /* PSO3_Card_GetSeatIndex; r30 */
    h114_g2_m(ctx, 30, (u32)seat);
    g_w16(ctx, self + DEFREQ_FIELD_26, 0xFFFF);
    g_w16(ctx, self + DEFREQ_DEFENDER_ID, 0xFFFF);
    g_w16(ctx, self + DEFREQ_CHOSEN_SLOT, 0xFFFF);
    int ownSeatSeen = 0;                                                         /* r27 */
    h114_g2_m(ctx, 27, 0);
    list = guest_call(ctx, PSO3_ActionList_FindActive, self);
    const s32 handCount = (s32)guest_call(ctx, PSO3_Battle_TeamHandCount, list);               /* PSO3_Battle_TeamHandCount; r28 */
    h114_g2_m(ctx, 28, (u32)handCount);
    if (handCount == 0) {
        g_w32(ctx, self + DEFREQ_DELAY, 0);
        g_w32(ctx, self + DEFREQ_STATE, 7);
        ctx->cr &= ~0x02000000u;                                                 /* crclr 6 */
        return guest_call(ctx, SDK_OSReport, G_STR_SKIPDEF_EMPTY_ACTLIST);                        /* OSReport("SkipDef by empty actlist!!!") */
    }
    for (s32 i = 0; i < handCount && g_s16(ctx, self + DEFREQ_DEFENDER_ID) == -1 && g_s16(ctx, self + DEFREQ_CHOSEN_SLOT) == -1; i++) {
        h114_g2_m(ctx, 29, (u32)i);
        list = guest_call(ctx, PSO3_ActionList_FindActive, self);
        const u32 card = h114_g2_m(ctx, 23, guest_call(ctx, PSO3_Battle_GetTeamHandCardAt, list, (u32)i));
        if (card == 0) continue;
        if (g_s16(ctx, card + HANDCARD_FIELD_1A) != -1) continue;
        list = guest_call(ctx, PSO3_ActionList_FindActive, self);
        const u32 slot = h114_g2_m(ctx, 22, guest_call(ctx, PSO3_Card_FindSlotByIdOffset220, list, (u32)g_s16(ctx, card + HANDCARD_OWNER_IDX)));  /* FindSlotByIdOffset220 */
        if (slot == 0) continue;
        if ((s32)(s8)g_u8(ctx, slot + DEFSLOT_SEAT) == seat) { ownSeatSeen = 1; h114_g2_m(ctx, 27, 1); }
        for (s32 k = 1; k < 7; k++) {
            h114_g2_m(ctx, 24, (u32)k);
            const u32 pool = h114_g2_m(ctx, 21, guest_call(ctx, PSO3_ActionPool_FindCard, self, (u32)k, 0xFFFFFFFFu));
            if (pool != 0 && slot != 0 && (g_u32(ctx, slot + DEFSLOT_FLAGS) & 8) == 0 && g_s16(ctx, card + HANDCARD_FIELD_1A) == -1) {
                list = guest_call(ctx, PSO3_ActionList_FindActive, self);
                const u32 ok = guest_call(ctx, PSO3_CardReq_Defense_CanUseDefense,
                                          (u32)g_s16(ctx, card + HANDCARD_OWNER_IDX), (u32)g_s16(ctx, pool + POOLCARD_ID), (u32)g_s16(ctx, card + HANDCARD_ID),
                                          (u32)seat, list + ENTRY_SLOT_BLOCK, sp + STK_DEF_OUT, 0, self + DEFREQ_FIELD_1C);
                if (ok != 0) {
                    g_w16(ctx, self + DEFREQ_DEFENDER_ID, g_u16(ctx, card + HANDCARD_ID));
                    break;
                }
            }
        }
    }
    if (g_s16(ctx, self + DEFREQ_DEFENDER_ID) == -1) {
        int giveUp = 0;
        if (ownSeatSeen) {
            list = guest_call(ctx, PSO3_ActionList_FindActive, self);
            if ((s32)guest_call(ctx, PSO3_Object_Get3cE_801E509C, list) <= 1) {
                list = guest_call(ctx, PSO3_ActionList_FindActive, self);
                if (guest_call(ctx, PSO3_Object_Get78Bit0, list) == 0) giveUp = 1;
            }
        }
        if (!giveUp) {
            list = guest_call(ctx, PSO3_ActionList_FindActive, self);
            const u32 bit = guest_call(ctx, PSO3_Object_Get78Bit0, list);
            g_w32(ctx, self + DEFREQ_DELAY, bit != 0 ? 0x3C : 0);
            g_w32(ctx, self + DEFREQ_STATE, 7);
            return bit;
        }
    }
    g_w32(ctx, self + DEFREQ_STATE, 3);
    g_w32(ctx, self + DEFREQ_DELAY, 0);
    return 3;
}

/* CardReq_Defense state 1: among the hand cards that match the chosen defender id and can use a defense, score each and
 * pick one at random among the best. Locals: sp+0xC candidate card slots (s16 each), sp+0x54 scores (s32 each). */
static u32 h114_g2_choose_defense(CPUState* ctx, u32 sp, u32 self) {
    u32 list = guest_call(ctx, PSO3_ActionList_FindActive, self);
    const s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, list);                    /* r26 */
    h114_g2_m(ctx, 26, (u32)seat);
    list = guest_call(ctx, PSO3_ActionList_FindActive, self);
    const s32 handCount = (s32)guest_call(ctx, PSO3_Battle_TeamHandCount, list);               /* r28 */
    h114_g2_m(ctx, 28, (u32)handCount);
    s32 best = (s32)SCORE_INITIAL_BEST;                                                 /* lis -2; addi 0x7960 = -100000; r24 */
    u32 count = 0;                                                               /* r25: candidates */
    u32 ties = 0;                                                                /* r23: candidates sharing the best score */
    h114_g2_m(ctx, 24, (u32)best);
    for (s32 i = 0; i < handCount; i++) {
        h114_g2_m(ctx, 27, (u32)i);
        list = guest_call(ctx, PSO3_ActionList_FindActive, self);
        const u32 card = h114_g2_m(ctx, 29, guest_call(ctx, PSO3_Battle_GetTeamHandCardAt, list, (u32)i));
        if (card == 0) continue;
        if (g_s16(ctx, card + HANDCARD_FIELD_1A) != -1) continue;
        const s32 id = g_s16(ctx, card + HANDCARD_ID);
        if (id == -1) continue;
        const s32 idxs = (s32)h114_g2_m(ctx, 30, (u32)g_s16(ctx, card + HANDCARD_OWNER_IDX));
        if (idxs == -1) continue;
        if (id != g_s16(ctx, self + DEFREQ_DEFENDER_ID)) continue;
        list = guest_call(ctx, PSO3_ActionList_FindActive, self);
        const u32 slot = h114_g2_m(ctx, 30, guest_call(ctx, PSO3_Card_FindSlotByIdOffset220, list, (u32)idxs));
        if (slot == 0) continue;
        if (g_u32(ctx, slot + DEFSLOT_FLAGS) & 8) continue;
        if (g_s16(ctx, card + HANDCARD_FIELD_1A) != -1) continue;
        list = guest_call(ctx, PSO3_ActionList_FindActive, self);
        const u32 ok = guest_call(ctx, PSO3_CardReq_Defense_CanUseDefense, (u32)g_s16(ctx, card + HANDCARD_OWNER_IDX), (u32)g_s16(ctx, self + DEFREQ_FIELD_26),
                                  (u32)g_s16(ctx, card + HANDCARD_ID), (u32)seat, list + ENTRY_SLOT_BLOCK, 0, 0, 0);
        if (ok == 0) continue;
        const s32 kind = g_s16(ctx, slot + DEFSLOT_KIND);
        g_w16(ctx, sp + STK_CANDIDATES + count * 2, g_u16(ctx, card + HANDCARD_OWNER_IDX));
        s32 score = (kind == 0 || kind == 1) ? 1000 : 0;
        score -= (s32)(s8)g_u8(ctx, slot + DEFSLOT_COST) * 3;
        if (seat == (s32)(s8)g_u8(ctx, slot + DEFSLOT_SEAT)) score += 1;
        g_w32(ctx, sp + STK_SCORES + count * 4, (u32)score);
        if (score > best) { best = score; ties = 1; h114_g2_m(ctx, 24, (u32)best); h114_g2_m(ctx, 23, 1); }
        else if (score == best) { ties++; h114_g2_m(ctx, 23, ties); }
        count++;
        h114_g2_m(ctx, 25, count);
    }
    if (count == 1) {
        const u32 only = (u32)g_s16(ctx, sp + STK_CANDIDATES);
        g_w16(ctx, self + DEFREQ_CHOSEN_SLOT, only);
        g_w32(ctx, self + DEFREQ_STATE, 5);
        return only;
    }
    if ((s32)ties > 0) {
        const u32 rnd = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + STK_BIAS_LO, rnd ^ 0x80000000u);                                /* int to float through the 2^52 bias double */
        g_w32(ctx, sp + STK_BIAS_HI, 0x43300000u);
        set_fpr(ctx, 1, g_f32(ctx, F32_RAND_SCALE));
        ctx->fpr[3] = read_f64(ctx, G_BATTLE_I2F_BIAS_F64);                                   /* lis -0x7fbf; addi 0x4af8: bias double */
        ctx->fpr[2] = read_f64(ctx, sp + STK_BIAS_HI);
        set_fpr(ctx, 0, g_f32(ctx, F32_255_0));
        set_fpr(ctx, 2, (float)(ctx->fpr[2] - ctx->fpr[3]));                       /* fsubs */
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));                       /* fmuls */
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));                       /* fmuls */
        u64 bits = 0;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &bits)) { union { u64 u; double d; } x = { bits }; ctx->fpr[0] = x.d; }
        { union { u64 u; double d; } x; x.d = ctx->fpr[0]; g_w32(ctx, sp + STK_FCTIW_HI, (u32)(x.u >> 32)); g_w32(ctx, sp + STK_FCTIW_LO, (u32)x.u); }
        const u32 raw = g_u32(ctx, sp + STK_FCTIW_LO);
        const u32 quotient = (u32)port_div((s32)raw, (s32)ties);
        u32 remaining = raw - quotient * ties;                                   /* raw modulo ties */
        s32 k = 0;
        if ((s32)count > 0) {
            for (u32 n = 0; n < count; n++) {
                if (best == (s32)g_u32(ctx, sp + STK_SCORES + (u32)k * 4)) {
                    const int stop = remaining == 0;
                    remaining--;
                    if (stop) break;
                }
                k++;
            }
        }
        if (k < (s32)count) {
            g_w16(ctx, self + DEFREQ_CHOSEN_SLOT, (u32)g_s16(ctx, sp + STK_CANDIDATES + (u32)k * 2));
            list = guest_call(ctx, PSO3_ActionList_FindActive, self);
            const u32 method = g_u32(ctx, g_u32(ctx, list + 8) + SETCARD_VT_ACTIVE_UPDATE);          /* virtual call, vtable slot 0x74 */
            ctx->gpr[12] = method; ctx->ctr = method;
            return guest_call(ctx, method, list);
        }
    }
    g_w32(ctx, self + DEFREQ_DELAY, 0);
    g_w32(ctx, self + DEFREQ_STATE, 6);
    ctx->cr &= ~0x02000000u;                                                     /* crclr 6 */
    guest_call(ctx, SDK_OSReport, G_STR_SKIPDEF_EMPTY_ACTLIST_SUB2);                                   /* OSReport("SkipDef by empty actlist-sub2----!!!!!") */
    list = guest_call(ctx, PSO3_ActionList_FindActive, self);
    return guest_call(ctx, PSO3_Object_Inc108, list);
}

/* helper from draft 3 */
static u32 h114_g3_FirstFreePoolSlot(CPUState* ctx, u32 self) {
    u32 slot = 7;
    ctx->gpr[30] = slot;
    do {
        const u32 card = guest_call(ctx, PSO3_ActionPool_FindCard, self, slot, g_u32(ctx, self + SETCARD_POOL_ARG));
        if (card == 0 || g_s16(ctx, card + POOLCARD_ID) == -1) break;
        slot++;
        ctx->gpr[30] = slot;
    } while ((s32)slot < 0xF);
    return slot;
}

/* helper from draft 4 */
/* Vtable-call helper for CardClient_IssueRequest: obj->vtable[0x24/4](obj, result, text), the "log + notify" call. */
static void h114_g4_Notify(CPUState* ctx, u32 obj, u32 result, u32 text) {
    const u32 method = g_u32(ctx, g_u32(ctx, obj + 8) + SETCARD_VT_NOTIFY);
    ctx->gpr[12] = method; ctx->ctr = method;
    ctx->gpr[5] = text;
    guest_call(ctx, method, obj, result, text);
}

/* The local player's entry in the card-player table 0x804D6C30 (lis -0x7fb3; addi 0x6c30), indexed by the s16 at +0x5C. */
enum { BCTX_PLAYER_SLOT = 0x5C };   /* player object: s16 player slot */
static u32 h114_g4_PlayerEntry(CPUState* ctx, u32 self) {
    return g_u32(ctx, G_PLAYER_TABLE + ((u32)g_s16(ctx, self + BCTX_PLAYER_SLOT) << 2));
}

/* The stub (blr) + OSReport of the phase-log text 0x80414D5C that precede every phase call. */
static void h114_g4_Report(CPUState* ctx) {
    guest_call(ctx, PSO3_Stub_NoOp);
    ctx->cr &= ~0x02000000u;                        /* crclr cr1eq (variadic call) */
    guest_call(ctx, SDK_OSReport, G_STR_CARD_ENTRY_4D5C);      /* OSReport; lis -0x7fbf; addi 0x4d5c */
}

/* Fields of a TObjControl object. */
enum {
    OBJCTRL_VTABLE      = 0x18,   /* -> the TObjControl vtable */
    OBJCTRL_FIELD_1C    = 0x1C,   /* s16: set to 2 by the constructor */
    OBJCTRL_FIELD_1E    = 0x1E    /* s16: cleared by the constructor */
};

/** 80049E24 PSO3_TObjControl_Ctor (21 instructions). Base-object constructor, then installs the TObjControl vtable
 *  (0x80438920), a type word copied from small data, and the 16-bit fields +0x1C = 2, +0x1E = 0. Returns self. */
void port_TObjControl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* run the base-object constructor */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);                         /* PSO3_TObject_Ctor(self) */
    g_w32(ctx, self + OBJCTRL_VTABLE, VTABLE_TObjControl);                       /* lis -0x7fbc; addi -0x76e0: vtable */
    /* the type word comes from small data */
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TOBJCONTROL));
    g_w16(ctx, self + OBJCTRL_FIELD_1C, 2);
    g_w16(ctx, self + OBJCTRL_FIELD_1E, 0);
    /* return self */
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80097BE8 PSO3_Nop_Thunk14 (12 instructions). Calls the no-op stub 0x80026208 and returns self. */
void port_Nop_Thunk14(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* the stub does nothing; the thunk only returns self */
    guest_call(ctx, PSO3_Nop_80026208, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80120320 PSO3_ByteSwap16InPlace_Thunk8 (13 instructions). Byte-swaps the u16 at self, then runs
 *  ByteSwap16And32InPlace on self + 4. Argument: r3 = self. Returns what the last callee leaves in r3. */
void port_ByteSwap16InPlace_Thunk8(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* the u16 at the start of the record */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self);
    /* the 0x40-byte block that follows it */
    guest_call(ctx, PSO3_ByteSwap16And32InPlace, self + 4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Layout of the record port_ByteSwap16And32InPlace swaps. */
enum {
    BSWAPREC_U16_2      = 0x02,   /* u16 fields before the u32 block (swapped in the order +2, +4, +0xC, +8, +0xA) */
    BSWAPREC_U16_4      = 0x04,
    BSWAPREC_U16_8      = 0x08,
    BSWAPREC_U16_A      = 0x0A,
    BSWAPREC_U16_C      = 0x0C,
    BSWAPREC_U16_3C     = 0x3C,   /* u16 fields after the u32 block */
    BSWAPREC_U16_3E     = 0x3E,
    BSWAPREC_U32_FIRST  = 0x10,   /* first of the u32 fields */
    BSWAPREC_U32_LAST   = 0x38    /* last of the u32 fields */
};

/** 80120354 PSO3_ByteSwap16And32InPlace (46 instructions). Byte-swaps a 0x40-byte record in place: u16 fields at
 * +2, +4, +0xC, +8, +0xA, then eleven u32 fields +0x10..+0x38, then u16 fields +0x3C and +0x3E. Returns the last
 * callee's r3. */
void port_ByteSwap16And32InPlace(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* the u16 fields before the u32 block (note the order +0xC, +8, +0xA) */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAPREC_U16_2);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAPREC_U16_4);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAPREC_U16_C);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAPREC_U16_8);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAPREC_U16_A);
    /* the eleven u32 fields */
    for (u32 off = BSWAPREC_U32_FIRST; off <= BSWAPREC_U32_LAST; off += 4)
        guest_call(ctx, PSO3_ByteSwap32InPlace, self + off);
    /* the two u16 fields after the u32 block */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAPREC_U16_3C);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAPREC_U16_3E);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Pointer table of sub-record lists used by Table_FindSubById2 (lis -0x7fbc; addi -0x7320). */
#define SUBTABLE_BASE       G_SUBTABLE_BASE
/* Sub-record of that table: 0x10 bytes, ends with id -1. */
enum {
    SUBREC_ID           = 0x00,   /* s16: id, -1 = end of list */
    SUBREC_VALUE        = 0x0C,   /* u32: the value the lookup returns */
    SUBREC_SIZE         = 0x10
};

/** 801241C4 PSO3_Table_FindSubById2 (19 instructions). Looks up a sub-record by id: r3 = table index into the pointer
 *  table at 0x80438CE0, r4 = pointer to an s16 id. The sub-records are 0x10 bytes each and end with id -1. Returns the
 *  word at +0xC of the record whose s16 id (+0) matches, or 0 when the table slot is empty / the id is not found. */
void port_Table_FindSubById2(CPUState* ctx) {
    const u32 index = ctx->gpr[3], idPtr = ctx->gpr[4];
    const u32 table = SUBTABLE_BASE;
    /* first sub-record of the list at this index */
    const u32 first = g_u32(ctx, table + (index << 2));
    u32 rec = first;
    u32 result = 0;
    while (first != 0) {
        const s32 id = g_s16(ctx, rec + SUBREC_ID);
        if (id == -1) break;                    /* terminator */
        if (id == g_s16(ctx, idPtr)) { result = g_u32(ctx, rec + SUBREC_VALUE); break; }
        rec += SUBREC_SIZE;
    }
    ctx->gpr[3] = result;
}

/* Fields of a technique effect object (TTecBarta / TTecProjectile). */
enum {
    TEC_TARGET          = 0x1C,   /* -> the target field object, 0 = gone */
    TEC_POS             = 0x20,   /* f32[3]: position */
    TEC_KIND            = 0xC6,   /* s16: effect ring type (5 = extra particle) */
    TEC_TARGET_ID       = 0xC8,   /* u16: field object id of the target */
    TEC_OBJECTS         = 0x130   /* -> u32[]: attached objects that follow the position */
};
#define F32_1_0     (GUEST_R2 - 0x6500)   /* f32 1.0 */
#define F32_10_0    (GUEST_R2 - 0x64FC)   /* f32 10.0: how far a lowered effect sinks */

/** 80135A1C PSO3_TTecBarta_Update (93 instructions). Per-frame update of the Barta technique effect: looks up its
 *  target field object (halfword +0xC8), deletes itself when it is gone, otherwise copies the effect position to every
 *  attached object (table at +0x130; for ring type 5 also the extra particle), then runs the collision, lifetime and
 *  area-apply steps. Argument: r3 = self. */
void port_TTecBarta_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = self;
    const u32 target = guest_call(ctx, PSO3_FieldObj_FindById_800B0D30, g_u16(ctx, self + TEC_TARGET_ID));
    g_w32(ctx, self + TEC_TARGET, target);
    if (g_u32(ctx, self + TEC_TARGET) == 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else {
        const u32 table = G_BARTA_EFFECT_TABLE;                  /* lis -0x7fc1; addi 0x1380: per-kind {row pointer, count} pairs */
        u32 i = 0;
        ctx->gpr[27] = table; ctx->gpr[31] = 0; ctx->gpr[29] = 0; ctx->gpr[28] = 0;
        s32 kind;
        for (;;) {
            kind = g_s16(ctx, self + TEC_KIND);
            if (!(i < g_u32(ctx, table + (u32)kind * 8 + 4))) break;
            ctx->gpr[31] = i; ctx->gpr[29] = i * 4; ctx->gpr[28] = i * 12;
            /* position copied from +0x20..0x28 into a local vector at sp+8 */
            g_w32(ctx, sp + 8, g_u32(ctx, self + TEC_POS));
            g_w32(ctx, sp + 0xC, g_u32(ctx, self + TEC_POS + 4));
            g_w32(ctx, sp + 0x10, g_u32(ctx, self + TEC_POS + 8));
            const u32 row = g_u32(ctx, table + (u32)g_s16(ctx, self + TEC_KIND) * 8);
            if (g_u32(ctx, row + i * 12 + 4) & 0x20) {                           /* row flag: lower the effect */
                set_fpr(ctx, 1, g_f32(ctx, sp + 0xC));
                set_fpr(ctx, 0, g_f32(ctx, F32_10_0));
                set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));               /* fsubs */
                write_f32(ctx, sp + 0xC, ctx->fpr[0]);
            }
            u32 obj = g_u32(ctx, g_u32(ctx, self + TEC_OBJECTS) + i * 4);
            if (obj != 0) guest_call(ctx, PSO3_TObj_SetPos70, obj, sp + 8);
            if (g_s16(ctx, self + TEC_KIND) == 5 && i == 5) {
                obj = g_u32(ctx, g_u32(ctx, self + TEC_OBJECTS) + i * 4);
                if (obj != 0) guest_call(ctx, PSO3_TObj_SetPos70, obj, sp + 8);
            }
            i++;
        }
        if (kind == 5) {
            const u32 particle = guest_call(ctx, PSO3_ParticleCtrl_NewById, self + TEC_POS, 0x18A, 0x14, 1);
            ctx->gpr[27] = particle;
            if (particle != 0) {
                const u32 entry = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_SD_TECHNIC_MODEL), 5);
                const u32 arg5 = g_u32(ctx, G_SD_TECHNIC_TEXLIST);
                set_fpr(ctx, 1, g_f32(ctx, F32_1_0));
                guest_call(ctx, PSO3_TObjMotion_SetTargetFlag200, particle, entry, arg5, 0, 0);
            }
        }
        guest_call(ctx, PSO3_TTecProjectile_CheckCollision_Thunk, self);                                      /* CheckCollision thunk */
        guest_call(ctx, PSO3_TEffect_AdvanceLifetime, self);
        guest_call(ctx, PSO3_TechArea_ApplyToTargets, self);
    }
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/* Extra fields of a technique projectile. */
enum {
    TEC_VELOCITY_X      = 0x48,   /* f32 */
    TEC_VELOCITY_Z      = 0x50,   /* f32 */
    TEC_STEP            = 0x64,   /* f32: movement step scale */
    TEC_PREV_POS        = 0x78    /* f32[3]: position before this step; +4 doubles as the recorded floor height */
};
#define F32_5_0     (GUEST_R2 - 0x6384)   /* f32 5.0: ray height offset */
#define F32_12_0    (GUEST_R2 - 0x6380)   /* f32 12.0: largest allowed floor height change */
#define F32_RAISE   (GUEST_R2 - 0x6388)   /* f32 10.0: probe raise offset */

/** 80145990 PSO3_TTecProjectile_CheckCollision (89 instructions). Moves a technique projectile one step
 * (position += velocity * step), snaps its height to the floor below it, and marks it for deletion when the floor is
 * too far from the recorded height or when a ray along the step hits a wall at a steep angle. */
void port_TTecProjectile_CheckCollision(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + TEC_PREV_POS, self + TEC_POS);       /* PSO3_Vec3_Copy: previous position = position */
    /* position.x += velocity.x * step; position.z += velocity.z * step (fmadds) */
    set_fpr(ctx, 2, g_f32(ctx, self + TEC_VELOCITY_X)); set_fpr(ctx, 1, g_f32(ctx, self + TEC_STEP)); set_fpr(ctx, 0, g_f32(ctx, self + TEC_POS));
    fmadds_to_fpr(ctx, 0, 2, 1, 0); write_f32(ctx, self + TEC_POS, ctx->fpr[0]);
    set_fpr(ctx, 2, g_f32(ctx, self + TEC_VELOCITY_Z)); set_fpr(ctx, 1, g_f32(ctx, self + TEC_STEP)); set_fpr(ctx, 0, g_f32(ctx, self + TEC_POS + 8));
    fmadds_to_fpr(ctx, 0, 2, 1, 0); write_f32(ctx, self + TEC_POS + 8, ctx->fpr[0]);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + 0x1C, self + TEC_POS);          /* probe point = new position */
    set_fpr(ctx, 1, g_f32(ctx, sp + 0x20));
    set_fpr(ctx, 0, g_f32(ctx, F32_RAISE));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));             /* probe y += raise offset */
    write_f32(ctx, sp + 0x20, ctx->fpr[0]);
    const u32 floor = guest_call(ctx, PSO3_csnVecterUnder, sp + 0x1C, 0x16EF);  /* PSO3_csnVecterUnder: floor hit or 0 */
    if (floor) {
        const u32 hit = g_u32(ctx, floor + 4);
        ctx->gpr[3] = hit;
        set_fpr(ctx, 1, g_f32(ctx, F32_5_0));
        set_fpr(ctx, 0, g_f32(ctx, hit + 4));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        write_f32(ctx, self + TEC_POS + 4, ctx->fpr[0]);                      /* y = floor height + offset */
    }
    set_fpr(ctx, 1, g_f32(ctx, self + TEC_PREV_POS + 4));
    set_fpr(ctx, 0, g_f32(ctx, self + TEC_POS + 4));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[0]));
    guest_call(ctx, PSO3_fabsf_80013FE8);                                  /* PSO3_fabsf (f1) */
    set_fpr(ctx, 0, g_f32(ctx, F32_12_0));
    if (ctx->fpr[1] > ctx->fpr[0]) {                               /* floor too far from the recorded height */
        set_fpr(ctx, 0, g_f32(ctx, self + TEC_PREV_POS + 4));
        write_f32(ctx, self + TEC_POS + 4, ctx->fpr[0]);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else {
        set_fpr(ctx, 0, g_f32(ctx, self + TEC_PREV_POS));
        ctx->gpr[3] = sp + 0x28; ctx->gpr[4] = sp + 0x34; ctx->gpr[5] = 0x100;
        set_fpr(ctx, 1, g_f32(ctx, F32_5_0));
        write_f32(ctx, sp + 0x28, ctx->fpr[0]);                        /* ray start: (prev.x, prev.y + off, prev.z) */
        set_fpr(ctx, 0, g_f32(ctx, self + TEC_PREV_POS + 4));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] + ctx->fpr[0]));
        write_f32(ctx, sp + 0x2C, ctx->fpr[1]);
        set_fpr(ctx, 0, g_f32(ctx, self + TEC_PREV_POS + 8)); write_f32(ctx, sp + 0x30, ctx->fpr[0]);
        set_fpr(ctx, 0, g_f32(ctx, self + TEC_POS)); write_f32(ctx, sp + 0x34, ctx->fpr[0]);   /* ray end: (x, same y, z) */
        write_f32(ctx, sp + 0x38, ctx->fpr[1]);
        set_fpr(ctx, 0, g_f32(ctx, self + TEC_POS + 8)); write_f32(ctx, sp + 0x3C, ctx->fpr[0]);
        const u32 wall = guest_call(ctx, PSO3_csnVector, sp + 0x28, sp + 0x34, 0x100);
        if (wall) {
            const u32 tri = g_u32(ctx, wall + 4);
            ctx->gpr[6] = tri;
            set_fpr(ctx, 0, g_f32(ctx, tri + 0x0C)); write_f32(ctx, sp + 0x10, ctx->fpr[0]);   /* wall normal */
            set_fpr(ctx, 0, g_f32(ctx, tri + 0x10)); write_f32(ctx, sp + 0x14, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, tri + 0x14)); write_f32(ctx, sp + 0x18, ctx->fpr[0]);
            guest_call(ctx, PSO3_AngleAndDistA, sp + 0x10, sp + 0x0C, sp + 8);
            const u32 angle = g_u32(ctx, sp + 0x0C);
            if ((s32)guest_call(ctx, PSO3_S16_AbsDiff, 0, angle) >= 0x1555)
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);                                      /* MarkForDelete */
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x50);
}

/** 80145AF4 PSO3_TTecProjectile_CheckCollision_Thunk (8 instructions). Calls CheckCollision (0x80145990) with the same
 * object and returns its r3. */
void port_TTecProjectile_CheckCollision_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* forward to the real CheckCollision with the same object */
    guest_call(ctx, PSO3_TTecProjectile_CheckCollision, self);
    port_frame_leave(ctx, 0x10);
}

/* Globals and object fields used when the character-select plates are reset. */
#define CHRSEL_SELECTIONS   G_CHRSEL_SELECTIONS   /* u32[4]: per-player selection words (lis -0x7fba; addi 0x6bd0) */
#define CHRSEL_FLOATS       G_CHRSEL_FLOATS   /* f32[4]: per-player float (lis -0x7fba; addi 0x6be0) */
#define CHRSEL_F32_INIT     (GUEST_R2 - 0x51CC)   /* f32 0.0: value the floats are reset to */
#define CHRSEL_INDEX        G_PLATE_SEL_SLOT_ADDR   /* s32: current character-select column, 0..3 */
enum {
    CHRSEL_PLATE_STRIDE = 0x0C,   /* bytes between the selection words of two plates */
    CHRSEL_SHARED_SEL   = 0x4DC,  /* u32[3]: selection words shared by all plates */
    CHRSEL_PLATE_SEL    = 0x500,  /* u32[3] per plate: its selection words */
    CHRSEL_FIELD_530    = 0x530   /* cleared with the rest */
};

/** 8019E5F8 PSO3_TAdChrSelPlyPlateGC_ResetSelections (34 instructions). Clears the four per-player selection words
 * (0x80466BD0) and sets the four floats at 0x80466BE0 to a constant; clears each of the four player plates' three
 * selection words (+0x500 + 0xC*i + 4*j) and the shared three words at +0x4DC; clears a small-data word and +0x530. */
void port_TAdChrSelPlyPlateGC_ResetSelections(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* the float every plate starts with (0.0) */
    set_fpr(ctx, 0, g_f32(ctx, CHRSEL_F32_INIT));
    /* for each of the four players */
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[31] = i;
        g_w32(ctx, CHRSEL_SELECTIONS + 4 * i, 0);
        write_f32(ctx, CHRSEL_FLOATS + 4 * i, ctx->fpr[0]);
        for (u32 j = 0; j < 3; j++) {
            g_w32(ctx, self + CHRSEL_PLATE_STRIDE * i + CHRSEL_PLATE_SEL + 4 * j, 0);
            g_w32(ctx, self + CHRSEL_SHARED_SEL + 4 * j, 0);
        }
    }
    /* back to the first column, clear the last word */
    g_w32(ctx, CHRSEL_INDEX, 0);
    g_w32(ctx, self + CHRSEL_FIELD_530, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* The 4-word table scanned by Table4_GetValidValue (lis -0x7fba; addi 0x6b48), entry -1 = unused. */
#define CHRSEL_TABLE4       G_CHRSEL_TABLE4
enum { CHRSEL_TABLE4_LAST = 0xC };   /* byte offset of the last entry */

/** 8019F930 PSO3_Table4_GetValidValue (26 instructions). Resets the small-data index at r13-0x4D70 to 0 when it is not
 *  in 0..3, then scans the 4 words at 0x80466B48 + 0xC, +8, +4, +0 (in that order) and returns the first one that is
 *  not -1, if it is in 0..4; 0 otherwise (also 0 when all four are -1). Leaf function. */
void port_Table4_GetValidValue(CPUState* ctx) {
    /* an out-of-range column resets to 0 */
    const s32 index = g_s32(ctx, CHRSEL_INDEX);
    if (index < 0 || (u32)index >= 4) g_w32(ctx, CHRSEL_INDEX, 0);
    /* scan from the last entry down to the first */
    for (u32 off = CHRSEL_TABLE4_LAST; ; off -= 4) {
        const u32 value = g_u32(ctx, CHRSEL_TABLE4 + off);
        /* the first entry that is set decides: 0..4 is returned, anything else gives 0 */
        if (value != 0xFFFFFFFFu) {
            ctx->gpr[3] = ((s32)value >= 0 && value <= 4) ? value : 0;
            return;
        }
        if (off == 0) break;
    }
    ctx->gpr[3] = 0;
}

/** 801A9DC0 PSO3_TAdMultiConfirmGC_Update (93 instructions). State machine of the multi-player confirm screen
 *  (state at +0x1C, character previews at +0x38 + 4*i, count of previews at +0x20). 0: go to 1. 1: put every preview
 *  in mode 2, go to 2. 2: when every preview object has field 0xFC == 3, set its +0x134 = 1 and clear +0x130, go to 3.
 *  3: pad button mask 2 -> Copy77E0To77DC_B, else mask 0xC -> Scene_Request_Thunk3. */
void port_TAdMultiConfirmGC_Update(CPUState* ctx) {
    enum { F_STATE = 0x1C, F_COUNT = 0x20, F_PREVIEWS = 0x38 };
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = self;
    const s32 state = g_s32(ctx, self + F_STATE);
    if (state == 2) {
        /* state 2: wait until every character preview is ready */
        u32 allReady = 1;
        u32 i = 0;
        ctx->gpr[28] = 1; ctx->gpr[29] = 0; ctx->gpr[30] = 0;
        while (i < g_u32(ctx, self + F_COUNT)) {
            const u32 preview = g_u32(ctx, self + F_PREVIEWS + 4 * i);
            ctx->gpr[3] = preview;
            if (preview != 0 && guest_call(ctx, PSO3_Object_CheckFcIs3, preview) == 0) {   /* Object_CheckFcIs3 */
                allReady = 0; ctx->gpr[28] = 0;
                break;
            }
            i++;
            ctx->gpr[29] = i; ctx->gpr[30] = 4 * i;
        }
        /* all ready: stop each preview from animating and go to state 3 */
        if (allReady == 1) {
            u32 j = 0;
            ctx->gpr[28] = 0; ctx->gpr[30] = 0;
            while (j < g_u32(ctx, self + F_COUNT)) {
                const u32 slot = self + F_PREVIEWS + 4 * j;
                ctx->gpr[29] = F_PREVIEWS + 4 * j;
                const u32 preview = g_u32(ctx, slot);
                ctx->gpr[3] = preview;
                if (preview != 0) {
                    guest_call(ctx, PSO3_Object_Set134One, preview);                          /* Object_Set134One */
                    guest_call(ctx, PSO3_Object_Clear130, g_u32(ctx, slot));                 /* Object_Clear130 */
                }
                j++;
                ctx->gpr[28] = j; ctx->gpr[30] = 4 * j;
            }
            g_w32(ctx, self + F_STATE, 3);
        }
    } else if (state < 2) {
        /* state 0 only advances to state 1 */
        if (state == 0) {
            g_w32(ctx, self + F_STATE, 1);
        } else if (state > 0) {                 /* state 1: put all four previews in mode 2 */
            u32 i;
            for (i = 0; i < 4; i++) {
                ctx->gpr[28] = i; ctx->gpr[30] = 4 * i;
                const u32 preview = g_u32(ctx, self + F_PREVIEWS + 4 * i);
                ctx->gpr[3] = preview;
                if (preview != 0) guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, preview, 2);        /* Preview_SetMode */
            }
            ctx->gpr[28] = 4; ctx->gpr[30] = 16;
            g_w32(ctx, self + F_STATE, 2);
        }
        /* negative state: nothing */
    } else if (state < 4) {                     /* state 3: wait for a pad button */
        const u32 pad = G_PAD_MAIN;            /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */
        ctx->gpr[29] = pad;
        /* button mask 2 confirms, mask 0xC goes back */
        if (guest_call(ctx, PSO3_Pad_IsPressed, pad, 2) != 0) {                         /* Pad_IsPressed */
            guest_call(ctx, PSO3_Copy77E0To77DC_B);                                        /* Copy77E0To77DC_B */
        } else if (guest_call(ctx, PSO3_Pad_IsPressed, pad, 0xC) != 0) {
            guest_call(ctx, PSO3_Scene_Request_Thunk3);                                        /* Scene_Request_Thunk3 */
        }
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801B0CD4 PSO3_Bits32_Clear_Thunk4 (19 instructions). Constructor-style init of a list object: both halfwords at +0 and +2
 *  become 0xFFFF, the bit set at +4 is cleared and the sub slots are processed. Argument r3 = object. */
void port_Bits32_Clear_Thunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* both halfwords at the start become -1 */
    g_w16(ctx, self, 0xFFFF);                       /* lis r4,1; addi r3,r4,-1 */
    g_w16(ctx, self + 2, 0xFFFF);                   /* li r0,-1 */
    /* clear the bit set, then process the sub slots */
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, self + 4);
    guest_call(ctx, PSO3_List_ProcessSubSlots, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Request states of the card ruler (+0x28). */
enum {
    CRREQ_START          = 0,
    CRREQ_FORWARD_1      = 1,
    CRREQ_CARD_PICKED    = 2,
    CRREQ_FORWARD_3      = 3,
    CRREQ_BUILD_TARGETS  = 4,
    CRREQ_FORWARD_5      = 5,
    CRREQ_APPEND_CAND    = 6,
    CRREQ_EXEC           = 7,
    CRREQ_FORWARD_8      = 8,
    CRREQ_TELL_ALLY      = 9,
    CRREQ_NOOP_10        = 10,
    CRREQ_NOOP_11        = 11,
    CRREQ_SEND_REQ0      = 12,
    CRREQ_SEND_REQ1      = 13,
    CRREQ_FINISHED       = 14
};
/* Pool card fields (action-pool entry). */
enum {
    POOLCARD_KIND      = 0x04,   /* s16: card kind */
    POOLCARD_DIR_MASK  = 0x14,   /* s8: allowed directions */
    POOLCARD_DIR_DEFAULT = 0x15  /* s8: default direction */
};

/** 801E483C PSO3_TCardRuler_ExecActionReq (469 instructions). Card-ruler action state machine: dispatches on the request
 *  state at +0x28 (jump table 0x8046D44C, 14 entries) and moves the object to its next request state.
 *  Argument r3 = ruler object. States 10, 11 and anything above 13 do nothing. */

/* object offsets */
#define H114_CR_VTBL        0x08    /* vtable pointer */
#define H114_CR_SELECT_ALL  0x14    /* nonzero = a team-mask target selection is pending */
#define H114_CR_CARD_ID     0x18    /* card id used with the action pool lookup */
#define H114_CR_CARD_SLOT   0x1C    /* card slot (negative or 0x10 = none) */
#define H114_CR_REQ_STATE   0x28    /* request state (the switch value) */
#define H114_CR_CUR_CARD    0x30    /* s16 current card handle, -1 = none */
#define H114_CR_PREV_CARD   0x32    /* s16 previous card handle */
#define H114_CR_CARDSTATE   0x34    /* embedded card-state record (reset with PSO3_CardState_Reset) */
#define H114_CR_CARD_SAVE   0x38    /* s16 copy of the current card handle */
#define H114_CR_RECENT_PTR  0x3A    /* s16 */
#define H114_CR_RECENT_LIST 0x3C    /* s16[] history, indexed by the signed count at +0x4C */
#define H114_CR_RECENT_CNT  0x4C    /* s8 number of history entries */
#define H114_CR_SEL_CAND    0x134   /* s16 candidate card handle, -1 = none */
#define H114_CR_FLAG_138    0x138
#define H114_CR_LIST_A      0x13C   /* s16[] chosen cards */
#define H114_CR_LIST_A_CNT  0x184
#define H114_CR_LIST_B      0x188   /* s16[] cards still to choose from */
#define H114_CR_LIST_B_CNT  0x1D0
#define H114_CR_TARGETING   0x1D4   /* targeting record (SetupTargeting / ComputeEffect) */
#define H114_CR_TEAM_IDX    0x1D7   /* byte inside the targeting record */
#define H114_CR_LIST_C      0x1DC   /* s16[] copy of list A */
#define H114_CR_TARGET_CARDS 0x238  /* s16[] valid target cards (all groups back to back) */
#define H114_CR_VALID_RES   0x280   /* result of ComputeValidTargets */
#define H114_CR_GROUP_CNT   0x284   /* s32[] cards per group */
#define H114_CR_GROUP_LIMIT 0x314   /* s32[] pick limit per group */
#define H114_CR_GROUP_NUM   0x3A4   /* number of groups */

/* number of entries of list A (+0x13C) equal to the s16 at self+off */
static s32 h114_g1_CountMatches(CPUState* ctx, u32 self, u32 off) {
    s32 hits = 0;
    const s32 n = g_s32(ctx, self + H114_CR_LIST_A_CNT);
    for (s32 k = 0; k < n; k++)
        if (g_s16(ctx, self + off) == g_s16(ctx, self + H114_CR_LIST_A + (u32)k * 2)) hits++;
    return hits;
}

/* 1 if the s16 at self+off is already in list A, else 0 (stops at the first hit) */
static u32 h114_g1_Contains(CPUState* ctx, u32 self, u32 off) {
    const s32 n = g_s32(ctx, self + H114_CR_LIST_A_CNT);
    for (s32 k = 0; k < n; k++)
        if (g_s16(ctx, self + off) == g_s16(ctx, self + H114_CR_LIST_A + (u32)k * 2)) return 1;
    return 0;
}

/* FindActive(self), then the method at vtable+0x74 of the result called with the result as r3 */
static void h114_g1_CallActiveVtbl74(CPUState* ctx, u32 self) {
    const u32 active = guest_call(ctx, PSO3_ActionList_FindActive, self);
    const u32 fn = g_u32(ctx, g_u32(ctx, active + 8) + SETCARD_VT_ACTIVE_UPDATE);
    ctx->gpr[12] = fn;
    ctx->ctr = fn;
    guest_call(ctx, fn, active);
}

void port_TCardRuler_ExecActionReq(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x80);
    ctx->gpr[31] = self;
    const u32 req = g_u32(ctx, self + H114_CR_REQ_STATE);
    const u32 kSeatTable = G_PLAYER_TABLE;             /* lis -0x7fb3; addi 0x6c30: battle seat objects */
    /* dispatch on the request state; each case does one step and moves to the next state */
    if (req <= 13) {
        switch (req) {
        case 0: {                                   /* start of an action: decide the first state */
            guest_call(ctx, PSO3_ActionList_FindActive, self);
            const s32 rule = (s32)guest_call(ctx, PSO3_Battle_GetRuleByte5);
            g_w32(ctx, self + H114_CR_REQ_STATE, rule > 1 ? CRREQ_SEND_REQ0 : CRREQ_FORWARD_1);
            u32 active = guest_call(ctx, PSO3_ActionList_FindActive, self);
            if (guest_call(ctx, PSO3_Battle_IsPlayerActive_Thunk, active) != 0) {
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_NOOP_10);
                break;
            }
            g_w32(ctx, self + H114_CR_FLAG_138, 0);
            active = guest_call(ctx, PSO3_ActionList_FindActive, self);
            if (guest_call(ctx, PSO3_Battle_PlayerHasCondition, active, self + H114_CR_CUR_CARD) == 0)
                break;
            active = guest_call(ctx, PSO3_ActionList_FindActive, self);
            if (guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, active) != 0) {
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_TELL_ALLY);
                g_w32(ctx, self + H114_CR_FLAG_138, 1);
                ctx->gpr[3] = 9;
            } else {
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_FORWARD_8);
            }
            break;
        }
        case 1: case 3: case 5: case 8:             /* forwarded to the active object's vtable method +0x74 */
            h114_g1_CallActiveVtbl74(ctx, self);
            break;
        case 9:                                     /* tell the ally the chosen card */
            if (g_s16(ctx, self + H114_CR_CUR_CARD) != -1) {
                const u32 active = guest_call(ctx, PSO3_ActionList_FindActive, self);
                const s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
                const u32 seatObj = g_u32(ctx, kSeatTable + (u32)seat * 4);
                const u32 flag = g_u32(ctx, self + H114_CR_FLAG_138);
                const u32 card = (u32)g_s16(ctx, self + H114_CR_CUR_CARD);
                guest_call(ctx, PSO3_Battle_SendAllyCardSync, seatObj, flag, card);  /* PSO3_Battle_SendAllyCardSync (network) */
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_NOOP_11);
            } else {
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_SEND_REQ0);
            }
            break;
        case 2: {                                   /* a card slot was picked */
            const s32 slot = g_s32(ctx, self + H114_CR_CARD_SLOT);
            if (slot < 0 || slot == 0x10) {         /* no slot: take back the previous card or give up */
                if (g_s16(ctx, self + H114_CR_PREV_CARD) != -1) {
                    guest_call(ctx, PSO3_CardState_Reset_8024E9E8, self + H114_CR_CARDSTATE);
                    g_w16(ctx, self + H114_CR_PREV_CARD, 0xFFFF);
                    g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_FORWARD_1);
                    g_w32(ctx, self + H114_CR_LIST_A_CNT, 0);
                    g_w32(ctx, self + H114_CR_LIST_B_CNT, 0);
                    g_w32(ctx, self + H114_CR_VALID_RES, 0);
                    g_w32(ctx, self + H114_CR_GROUP_NUM, 0);
                    ctx->gpr[3] = 1;
                } else {
                    g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_SEND_REQ0);
                }
                break;
            }
            const u32 card = guest_call(ctx, PSO3_ActionPool_FindCard, self, (u32)slot, g_u32(ctx, self + H114_CR_CARD_ID));
            if (card == 0) {
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_SEND_REQ0);
                break;
            }
            const s32 kind = g_s16(ctx, card + POOLCARD_KIND);
            if (kind == 4 || kind == 0xE) {         /* remember the card, count it in the history and play a sound */
                g_w16(ctx, self + H114_CR_PREV_CARD, g_s16(ctx, self + H114_CR_CUR_CARD));
                const u32 cnt = g_u8(ctx, self + H114_CR_RECENT_CNT);
                const u32 cur = (u32)g_s16(ctx, self + H114_CR_CUR_CARD);
                g_w8(ctx, self + H114_CR_RECENT_CNT, cnt + 1);
                g_w16(ctx, self + (u32)((s32)(s8)cnt * 2) + H114_CR_RECENT_LIST, cur);
                g_w16(ctx, self + H114_CR_RECENT_PTR, g_s16(ctx, self + H114_CR_CUR_CARD));
                g_w16(ctx, self + H114_CR_CUR_CARD, 0xFFFF);
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_FORWARD_1);
                ctx->gpr[3] = 0xFFFFFFFFu;
                const s32 hist = (s8)g_u8(ctx, self + H114_CR_RECENT_CNT);
                if (hist == 1) guest_call(ctx, PSO3_SE_Play_80130608, 0x51450, 0, 0, 0);          /* PSO3_SE_Play (sound) */
                else if (hist == 2) guest_call(ctx, PSO3_SE_Play_80130608, 0x51451, 0, 0, 0);
                else if (hist == 3) guest_call(ctx, PSO3_SE_Play_80130608, 0x51452, 0, 0, 0);
                break;
            }
            if (g_u32(ctx, self + H114_CR_SELECT_ALL) == 0) {
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_FORWARD_3);
                g_w32(ctx, self + H114_CR_SELECT_ALL, 0);
                ctx->gpr[3] = 3;
                break;
            }
            if (g_s16(ctx, self + H114_CR_SEL_CAND) == -1) {
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_BUILD_TARGETS);
                g_w32(ctx, self + H114_CR_FLAG_138, 1);
                ctx->gpr[3] = 4;
                break;
            }
            g_w16(ctx, self + H114_CR_CARD_SAVE, g_s16(ctx, self + H114_CR_CUR_CARD));
            if (guest_call(ctx, PSO3_ActionCtx_SetupTargeting, self + H114_CR_TARGETING, self + H114_CR_CARDSTATE, 0xFFFFFFFFu,
                           (u32)g_s16(ctx, self + H114_CR_CUR_CARD), 0xFFFFFFFFu) != 0) {   /* PSO3_ActionCtx_SetupTargeting */
                const u32 idx = guest_call(ctx, PSO3_TeamMask_ToIndex, g_u32(ctx, self + H114_CR_SELECT_ALL));
                g_w8(ctx, self + H114_CR_TEAM_IDX, idx);
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_EXEC);
            } else {
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_SEND_REQ0);
            }
            break;
        }
        case 4: {                                   /* build the lists of valid targets */
            if (g_u32(ctx, self + H114_CR_FLAG_138) == 0) {
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_FORWARD_3);
                break;
            }
            if (g_u32(ctx, self + H114_CR_SELECT_ALL) == 0) {
                g_w16(ctx, self + H114_CR_CUR_CARD, 0xFFFF);
                g_w16(ctx, self + H114_CR_PREV_CARD, 0xFFFF);
                guest_call(ctx, PSO3_CardState_Reset_8024E9E8, self + H114_CR_CARDSTATE);
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_SEND_REQ1);
                break;
            }
            g_w16(ctx, self + H114_CR_CARD_SAVE, g_s16(ctx, self + H114_CR_CUR_CARD));
            if (guest_call(ctx, PSO3_ActionCtx_SetupTargeting, self + H114_CR_TARGETING, self + H114_CR_CARDSTATE, 0xFFFFFFFFu,
                           0xFFFFFFFFu, 0xFFFFFFFFu) != 0) {
                const u32 idx = guest_call(ctx, PSO3_TeamMask_ToIndex, g_u32(ctx, self + H114_CR_SELECT_ALL));
                g_w8(ctx, self + H114_CR_TEAM_IDX, idx);
                const u32 fn = g_u32(ctx, g_u32(ctx, self + H114_CR_VTBL) + SETCARD_VT_GET_ACTION);
                ctx->gpr[12] = fn;
                ctx->ctr = fn;
                const u32 res = guest_call(ctx, fn, self);
                const u32 valid = guest_call(ctx, PSO3_Card_ComputeValidTargets, res, self + H114_CR_TARGETING, self + H114_CR_TARGET_CARDS,
                                             self + H114_CR_GROUP_CNT, self + H114_CR_GROUP_LIMIT, self + H114_CR_GROUP_NUM);
                g_w32(ctx, self + H114_CR_VALID_RES, valid);        /* PSO3_Card_ComputeValidTargets */
            } else {
                g_w32(ctx, self + H114_CR_VALID_RES, 0);
                g_w32(ctx, self + H114_CR_GROUP_NUM, 0);
            }
            g_w32(ctx, self + H114_CR_LIST_B_CNT, 0);
            u32 base = 0;                           /* first card index of the current group */
            s32 grp = 0;
            s32 groups = 0;
            while (grp < (groups = g_s32(ctx, self + H114_CR_GROUP_NUM))) {
                const u32 rec = self + (u32)grp * 4;
                const s32 count = g_s32(ctx, rec + H114_CR_GROUP_CNT);
                s32 limit = g_s32(ctx, rec + H114_CR_GROUP_LIMIT);
                const u32 end = base + (u32)count;
                for (u32 j = base; (s32)j < (s32)end; j++)      /* limit minus the cards of this group already chosen */
                    limit -= h114_g1_CountMatches(ctx, self, H114_CR_TARGET_CARDS + j * 2);
                if (limit >= 0) {
                    if (count <= limit) {           /* the whole group fits: add its new cards to list A */
                        for (u32 j = base; (s32)j < (s32)end; j++) {
                            const u32 off = H114_CR_TARGET_CARDS + j * 2;
                            if (!h114_g1_Contains(ctx, self, off)) {
                                const u32 n = g_u32(ctx, self + H114_CR_LIST_A_CNT);
                                const s32 card = g_s16(ctx, self + off);
                                g_w32(ctx, self + H114_CR_LIST_A_CNT, n + 1);
                                g_w16(ctx, self + H114_CR_LIST_A + n * 2, (u32)card);
                            }
                        }
                    } else if (limit > 0) {         /* too many: the new cards go to list B (to choose from) */
                        for (u32 j = base; (s32)j < (s32)end; j++) {
                            const u32 off = H114_CR_TARGET_CARDS + j * 2;
                            if (!h114_g1_Contains(ctx, self, off)) {
                                const u32 n = g_u32(ctx, self + H114_CR_LIST_B_CNT);
                                const s32 card = g_s16(ctx, self + off);
                                g_w32(ctx, self + H114_CR_LIST_B_CNT, n + 1);
                                g_w16(ctx, self + H114_CR_LIST_B + n * 2, (u32)card);
                            }
                        }
                    }
                    base += g_u32(ctx, rec + H114_CR_GROUP_CNT);
                }
                grp++;
            }
            if (g_s32(ctx, self + H114_CR_LIST_B_CNT) > 0) {
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_FORWARD_5);
                ctx->gpr[3] = (u32)groups;
            } else if (g_u32(ctx, self + H114_CR_VALID_RES) == 0 || groups == 0) {
                guest_call(ctx, PSO3_CardState_Reset_8024E9E8, self + H114_CR_CARDSTATE);
                g_w16(ctx, self + H114_CR_CUR_CARD, 0xFFFF);
                g_w16(ctx, self + H114_CR_PREV_CARD, 0xFFFF);
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_SEND_REQ1);
                ctx->gpr[3] = 0xFFFFFFFFu;
            } else {
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_EXEC);
                ctx->gpr[3] = (u32)groups;
            }
            break;
        }
        case 6: {                                   /* append the candidate card to list A */
            const s32 cand = g_s16(ctx, self + H114_CR_SEL_CAND);
            if (cand == -1) {
                g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_SEND_REQ1);
                break;
            }
            const u32 n = g_u32(ctx, self + H114_CR_LIST_A_CNT);
            g_w32(ctx, self + H114_CR_LIST_A_CNT, n + 1);
            g_w16(ctx, self + n * 2 + H114_CR_LIST_A, (u32)cand);
            g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_BUILD_TARGETS);
            ctx->gpr[3] = self + n * 2;
            break;
        }
        case 7: {                                   /* run the chosen action and report it */
            const u32 active = guest_call(ctx, PSO3_ActionList_FindActive, self);
            const u32 seat = (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
            ctx->gpr[29] = seat;
            for (u32 k = 0; (s32)k < g_s32(ctx, self + H114_CR_LIST_A_CNT); k++)    /* copy list A to list C */
                g_w16(ctx, self + H114_CR_LIST_C + k * 2, g_s16(ctx, self + H114_CR_LIST_A + k * 2));
            guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, sp + 8);
            u32 fn = g_u32(ctx, g_u32(ctx, self + H114_CR_VTBL) + SETCARD_VT_GET_ACTION);
            ctx->gpr[12] = fn;
            ctx->ctr = fn;
            const u32 res = guest_call(ctx, fn, self);
            guest_call(ctx, PSO3_Card_ComputeEffect, res, self + H114_CR_TARGETING, sp + 8);
            guest_call(ctx, PSO3_Stub_NoOp);
            ctx->cr &= ~0x02000000u;                /* crclr 6 (variadic call) */
            guest_call(ctx, SDK_OSReport, G_STR_CARDRULER_EXECACTIONREQ_ENTRY);              /* OSReport; lis -0x7fbf; addi 0x4a08 */
            const u32 seatObj = g_u32(ctx, kSeatTable + (seat << 2));
            const u32 seq = guest_call(ctx, PSO3_Battle_AllocSeqIdAndCopyActionCtx, seatObj, sp + 8);  /* PSO3_Battle_AllocSeqIdAndCopyActionCtx (network) */
            fn = g_u32(ctx, g_u32(ctx, self + H114_CR_VTBL) + SETCARD_VT_NOTIFY);
            ctx->gpr[12] = fn;
            ctx->ctr = fn;
            guest_call(ctx, fn, self, seq, G_STR_TCARD_CLIENT_TASK_PTR_PL_EXEC_ACTION);            /* lis -0x7fbf; addi 0x4a14 */
            guest_call(ctx, PSO3_Stub_NoOp);
            g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_SEND_REQ1);
            break;
        }
        case 12:
        case 13: {                                  /* send the card client request (13: 1, 12: 0) */
            const u32 active = guest_call(ctx, PSO3_ActionList_FindActive, self);
            guest_call(ctx, PSO3_CardClient_IssueRequest, active, req == 13 ? 1 : 0);
            g_w32(ctx, self + H114_CR_REQ_STATE, CRREQ_FINISHED);
            break;
        }
        default:                                    /* 10, 11: nothing to do */
            break;
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x80);
}

/* fnmsubs dest = -(a*b - add) with single rounding (fused) */
static void h114_g1_fnmsubs(CPUState* c, unsigned dest, unsigned a, unsigned b, unsigned add) {
    double value;
    if (ppc_fma(c, c->fpr[a], c->fpr[b], c->fpr[add], true, true, true, &value)) set_fpr(c, dest, value);
}

/* Extra field of the CardReq_Defense request object. */
enum { DEFREQ_VTABLE = 0x08 };

/** 801E6A88 PSO3_CardReq_Defense (409 instructions). State machine of the Defense card request (state at +0x14):
 *  waits while a figure is busy or the action list has a pending value, then runs the state through a jump table:
 *  0 pick the defender, 1 choose among defenses, 2 / 4 advance, 3 call the action list's virtual +0x74,
 *  5 send the guard packet, 6 / 7 count down +0x18 and issue the card client request. Argument: r3 = self. */
void port_CardReq_Defense(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved_gprs[11];
    for (unsigned n = 0; n < 11; n++) saved_gprs[n] = ctx->gpr[21 + n];
    const u32 sp = port_frame_enter(ctx, 0x130);
    ctx->gpr[31] = self;
    /* do nothing while a figure is busy or the active action list has a pending value */
    u32 r3 = guest_call(ctx, PSO3_Battle_AnyFigureBusy_801EAB7C, 1);
    if (r3 == 0) {
        u32 list = guest_call(ctx, PSO3_ActionList_FindActive, self);
        r3 = guest_call(ctx, PSO3_Object_Get21c, list);
        if (r3 == 0) {
            const u32 state = g_u32(ctx, self + DEFREQ_STATE);
            if (state <= 7) {
                r3 = G_SWITCHDATA_D_D6DC;                                                /* lis -0x7fb9; addi -0x2924: jump table */
                switch (state) {
                /* state 0: pick the defender; state 1: choose the defense */
                case 0: r3 = h114_g2_pick_defender(ctx, sp, self); break;
                case 1: r3 = h114_g2_choose_defense(ctx, sp, self); break;
                /* state 2: send the guard packet when a defense was chosen, else count down */
                case 2:
                    g_w32(ctx, self + DEFREQ_STATE, g_s16(ctx, self + DEFREQ_CHOSEN_SLOT) != -1 ? 5 : 6);
                    break;
                /* state 3: call the action list's virtual +0x74 */
                case 3:
                    list = guest_call(ctx, PSO3_ActionList_FindActive, self);
                    {
                        const u32 method = g_u32(ctx, g_u32(ctx, list + 8) + SETCARD_VT_ACTIVE_UPDATE);
                        ctx->gpr[12] = method; ctx->ctr = method;
                        r3 = guest_call(ctx, method, list);
                    }
                    break;
                /* state 4: without a pool card wait (0x3C frames if possible), else go on */
                case 4:
                    if (g_s16(ctx, self + DEFREQ_FIELD_26) == -1) {
                        list = guest_call(ctx, PSO3_ActionList_FindActive, self);
                        r3 = guest_call(ctx, PSO3_Object_Get78Bit0, list);
                        g_w32(ctx, self + DEFREQ_DELAY, r3 != 0 ? 0x3C : 0);
                        g_w32(ctx, self + DEFREQ_STATE, 7);
                    } else {
                        g_w32(ctx, self + DEFREQ_STATE, g_s16(ctx, self + DEFREQ_CHOSEN_SLOT) != -1 ? 5 : 1);
                    }
                    break;
                /* state 5: send the guard packet, then go to state 6 */
                case 5: {
                    list = guest_call(ctx, PSO3_ActionList_FindActive, self);
                    const s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, list);    /* r21 */
                    ctx->gpr[21] = (u32)seat;
                    guest_call(ctx, PSO3_Stub_NoOp);
                    ctx->cr &= ~0x02000000u;                                     /* crclr 6 */
                    guest_call(ctx, SDK_OSReport, G_STR_CARDREQ_DEFENSE_ENTRY);                   /* OSReport("Entry..>>") */
                    const u32 packet = guest_call(ctx, PSO3_Battle_PreparePacketWithSeqId,
                                                  g_u32(ctx, G_PLAYER_TABLE + (u32)seat * 4),   /* lis -0x7fb3; addi 0x6c30 */
                                                  (u32)g_s16(ctx, self + DEFREQ_CHOSEN_SLOT), (u32)g_s16(ctx, self + DEFREQ_FIELD_26),
                                                  (u32)g_s16(ctx, self + DEFREQ_DEFENDER_ID));
                    const u32 method = g_u32(ctx, g_u32(ctx, self + DEFREQ_VTABLE) + SETCARD_VT_NOTIFY); /* virtual slot 0x24 (ExecActionReq) */
                    ctx->gpr[12] = method; ctx->ctr = method;
                    guest_call(ctx, method, self, packet, G_STR_TCARDCLIENT_TASKPTR_EXECA);
                    r3 = guest_call(ctx, PSO3_Stub_NoOp);
                    g_w32(ctx, self + DEFREQ_STATE, 6);
                    break;
                }
                /* states 6 and 7: count down the delay, then issue the card client request */
                case 6:
                case 7: {
                    r3 = g_u32(ctx, self + DEFREQ_DELAY);
                    if (r3 != 0) {
                        g_w32(ctx, self + DEFREQ_DELAY, r3 - 1);
                    } else {
                        list = guest_call(ctx, PSO3_ActionList_FindActive, self);
                        r3 = guest_call(ctx, PSO3_CardClient_IssueRequest, list, state == 6 ? 1 : 0);
                        g_w32(ctx, self + DEFREQ_STATE, 8);
                    }
                    break;
                }
                }
            }
        }
    }
    ctx->gpr[3] = r3;
    for (unsigned n = 0; n < 11; n++) ctx->gpr[21 + n] = saved_gprs[n];
    port_frame_leave(ctx, 0x130);
}

/* Fields of the card client object. */
enum {
    CLIENT_VTABLE       = 0x08,
    CLIENT_LISTENER     = 0x10,   /* -> object told to reset (vtable +0x10) */
    CLIENT_STATE        = 0x38,   /* requested phase, see CLIENTST_* */
    CLIENT_FIELD_3C     = 0x3C,
    CLIENT_LAST_PHASE   = 0x4C,   /* phase last sent */
    CLIENT_FIELD_50     = 0x50,   /* 0 = idle, 2 = a phase request is running */
    CLIENT_PLAYER_INDEX = 0x5C,   /* s16: index of the local player */
    CLIENT_FIELD_108    = 0x108,
    CLIENT_TIMER_A      = 0x114,  /* phase timer */
    CLIENT_TIMER_B      = 0x194   /* phase timer */
};
/* Phases the client can request (CLIENT_STATE). */
enum {
    CLIENTST_PACKET = 1, CLIENTST_START = 2, CLIENTST_DICE = 3, CLIENTST_DRAW = 4, CLIENTST_MOVE = 5,
    CLIENTST_SET = 6, CLIENTST_CALC = 7, CLIENTST_CALC_ONE = 8, CLIENTST_POOL = 9
};
/* Stack slots of IssueRequest. */
enum { STK_CLIENT_PACKET = 0x08, STK_CLIENT_PACKET_SEAT = 0x18 };

/* CardClient fields (named in readability round 3). */
enum {
    CLIENT_LISTENER_VMT_RESET = 0x10,   /* vtable slot of the listener's reset method (called with 1) */
};

/** 801EDCD4 PSO3_CardClient_IssueRequest (253 instructions). Issues the card-battle request for the current
 * state (+0x38): tells the attached object (+0x10) to reset, then (if arg4 == 0 and the local player is active)
 * dispatches over the state with a jump table (states 1..9; 0, 10 and above do nothing), storing the state in +0x4C
 * and running the matching phase (packet send, StartGame, EndPhase Dice/Draw/Move/Set, ExecAction...). Returns 1,
 * or 0 when the player is not active. Callee-saved: r30, r31. */
void port_CardClient_IssueRequest(CPUState* ctx) {
    const u32 self = ctx->gpr[3], reset_only = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self; ctx->gpr[30] = reset_only;
    /* tell the attached object to reset */
    const u32 listener = g_u32(ctx, self + CLIENT_LISTENER);
    if (listener) {
        const u32 method = g_u32(ctx, g_u32(ctx, listener + CLIENT_VTABLE) + CLIENT_LISTENER_VMT_RESET);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, listener, 1);
    }
    if (reset_only != 0) {
        g_w32(ctx, self + CLIENT_FIELD_50, 0);
        ctx->gpr[3] = 1;
    } else {
        g_w32(ctx, self + CLIENT_FIELD_3C, 0);
        /* a new phase starts: reset both phase timers */
        g_w32(ctx, self + CLIENT_FIELD_108, 0);
        guest_call(ctx, PSO3_TCardRuler_PhaseTimerReset, self + CLIENT_TIMER_A);
        guest_call(ctx, PSO3_TCardRuler_PhaseTimerReset, self + CLIENT_TIMER_B);
        /* only the active player sends a phase request */
        if (!guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, (u32)g_s16(ctx, self + CLIENT_PLAYER_INDEX))) {
            g_w32(ctx, self + CLIENT_LAST_PHASE, 0);
            ctx->gpr[3] = 0;
        } else {
            g_w32(ctx, self + CLIENT_FIELD_50, 2);
            const u32 state = g_u32(ctx, self + CLIENT_STATE);
            ctx->gpr[4] = state;
            /* jump table 0x8046DC3C: 0,10 -> end; 1 packet; 2 start; 3 dice; 4 draw; 5 move; 6 set; 7 calc; 8 one; 9 pool */
            switch (state <= 10 ? state : 0) {
            case CLIENTST_POOL: {
                const u32 pool = guest_call(ctx, PSO3_ActionPool_GetInstance_80217294);
                if (pool) guest_call(ctx, PSO3_ActionPool_GetRecordViaThunk, pool, (u32)g_s16(ctx, self + CLIENT_PLAYER_INDEX));
                g_w32(ctx, self + CLIENT_FIELD_50, 0);
                break;
            }
            case CLIENTST_PACKET:
                g_w32(ctx, self + CLIENT_LAST_PHASE, state);
                guest_call(ctx, PSO3_Packet_Init_Thunk17, sp + STK_CLIENT_PACKET);
                g_w8(ctx, sp + STK_CLIENT_PACKET_SEAT, (u32)g_s16(ctx, self + CLIENT_PLAYER_INDEX));
                guest_call(ctx, PSO3_Packet_Send_Thunk6, sp + STK_CLIENT_PACKET);
                break;
            case CLIENTST_START:
                g_w32(ctx, self + CLIENT_LAST_PHASE, state);
                h114_g4_Report(ctx);
                h114_g4_Notify(ctx, self, guest_call(ctx, PSO3_CardClient_StartGame, h114_g4_PlayerEntry(ctx, self)), G_STR_TCARD_CLIENT_TASK_PTR_M_N_PLAYER_STA);
                guest_call(ctx, PSO3_Stub_NoOp);
                break;
            case CLIENTST_DICE: {
                g_w32(ctx, self + CLIENT_LAST_PHASE, state);
                u32 block = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)g_s16(ctx, self + CLIENT_PLAYER_INDEX));
                const u32 second = (u32)g_s8(ctx, block + 1);
                ctx->gpr[30] = second;
                block = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)g_s16(ctx, self + CLIENT_PLAYER_INDEX));
                const int first_wins = g_s8(ctx, block) > (s32)second;
                h114_g4_Report(ctx);
                const u32 res = guest_call(ctx, PSO3_CardClient_EndPhaseDice, h114_g4_PlayerEntry(ctx, self), first_wins ? 1 : 0);
                h114_g4_Notify(ctx, self, res, first_wins ? G_STR_TCARD_CLIENT_TASK_PTR_M_N_PLAYER_END : G_STR_TCARD_CLIENT_TASK_PTR_M_N_PLAYER_END_4DD0);
                guest_call(ctx, PSO3_Stub_NoOp);
                break;
            }
            case CLIENTST_DRAW:
                g_w32(ctx, self + CLIENT_LAST_PHASE, state);
                h114_g4_Report(ctx);
                h114_g4_Notify(ctx, self, guest_call(ctx, PSO3_CardClient_EndPhaseDraw, h114_g4_PlayerEntry(ctx, self)), G_STR_TCARD_CLIENT_TASK_PTR_M_N_PLAYER_END_4E08);
                guest_call(ctx, PSO3_Stub_NoOp);
                break;
            case CLIENTST_MOVE:
                g_w32(ctx, self + CLIENT_LAST_PHASE, state);
                h114_g4_Report(ctx);
                h114_g4_Notify(ctx, self, guest_call(ctx, PSO3_CardClient_EndPhaseMove, h114_g4_PlayerEntry(ctx, self)), G_STR_TCARD_CLIENT_TASK_PTR_M_N_PLAYER_END_4E3C);
                guest_call(ctx, PSO3_Stub_NoOp);
                break;
            case CLIENTST_SET:
                g_w32(ctx, self + CLIENT_LAST_PHASE, state);
                h114_g4_Report(ctx);
                h114_g4_Notify(ctx, self, guest_call(ctx, PSO3_CardClient_EndPhaseSet, h114_g4_PlayerEntry(ctx, self)), G_STR_TCARD_CLIENT_TASK_PTR_M_N_PLAYER_END_4E70);
                guest_call(ctx, PSO3_Stub_NoOp);
                break;
            case CLIENTST_CALC:
                g_w32(ctx, self + CLIENT_LAST_PHASE, state);
                h114_g4_Report(ctx);
                h114_g4_Notify(ctx, self, guest_call(ctx, PSO3_CardClient_ExecActionCalc, h114_g4_PlayerEntry(ctx, self)), G_STR_TCARD_CLIENT_TASK_PTR_M_N_PLAYER_EXE);
                guest_call(ctx, PSO3_Stub_NoOp);
                break;
            case CLIENTST_CALC_ONE:
                g_w32(ctx, self + CLIENT_LAST_PHASE, state);
                ctx->gpr[3] = G_SWITCHDATA_D_DC3C;                              /* r3 still holds the table base */
                guest_call(ctx, PSO3_Battle_GetStateBlockIfPhase4);                           /* PSO3_Battle_GetStateBlockIfPhase4 (result unused) */
                h114_g4_Report(ctx);
                h114_g4_Notify(ctx, self, guest_call(ctx, PSO3_CardClient_ExecActCalcOne, (u32)g_s16(ctx, self + CLIENT_PLAYER_INDEX)), G_STR_TCARD_CLIENT_TASK_PTR_M_N_PLAYER_EXE_4ED4);
                guest_call(ctx, PSO3_Stub_NoOp);
                break;
            default:
                break;
            }
            ctx->gpr[3] = 1;
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* Direction picker (TDirectionSelect) fields and the pool card / active-list fields it uses. */
enum {
    DIRSEL_VTABLE       = 0x08,
    DIRSEL_DIRECTION    = 0x20,   /* s32: selected direction mask, -1 = not chosen yet */
    DIRSEL_VT_QUERY     = 0x48    /* vtable slot: (self, k, 0, 0) -> nonzero when input k is active */
};
enum { DIRREC_POOL_SLOT = 0x08 };           /* u32 of the active record: card pool slot */
enum { DIRFIELD_DIRECTION = 0x6C, DIRFIELD_CONFIRMED = 0x78 };   /* fields of the active list's +0x194 object */
enum { STK_PRESET_MASK = 0x08, STK_PRESET_ARG = 0x0C };         /* out buffer of GetCameraFacingPreset */
#define SE_DIRSEL_PRESET    0x51442u   /* sound: a preset direction was chosen */
#define SE_DIRSEL_CONFIRM   0x51427u   /* sound: direction confirmed */
#define SE_DIRSEL_CANCEL    0x5143Eu   /* sound: second confirm action */

/** 801F0864 PSO3_TDirectionSelect_UpdateDirectionSelect (134 instructions). Per-frame update of the direction picker:
 *  if there is an active action-list object whose +0x61A0 getter is non-null, it marks the active battle player,
 *  initialises the selected direction (self+0x20) from the card record when it is -1, and mirrors it into the active
 *  list's field at +0x6C. It then asks the vtable method +0x48 (self, k, 0, 0) for each preset k (camera-facing preset
 *  in a stack buffer) and, for the first preset the card allows, selects it (plays SE 0x51442, resets +0x6C/+0x78).
 *  Otherwise vf+0x48 with 2 (confirm: SE 0x51427) and 4 (SE 0x5143E) are tested. Host effects: sound effects. */
void port_TDirectionSelect_UpdateDirectionSelect(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_ActionList_FindActive, self);
    if (guest_call(ctx, PSO3_Obj_Get61A0_80158288) != 0) {                    /* PSO3_Obj_Get61A0(active) */
        u32 r30, r31;
        u32 active = guest_call(ctx, PSO3_ActionList_FindActive, self);
        guest_call(ctx, PSO3_BattlePlayer_Set21C, active, 1);
        const u32 record = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, self);
        const u32 dirNow = g_u32(ctx, self + DIRSEL_DIRECTION);
        /* the pool slot of the active record; r30 keeps it for the whole update */
        r30 = g_u32(ctx, record + DIRREC_POOL_SLOT);
        ctx->gpr[30] = r30;
        /* no direction chosen yet: start from the card's default direction */
        if (dirNow == 0xFFFFFFFFu) {
            const u32 card = guest_call(ctx, PSO3_ActionPool_FindCard, self, r30, 0xFFFFFFFFu);
            g_w32(ctx, self + DIRSEL_DIRECTION, (u32)g_s8(ctx, card + POOLCARD_DIR_DEFAULT));
        }
        /* mirror the direction into the active list */
        r31 = g_u32(ctx, self + DIRSEL_DIRECTION);
        ctx->gpr[31] = r31;
        g_w32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self) + DIRFIELD_DIRECTION, r31);     /* GetActiveField194 */
        /* try each camera-facing preset; the first one the card allows is selected */
        r31 = 0;
        ctx->gpr[31] = r31;
        for (;;) {
            const u32 limit = guest_call(ctx, PSO3_Global_Return4, self);
            if (!((s32)r31 < (s32)limit)) break;
            guest_call(ctx, PSO3_Battle_GetCameraFacingPreset, self, r31, sp + STK_PRESET_MASK);    /* GetCameraFacingPreset(self, k, &out) */
            u32 method = g_u32(ctx, g_u32(ctx, self + DIRSEL_VTABLE) + DIRSEL_VT_QUERY);
            ctx->gpr[12] = method; ctx->ctr = method;
            if (guest_call(ctx, method, self, g_u32(ctx, sp + STK_PRESET_ARG), 0, 0) != 0) {
                const u32 card = guest_call(ctx, PSO3_ActionPool_FindCard, self, r30, 0xFFFFFFFFu);
                const u32 mask = g_u32(ctx, sp + STK_PRESET_MASK);
                if (((u32)g_s8(ctx, card + POOLCARD_DIR_MASK) & mask) != 0) {
                    g_w32(ctx, self + DIRSEL_DIRECTION, mask);
                    guest_call(ctx, PSO3_SE_Play_80130608, SE_DIRSEL_PRESET, 0, 0, 0);      /* PSO3_SE_Play (lis 5; addi 0x1442) */
                    r31 = g_u32(ctx, self + DIRSEL_DIRECTION);
                    ctx->gpr[31] = r31;
                    g_w32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self) + DIRFIELD_DIRECTION, r31);
                    r31 = 0;
                    ctx->gpr[31] = r31;
                    g_w32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self) + DIRFIELD_CONFIRMED, r31);
                    break;
                }
            }
            r31++;
            ctx->gpr[31] = r31;
        }
        u32 method = g_u32(ctx, g_u32(ctx, self + DIRSEL_VTABLE) + DIRSEL_VT_QUERY);
        ctx->gpr[12] = method; ctx->ctr = method;
        /* query code 2: confirm with no direction (mirrored value 0) */
        if (guest_call(ctx, method, self, 2, 0, 0) != 0) {
            r31 = 0;
            ctx->gpr[31] = r31;
            g_w32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self) + DIRFIELD_DIRECTION, r31);
            r31 = 1;
            ctx->gpr[31] = r31;
            g_w32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self) + DIRFIELD_CONFIRMED, r31);
            guest_call(ctx, PSO3_ActionList_CallActiveVf78, self);
            guest_call(ctx, PSO3_SE_Play_80130608, SE_DIRSEL_CONFIRM, 0, 0, 0);    /* lis 5; addi 0x1427 */
        } else {
            method = g_u32(ctx, g_u32(ctx, self + DIRSEL_VTABLE) + DIRSEL_VT_QUERY);
            ctx->gpr[12] = method; ctx->ctr = method;
            /* query code 4: confirm with the selected direction */
            if (guest_call(ctx, method, self, 4, 0, 0) != 0) {
                r31 = g_u32(ctx, self + DIRSEL_DIRECTION);
                ctx->gpr[31] = r31;
                g_w32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self) + DIRFIELD_DIRECTION, r31);
                r31 = 1;
                ctx->gpr[31] = r31;
                g_w32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self) + DIRFIELD_CONFIRMED, r31);
                guest_call(ctx, PSO3_ActionList_CallActiveVf78, self);
                guest_call(ctx, PSO3_SE_Play_80130608, SE_DIRSEL_CANCEL, 0, 0, 0);    /* lis 5; addi 0x143e */
            }
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/* First free card-pool slot: tries slots 7..14 until FindCard returns null or a card whose +8 half is -1
 * (the original's r30 loop); returns the slot reached. Leaves the last FindCard result in r3. */

/* Fields of the card ruler as used by SetCard. */
enum {
    SETCARD_VTABLE      = 0x08,
    SETCARD_CARD_IDX    = 0x18,   /* s32: chosen pool card, <0 or 0x10 = none */
    SETCARD_FREE_SLOT   = 0x1C,   /* s32: first free slot (set in state 7) */
    SETCARD_TARGET_A    = 0x20,   /* s32: first target, <0 = none */
    SETCARD_TARGET_B    = 0x24,   /* s32: second target, <0 = none */
    SETCARD_CLIENT_ID   = 0x2C,   /* s16: id sent with the request */
    SETCARD_HAND_A      = 0x2E,   /* output array of CollectPlayableHandCards */
    SETCARD_HAND_B      = 0x3C,   /* output array of CollectPlayableHandCards */
    SETCARD_PLAYABLE    = 0x54    /* number of playable hand cards */
};

/** 801F3B40 PSO3_TCardRuler_SetCard (276 instructions). State machine on self+0x28 (0..12; larger values do nothing):
 *  0 collects the playable hand cards (state 1); 1/3/5/8 call vtable +0x74 of the active list object; 2 decides the next
 *  state from the card record (5, 7, 3 or 4, or 0xB when the card index is -1/0x10); 4 and 6 and 10 and 9 build and send
 *  a card-client request (OSReport "Entry", AllocSeqId*, vtable +0x24 of self) then go to state 0xC (9: 0xB); 7 finds the
 *  first free slot (self+0x1C) and goes to 10; 11/12 issue a card-client request (0/1) and go to state 0xD.
 *  Host effects: OSReport and card-client requests (network). */
void port_TCardRuler_SetCard(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    enum { STATE = 0x28 };
    ctx->gpr[31] = self;
    const u32 state = g_u32(ctx, self + STATE);
    if (state <= 12) {
        u32 method, seat, req, active;
        switch (state) {
        /* state 0: collect the playable hand cards, go to state 1 */
        case 0:
            g_w32(ctx, self + STATE, 1);
            g_w32(ctx, self + SETCARD_PLAYABLE, guest_call(ctx, PSO3_TCardRuler_CollectPlayableHandCards, self, self + SETCARD_HAND_A, self + SETCARD_HAND_B));  /* CollectPlayableHandCards */
            break;
        /* states 1, 3, 5, 8: the active list object handles them (virtual +0x74) */
        case 1: case 3: case 5: case 8:
            active = guest_call(ctx, PSO3_ActionList_FindActive, self);
            method = g_u32(ctx, g_u32(ctx, active + SETCARD_VTABLE) + SETCARD_VT_ACTIVE_UPDATE);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, active);
            break;
        /* state 2: pick the next state from the chosen card */
        case 2: {
            const s32 cardIdx = g_s32(ctx, self + SETCARD_CARD_IDX);
            if (cardIdx < 0 || cardIdx == 0x10) {
                active = guest_call(ctx, PSO3_ActionList_FindActive, self);
                seat = guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
                ctx->gpr[30] = seat;
                method = g_u32(ctx, g_u32(ctx, self + SETCARD_VTABLE) + SETCARD_VT_GET_ACTION);
                ctx->gpr[12] = method; ctx->ctr = method;
                req = guest_call(ctx, method, self);
                guest_call(ctx, PSO3_AssistList_GetLiveEffectCode, req, seat);                    /* AssistList_GetLiveEffectCode */
                g_w32(ctx, self + STATE, 0xB);
            } else {
                const u32 card = guest_call(ctx, PSO3_ActionPool_FindCard, self, (u32)cardIdx, g_u32(ctx, self + SETCARD_POOL_ARG));
                const s32 kind = g_s16(ctx, card + POOLCARD_KIND);
                if (kind == 5) g_w32(ctx, self + STATE, 5);
                else if (kind == 2) g_w32(ctx, self + STATE, 7);
                else if (g_s32(ctx, self + SETCARD_TARGET_A) >= 0 && g_s32(ctx, self + SETCARD_TARGET_B) >= 0) g_w32(ctx, self + STATE, 4);
                else g_w32(ctx, self + STATE, 3);
            }
            break;
        }
        /* state 4: send the "set card" request with both targets */
        case 4:
            if (g_s32(ctx, self + SETCARD_TARGET_A) < 0 || g_s32(ctx, self + SETCARD_TARGET_B) < 0) {
                g_w32(ctx, self + STATE, 0xC);
            } else {
                const u32 slot = h114_g3_FirstFreePoolSlot(ctx, self);
                g_w8(ctx, sp + 8, g_u32(ctx, self + SETCARD_TARGET_A));
                g_w8(ctx, sp + 9, g_u32(ctx, self + SETCARD_TARGET_B));
                g_w8(ctx, sp + 0xA, 0);
                active = guest_call(ctx, PSO3_ActionList_FindActive, self);
                seat = (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);  /* extsh */
                ctx->gpr[29] = seat;
                guest_call(ctx, PSO3_Stub_NoOp);
                ctx->cr &= ~0x02000000u;                                    /* crclr 6 */
                guest_call(ctx, SDK_OSReport, G_STR_CARDRULER_SETCARD_ENTRY);                  /* OSReport("Entry...") */
                req = guest_call(ctx, PSO3_Battle_AllocSeqIdAndCopy, g_u32(ctx, G_PLAYER_TABLE + (seat << 2)),
                                 (u32)g_s16(ctx, self + SETCARD_CLIENT_ID), slot, sp + 8);   /* AllocSeqIdAndCopy */
                method = g_u32(ctx, g_u32(ctx, self + SETCARD_VTABLE) + SETCARD_VT_NOTIFY);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, self, req, G_STR_TCARDCLIENT_TASKPTR_SETCARD_A);
                guest_call(ctx, PSO3_Stub_NoOp);
                g_w32(ctx, self + STATE, 0xC);
            }
            break;
        /* state 6: send the request for the free slot, then go to 0xC */
        case 6:
            if (g_s32(ctx, self + SETCARD_FREE_SLOT) >= 0) {
                active = guest_call(ctx, PSO3_ActionList_FindActive, self);
                seat = (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
                ctx->gpr[30] = seat;
                guest_call(ctx, PSO3_Stub_NoOp);
                ctx->cr &= ~0x02000000u;
                guest_call(ctx, SDK_OSReport, G_STR_CARDRULER_SETCARD_ENTRY);
                req = guest_call(ctx, PSO3_Battle_AllocSeqId_Thunk, g_u32(ctx, G_PLAYER_TABLE + (seat << 2)),
                                 (u32)g_s16(ctx, self + SETCARD_CLIENT_ID), (u32)(s32)(s16)g_u32(ctx, self + SETCARD_FREE_SLOT));  /* AllocSeqId_Thunk */
                method = g_u32(ctx, g_u32(ctx, self + SETCARD_VTABLE) + SETCARD_VT_NOTIFY);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, self, req, G_STR_TCARDCLIENT_TASKPTR_SETCARD_B);
                guest_call(ctx, PSO3_Stub_NoOp);
            }
            g_w32(ctx, self + STATE, 0xC);
            break;
        /* state 7: find the first free pool slot (7..14) and go to state 0xA */
        case 7: {
            const u32 slot = h114_g3_FirstFreePoolSlot(ctx, self);
            ctx->gpr[3] = slot - 7;
            g_w32(ctx, self + SETCARD_FREE_SLOT, slot - 7);
            g_w32(ctx, self + STATE, 0xA);
            break;
        }
        /* state 9: send the request for the chosen card, then go to state 0xB */
        case 9: {
            const s32 cardIdx = g_s32(ctx, self + SETCARD_CARD_IDX);
            if (cardIdx < 0 || cardIdx == 0x10) {
                g_w32(ctx, self + STATE, 0xB);
            } else {
                active = guest_call(ctx, PSO3_ActionList_FindActive, self);
                guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
                guest_call(ctx, PSO3_Stub_NoOp);
                ctx->cr &= ~0x02000000u;
                guest_call(ctx, SDK_OSReport, G_STR_CARDRULER_SETCARD_ENTRY);
                const u32 card = guest_call(ctx, PSO3_ActionPool_FindCard, self, g_u32(ctx, self + SETCARD_CARD_IDX), g_u32(ctx, self + SETCARD_POOL_ARG));
                req = guest_call(ctx, PSO3_Battle_AllocSeqId_Thunk3, (u32)g_s16(ctx, card + POOLCARD_ID));   /* AllocSeqId_Thunk3 */
                method = g_u32(ctx, g_u32(ctx, self + SETCARD_VTABLE) + SETCARD_VT_NOTIFY);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, self, req, G_STR_TCARDCLIENT_TASKPTR_EXECL);
                guest_call(ctx, PSO3_Stub_NoOp);
                g_w32(ctx, self + STATE, 0xB);
            }
            break;
        }
        /* state 10: send the request for the free slot with its packet, then go to 0xC */
        case 10:
            if (g_s32(ctx, self + SETCARD_FREE_SLOT) >= 0) {
                active = guest_call(ctx, PSO3_ActionList_FindActive, self);
                seat = (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
                ctx->gpr[30] = seat;
                guest_call(ctx, PSO3_Stub_NoOp);
                ctx->cr &= ~0x02000000u;
                guest_call(ctx, SDK_OSReport, G_STR_CARDRULER_SETCARD_ENTRY);
                req = guest_call(ctx, PSO3_Battle_AllocSeqIdAndInitPacket, g_u32(ctx, G_PLAYER_TABLE + (seat << 2)),
                                 (u32)g_s16(ctx, self + SETCARD_CLIENT_ID), g_u32(ctx, self + SETCARD_FREE_SLOT));  /* AllocSeqIdAndInitPacket */
                method = g_u32(ctx, g_u32(ctx, self + SETCARD_VTABLE) + SETCARD_VT_NOTIFY);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, self, req, G_STR_TCARD_CLIENT_TASK_PTR_PL_SET_CARD_IT);
                guest_call(ctx, PSO3_Stub_NoOp);
            }
            g_w32(ctx, self + STATE, 0xC);
            break;
        /* states 11 and 12: issue a card client request (0 / 1), then go to state 0xD */
        case 11:
            active = guest_call(ctx, PSO3_ActionList_FindActive, self);
            guest_call(ctx, PSO3_CardClient_IssueRequest, active, 0);
            g_w32(ctx, self + STATE, 0xD);
            break;
        case 12:
            active = guest_call(ctx, PSO3_ActionList_FindActive, self);
            guest_call(ctx, PSO3_CardClient_IssueRequest, active, 1);
            g_w32(ctx, self + STATE, 0xD);
            break;
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Data used by Rank_ComputeTierFromValue. */
#define RANK_THRESHOLDS     G_RANK_THRESHOLDS   /* f32[]: ascending tier thresholds (85.0, 75.0, 65.0, 60.0 ...); lis -0x7fb9; addi 0x4a5c */
#define RANK_DEFAULTS       G_RANK_DEFAULTS   /* 4 rows of 0x28 bytes: default values; lis -0x7fb3; addi 0x7928 */
#define RANK_BIAS_DOUBLE    G_RANK_BIAS_DOUBLE   /* f64 0x4330000080000000 (int-to-float bias); lis -0x7fbe; addi -0x6a00 */
#define RANK_F32_38_0       (GUEST_R2 - 0x42E4)   /* f32 38.0 */
#define RANK_F32_3_0        (GUEST_R2 - 0x42E0)   /* f32 3.0 */
#define RANK_F32_1_8        (GUEST_R2 - 0x42DC)   /* f32 1.8 */
#define RANK_F32_2_3        (GUEST_R2 - 0x42D8)   /* f32 2.3 */
#define RANK_F32_0_8        (GUEST_R2 - 0x42E8)   /* f32 0.8 */
#define RANK_F32_0_0        (GUEST_R2 - 0x42D4)   /* f32 0.0: smallest score that still counts */
enum {
    RANK_CVT_0 = 0x08, RANK_CVT_1 = 0x10, RANK_CVT_2 = 0x18, RANK_CVT_3 = 0x20, RANK_CVT_4 = 0x28,   /* stack: int-to-double pairs (high word, +4 biased value) */
    RANK_ROW_SIZE = 0x28,                    /* bytes per default row */
    RANK_ROW_A = 0x00, RANK_ROW_B = 0x02, RANK_ROW_C = 0x1C, RANK_ROW_D = 0x22, RANK_ROW_E = 0x24   /* u16 defaults */
};

/** 80215E20 PSO3_Rank_ComputeTierFromValue (111 instructions). Weighted score from up to six values (arguments r3, r5..r9; a
 *  negative argument is replaced by the default of row r4 in the 0x28-byte table at 0x804D7928) compared against the
 *  ascending threshold table at 0x80474A5C; returns the index of the first threshold the score does not exceed
 *  (or the first one above 0.0). r4 outside 0..3 uses only r3 as the score. */
void port_Rank_ComputeTierFromValue(CPUState* ctx) {
    s32 value = (s32)ctx->gpr[3];
    const s32 row_index = (s32)ctx->gpr[4];
    u32 a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 threshold = RANK_THRESHOLDS;
    u32 tier = 0;
    const u32 kBias = RANK_BIAS_DOUBLE;
    /* a negative score argument is replaced by the current turn value */
    if (value < 0) value = g_s16(ctx, G_GAME_TURN_SE_MODE);         /* lis -0x7fb3; addi 0x6f40 */
    /* row outside 0..3: the score is just the (int-to-float converted) value */
    if (row_index < 0 || row_index >= 4) {
        g_w32(ctx, sp + RANK_CVT_0 + 4, (u32)value ^ 0x80000000u);
        g_w32(ctx, sp + RANK_CVT_0, 0x43300000u);
        set_fpr(ctx, 1, read_f64(ctx, kBias));
        set_fpr(ctx, 0, read_f64(ctx, sp + RANK_CVT_0));
        set_fpr(ctx, 2, (float)(ctx->fpr[0] - ctx->fpr[1]));
    } else {
        /* negative weights come from the default row; then a weighted sum of the six values */
        const u32 row = RANK_DEFAULTS + (u32)row_index * RANK_ROW_SIZE;
        if ((s32)a5 < 0) a5 = g_u16(ctx, row + RANK_ROW_A);
        if ((s32)a6 < 0) a6 = g_u16(ctx, row + RANK_ROW_B);
        if ((s32)a7 < 0) a7 = g_u16(ctx, row + RANK_ROW_C);
        if ((s32)a8 < 0) a8 = g_u16(ctx, row + RANK_ROW_D);
        if ((s32)a9 < 0) a9 = g_u16(ctx, row + RANK_ROW_E);
        g_w32(ctx, sp + RANK_CVT_4 + 4, (a5 - a6) ^ 0x80000000u);
        g_w32(ctx, sp + RANK_CVT_4, 0x43300000u);
        set_fpr(ctx, 6, read_f64(ctx, kBias));
        set_fpr(ctx, 0, read_f64(ctx, sp + RANK_CVT_4));
        g_w32(ctx, sp + RANK_CVT_3 + 4, a7 ^ 0x80000000u);
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[6]));
        set_fpr(ctx, 1, g_f32(ctx, RANK_F32_38_0));
        g_w32(ctx, sp + RANK_CVT_3, 0x43300000u);
        set_fpr(ctx, 3, g_f32(ctx, RANK_F32_3_0));
        set_fpr(ctx, 2, read_f64(ctx, sp + RANK_CVT_3));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        g_w32(ctx, sp + RANK_CVT_2 + 4, a8 ^ 0x80000000u);
        set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[6]));
        set_fpr(ctx, 4, g_f32(ctx, RANK_F32_1_8));
        g_w32(ctx, sp + RANK_CVT_2, 0x43300000u);
        set_fpr(ctx, 5, g_f32(ctx, RANK_F32_2_3));
        set_fpr(ctx, 2, read_f64(ctx, sp + RANK_CVT_2));
        fmadds_to_fpr(ctx, 0, 3, 1, 0);                    /* fmadds f0 = f3*f1 + f0 */
        g_w32(ctx, sp + RANK_CVT_1 + 4, (u32)value ^ 0x80000000u);
        set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[6]));
        set_fpr(ctx, 3, g_f32(ctx, RANK_F32_0_8));
        g_w32(ctx, sp + RANK_CVT_1, 0x43300000u);
        set_fpr(ctx, 2, read_f64(ctx, sp + RANK_CVT_1));
        h114_g1_fnmsubs(ctx, 0, 4, 1, 0);           /* fnmsubs f0 = -(f4*f1 - f0) */
        g_w32(ctx, sp + RANK_CVT_0 + 4, a9 ^ 0x80000000u);
        set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[6]));
        g_w32(ctx, sp + RANK_CVT_0, 0x43300000u);
        set_fpr(ctx, 2, read_f64(ctx, sp + RANK_CVT_0));
        h114_g1_fnmsubs(ctx, 0, 5, 1, 0);
        set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[6]));
        fmadds_to_fpr(ctx, 2, 3, 1, 0);                    /* fmadds f2 = f3*f1 + f0 */
    }
    set_fpr(ctx, 0, g_f32(ctx, RANK_F32_0_0));
    /* walk the thresholds until one is not above the score (or is below 0.0) */
    for (;;) {
        set_fpr(ctx, 1, g_f32(ctx, threshold));
        if (ctx->fpr[1] <= ctx->fpr[2]) break;      /* fcmpo f1,f2; cror eq,lt,eq; beq */
        if (ctx->fpr[1] < ctx->fpr[0]) break;       /* fcmpo f1,f0; bge continues */
        threshold += 4;
        tier++;
    }
    ctx->gpr[3] = tier;
    port_frame_leave(ctx, 0x30);
}

/* Common bytes of the small battle command / message objects built by the thunks below. */
enum {
    BATTLEMSG_BYTE_1    = 0x01,   /* stamped by each thunk (message id) */
    BATTLEMSG_BYTE_4    = 0x04,   /* stamped by each thunk (message type) */
    BATTLEMSG_BYTE_140  = 0x140   /* BattleCmdHandler_05 clears it */
};

/** 8021D4C4 PSO3_GetGlobalByte6CC8_ThunkI (16 instructions). Runs GetGlobalByte6CC8 on self, then sets byte 4 to 0x27 and
 *  byte 1 to 6. Argument: r3 = self. Returns self. */
void port_GetGlobalByte6CC8_ThunkI(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* fill the object from the globals, then stamp its type and id */
    guest_call(ctx, PSO3_GetGlobalByte6CC8, self);
    g_w8(ctx, self + BATTLEMSG_BYTE_4, 0x27);
    ctx->gpr[3] = self;
    g_w8(ctx, self + BATTLEMSG_BYTE_1, 6);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80224C80 PSO3_LayoutElem_SetDrawCallback_Thunk10 (11 instructions). SetDrawCallback(r3, r4, callback 0x80222920,
 *  r6 = the caller's r5). Returns the callee's r3. */
void port_LayoutElem_SetDrawCallback_Thunk10(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    /* r7 and r6 are left as the original leaves them; the draw callback is inserted as the third argument */
    ctx->gpr[7] = 0x80220000u;                           /* lis -0x7fde */
    ctx->gpr[6] = arg5;
    ctx->gpr[5] = PSO3_CardText_DrawSmallAtPoint;                           /* lis -0x7fde; addi 0x2920 */
    ctx->gpr[3] = guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, arg3, arg4, PSO3_CardText_DrawSmallAtPoint, arg5);
    port_frame_leave(ctx, 0x10);
}

/** 80224CAC PSO3_LayoutElem_SetDrawCallback_Thunk9 (11 instructions). Calls LayoutElem_SetDrawCallback(elem, arg4,
 * 0x80222B4C, old arg5): the draw function 0x80222B4C is inserted as the third argument. */
void port_LayoutElem_SetDrawCallback_Thunk9(CPUState* ctx) {
    const u32 elem = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* the draw callback is inserted as the third argument */
    ctx->gpr[7] = 0x80220000u;                     /* lis r7, -0x7fde (left in r7, not an argument) */
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, elem, arg4, PSO3_CardText_DrawFormattedInScissor /* lis -0x7fde; addi 0x2b4c */, arg5);
    port_frame_leave(ctx, 0x10);
}

/** 8022DD44 PSO3_ByteSwap16At2_Thunk31 (13 instructions). Byte-swaps the halfword at +2 of the object, then the 16/32-bit
 *  block at +0xC. Argument r3 = object. */
void port_ByteSwap16At2_Thunk31(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* the u16 at +2, then the 16/32-bit block at +0xC */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16And32InPlace2, self + 0xC);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Range of u16 fields swapped by ByteSwap16At2And16Alt33. */
enum { BSWAP_ALT33_FIRST = 0x10, BSWAP_ALT33_LAST = 0x1A };

/** 8022E6BC PSO3_ByteSwap16At2And16Alt33 (23 instructions). Byte-swaps the u16 at +2 (via ByteSwap16AtPlus2) and then
 *  the six u16 at +0x10..+0x1A of the record. Returns the address of the last one (self + 0x1A) in r3. */
void port_ByteSwap16At2And16Alt33(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* the u16 at +2 */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    u32 off;
    /* the six u16 fields +0x10..+0x1A */
    for (off = BSWAP_ALT33_FIRST; off <= BSWAP_ALT33_LAST; off += 2) guest_call(ctx, PSO3_ByteSwap16InPlace, self + off);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Layout of the record port_ByteSwap16And32InPlace2 swaps. */
enum {
    BSWAP2_U32          = 0x08,   /* one u32 */
    BSWAP2_RUN_A        = 0x0C,   /* 36 u16 */
    BSWAP2_RUN_A_COUNT  = 0x24,
    BSWAP2_RUN_B        = 0x54,   /* 8 u16 */
    BSWAP2_RUN_C        = 0x64,   /* 8 u16 */
    BSWAP2_SHORT_COUNT  = 8       /* length of runs B and C */
};

/** 8022F530 PSO3_ByteSwap16And32InPlace2 (33 instructions). Byte-swaps a record in place: u16 at +0, 36 u16 at +0xC,
 *  8 u16 at +0x54 and 8 at +0x64, and the u32 at +8. Argument: r3 = record. Returns record + 8. */
void port_ByteSwap16And32InPlace2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    /* the u16 at the start */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self);
    /* the 36 u16 starting at +0xC */
    for (u32 i = 0; (s32)i < BSWAP2_RUN_A_COUNT; i++) {
        ctx->gpr[29] = i; ctx->gpr[31] = i * 2;
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAP2_RUN_A + i * 2);
    }
    /* the two runs of 8 u16 at +0x54 and +0x64 */
    for (u32 j = 0; (s32)j < BSWAP2_SHORT_COUNT; j++) {
        ctx->gpr[29] = j; ctx->gpr[31] = j * 2; ctx->gpr[30] = self + j * 2;
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + j * 2 + BSWAP2_RUN_B);
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + j * 2 + BSWAP2_RUN_C);
    }
    /* the u32 at +8 */
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + BSWAP2_U32);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Fields of a board square. */
enum {
    SQUARE_FIELD_00     = 0x00,   /* u8: cleared */
    SQUARE_FIELD_10     = 0x10,   /* s32: -1 = none */
    SQUARE_IDS          = 0x14,   /* s16[31]: -1 = none */
    SQUARE_ID_COUNT     = 0x1F,
    SQUARE_FIELD_54     = 0x54    /* s16: cleared */
};

/** 80235738 PSO3_BoardSquare_Clear (13 instructions). Resets a board square: byte +0 = 0, word +0x10 = -1, the 31
 *  halfwords +0x14..+0x50 = -1, halfword +0x54 = 0. r3 stays the square. */
void port_BoardSquare_Clear(CPUState* ctx) {
    const u32 square = ctx->gpr[3];
    u32 i;
    /* byte and word fields are reset, the 31 ids become -1 */
    g_w8(ctx, square + SQUARE_FIELD_00, 0);
    g_w32(ctx, square + SQUARE_FIELD_10, 0xFFFFFFFFu);
    for (i = 0; i < SQUARE_ID_COUNT; i++) g_w16(ctx, square + SQUARE_IDS + 2 * i, 0xFFFF);
    g_w16(ctx, square + SQUARE_FIELD_54, 0);
    /* r4 keeps the -1 the original last loaded */
    ctx->gpr[4] = 0xFFFFFFFFu;
}

/** 802390FC PSO3_GetGlobalByte6CCC_Thunk11 (16 instructions). Fills the object from globals, then stamps type 0x4C at +4 and
 *  0x1F at +1. Argument r3 = object; returns the object. */
void port_GetGlobalByte6CCC_Thunk11(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* fill the object from the globals, then stamp its type and id */
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    g_w8(ctx, self + BATTLEMSG_BYTE_4, 0x4C);
    g_w8(ctx, self + BATTLEMSG_BYTE_1, 0x1F);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Fields of a card set and of its card objects. */
enum {
    CARDSET_SLOTS       = 0x20,   /* u32[8]: card objects */
    CARDSET_HAND        = 0x62,   /* s16[6]: hand card ids */
    CARDSET_IDS         = 0x72,   /* s16[8]: card id of each slot */
    CARDSET_HANDLE      = 0x84,   /* -> card handle / hand object */
    CARDSET_TEAM        = 0x1ED4, /* -> team record */
    CARDSET_SLOT_COUNT  = 8,
    CARDSET_HAND_SIZE   = 6
};
enum { CARDOBJ_FLAGS = 0x50, CARDOBJ_VTABLE = 0x18 };   /* flag bit 2 = destroyed */
enum { TEAM_IMMUNE_LIST = 0xDE0 };                      /* argument of Card_IsImmuneOnTeam */
enum { STK_REMOVED_IDS = 0x08, STK_REMOVED_IMMUNE = 0x18 };   /* s16[8] ids, u32[8] immune flags */

/** 8023B2D0 PSO3_CardSet_RemoveDestroyedAndReturn (172 instructions). For the 8 card slots (objects at self+0x20+4i,
 *  ids at s16 self+0x72+2i): every slot whose object has flag bit 0x2 set is removed - its id is remembered (with an
 *  "immune on team" flag), pushed to the history if it is not in the 6-entry hand list at self+0x62 (and handed to
 *  CardHandle_GetSlotIndex), the id is set to -1 and the object destroyed through vtable +8 (delete flag 1).
 *  The remaining slots are compacted; ReplicateAll(self, 0) runs if anything moved. Finally each removed id that was
 *  immune is inserted back into the hand through Hand_InsertCard and stored in the first free hand entry.
 *  Stack: s16[8] ids at sp+8, u32[8] immune flags at sp+0x18. */
void port_CardSet_RemoveDestroyedAndReturn(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved_gprs[32];
    for (u32 r = 23; r <= 31; r++) saved_gprs[r] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, 0x60);
    ctx->gpr[27] = self;
    /* remove every destroyed card: remember its id and whether it is immune on the team */
    u32 count = 0;
    for (u32 i = 0; i < CARDSET_SLOT_COUNT; i++) {
        const u32 slotAddr = self + CARDSET_SLOTS + i * 4, idAddr = self + CARDSET_IDS + i * 2;
        const u32 obj = g_u32(ctx, slotAddr);
        if (obj == 0 || (g_u32(ctx, obj + CARDOBJ_FLAGS) & 2) == 0) continue;
        const u32 team = g_u32(ctx, self + CARDSET_TEAM);
        const u32 immune = guest_call(ctx, PSO3_Card_IsImmuneOnTeam, g_u32(ctx, team + TEAM_IMMUNE_LIST), (u32)g_s16(ctx, idAddr));
        g_w32(ctx, sp + STK_REMOVED_IMMUNE + count * 4, immune != 0 ? 1 : 0);
        const s32 card = g_s16(ctx, idAddr);
        g_w16(ctx, sp + STK_REMOVED_IDS + count * 2, (u32)card);
        count++;
        ctx->gpr[29] = count;
        int inHand = 0;
        for (u32 j = 0; j < CARDSET_HAND_SIZE; j++)
            if (g_s16(ctx, self + CARDSET_HAND + j * 2) == card) { inHand = 1; break; }
        /* not in the hand: push it to the history */
        if (!inHand) {
            guest_call(ctx, PSO3_History_Shift15AndPush, self, (u32)card, 1);
            guest_call(ctx, PSO3_CardHandle_GetSlotIndex_ThunkB, g_u32(ctx, self + CARDSET_HANDLE), (u32)g_s16(ctx, idAddr));
        }
        g_w16(ctx, idAddr, 0xFFFF);
        const u32 again = g_u32(ctx, slotAddr);
        if (again != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, again + CARDOBJ_VTABLE) + 8);   /* destructor, delete flag 1 */
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, again, 1);
            g_w32(ctx, slotAddr, 0);
        }
    }
    /* compact the live slots to the front */
    u32 kept = 0, moved = 0;
    for (u32 i = 0; i < CARDSET_SLOT_COUNT; i++) {
        const u32 obj = g_u32(ctx, self + CARDSET_SLOTS + i * 4);
        if (obj == 0) continue;
        if (i != kept) {
            g_w32(ctx, self + CARDSET_SLOTS + kept * 4, obj);
            const s32 id = g_s16(ctx, self + CARDSET_IDS + i * 2);
            g_w16(ctx, self + CARDSET_IDS + kept * 2, (u32)id);
            moved = 1;
        }
        kept++;
    }
    for (u32 m = kept; m < CARDSET_SLOT_COUNT; m++) {
        g_w32(ctx, self + CARDSET_SLOTS + m * 4, 0);
        g_w16(ctx, self + CARDSET_IDS + m * 2, 0xFFFF);
    }
    ctx->gpr[3] = 16;
    /* tell the clients about the compacted slots */
    if (moved) guest_call(ctx, PSO3_CardSet_ReplicateAll, self, 0);
    /* put the immune cards back into the hand */
    for (u32 idx = 0; (s32)idx < (s32)count; idx++) {
        if (g_u32(ctx, sp + STK_REMOVED_IMMUNE + idx * 4) == 0) continue;
        s32 slot = -1;
        u32 j;
        for (j = 0; j < CARDSET_HAND_SIZE; j++)
            if (g_s16(ctx, self + CARDSET_HAND + j * 2) == -1) { slot = (s32)j; break; }
        ctx->gpr[3] = j * 2;
        if (slot < 0) continue;
        const s32 card = g_s16(ctx, sp + STK_REMOVED_IDS + idx * 2);
        ctx->gpr[3] = guest_call(ctx, PSO3_Hand_InsertCard, g_u32(ctx, self + CARDSET_HANDLE), (u32)card);
        if (ctx->gpr[3] != 0) {
            ctx->gpr[3] = (u32)slot * 2 + CARDSET_HAND;
            g_w16(ctx, sp + STK_REMOVED_IDS + idx * 2, 0xFFFF);
            g_w16(ctx, self + CARDSET_HAND + (u32)slot * 2, (u32)card);
        }
    }
    for (u32 r = 23; r <= 31; r++) ctx->gpr[r] = saved_gprs[r];
    port_frame_leave(ctx, 0x60);
}

/* Fields of the battle object used by the replication batch functions. */
enum {
    BTL_REPL_PENDING    = 0xDD4,  /* s32: 1 = a batch was begun */
    BTL_RULES           = 0xDDC,  /* -> rules object */
    BTL_PLAYERS         = 0xE00,  /* u32[4]: player records */
    BTL_REPL_FLAG       = 0x1F5C  /* cleared at begin / flush */
};
/* Fields of a player record. */
enum {
    PLAYER_FLAGS        = 0x248,
    PLAYER_ARR_A        = 0x4A4,  PLAYER_ARR_A_SAVE = 0x11B8, PLAYER_ARR_A_LEN = 0x900,
    PLAYER_ARR_B        = 0xDA4,  PLAYER_ARR_B_SAVE = 0x1AB8, PLAYER_ARR_B_LEN = 0x414,
    PLAYER_ARR_C        = 0x2A4,  PLAYER_ARR_C_SAVE = 0x3A4,  PLAYER_ARR_C_LEN = 0x100
};

/** 8023DBC4 PSO3_Battle_FlushReplicationBatch (62 instructions). Battle object r3 holds four player-state pointers at
 *  +0xE00. With +0xDD4 == 0 every player's card set is replicated and its card table published. Otherwise +0xDD4 is
 *  cleared and, per player, the card/status arrays are shifted down (+0x11B8 -> +0x4A4 size 0x900, +0x1AB8 -> +0xDA4
 *  size 0x414), the card set is replicated, +0x3A4 -> +0x2A4 (0x100) is moved, the table is published; +0x1F5C = 0. */
void port_Battle_FlushReplicationBatch(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = self;
    /* nothing was begun: just replicate every player and publish the card table */
    if (g_u32(ctx, self + BTL_REPL_PENDING) == 0) {
        u32 i;
        for (i = 0; i < 4; i++) {
            const u32 player = g_u32(ctx, self + BTL_PLAYERS + 4 * i);
            ctx->gpr[29] = player; ctx->gpr[30] = i; ctx->gpr[31] = 4 * i;
            if (player != 0) {
                guest_call(ctx, PSO3_CardSet_ReplicateAll, player, 0);        /* CardSet_ReplicateAll */
                guest_call(ctx, PSO3_Player_PublishCardTable, player, 0);        /* Player_PublishCardTable */
            }
        }
    } else {
        /* a batch was begun: end it and move the saved arrays back before replicating */
        u32 i;
        g_w32(ctx, self + BTL_REPL_PENDING, 0);
        for (i = 0; i < 4; i++) {
            const u32 player = g_u32(ctx, self + BTL_PLAYERS + 4 * i);
            ctx->gpr[29] = i; ctx->gpr[30] = player; ctx->gpr[31] = 4 * i;
            if (player != 0) {
                guest_call(ctx, SDK_memmove, player + PLAYER_ARR_A, player + PLAYER_ARR_A_SAVE, PLAYER_ARR_A_LEN);
                guest_call(ctx, SDK_memmove, player + PLAYER_ARR_B, player + PLAYER_ARR_B_SAVE, PLAYER_ARR_B_LEN);
                guest_call(ctx, PSO3_CardSet_ReplicateAll, player, 0);        /* CardSet_ReplicateAll */
                guest_call(ctx, SDK_memmove, player + PLAYER_ARR_C, player + PLAYER_ARR_C_SAVE, PLAYER_ARR_C_LEN);
                guest_call(ctx, PSO3_Player_PublishCardTable, player, 0);        /* Player_PublishCardTable */
            }
        }
        g_w32(ctx, self + BTL_REPL_FLAG, 0);
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8023DCBC PSO3_Battle_BeginReplicationBatch (38 instructions). Once per batch (flag +0xDD4): sets the flag, clears +0x1F5C
 *  and, for each of the 4 player records (pointers at +0xE00), shifts three data blocks inside the record
 *  (0x900 bytes 0x4A4 -> 0x11B8, 0x414 bytes 0xDA4 -> 0x1AB8, 0x100 bytes 0x2A4 -> 0x3A4). Argument r3 = battle object. */
void port_Battle_BeginReplicationBatch(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    /* only the first call of a batch does anything */
    if (g_s32(ctx, self + BTL_REPL_PENDING) != 1) {
        g_w32(ctx, self + BTL_REPL_PENDING, 1);
        ctx->gpr[31] = 0;
        ctx->gpr[30] = 0;
        g_w32(ctx, self + BTL_REPL_FLAG, 0);
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[31] = i * 4;
            ctx->gpr[30] = i;
            const u32 rec = g_u32(ctx, self + BTL_PLAYERS + i * 4);
            ctx->gpr[29] = rec;
            /* save the three data blocks of each player to their shifted places */
            if (rec != 0) {
                guest_call(ctx, SDK_memmove, rec + PLAYER_ARR_A_SAVE, rec + PLAYER_ARR_A, PLAYER_ARR_A_LEN);
                guest_call(ctx, SDK_memmove, rec + PLAYER_ARR_B_SAVE, rec + PLAYER_ARR_B, PLAYER_ARR_B_LEN);
                guest_call(ctx, SDK_memmove, rec + PLAYER_ARR_C_SAVE, rec + PLAYER_ARR_C, PLAYER_ARR_C_LEN);
            }
        }
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Data of Battle_CheckMatchOver. */
#define MATCHOVER_TABLE_ALIVE   G_MATCHOVER_TABLE_ALIVE   /* two-word team table start (mode != 1) */
#define MATCHOVER_TABLE_DEAD    G_MATCHOVER_TABLE_DEAD   /* two-word team table start (mode 1) */
#define MATCHOVER_CLEAR_MASK    0xFFFFB7FBu   /* ~0x4804 */
enum {
    RULES_MODE          = 0x14C,  /* s8 of the rules object: 1 = count dead teams */
    PLAYERFLAG_BIT_4    = 0x04,   /* set on players of a team with table entry 0 */
    STK_TEAM_TABLE_DEAD = 0x08,   /* team table (mode 1) */
    STK_TEAM_TABLE_ALIVE = 0x10   /* team table (mode != 1) */
};

/** 80240788 PSO3_Battle_CheckMatchOver (168 instructions). Looks at the four players (+0xE00) and decides whether one
 *  team has been wiped out. The rules object (+0xDDC) byte +0x14C selects the mode: when it is not 1, a team is marked
 *  alive (table entry = 1) for every player whose story character passes Object_Mask50(...,2); when it is 1, a team is
 *  marked dead (entry = 0) for every player whose story character fails that test. The two-word table starts from
 *  the data at 0x8041A704 (mode != 1) or 0x8041A70C (mode 1). Both entries nonzero: DetermineWinner(self, 0x4000).
 *  Exactly one nonzero: every player gets +0x248 &= ~0x4804, and players of a team with entry 0 get +0x248 |= 4.
 *  If the match ended BroadcastRulesIfChanged is called. Returns 1 when the match is over, else 0. */
void port_Battle_CheckMatchOver(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    u32 over = 0;
    ctx->gpr[30] = self; ctx->gpr[31] = 0;
    const u32 rules = g_u32(ctx, self + BTL_RULES);
    ctx->gpr[3] = rules;
    const int deadMode = g_s8(ctx, rules + RULES_MODE) == 1;
    const u32 table = deadMode ? sp + STK_TEAM_TABLE_DEAD : sp + STK_TEAM_TABLE_ALIVE;                /* two-word team table on the stack */
    const u32 source = deadMode ? MATCHOVER_TABLE_DEAD : MATCHOVER_TABLE_ALIVE;
    const u32 mark = deadMode ? 0 : 1;
    const u32 clearMask = MATCHOVER_CLEAR_MASK;
    u32 i;
    /* start the team table from its initial words */
    ctx->gpr[27] = deadMode ? 0 : table; ctx->gpr[28] = deadMode ? 0 : 1;
    ctx->gpr[25] = 0; ctx->gpr[29] = 0;
    {
        const u32 w0 = g_u32(ctx, source), w1 = g_u32(ctx, source + 4);
        g_w32(ctx, table, w0);
        g_w32(ctx, table + 4, w1);
    }
    /* mark each team alive (mode != 1) or dead (mode 1) from its players' story characters */
    for (i = 0; i < 4; i++) {
        const u32 slot = self + BTL_PLAYERS + 4 * i;
        ctx->gpr[25] = i; ctx->gpr[29] = 4 * i; ctx->gpr[26] = BTL_PLAYERS + 4 * i;
        u32 player = g_u32(ctx, slot);
        ctx->gpr[3] = player;
        if (player == 0) continue;
        const u32 story = guest_call(ctx, PSO3_Session_GetStoryCharacter_8023C03C, player);                 /* Session_GetStoryCharacter */
        if (story == 0) continue;
        const u32 m = guest_call(ctx, PSO3_Object_Mask50_80238D7C, story, 2);                   /* Object_Mask50 */
        if (deadMode ? (m != 0) : (m == 0)) continue;
        const u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, g_u32(ctx, slot));        /* Session_GetTeamIndex */
        g_w32(ctx, table + (team << 2), mark);
    }
    /* both teams marked: decide the winner; exactly one: flag the players of the match result */
    const u32 t0 = g_u32(ctx, table), t1 = g_u32(ctx, table + 4);
    if (t0 != 0 && t1 != 0) {
        ctx->gpr[31] = 1; over = 1;
        guest_call(ctx, PSO3_Battle_DetermineWinner, self, 0x4000);                             /* Battle_DetermineWinner */
    } else if (t0 != 0 || t1 != 0) {
        ctx->gpr[31] = 1; over = 1;
        ctx->gpr[27] = deadMode ? clearMask : table; ctx->gpr[28] = deadMode ? table : clearMask;
        for (i = 0; i < 4; i++) {
            const u32 slot = self + BTL_PLAYERS + 4 * i;
            ctx->gpr[25] = i; ctx->gpr[29] = 4 * i; ctx->gpr[26] = BTL_PLAYERS + 4 * i;
            const u32 player = g_u32(ctx, slot);
            ctx->gpr[3] = player;
            if (player == 0) continue;
            g_w32(ctx, player + PLAYER_FLAGS, g_u32(ctx, player + PLAYER_FLAGS) & clearMask);
            const u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, g_u32(ctx, slot));    /* Session_GetTeamIndex */
            if (g_u32(ctx, table + (team << 2)) == 0) {
                const u32 again = g_u32(ctx, slot);
                ctx->gpr[3] = again;
                g_w32(ctx, again + PLAYER_FLAGS, g_u32(ctx, again + PLAYER_FLAGS) | PLAYERFLAG_BIT_4);
            }
        }
    }
    if (over) {
        guest_call(ctx, PSO3_Battle_BroadcastRulesIfChanged, self);                                     /* Battle_BroadcastRulesIfChanged */
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 80243128 PSO3_BattleCmdHandler_05 (18 instructions). Builds battle command 5: GetGlobalByte6CCC(cmd) fills byte +0,
 *  then +4 = 5, +1 = 0x51, +0x140 = 0. Returns the command buffer. */
void port_BattleCmdHandler_05(CPUState* ctx) {
    const u32 cmd = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = cmd;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, cmd);                                          /* GetGlobalByte6CCC */
    /* stamp the command type and id, clear the last byte */
    g_w8(ctx, cmd + BATTLEMSG_BYTE_4, 5);
    g_w8(ctx, cmd + BATTLEMSG_BYTE_1, 0x51);
    g_w8(ctx, cmd + BATTLEMSG_BYTE_140, 0);
    ctx->gpr[3] = cmd;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Tables of Vec3_Copy_ThunkH. */
#define VECSLOT_VECTORS     G_VECSLOT_VECTORS   /* 12-byte vectors, one per slot (lis -0x7fb1; addi -0x64d8) */
#define VECSLOT_FLAGS       G_CAMDIR_SHOT_CACHE   /* u32 flag word per slot (lis -0x7fb1; addi -0x64e8) */
enum { VECSLOT_VEC_SIZE = 12, VECSLOT_FLAG_SET = 2 };

/** 8025374C PSO3_Vec3_Copy_ThunkH (21 instructions). Copies the vector arg4 into slot `self` of the 12-byte
 * table 0x804E9B28 and sets bit 1 of the flag word `self` in the table 0x804E9B18. r3 returns the flag table base. */
void port_Vec3_Copy_ThunkH(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* copy the vector into this slot */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, VECSLOT_VECTORS + self * VECSLOT_VEC_SIZE, arg4);
    /* then set the flag bit of this slot */
    const u32 flags = VECSLOT_FLAGS;
    ctx->gpr[3] = flags;
    ctx->gpr[4] = self << 2;
    g_w32(ctx, flags + (self << 2), g_u32(ctx, flags + (self << 2)) | VECSLOT_FLAG_SET);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Size of a grid region record. */
enum { GRIDREGION_SIZE = 0x40 };

/** 802597C0 PSO3_GridRegion_Clear (10 instructions). Zeroes the 0x40-byte region record. Argument r3 = record. */
void port_GridRegion_Clear(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* zero the whole record */
    guest_call(ctx, SDK_memset, self, 0, GRIDREGION_SIZE);
    port_frame_leave(ctx, 0x10);
}

/** 802597E8 PSO3_GridRegion_Init (14 instructions). Clears the region (GridRegion_Clear, a 0x40-byte memset) when r4
 *  is nonzero. Returns the region. */
void port_GridRegion_Init(CPUState* ctx) {
    const u32 region = ctx->gpr[3], clear = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = region;
    /* clear the region only when asked to */
    if (clear != 0) guest_call(ctx, PSO3_GridRegion_Clear, region);                      /* GridRegion_Clear */
    ctx->gpr[3] = region;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Layout of the object cleared by Mem_ZeroThunkC. */
enum {
    ZEROOBJ_PART_A_SIZE = 0x80,   /* bytes cleared at +0 */
    ZEROOBJ_PART_B      = 0x80,   /* second cleared part starts here */
    ZEROOBJ_PART_B_SIZE = 0x84,
    ZEROOBJ_FLAG        = 0x10C   /* set to 1 */
};

/** 8028B238 PSO3_Mem_ZeroThunkC (19 instructions). Clears 0x80 bytes at self and 0x84 bytes at self + 0x80, then sets
 *  the word at +0x10C to 1. Argument: r3 = self. Returns the second memset's result. */
void port_Mem_ZeroThunkC(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* clear the two parts, then set the flag word */
    guest_call(ctx, SDK_memset, self, 0, ZEROOBJ_PART_A_SIZE);
    guest_call(ctx, SDK_memset, self + ZEROOBJ_PART_B, 0, ZEROOBJ_PART_B_SIZE);
    g_w32(ctx, self + ZEROOBJ_FLAG, 1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Fields of the rule-select menu used by StateConfirm. */
enum {
    RULEMENU_VTABLE     = 0x18,
    RULEMENU_MODE       = 0x34,   /* s32: 6 selects the alternate popup texts */
    RULEMENU_OTHER_WINDOW = 0x60, /* -> window that gets flag 0x40 */
    RULEMENU_OLD_WINDOW = 0x64,   /* -> window closed on the first frame */
    RULEMENU_POPUP      = 0x6C,   /* -> the yes/no popup */
    RULEMENU_CARD_BATTLE = 0x384, /* s32: 1 = card battle */
    RULEMENU_FIELD_388  = 0x388,
    RULEMENU_FLAGS      = 0x3AC,  /* u32: bit 8 cleared when the popup finishes */
    RULEMENU_SLOTS      = 0x38C   /* 4 x 8 bytes: player slot words */
};
#define RULEMENU_FLAG_8     8u
#define RULEMENU_PRIORITY   (GUEST_R2 - 0x3A7C)   /* f32 30200.0: popup draw priority */

/* TCCMenuSeqBase fields (named in readability round 3). */
enum {
    MENUSEQ_VT_ON_CONTROLLER_EVENT = 0x1C,   /* vtable slot: apply remote controller event to the window (menu, window) */
};

/** 8029C4F0 PSO3_TCCRuleSelectMenu_StateConfirm (176 instructions). The "confirm" state of the rule-select menu:
 * on the first frame it closes the old window, builds a yes/no popup (+0x6C) with cursor on "yes", echoes the cursor
 * to the remote side in card battles; every frame it reads the popup result: "no" (entry 0) returns to state arg5
 * (clearing the deck-check flag and the occupied player slots when arg5 == 9 and +0x388 == 0), "yes" (entry 1) or any
 * other entry goes to state 3, and a cancel returns to state 3. arg4 is the popup message. Callee-saved r28-r31. */
void port_TCCRuleSelectMenu_StateConfirm(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[28] = arg4; ctx->gpr[31] = arg5;
    int to_end = 0;
    /* first frame: close the saved_gprs window and build the yes/no popup */
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self)) {                          /* IsStateJustChanged */
        const u32 old_window = g_u32(ctx, self + RULEMENU_OLD_WINDOW);
        if (old_window) {
            guest_call(ctx, PSO3_Window_Close, old_window);
            g_w32(ctx, self + RULEMENU_OLD_WINDOW, 0);
        }
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetLocalPlayer);
        if (!player) {
            to_end = 1;
        } else {
            const u32 ref = guest_call(ctx, PSO3_Get3CC, player);
            g_w32(ctx, self + RULEMENU_POPUP, guest_call(ctx, PSO3_TWindowMessageYesNo_Create, self, ref));   /* TWindowMessageYesNo_Create */
            u32 title, text;
            if ((s32)g_u32(ctx, self + RULEMENU_MODE) == 6) { title = G_RULEMENU_CONFIRM_TITLE_F32_MODE6; text = G_RULEMENU_CONFIRM_TEXT_POS_MODE6; }   /* lis -0x7fbe; -0x14cc / -0x14ec */
            else { title = G_RULEMENU_CONFIRM_TITLE_F32; text = G_RULEMENU_CONFIRM_TEXT_POS; }                                    /* -0x14d4 / -0x14f4 */
            set_fpr(ctx, 1, g_f32(ctx, title));
            guest_call(ctx, PSO3_Popup_CreateYesNo0, g_u32(ctx, self + RULEMENU_POPUP), arg4, text);
            guest_call(ctx, PSO3_TWindowSub_SetMenuCursor, g_u32(ctx, self + RULEMENU_POPUP), 1);            /* SetMenuCursor(1) */
            set_fpr(ctx, 1, g_f32(ctx, RULEMENU_PRIORITY));
            guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsertViaThunk, g_u32(ctx, self + RULEMENU_POPUP));               /* SetPriorityAndReinsert */
            if ((s32)g_u32(ctx, self + RULEMENU_CARD_BATTLE) == 1 && guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide))   /* IsCardBattleRemoteSide */
                guest_call(ctx, PSO3_TWindowBase_SetFlag40_Thunk, g_u32(ctx, self + RULEMENU_POPUP));           /* SetFlag40_Thunk */
            const u32 other = g_u32(ctx, self + RULEMENU_OTHER_WINDOW);
            ctx->gpr[3] = other;
            if (other) guest_call(ctx, PSO3_TWindowBase_SetFlag40, other);                      /* SetFlag40 */
        }
    }
    /* every frame: echo the cursor to the remote side and read the popup result */
    if (!to_end) {
        if ((s32)g_u32(ctx, self + RULEMENU_CARD_BATTLE) == 1 && guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC)) {   /* IsCardBattleAndLocal5BAC */
            const u32 entry = guest_call(ctx, PSO3_WindowRef_GetCurrentEntry, g_u32(ctx, self + RULEMENU_POPUP));   /* GetCurrentEntry */
            guest_call(ctx, PSO3_TCCMenuSeqBase_SendCursorEcho, self, 0, (u32)(s32)(s16)entry);               /* SendCursorEcho(0) */
        }
        if ((s32)g_u32(ctx, self + RULEMENU_CARD_BATTLE) == 1 && guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide)) {   /* IsCardBattleRemoteSide */
            const u32 popup = g_u32(ctx, self + RULEMENU_POPUP);
            ctx->gpr[3] = popup;
            if (popup) {
                const u32 obj = guest_call(ctx, PSO3_Object_Get24B, popup);                  /* Object_Get24B */
                const u32 method = g_u32(ctx, g_u32(ctx, self + RULEMENU_VTABLE) + MENUSEQ_VT_ON_CONTROLLER_EVENT);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, self, obj);
            }
        }
        if (guest_call(ctx, PSO3_WindowRef_GetFlag2, g_u32(ctx, self + RULEMENU_POPUP))) {                 /* WindowRef_GetFlag2: a choice was made */
            const u32 choice = guest_call(ctx, PSO3_WindowRef_GetCurrentEntry, g_u32(ctx, self + RULEMENU_POPUP));
            ctx->gpr[29] = choice;
            if ((s32)g_u32(ctx, self + RULEMENU_CARD_BATTLE) == 1 && guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC))
                guest_call(ctx, PSO3_TCCMenuSeqBase_SendCursorEcho, self, 1, (u32)(s32)(s16)choice);         /* SendCursorEcho(1) */
            /* entry 1 = yes: go to state 3; entry 0 = no: back to state arg5; anything else: state 3 */
            if ((s32)choice == 1) {
                g_w32(ctx, self + RULEMENU_FLAGS, g_u32(ctx, self + RULEMENU_FLAGS) & ~RULEMENU_FLAG_8);
                guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);                                /* SetState(3) */
            } else if ((s32)choice == 0) {
                if (arg5 == 9 && g_u32(ctx, self + RULEMENU_FIELD_388) == 0) {
                    guest_call(ctx, PSO3_TCCRuleSelectMenu_ClearDeckCheckFlag);                                     /* ClearDeckCheckFlag */
                    ctx->gpr[28] = 0; ctx->gpr[29] = 0;
                    for (u32 slot = 0; slot < 4; slot++) {
                        ctx->gpr[28] = slot; ctx->gpr[29] = slot * 8;
                        ctx->gpr[3] = self + slot * 8;
                        if (g_u32(ctx, self + slot * 8 + RULEMENU_SLOTS) != 0 || g_u32(ctx, self + slot * 8 + RULEMENU_SLOTS + 4) != 0)
                            guest_call(ctx, PSO3_PlayerSlot_Clear, slot, 0, 1);
                    }
                }
                guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, arg5);                             /* SetState(arg5) */
            } else {
                guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);
            }
        } else if (guest_call(ctx, PSO3_WindowRef_GetFlag4, g_u32(ctx, self + RULEMENU_POPUP))) {          /* WindowRef_GetFlag4: cancelled */
            if ((s32)g_u32(ctx, self + RULEMENU_CARD_BATTLE) == 1 && guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC))
                guest_call(ctx, PSO3_TCCMenuSeqBase_SendCursorEcho, self, 2, 0xFFFFFFFFu);                   /* SendCursorEcho(2, -1) */
            g_w32(ctx, self + RULEMENU_FLAGS, g_u32(ctx, self + RULEMENU_FLAGS) & ~RULEMENU_FLAG_8);
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);
        }
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Fields of the team result screen (TCCAdBattleResult_Team). */
enum {
    BRES_FRAME          = 0x48,   /* s32: frame counter */
    BRES_OLD_LAYOUT     = 0x64,   /* -> layout object deleted when the state starts */
    BRES_LAYOUT         = 0x6C,   /* -> the large layout */
    BRES_STATS_LAYOUT   = 0x70,   /* -> the stats layout, 0 = none */
    BRES_CARD_OBJ       = 0x74,   /* -> card object that gets flag 0x20 */
    BRES_HOLD_TIMER     = 0x7C,   /* s32 per team (stride 4): frames the cursor panel is held */
    BRES_PANELS         = 0x84,   /* u32 per team (stride 0x10) x 4: player panels */
    BRES_CURSOR         = 0xA4,   /* u32 per team (stride 4): panel cursor */
    BRES_PANEL_COUNT    = 0xAC,   /* s32 per team (stride 4): number of panels */
    BRES_CAPTION_INDEX  = 0xBC,   /* s32 per team/slot: caption text index, -1 = none */
    BRES_CALLBACK_DATA  = 0xD8,   /* draw callback data per team/panel (stride 0x20 / 8) */
    BRES_PANEL_STATE    = 0x188,  /* s32 per team (stride 4): see BRES_ST_* */
    BRES_CAPTION        = 0x134,  /* caption record (text), 0x10 bytes per slot */
    BRES_CAPTION_COLOR  = 0x138,
    BRES_CAPTION_MODE   = 0x13C,
    BRES_HOLD_FRAMES    = 0x5A,   /* 90 frames: cursor panel hold time / flag frame */
    BRES_BLINK_PERIOD   = 0x3C,   /* 60 frames: caption alternation period */
    BRES_TEAM_STRIDE_PANELS  = 0x10,   /* per-team stride of the panel / caption-index arrays */
    BRES_TEAM_STRIDE_RECORDS = 0x20,   /* per-team stride of the caption records */
    BRES_TEAM_STRIDE_TEXT    = 0xA0,   /* per-team stride of the caption text buffers */
    BRES_SLOT_STRIDE_RECORD  = 0x10,   /* per-slot stride of a caption record */
    BRES_SLOT_STRIDE_TEXT    = 0x14,   /* per-slot stride of a caption text buffer */
    BRES_CAPTION_TEXT_BUF    = 0x190,  /* team text buffers: blank-caption text (self + 0xA0*team + 0x14*slot + this) */
    BRES_CVT_SLOT            = 0x08    /* stack: int-to-double conversion pair (high word, then the biased value) */
};
/* Panel states (BRES_PANEL_STATE). */
enum {
    BRES_ST_INIT = 0, BRES_ST_WAIT_READY = 1, BRES_ST_WAIT_CURSOR = 2, BRES_ST_HOLD = 3, BRES_ST_SCALE_IN = 4, BRES_ST_ADVANCE = 5
};
#define BRES_CALLBACK_ARGS      G_BRES_CALLBACK_ARGS   /* u32[2]: draw callback argument per team (lis -0x7fb8; addi -0x2a8) */
#define BRES_CAPTION_POS_TABLE  G_BRES_CAPTION_POS_TABLE   /* element ids of the captions, 8 bytes per team (lis -0x7fbe; addi -0x1280) */
#define BRES_CAPTION_TEXT_TABLE G_BRES_CAPTION_TEXT_TABLE   /* caption text ids (lis -0x7fbe; addi -0x1270) */
#define BRES_BIAS_DOUBLE        G_BRES_BIAS_DOUBLE   /* f64 int-to-float bias (lfd -0x11f8) */
#define BRES_F32_0_0            (GUEST_R2 - 0x3A04)   /* f32 0.0: panel scale before it grows */
#define BRES_F32_30_0           (GUEST_R2 - 0x3A00)   /* f32 30.0: blink threshold */

/** 802A3780 PSO3_TCCAdBattleResult_Team_CyclePlayerPanels (165 instructions). Advances the result-screen panel state
 *  machine of both teams (state word at self + t*4 + 0x188, panel cursor at +0xA4, panel count at +0xAC, panels at
 *  self + t*0x10 + 0x84 + k*4): 0 sets the previews' mode, 1 waits until every panel is state 3, 2 waits for the
 *  cursor panel, 3 counts 90 frames, 4 waits for the scale-in, 5 steps the cursor and installs its draw callback.
 *  Argument: r3 = self. */
void port_TCCAdBattleResult_Team_CyclePlayerPanels(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved_gprs[10];
    for (unsigned n = 0; n < 10; n++) saved_gprs[n] = ctx->gpr[22 + n];
    port_frame_enter(ctx, 0x30);
    u32 r3 = self;
    ctx->gpr[29] = self;
    for (u32 t = 0; (s32)t < 2; t++) {
        const u32 off4 = t * 4, off16 = t * 0x10, off32 = t * 0x20;
        const u32 slot = self + off4;
        ctx->gpr[30] = t; ctx->gpr[28] = off32; ctx->gpr[27] = off16; ctx->gpr[26] = off4; ctx->gpr[31] = slot;
        /* one state machine per team */
        const s32 state = g_s32(ctx, slot + BRES_PANEL_STATE);
        const u32 cursor = g_u32(ctx, slot + BRES_CURSOR);
        switch (state) {
        case BRES_ST_INIT: {
            const u32 row = self + off16;
            ctx->gpr[31] = row;
            for (u32 k = 0; (s32)k < 4; k++) {
                r3 = g_u32(ctx, row + BRES_PANELS + k * 4);
                if (r3 != 0) r3 = guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, r3, 2);           /* Preview_SetMode(panel, 2) */
            }
            r3 = guest_call(ctx, PSO3_TCCAdBattleResult_Team_SetPanelState, self, t, BRES_ST_WAIT_READY);                       /* SetPanelState(self, t, BRES_ST_WAIT_READY) */
            break;
        }
        case BRES_ST_WAIT_READY: {
            const u32 row = self + off16;
            int allReady = 1;                                                    /* r23 */
            for (u32 j = 0; (s32)j < g_s32(ctx, slot + BRES_PANEL_COUNT); j++) {
                r3 = g_u32(ctx, row + BRES_PANELS + j * 4);
                if (r3 != 0) {
                    r3 = guest_call(ctx, PSO3_Object_CheckFcIs3, r3);
                    if (r3 == 0) { allReady = 0; break; }
                }
            }
            if (allReady) r3 = guest_call(ctx, PSO3_TCCAdBattleResult_Team_SetPanelState, self, t, BRES_ST_ADVANCE);
            break;
        }
        case BRES_ST_WAIT_CURSOR:
            r3 = g_u32(ctx, self + off16 + cursor * 4 + BRES_PANELS);
            r3 = guest_call(ctx, PSO3_TCCAdBattleResult_Team_Panel_IsState3, r3);                               /* Panel_IsState3 */
            if (r3 != 0) r3 = guest_call(ctx, PSO3_TCCAdBattleResult_Team_SetPanelState, self, t, BRES_ST_HOLD);
            break;
        case BRES_ST_HOLD:
            if (g_s32(ctx, slot + BRES_PANEL_COUNT) > 1) {
                const s32 frames = g_s32(ctx, slot + BRES_HOLD_TIMER);
                r3 = (u32)frames;
                g_w32(ctx, slot + BRES_HOLD_TIMER, (u32)frames + 1);
                if (frames > BRES_HOLD_FRAMES) {
                    r3 = g_u32(ctx, self + off16 + cursor * 4 + BRES_PANELS);
                    guest_call(ctx, PSO3_TCCAdBattleResult_Team_Panel_SetState2, r3);                            /* Panel_SetState2 */
                    r3 = guest_call(ctx, PSO3_TCCAdBattleResult_Team_SetPanelState, self, t, BRES_ST_SCALE_IN);
                    g_w32(ctx, slot + BRES_HOLD_TIMER, 0);
                }
            }
            break;
        case BRES_ST_SCALE_IN: {
            const u32 off = off16 + cursor * 4 + BRES_PANELS;                           /* r24 */
            ctx->gpr[24] = off;
            r3 = guest_call(ctx, PSO3_TCCAdBattleResult_Team_Panel_IsState4, g_u32(ctx, self + off));           /* Panel_IsState4 */
            if (r3 != 0) {
                r3 = guest_call(ctx, PSO3_TCCAdBattleResult_Team_SetPanelState, self, t, BRES_ST_ADVANCE);
                r3 = g_u32(ctx, self + off);
                set_fpr(ctx, 1, g_f32(ctx, BRES_F32_0_0));
                r3 = guest_call(ctx, PSO3_TCCAdBattleResult_Team_Panel_SetScale, r3);                           /* Panel_SetScale(panel, f1) */
            }
            break;
        }
        case BRES_ST_ADVANCE: {
            g_w32(ctx, slot + BRES_CURSOR, cursor + 1);
            r3 = g_u32(ctx, slot + BRES_CURSOR);
            if ((s32)r3 >= g_s32(ctx, slot + BRES_PANEL_COUNT)) g_w32(ctx, slot + BRES_CURSOR, 0);
            const u32 cur = g_u32(ctx, slot + BRES_CURSOR);
            const u32 off = off16 + cur * 4 + BRES_PANELS;                              /* r24 */
            ctx->gpr[24] = off;
            if (g_u32(ctx, self + off) == 0) {
                r3 = guest_call(ctx, PSO3_TCCAdBattleResult_Team_SetPanelState, self, t, BRES_ST_ADVANCE);
            } else {
                const u32 callbackArg = g_u32(ctx, BRES_CALLBACK_ARGS + off4);
                const u32 callbackData = g_u32(ctx, self + BRES_CALLBACK_DATA + off32 + cur * 8);
                const u32 layout = g_u32(ctx, self + BRES_LAYOUT);
                r3 = guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, layout + LAYOUT_ELEM_OFFSET, callbackArg, PSO3_TMenuCharModel_DrawWithStateSave, callbackData);   /* lis -0x7fd6; addi 0x5a40 */
                r3 = g_u32(ctx, self + off);
                r3 = guest_call(ctx, PSO3_TCCAdBattleResult_Team_Panel_SetState1, r3);                           /* Panel_SetState1 */
                r3 = guest_call(ctx, PSO3_TCCAdBattleResult_Team_SetPanelState, self, t, BRES_ST_WAIT_CURSOR);
            }
            break;
        }
        default:
            break;
        }
    }
    ctx->gpr[3] = r3;
    for (unsigned n = 0; n < 10; n++) ctx->gpr[22 + n] = saved_gprs[n];
    port_frame_leave(ctx, 0x30);
}

/** 802A3A14 PSO3_TCCAdBattleResult_Team_StateBrowse (149 instructions). The "browse" state of the team result
 * screen: on the first frame it deletes the old layout object (+0x64) and rebuilds the large layout; every frame it
 * cycles the player panels, sets a card-object flag at frame 0x5A, and (when the stats layout +0x70 exists) formats
 * the team stats and writes the two-by-two grid of captions (the text of entry +0xBC.. is chosen from the frame
 * counter mod 60). When the shortcut menu is not active and the pad button 4 is pressed, it sets the preview mode of
 * every player's character preview, plays sound 0x51424 and moves to state 2. Callee-saved r17-r31. */
void port_TCCAdBattleResult_Team_StateBrowse(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved[15];
    for (int k = 0; k < 15; k++) saved[k] = ctx->gpr[17 + k];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[24] = self;
    /* first frame: replace the saved_gprs layout with the large one */
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self)) {                        /* IsStateJustChanged */
        const u32 old_layout = g_u32(ctx, self + BRES_OLD_LAYOUT);
        if (old_layout) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, old_layout);
            g_w32(ctx, self + BRES_OLD_LAYOUT, 0);
        }
        guest_call(ctx, PSO3_TCCAdBattleResult_Team_BuildLayoutLarge, self);                          /* Team_BuildLayoutLarge */
    }
    /* advance the player panels of both teams */
    guest_call(ctx, PSO3_TCCAdBattleResult_Team_CyclePlayerPanels, self);                              /* Team_CyclePlayerPanels */
    if ((s32)g_u32(ctx, self + BRES_FRAME) == BRES_HOLD_FRAMES) {
        const u32 card_obj = g_u32(ctx, self + BRES_CARD_OBJ);
        ctx->gpr[3] = card_obj;
        if (card_obj) guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, card_obj + LAYOUT_ELEM_OFFSET); /* CardObjFlags_Set20 */
    }
    /* with a stats layout: format the stats and write the captions (frame % 60 decides blank or text) */
    if (g_u32(ctx, self + BRES_STATS_LAYOUT) != 0) {
        guest_call(ctx, PSO3_TCCAdBattleResult_Team_FormatTeamStats, self);                          /* Team_FormatTeamStats */
        const u32 pointer_table = BRES_CAPTION_POS_TABLE;
        ctx->gpr[31] = pointer_table;
        for (u32 team = 0; team < 2; team++) {
            for (u32 slot = 0; slot < 2; slot++) {
                const u32 r30 = self + BRES_TEAM_STRIDE_PANELS * team;
                const u32 r29 = self + BRES_TEAM_STRIDE_TEXT * team;
                const u32 r28 = self + BRES_TEAM_STRIDE_RECORDS * team;
                const u32 r27 = pointer_table + 8 * team;
                ctx->gpr[30] = r30; ctx->gpr[29] = r29; ctx->gpr[28] = r28; ctx->gpr[27] = r27;
                ctx->gpr[26] = team; ctx->gpr[25] = slot;
                const s32 index = g_s32(ctx, r30 + BRES_CAPTION_INDEX + 4 * slot);
                if (index == -1) continue;
                const u32 box = r28 + BRES_SLOT_STRIDE_RECORD * slot;                      /* caption record at +0x134 (text, colour, mode) */
                /* frame counter % 60 as a float, compared with a threshold */
                const s32 frame = g_s32(ctx, self + BRES_FRAME);
                const s32 rem = (s32)((u32)frame - (u32)port_div(frame, BRES_BLINK_PERIOD) * BRES_BLINK_PERIOD);
                g_w32(ctx, sp + BRES_CVT_SLOT, 0x43300000u);
                set_fpr(ctx, 2, read_f64(ctx, BRES_BIAS_DOUBLE));
                set_fpr(ctx, 0, g_f32(ctx, BRES_F32_30_0));
                g_w32(ctx, sp + BRES_CVT_SLOT + 4, (u32)rem ^ 0x80000000u);
                set_fpr(ctx, 1, (float)(read_f64(ctx, sp + BRES_CVT_SLOT) - ctx->fpr[2]));
                if (ctx->fpr[1] < ctx->fpr[0]) {                        /* fcmpo + bge */
                    g_w32(ctx, box + BRES_CAPTION, r29 + BRES_SLOT_STRIDE_TEXT * slot + BRES_CAPTION_TEXT_BUF);
                    g_w32(ctx, box + BRES_CAPTION_COLOR, 0xFFFFFFFFu);
                } else {
                    const u32 name = g_u32(ctx, BRES_CAPTION_TEXT_TABLE + ((u32)index << 2));
                    g_w32(ctx, box + BRES_CAPTION, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x29, name));
                    g_w32(ctx, box + BRES_CAPTION_COLOR, 0xFFFFFF00u);
                }
                g_w32(ctx, box + BRES_CAPTION_MODE, 2);
                u32 layout = g_u32(ctx, self + BRES_STATS_LAYOUT);
                if (layout) layout += LAYOUT_ELEM_OFFSET;
                guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, layout, g_u32(ctx, r27 + 4 * slot), box + BRES_CAPTION);   /* LayoutElem_SetTextBoxed */
            }
        }
    }
    /* pad button 4 (no shortcut menu): previews to mode 1, sound, go to state 2 */
    if (!guest_call(ctx, PSO3_ShortCut_IsActive_Thunk)) {                             /* ShortCut_IsActive_Thunk */
        if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */, 4)) {   /* Pad_IsPressed */
            for (u32 player = 0; player < 2; player++) {
                for (u32 member = 0; member < 4; member++) {
                    const u32 preview = g_u32(ctx, self + BRES_TEAM_STRIDE_PANELS * player + BRES_PANELS + 4 * member);
                    if (preview) guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, preview, 1);   /* Preview_SetMode(1) */
                }
            }
            guest_call(ctx, PSO3_SE_Play_80130608, 0x51424, 0, 0, 0);          /* PSO3_SE_Play (lis 5; addi 0x1424) */
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 2);                   /* SetState(2) */
        }
    }
    for (int k = 0; k < 15; k++) ctx->gpr[17 + k] = saved[k];
    port_frame_leave(ctx, 0x50);
}

/** 802AAEF0 PSO3_ByteSwap16At2And16Alt14 (15 instructions). Byte-swaps the 16-bit field at +2 (0x8000FEBC) and the
 *  16-bit fields at +8 and +0xA (0x800FC900) in place. */
void port_ByteSwap16At2And16Alt14(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* the u16 at +2, then the u16 at +8 and +0xA */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 8);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAPREC_U16_A);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* The object these thunks look at holds its target at +0x104. */
enum { TESTBIT_TARGET = 0x104 };

/** 802BA398 PSO3_Word0_TestBit10_Thunk2 (16 instructions). Returns the word at +0x104 when the bit-10 test thunk
 * (0x802BA3D8) passes for the object, else 0. */
void port_Word0_TestBit10_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* when the test passes return the target, else 0 */
    if (guest_call(ctx, PSO3_Word0_TestBit10_Thunk, self)) ctx->gpr[3] = g_u32(ctx, self + TESTBIT_TARGET);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802BA3D8 PSO3_Word0_TestBit10_Thunk (16 instructions). Returns 1 if the pointer at self+0x104 is non-null and
 *  PSO3_Word0_TestBit10 (0x8001B67C) says its bit is set, else 0. */
void port_Word0_TestBit10_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 target = g_u32(ctx, self + TESTBIT_TARGET);
    /* 1 only when the target exists and its bit is set */
    ctx->gpr[3] = target;
    if (target != 0 && guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, target) != 0) ctx->gpr[3] = 1;
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/* Fields of a card-list entry returned by GetEntry88. */
enum { LISTENTRY_VALUE_A = 0x18, LISTENTRY_VALUE_B = 0x1A };   /* s16 each */

/** 802BB474 PSO3_CardList_GetEntry88_Thunk2 (22 instructions). Looks up a card-list entry (r3 = list, r4 = index) and
 *  stores its two s16 fields at +0x18 and +0x1A into the words at r5 and r6 (both 0 when there is no entry). */
void port_CardList_GetEntry88_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4], out1 = ctx->gpr[5], out2 = ctx->gpr[6];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = out1;
    ctx->gpr[31] = out2;
    const u32 entry = guest_call(ctx, PSO3_CardList_GetEntry88_Thunk, self, index);
    /* no entry: both outputs 0; else the two halfwords widened to words */
    if (entry == 0) {
        g_w32(ctx, out1, 0);
        g_w32(ctx, out2, 0);
    } else {
        g_w32(ctx, out1, (u32)g_s16(ctx, entry + LISTENTRY_VALUE_A));
        g_w32(ctx, out2, (u32)g_s16(ctx, entry + LISTENTRY_VALUE_B));
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Fields of the player texture loader. */
enum {
    TEXLOAD_BUFFER      = 0x1C,   /* -> destination buffer, 0 = none */
    TEXLOAD_BUSY        = 0x20,   /* 1 = a read is running */
    TEXLOAD_CURRENT     = 0x24,   /* s32: file index currently loaded / requested */
    TEXLOAD_FILE        = 0x28,   /* ADXF file handle, 0 = open failed */
    TEXLOAD_REQUEST     = 0x3C,   /* s32: remembered request, -1 = none */
    TEXLOAD_USER        = 0x40,   /* user value of the request */
    TEXLOAD_FILE_COUNT  = 0x41,   /* files 0..0x40 */
    TEXLOAD_AFS_ARCHIVE = 0xB2    /* AFS archive id of the textures */
};

/** 802C8944 PSO3_TCCPlayerTexLoad_Request (56 instructions). Requests player texture file `idx` (0..0x40) from the
 *  AFS archive 0xB2: returns 0 if idx is out of range or no buffer (self+0x1C) is set, 1 if it is already the current
 *  file; otherwise resets the loader, opens the file (self+0x28), and starts an asynchronous read of the whole file
 *  (ADXF_ReadNw into the buffer). Open failure still returns 1 (request remembered at +0x3C/+0x40); a negative size
 *  resets and returns 0. Args: r4 = idx, r5 = user value stored at +0x40. Host effects: file read request. */
void port_TCCPlayerTexLoad_Request(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4], user = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = idx; ctx->gpr[29] = self; ctx->gpr[31] = user;
    /* out of range or no buffer: refuse; already loaded: done */
    if ((s32)idx < 0 || (s32)idx >= TEXLOAD_FILE_COUNT || g_u32(ctx, self + TEXLOAD_BUFFER) == 0) {
        ctx->gpr[3] = 0;
    } else if ((s32)idx == g_s32(ctx, self + TEXLOAD_CURRENT)) {
        ctx->gpr[3] = 1;
    } else {
        /* a new file: reset the loader and open it */
        guest_call(ctx, PSO3_TCCPlayerTexLoad_Reset_802C88E4, self);
        g_w32(ctx, self + TEXLOAD_CURRENT, idx);
        g_w32(ctx, self + TEXLOAD_FILE, guest_call(ctx, SDK_ADXF_OpenAfs, TEXLOAD_AFS_ARCHIVE, g_u32(ctx, self + TEXLOAD_CURRENT)));
        if (g_u32(ctx, self + TEXLOAD_FILE) == 0) {
            g_w32(ctx, self + TEXLOAD_REQUEST, idx);
            ctx->gpr[3] = 1;
            g_w32(ctx, self + TEXLOAD_USER, user);
        } else {
            /* opened: start the asynchronous read of the whole file */
            g_w32(ctx, self + TEXLOAD_REQUEST, 0xFFFFFFFFu);
            g_w32(ctx, self + TEXLOAD_BUSY, 1);
            const u32 size = guest_call(ctx, SDK_ADXF_GetFsizeSct, g_u32(ctx, self + TEXLOAD_FILE));
            if ((s32)size < 0) {
                guest_call(ctx, PSO3_TCCPlayerTexLoad_Reset_802C88E4, self);
                ctx->gpr[3] = 0;
            } else {
                g_w32(ctx, self + TEXLOAD_USER, user);
                guest_call(ctx, SDK_ADXF_ReadNw, g_u32(ctx, self + TEXLOAD_FILE), size, g_u32(ctx, self + TEXLOAD_BUFFER));
                ctx->gpr[3] = 1;
            }
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* The 42-entry halfword table searched by Table80422788_FindIndex (lis -0x7fbe; addi 0x2788). */
#define TABLE_80422788      G_TABLE_80422788
enum { TABLE_80422788_COUNT = 0x2A };

/** 802D394C PSO3_Table80422788_FindIndex (15 instructions). Returns the index of the s16 value `arg` (compared as a
 * sign-extended halfword) in the 42-entry halfword table at 0x80422788, or -1. */
void port_Table80422788_FindIndex(CPUState* ctx) {
    const s32 wanted = (s32)(s16)ctx->gpr[3];
    ctx->gpr[5] = (u32)wanted;
    /* linear search; r3 ends as the index (or -1) */
    for (u32 i = 0; i < TABLE_80422788_COUNT; i++) {
        ctx->gpr[3] = i; ctx->gpr[4] = 2 * i;
        const s32 value = g_s16(ctx, TABLE_80422788 + 2 * i);
        ctx->gpr[0] = (u32)value;
        if (value == wanted) return;
    }
    ctx->gpr[3] = 0xFFFFFFFFu;
}

/* Save slot panel fields. */
enum {
    SAVESLOT_MODE       = 0x34,   /* 1 or 2 */
    SAVESLOT_LAYOUT     = 0x6C,   /* -> layout holding the char-info elements */
    SAVESLOT_LAYOUT2    = 0x78,   /* -> second layout */
    SAVESLOT_MODE2_TABLE_SKIP = 0x10   /* mode 2 uses the element-id row this far behind mode 1 */
};
#define SAVESLOT_ELEM_IDS   G_SAVESLOT_ELEM_IDS   /* u32[4] per mode: element ids (lis -0x7fbe; addi 0x3ab8) */

/** 802DC134 PSO3_SaveSlot_GetCharInfoAndLayout (53 instructions). For a save-slot panel in mode 1 or 2 that has both
 *  layout objects (+0x6C, +0x78): for each of the 4 character slots shows the char-info element (SetKind4) when the slot
 *  has character info, otherwise clears it. Mode 1 uses the element-id table at 0x80423AB8, mode 2 the one at +0x10.
 *  Argument: r3 = self. Returns the last callee's r3 (or the mode when nothing is done). */
void port_SaveSlot_GetCharInfoAndLayout(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    u32 r3 = g_u32(ctx, self + SAVESLOT_MODE);                                            /* mode */
    ctx->gpr[28] = self;
    if ((r3 == 1 || r3 == 2) && g_u32(ctx, self + SAVESLOT_LAYOUT) != 0 && g_u32(ctx, self + SAVESLOT_LAYOUT2) != 0) {
        const u32 table = SAVESLOT_ELEM_IDS + (r3 != 1 ? SAVESLOT_MODE2_TABLE_SKIP : 0u);
        ctx->gpr[30] = table;
        /* per character slot: show the element when the slot has character info, else clear it */
        for (u32 j = 0; (s32)j < 4; j++) {
            ctx->gpr[29] = j; ctx->gpr[31] = j * 4;
            r3 = guest_call(ctx, PSO3_SaveSlot_GetCharInfo_ThunkA, j);
            const u32 elemId = g_u32(ctx, table + j * 4);
            if (r3 != 0) {
                u32 other = g_u32(ctx, self + SAVESLOT_LAYOUT2);
                if (other != 0) other += LAYOUT_ELEM_OFFSET;
                r3 = guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + SAVESLOT_LAYOUT) + LAYOUT_ELEM_OFFSET, elemId, other, 0);   /* LayoutElem_SetKind4 */
            } else {
                r3 = guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + SAVESLOT_LAYOUT) + LAYOUT_ELEM_OFFSET, elemId);              /* LayoutElem_Clear */
            }
        }
    }
    ctx->gpr[3] = r3;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Fields of the move-file menu (TCCAdAeMultiPlyMoveFile). */
enum {
    MOVEFILE_PAGE       = 0x34,   /* s32: 1 or 2 */
    MOVEFILE_NAME_A     = 0x25C,  /* char[16] */
    MOVEFILE_NAME_B     = 0x26C,  /* char[16] */
    MOVEFILE_NAME_C     = 0x27C,  /* char[16] */
    MOVEFILE_SELECTED   = 0x28C,  /* u8: -1 = nothing selected */
    MOVEFILE_NAME_LEN   = 0x10,
    MOVEFILE_NAMES_SIZE = 0x30
};
/* Layout element ids of the name boxes per page. */
enum {
    MOVEFILE_P1_NAME_A = 0x4C, MOVEFILE_P1_NAME_B = 0x49, MOVEFILE_P1_NAME_C = 0x4A, MOVEFILE_P1_CLEAR = 0x54,
    MOVEFILE_P2_NAME_A = 0x8E, MOVEFILE_P2_NAME_B = 0x85, MOVEFILE_P2_NAME_C = 0x86, MOVEFILE_P2_CLEAR = 0x97
};

/** 802DDED4 PSO3_TCCAdAeMultiPlyMoveFile_ClearNames (88 instructions). Marks +0x28C as -1, empties the three 16-byte name
 *  buffers at +0x25C/+0x26C/+0x27C (memset, then strncpy of the empty string constant) and writes them to the layout text
 *  elements of the current page (state +0x34: 1 = ids 0x4C/0x49/0x4A, clear 0x54; 2 = ids 0x8E/0x85/0x86, clear 0x97). */
void port_TCCAdAeMultiPlyMoveFile_ClearNames(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* nothing selected, and all three names emptied */
    g_w8(ctx, self + MOVEFILE_SELECTED, 0xFF);
    guest_call(ctx, SDK_memset, self + MOVEFILE_NAME_A, 0, MOVEFILE_NAMES_SIZE);
    guest_call(ctx, SDK_strncpy, self + MOVEFILE_NAME_A, GUEST_R2 - 0x32BC, MOVEFILE_NAME_LEN);
    guest_call(ctx, SDK_strncpy, self + MOVEFILE_NAME_B, GUEST_R2 - 0x32BC, MOVEFILE_NAME_LEN);
    guest_call(ctx, SDK_strncpy, self + MOVEFILE_NAME_C, GUEST_R2 - 0x32BC, MOVEFILE_NAME_LEN);
    /* show the empty names in the text elements of the current page and clear the marker */
    const s32 page = g_s32(ctx, self + MOVEFILE_PAGE);
    if (page == 1) {
        guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, h114_g1_Elem(ctx, self), MOVEFILE_P1_NAME_A, self + MOVEFILE_NAME_A);
        guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, h114_g1_Elem(ctx, self), MOVEFILE_P1_NAME_B, self + MOVEFILE_NAME_B);
        guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, h114_g1_Elem(ctx, self), MOVEFILE_P1_NAME_C, self + MOVEFILE_NAME_C);
        const u32 elem = h114_g1_Elem(ctx, self);
        if (elem) guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, elem, MOVEFILE_P1_CLEAR);
        else ctx->gpr[3] = 0;
    } else if (page == 2) {
        guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, h114_g1_Elem(ctx, self), MOVEFILE_P2_NAME_A, self + MOVEFILE_NAME_A);
        guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, h114_g1_Elem(ctx, self), MOVEFILE_P2_NAME_B, self + MOVEFILE_NAME_B);
        guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, h114_g1_Elem(ctx, self), MOVEFILE_P2_NAME_C, self + MOVEFILE_NAME_C);
        const u32 elem = h114_g1_Elem(ctx, self);
        if (elem) guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, elem, MOVEFILE_P2_CLEAR);
        else ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Fields and states of the multi-player confirm menu. */
enum {
    MPCONF_FIELD_60     = 0x60,   /* 0 = enter menu state 3 (close) */
    MPCONF_STATE       = 0x34,
    MPCONF_ST_OPEN = 1, MPCONF_ST_WAIT_BUTTON = 2, MPCONF_ST_CLOSE = 3
};

/** 802DF1FC PSO3_TCCAdAeMultiPlyConfirm_UpdateStates (34 instructions). If +0x60 is zero, enters menu state 3; then runs the
 *  handler of the state at +0x34 (1 = StateOpen, 2 = StateWaitButton, 3 = RequestClose). Argument r3 = menu. */
void port_TCCAdAeMultiPlyConfirm_UpdateStates(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + MPCONF_FIELD_60) == 0)
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, MPCONF_ST_CLOSE);
    /* run the handler of the current state */
    const s32 state = g_s32(ctx, self + MPCONF_STATE);
    if (state == MPCONF_ST_OPEN) guest_call(ctx, PSO3_TCCAdAeMultiPlyConfirm_StateOpen, self);
    else if (state == MPCONF_ST_WAIT_BUTTON) guest_call(ctx, PSO3_TCCAdAeMultiPlyConfirm_StateWaitButton, self);
    else if (state == MPCONF_ST_CLOSE) guest_call(ctx, PSO3_TCCMenuSeqBase_RequestClose, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Fields of the card map downloader. */
enum {
    MAPDL_STATE         = 0x1C,   /* 0 probe, 2 wait for file, 3 watch the cards */
    MAPDL_FILE          = 0xF28,  /* memory-card file being closed */
    MAPDL_MAP_FILE      = 0xF2C,  /* map file decoded in state 2 */
    MAPDL_STATUS        = 0xF38,  /* u32[2]: last probe status of each memory-card slot */
    MAPDL_CALLBACK      = 0xF40,  /* -> optional callback */
    MAPDL_CHANGED       = 0xF44   /* 1 = a card changed since the last callback */
};

/** 802EFFA0 PSO3_TCardMapDataDL_Update (83 instructions). State machine on self+0x1C: state 0 resets the downloader,
 *  probes both memory-card slots (all must probe and close OK), scans the cards and goes to state 3, then fires the
 *  optional callback at +0xF40 when +0xF44 is set and clears +0xF44; state 2 waits for the file at +0xF28 to finish
 *  closing and then decodes the map file +0xF2C (state 3); state 3 re-probes both slots and, if any status in
 *  +0xF38[] changed, sets +0xF44 = 1 and returns to state 0. Other states do nothing.
 *  Host effects: memory-card access (Probe/Close), callback. */
void port_TCardMapDataDL_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = self;
    const s32 state = g_s32(ctx, self + MAPDL_STATE);
    /* state 2: wait for the file to close, then decode the map file */
    if (state == 2) {
        ctx->gpr[3] = guest_call(ctx, PSO3_MemCard_FinishAndClose, g_u32(ctx, self + MAPDL_FILE));   /* MemCard_FinishAndClose */
        if (ctx->gpr[3] == 0) {
            guest_call(ctx, PSO3_TCardMapDataDL_DecodeMapFile, self, g_u32(ctx, self + MAPDL_MAP_FILE));       /* DecodeMapFile */
            g_w32(ctx, self + MAPDL_STATE, 3);
        }
    } else if (state == 0) {
        /* state 0: reset and probe both slots; when all are fine scan the cards and fire the callback */
        guest_call(ctx, PSO3_TCardMapDataDL_Reset, self);                         /* TCardMapDataDL_Reset */
        u32 allOk = 1, slot = 0;
        ctx->gpr[31] = 1;
        do {
            ctx->gpr[30] = slot;
            if (guest_call(ctx, PSO3_MemCard_Probe, slot) != 0) {          /* MemCard_Probe */
                if (guest_call(ctx, PSO3_MemCard_FinishAndClose, slot) != 0) allOk = 0;
            }
            slot++;
        } while ((s32)slot <= 1);
        ctx->gpr[30] = slot; ctx->gpr[31] = allOk;
        if (allOk != 0) {
            guest_call(ctx, PSO3_TCardMapDataDL_ScanMemoryCards, self);                     /* ScanMemoryCards */
            g_w32(ctx, self + MAPDL_STATE, 3);
        }
        if (g_u32(ctx, self + MAPDL_CHANGED) != 0) {
            const u32 callback = g_u32(ctx, self + MAPDL_CALLBACK);
            if (callback != 0) {
                ctx->gpr[12] = callback; ctx->ctr = callback;
                guest_call(ctx, callback, ctx->gpr[3]);             /* r3 passes through from the last call */
            }
        }
        g_w32(ctx, self + MAPDL_CHANGED, 0);
    } else if (state == 3) {
        /* state 3: re-probe; any change goes back to state 0 and raises the changed flag */
        u32 changed = 0;
        for (u32 i = 0; i < 2; i++) {
            ctx->gpr[29] = i; ctx->gpr[31] = i * 4;
            const u32 status = guest_call(ctx, PSO3_MemCard_Probe, i);
            if (g_u32(ctx, self + MAPDL_STATUS + i * 4) != status) changed = 1;
            g_w32(ctx, self + MAPDL_STATUS + i * 4, status);
        }
        ctx->gpr[30] = changed;
        if (changed != 0) {
            ctx->gpr[3] = 1;
            g_w32(ctx, self + MAPDL_CHANGED, 1);
            g_w32(ctx, self + MAPDL_STATE, 0);
        }
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Data and fields shared by the battle HUD card-slot builders. */
enum { HUD_CVT_0 = 0x48, HUD_CVT_1 = 0x50 };   /* stack: int-to-double pairs (high word, +4 biased value) */
#define HUD_BIAS_DOUBLE     G_HUD_BIAS_DOUBLE   /* f64 int-to-float bias (lis -0x7fbd; lfd -0x3db0) */
#define HUD_LABEL_TABLE     G_HUD_LABEL_TABLE   /* u32[4]: label text per player (lis -0x7fb8; addi 0x6198) */
enum {
    HUDELEM_LAYOUT      = 0x1C,   /* the layout part of a HUD element object */
    CARDSUB_CARD_ID     = 0x06,   /* s16: card id of the slot sub-record */
    HUD_FIRST_CARD_SLOT = 7       /* player slots 7..14 hold the cards */
};

/** 802F43A0 PSO3_BattleHud_BuildCardSlotElementAlt (190 instructions). Builds / updates the eight card-slot HUD
 *  elements of one player (r6 = player 0..3) when r4 is nonzero. r3 = HUD, r5 = HUD entry (+0x30 = element index).
 *  The HUD keeps its element pointers at +player*32 + 0x2C + 4*slot. Counts the player's slots 7..14 that have a
 *  card sub-record without flag 2 (the spacing divisor), then per slot: creates the layer element when missing,
 *  positions it (x = base + running offset, offset += width / count, width clamped), sets the card texture, then
 *  the cost/level display by the card type (CallVf13 result 0..3). A slot without a valid card deletes its element. */
void port_BattleHud_BuildCardSlotElementAlt(CPUState* ctx) {
    enum { H_LAYER = 0x24, H_ELEMS = 0x2C, E_INDEX = 0x30, S_FLAGS = 0x24, S_FLAGS2 = 0x28 };
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], entry = ctx->gpr[5], player = ctx->gpr[6];
    const u32 saved_r23 = ctx->gpr[23], saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const double saved_fF30 = ctx->fpr[30], saved_fF30_ps1 = ctx->ps1[30], saved_fF31 = ctx->fpr[31], saved_fF31_ps1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    ctx->gpr[26] = self; ctx->gpr[23] = entry; ctx->gpr[24] = player;
    if (arg4 != 0) {
        /* the battle context of the first table entry */
        const u32 tbl = guest_call(ctx, PSO3_Table8046d298_Get8, 0);                        /* Table8046d298_Get8(0) */
        if (tbl != 0) {
            const u32 battle = guest_call(ctx, PSO3_Obj_GetA8, tbl);               /* Obj_GetA8 */
            ctx->gpr[28] = battle;
            if (battle != 0) {
                guest_call(ctx, PSO3_AeLayer_GetElement3C, g_u32(ctx, self + H_LAYER), g_u32(ctx, entry + E_INDEX), sp + 8);  /* AeLayer_GetElement3C */
                ctx->gpr[30] = player; ctx->gpr[25] = 0;
                /* count the player's card slots that hold a visible card: it divides the spacing */
                u32 count = 0, j;
                for (j = 0; j < 8; j++) {
                    ctx->gpr[23] = j;
                    const u32 e = guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry_8021C940, battle, j + HUD_FIRST_CARD_SLOT, player);   /* BattleCtx_GetPlayerSlotEntry */
                    if (e == 0) continue;
                    const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, e);            /* CardSlot_GetSubD8 */
                    if (sub == 0) continue;
                    if ((g_u32(ctx, sub + S_FLAGS) & 2) == 0) { count++; ctx->gpr[25] = count; }
                }
                ctx->gpr[23] = 8;
                ctx->gpr[3] = count ^ 0x80000000u;
                g_w32(ctx, sp + HUD_CVT_0 + 4, count ^ 0x80000000u);
                g_w32(ctx, sp + HUD_CVT_0, 0x43300000u);
                const double bias = read_f64(ctx, HUD_BIAS_DOUBLE);
                ctx->fpr[2] = bias;
                const float width = g_f32(ctx, sp + 0x10);
                const float limit = g_f32(ctx, GUEST_R2 - 0x302C);
                set_fpr(ctx, 3, width);
                set_fpr(ctx, 0, limit);
                const float countF = (float)(read_f64(ctx, sp + HUD_CVT_0) - bias);
                set_fpr(ctx, 1, countF);
                float step = (float)((double)width / (double)countF);
                set_fpr(ctx, 30, step);
                if (step > limit) { step = limit; ctx->fpr[30] = ctx->fpr[0]; } /* fmr f30, f0 (ps0 only) */
                float cursor = g_f32(ctx, GUEST_R2 - 0x3028);
                set_fpr(ctx, 31, cursor);
                const u32 base = self + (player << 5);                          /* r31: this player's element row */
                ctx->gpr[31] = base; ctx->gpr[29] = 0; ctx->gpr[25] = 0;
                /* lay out the eight slot elements left to right */
                u32 slot;
                for (slot = 0; slot < 8; slot++) {
                    const u32 elemAt = base + H_ELEMS + 4 * slot;
                    ctx->gpr[29] = slot; ctx->gpr[25] = 4 * slot; ctx->gpr[23] = H_ELEMS + 4 * slot;
                    u32 elem = g_u32(ctx, elemAt);
                    ctx->gpr[27] = elem;
                    u32 ret;
                    const u32 e = guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry_8021C940, battle, slot + HUD_FIRST_CARD_SLOT, player);
                    u32 sub = 0;
                    if (e != 0) {
                        sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, e);
                        ctx->gpr[24] = sub;
                    }
                    if (e == 0 || sub == 0 || (g_u32(ctx, sub + S_FLAGS) & 2) != 0) {
                        /* no usable card in this slot: delete the element */
                        if (elem != 0) {
                            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, elem);                 /* UIObject_MarkForDelete */
                            g_w32(ctx, elemAt, 0);
                        }
                        continue;
                    }
                    if (elem == 0) {
                        elem = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + H_LAYER), 0x12, 0);   /* TAeLayer_Create */
                        ctx->gpr[27] = elem;
                        g_w32(ctx, elemAt, elem);
                    }
                    const u32 pos = g_u32(ctx, sp + 0x2C);
                    const float px = g_f32(ctx, pos + 4), py = g_f32(ctx, pos + 8);
                    set_fpr(ctx, 0, px); set_fpr(ctx, 2, py);
                    set_fpr(ctx, 1, (float)((double)px + ctx->fpr[31]));
                    ret = guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, elem + HUDELEM_LAYOUT);            /* CardObj_SetXY18(elem+0x1C, f1, f2) */
                    set_fpr(ctx, 31, (float)(ctx->fpr[31] + ctx->fpr[30]));
                    const u32 record = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, (u32)g_s16(ctx, sub + CARDSUB_CARD_ID));  /* CardTable_GetRecordById_Thunk */
                    ret = record;
                    if (record != 0) {
                        if (g_u32(ctx, sub + S_FLAGS2) & 0x40000000u) {
                            ret = guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, elem ? elem + HUDELEM_LAYOUT : elem, 0x12, 0xE, 0x1C1, 0);
                        } else {
                            ret = guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, elem ? elem + HUDELEM_LAYOUT : elem, 0x12, 2, g_u32(ctx, record), 0);
                        }
                        ret = guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, elem + HUDELEM_LAYOUT, 0x13, 0x18);   /* LayoutElem_SetTextByIndex */
                    }
                    const u32 kind = guest_call(ctx, PSO3_Object_CallVf13ViaThunk2, ret);         /* Object_CallVf13ViaThunk2 (r3 passes through) */
                    if (kind == 1 || kind == 2 || kind == 3) {
                        const u32 off = kind == 1 ? 0x1C : kind == 2 ? 0x1E : 0x1D;
                        const u32 mode = kind == 1 ? 1 : kind == 2 ? 3 : 5;
                        const u32 value = (u32)g_s8(ctx, sub + off);
                        guest_call(ctx, PSO3_LayoutElem_SetGlyphNumber, elem ? elem + HUDELEM_LAYOUT : elem, 0x14, 0x227, value, mode);   /* LayoutElem_SetGlyphNumber */
                    } else if (kind == 0) {
                        guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, elem + HUDELEM_LAYOUT, 0x14);        /* LayoutElem_Clear */
                    } else {
                        break;                                                  /* CHECK: unreachable (clrlwi 0x1e keeps 0..3) */
                    }
                }
            }
        }
    }
    ctx->gpr[23] = saved_r23; ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    ctx->fpr[30] = saved_fF30; ctx->ps1[30] = saved_fF30_ps1; ctx->fpr[31] = saved_fF31; ctx->ps1[31] = saved_fF31_ps1;
    port_frame_leave(ctx, 0xA0);
}

/* BattleHud fields (named in readability round 3). */
enum {
    HUDIDS_CARD_TEXT = 0xC,   /* u32 layout element id of the text set to text 0x18 */
    HUDIDS_KIND_LABEL = 0x10,   /* u32 layout element id of the card-kind label text */
    HUDIDS_KIND_NUMBER = 0x14,   /* u32 layout element id of the glyph number (cost/level value) */
    HUDIDS_RATIO = 0x18,   /* u32 layout element id drawn with the level / cost ratio */
};

/** 802F4840 PSO3_BattleHud_BuildCardSlotElement (211 instructions). Updates the HUD element of one card slot for
 *  player r6: r3 = HUD, r4 = participating-player object (nonzero), r5 = element-id table. Fetches the player's slot-0
 *  card sub-record, sets the card texture / text on the HUD element (+0x28), shows or removes the per-player marker
 *  layer (+0xAC + 4*player) depending on Battle_IsPlayerParticipating, then fills in the cost/level readouts by card
 *  kind (CallVf13 result 0..3) and finally the cost/level ratio draw callback and the packed callback. */
void port_BattleHud_BuildCardSlotElement(CPUState* ctx) {
    enum { H_LAYER = 0x24, H_ELEM = 0x28, H_MARKERS = 0xAC, S_FLAGS2 = 0x28 };
    const u32 self = ctx->gpr[3], who = ctx->gpr[4], ids = ctx->gpr[5], player = ctx->gpr[6];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[28] = who; ctx->gpr[29] = self; ctx->gpr[30] = ids; ctx->gpr[27] = player;
    if (who != 0) {
        /* the battle context of the first table entry */
        u32 tbl = guest_call(ctx, PSO3_Table8046d298_Get8, 0);                              /* Table8046d298_Get8(0) */
        if (tbl != 0) {
            const u32 battle = guest_call(ctx, PSO3_Obj_GetA8, tbl);               /* Obj_GetA8 */
            if (battle != 0) {
                const u32 e = guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry_8021C940, battle, 0, player);  /* BattleCtx_GetPlayerSlotEntry */
                if (e != 0) {
                    const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, e);            /* CardSlot_GetSubD8 */
                    ctx->gpr[31] = sub;
                    if (sub != 0) {
                        u32 ret;
                        const u32 record = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, (u32)g_s16(ctx, sub + CARDSUB_CARD_ID));   /* CardTable_GetRecordById_Thunk */
                        ret = record;
                        ctx->gpr[5] = record;
                        if (record != 0) {
                            u32 el = g_u32(ctx, self + H_ELEM);
                            if (g_u32(ctx, sub + S_FLAGS2) & 0x40000000u) {
                                ret = guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, el ? el + HUDELEM_LAYOUT : el, g_u32(ctx, ids + 8), 0xE, 0x1C1, 0);
                            } else {
                                ret = guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, el ? el + HUDELEM_LAYOUT : el, g_u32(ctx, ids + 8), 2, g_u32(ctx, record), 0);
                            }
                            ret = guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + H_ELEM) + HUDELEM_LAYOUT, g_u32(ctx, ids + HUDIDS_CARD_TEXT), 0x18);   /* SetTextByIndex */
                        }
                        /* a participating player gets a marker layer; otherwise the marker is removed and a label shown */
                        const u32 present = guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, who);  /* Battle_IsPlayerParticipating */
                        if (present != 0) {
                            const u32 markerAt = self + (player << 2);
                            ctx->gpr[28] = markerAt;
                            if (g_u32(ctx, markerAt + H_MARKERS) == 0) {
                                const u32 marker = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + H_LAYER), 0xF, 0);   /* TAeLayer_Create */
                                g_w32(ctx, markerAt + H_MARKERS, marker);
                            }
                            guest_call(ctx, PSO3_AeLayer_GetElement3C, g_u32(ctx, self + H_LAYER), g_u32(ctx, ids), sp + 8);   /* AeLayer_GetElement3C */
                            const u32 pos = g_u32(ctx, sp + 0x2C);
                            const u32 marker = g_u32(ctx, markerAt + H_MARKERS);
                            set_fpr(ctx, 1, g_f32(ctx, pos + 4));
                            set_fpr(ctx, 2, g_f32(ctx, pos + 8));
                            guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, marker + HUDELEM_LAYOUT);        /* CardObj_SetXY18(marker+0x1C, f1, f2) */
                            ret = guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + H_ELEM) + HUDELEM_LAYOUT, g_u32(ctx, ids));   /* LayoutElem_Clear */
                        } else {
                            const u32 off = player << 2;
                            const u32 markerAt = self + off;
                            ctx->gpr[27] = off; ctx->gpr[28] = markerAt;
                            const u32 marker = g_u32(ctx, markerAt + H_MARKERS);
                            if (marker != 0) {
                                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, marker);           /* UIObject_MarkForDelete */
                                g_w32(ctx, markerAt + H_MARKERS, 0);
                            }
                            const u32 label = g_u32(ctx, HUD_LABEL_TABLE + off);
                            ret = guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + H_ELEM) + HUDELEM_LAYOUT, g_u32(ctx, ids), label);
                        }
                        const u32 kind = guest_call(ctx, PSO3_Object_CallVf13ViaThunk2, ret);     /* Object_CallVf13ViaThunk2 (r3 passes through) */
                        int ok = 1;
                        if (kind == 1 || kind == 2 || kind == 3) {
                            const u32 off = kind == 1 ? 0x1C : kind == 2 ? 0x1E : 0x1D;
                            const u32 textId = kind == 1 ? 7 : kind == 2 ? 4 : 0xC;
                            const u32 mode = kind == 1 ? 1 : kind == 2 ? 3 : 5;
                            const u32 value = (u32)g_s8(ctx, sub + off);
                            ctx->gpr[27] = value;
                            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + H_ELEM) + HUDELEM_LAYOUT, g_u32(ctx, ids + HUDIDS_KIND_LABEL), textId);
                            u32 el = g_u32(ctx, self + H_ELEM);
                            guest_call(ctx, PSO3_LayoutElem_SetGlyphNumber, el ? el + HUDELEM_LAYOUT : el, g_u32(ctx, ids + HUDIDS_KIND_NUMBER), 0x227, value, mode);   /* SetGlyphNumber */
                        } else if (kind == 0) {
                            guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + H_ELEM) + HUDELEM_LAYOUT, g_u32(ctx, ids + HUDIDS_KIND_LABEL));
                            guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + H_ELEM) + HUDELEM_LAYOUT, g_u32(ctx, ids + HUDIDS_KIND_NUMBER));
                        } else {
                            ok = 0;                                             /* CHECK: unreachable (clrlwi 0x1e keeps 0..3) */
                        }
                        /* finally the level / cost ratio display */
                        if (ok) {
                            u32 target = g_u32(ctx, self + H_ELEM);
                            if (target != 0) target += HUDELEM_LAYOUT;
                            ctx->gpr[28] = target;
                            const u32 cost = guest_call(ctx, PSO3_CardSlot_GetMoveCost, sub);     /* CardSlot_GetMoveCost */
                            const u32 level = (u32)g_s8(ctx, sub + DEFSLOT_COST);   /* the same slot field the defense score counts, shown as the level */
                            g_w32(ctx, sp + HUD_CVT_0 + 4, cost ^ 0x80000000u);
                            g_w32(ctx, sp + HUD_CVT_0, 0x43300000u);
                            g_w32(ctx, sp + HUD_CVT_1 + 4, level ^ 0x80000000u);
                            g_w32(ctx, sp + HUD_CVT_1, 0x43300000u);
                            const double bias = read_f64(ctx, HUD_BIAS_DOUBLE);
                            ctx->fpr[2] = bias;
                            const float costF = (float)(read_f64(ctx, sp + HUD_CVT_0) - bias);
                            set_fpr(ctx, 1, costF);
                            const float levelF = (float)(read_f64(ctx, sp + HUD_CVT_1) - bias);
                            set_fpr(ctx, 0, levelF);
                            set_fpr(ctx, 1, (float)((double)levelF / (double)costF));    /* fdivs f1, f0, f1 */
                            guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk14, target, g_u32(ctx, ids + HUDIDS_RATIO), 0x236);   /* LayoutElem_SetDrawCallback_Thunk14(f1) */
                            u32 el = g_u32(ctx, self + H_ELEM);
                            guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, el ? el + HUDELEM_LAYOUT : el, g_u32(ctx, ids + HUDELEM_LAYOUT), 0xE, 0x237, 0);
                        }
                    }
                }
            }
        }
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}
