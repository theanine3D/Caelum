/* Hot-function batch109 (2026-11-25 recordings audit): 50 most-called unported functions (pso_ep3_ports_batch109.md). */
#include "port.h"
/* PlayerBlock fields (named in readability round 3). */
enum {
    PBLK_FIELD_28 = 0x28,   /* per-player block word at +0x28 (zero = no such record) */
};


static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
/* UpdateHandCardFlags: the card action record (+0 player s8, +1 slot s8) and the card list */
enum { CREC_SLOT = 1, CREC_CARD_ID = 8, CREC_FLAGS = 0xC, CREC_BYTE_14 = 0x14, CREC_BYTE_15 = 0x15, CREC_COST_BYTE = 0x17, CREC_ABILITY_FLAGS = 0x24 };
enum { CREC_FLAG_USABLE = 1, CREC_FLAG_MATCHES = 2, CREC_FLAG_PENDING = 4, CREC_ABILITY_MASK = 0x500 };
enum { CLIST_IDS = 8, CLIST_COUNT = 0x18 };                    /* card list: s16 ids from +8, s8 count */
enum { CALLER_ARG_IDS = 8, CALLER_ARG_COUNT = 0xC, CALLER_ARG_REC = 0x10, CALLER_ARG_12 = 0x14, CALLER_ARG_LIST = 0x18, CALLER_ARG_CTRL = 0x1C };   /* the caller's frame */
enum { STK_AFFORD_ARG9 = 8, STK_AFFORD_ARG10 = 0xC, STK_AFFORD_ARG11 = 0x10, STK_AFFORD_ARG12 = 0x14 };   /* stack-passed arguments of CanAffordAction */
enum { STK_SAVED_A6 = 0x18, STK_SAVED_A7 = 0x1C, STK_SAVED_A8 = 0x20 };

static void h109_g1_UpdateHandCardFlags(CPUState* ctx, u32 sp, u32 caller_sp) {
    /* register arguments (mode: 1 = probe the card, 3.. = remember values, 5 = id list test) */
    const u32 mode = ctx->gpr[3];                       /* r15 */
    const u32 arg4 = ctx->gpr[4];                       /* r16 */
    const u32 player = ctx->gpr[5];                     /* r17 */
    const u32 a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8];
    const u32 a9 = ctx->gpr[9];                         /* r14 */
    const u32 base = ctx->gpr[10];                      /* r18 */
    /* stack-passed arguments (the caller's frame) */
    const u32 arg_count = g_u32(ctx, caller_sp + CALLER_ARG_COUNT);  /* 0x27c(r1) */
    const u32 rec = g_u32(ctx, caller_sp + CALLER_ARG_REC);       /* r19 */
    const u32 arg12 = g_u32(ctx, caller_sp + CALLER_ARG_12);     /* r20 */
    const u32 list = g_u32(ctx, caller_sp + CALLER_ARG_LIST);      /* r21 */
    const u32 arg14 = g_u32(ctx, caller_sp + CALLER_ARG_CTRL);     /* r22 */
    u32 playable_out = arg14;                           /* r22 */
    u32 ctrl = arg14;                                   /* r27 */
    u32 r14, r16 = arg4, r20 = arg12, r23, r24, r25, r26, r30;
    const u32 rec_off = player * 0x175Cu;               /* r31 */
    u32 r28, r29;
    u32 tmp;
    enum { CTX_A = 0x1BC, CTX_B = 0x158, CTX_C = 0xF4, CTX_D = 0x90, CTX_E = 0x2C, OUT_28 = 0x28, OUT_24 = 0x24 };
    const u32 K_Prepare = PSO3_ActionCtx_PrepareExec_801E50A4, K_Setup = PSO3_ActionCtx_SetupTargeting, K_Playable = PSO3_UI_IsCardPlayable, K_Cond22 = PSO3_AbilityCtx_LastCondIsType22;
    const u32 K_SlotGet = PSO3_CardSlotRec_Get_801EF58C, K_CanAct = PSO3_CardSlot_CanActNow, K_CanEquip = PSO3_CardSlot_CanEquipAction, K_CanAfford = PSO3_AI_CanAffordAction;
    const u32 K_Melee = PSO3_Card_IsRangeClassMelee;

    /* keep r6..r8 in the frame for the mode >= 3 step below */
    g_w32(ctx, sp + STK_SAVED_A6, a6);
    g_w32(ctx, sp + STK_SAVED_A7, a7);
    g_w32(ctx, sp + STK_SAVED_A8, a8);
    if (playable_out == 0) {
        ctrl = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);            /* GetBattleController4414 */
    }
    ctx->gpr[3] = base + rec_off;
    r29 = g_u32(ctx, base + rec_off + 0x2C);
    r28 = (r29 == 0);
    r14 = a9;

    /* a card list whose ids contain the record's card marks it as matching */
    if (rec != 0 && list != 0) {
        const s32 n = g_s8(ctx, list + CLIST_COUNT);
        ctx->gpr[3] = 0;
        for (s32 i = 0; i < n; i++) {
            ctx->gpr[3] = (u32)(2 * i);
            if (g_s16(ctx, rec + CREC_CARD_ID) == g_s16(ctx, list + CLIST_IDS + 2 * (u32)i)) {
                g_w32(ctx, rec + CREC_FLAGS, g_u32(ctx, rec + CREC_FLAGS) | CREC_FLAG_MATCHES);
                return;
            }
        }
        if (n > 0) ctx->gpr[3] = (u32)(2 * n);
    }
    /* the record's card is the compared card id */
    if (rec != 0) {
        ctx->gpr[3] = (u32)g_s16(ctx, rec + CREC_CARD_ID);
        if (g_s16(ctx, rec + CREC_CARD_ID) == (s32)(s16)a9) {
            g_w32(ctx, rec + CREC_FLAGS, g_u32(ctx, rec + CREC_FLAGS) | CREC_FLAG_MATCHES);
            return;
        }
    }

    if ((s32)mode == 1 && g_s8(ctx, rec) == (s32)player && g_s16(ctx, rec + CREC_CARD_ID) != -1) {
        if (playable_out != 0) {
            /* ---- with a rule controller: probe the card against every hand/field card ---- */
            r14 = 0;
            g_w32(ctx, sp + OUT_28, 0);
            g_w32(ctx, sp + OUT_24, 0);
            tmp = (u32)g_s8(ctx, rec + CREC_SLOT);
            if (tmp == 0 || ((s32)tmp >= 7 && (s32)tmp < 0xF)) {
                guest_call(ctx, K_Prepare, sp + CTX_A);
                if (guest_call(ctx, K_Setup, sp + CTX_A, list, (u32)-1, (u32)g_s16(ctx, rec + CREC_CARD_ID), (u32)-1) != 0 &&
                    guest_call(ctx, K_Playable, sp + CTX_A, playable_out, sp + OUT_28) != 0 &&
                    guest_call(ctx, K_Cond22, playable_out, sp + CTX_A) == 0)
                    r14 = 1;
            }
            tmp = (u32)g_s8(ctx, rec + CREC_SLOT);
            if ((s32)tmp >= 1 && (s32)tmp < 7) {
                guest_call(ctx, K_Prepare, sp + CTX_B);
                guest_call(ctx, K_Prepare, sp + CTX_C);
                r16 = guest_call(ctx, K_SlotGet, 0, player, base);
                if (r14 == 0 && r16 != 0 && g_s16(ctx, r16 + 8) != -1 &&
                    guest_call(ctx, K_Setup, sp + CTX_B, list, (u32)g_s16(ctx, rec + CREC_CARD_ID), (u32)g_s16(ctx, r16 + 8), (u32)-1) != 0 &&
                    guest_call(ctx, K_Setup, sp + CTX_C, list, (u32)-1, (u32)g_s16(ctx, r16 + 8), (u32)-1) != 0 &&
                    guest_call(ctx, K_Playable, sp + CTX_B, playable_out, sp + OUT_28) != 0) {
                    if (guest_call(ctx, K_Cond22, playable_out, sp + CTX_B) == 0) {
                        r14 = 1;
                    } else if (guest_call(ctx, K_Cond22, playable_out, sp + CTX_C) == 0) {
                        guest_call(ctx, K_Prepare, sp + CTX_D);
                        for (r20 = 1; r20 < 7; r20++) {
                            const u32 other = guest_call(ctx, K_SlotGet, r20, player, base);
                            if (other != 0 &&
                                guest_call(ctx, K_Setup, sp + CTX_D, list, (u32)g_s16(ctx, rec + CREC_CARD_ID), (u32)g_s16(ctx, r16 + 8), (u32)g_s16(ctx, other + 8)) != 0 &&
                                guest_call(ctx, K_Playable, sp + CTX_D, playable_out, sp + OUT_24) != 0 &&
                                guest_call(ctx, K_Cond22, playable_out, sp + CTX_D) == 0) {
                                r14 = 1;
                                break;
                            }
                        }
                    }
                }
                for (r20 = 7; r20 < 0xF; r20++) {
                    r16 = guest_call(ctx, K_SlotGet, r20, player, base);
                    if (r14 == 0 && r16 != 0 && g_s16(ctx, r16 + 8) != -1 &&
                        guest_call(ctx, K_Setup, sp + CTX_B, list, (u32)g_s16(ctx, rec + CREC_CARD_ID), (u32)g_s16(ctx, r16 + 8), (u32)-1) != 0 &&
                        guest_call(ctx, K_Setup, sp + CTX_C, list, (u32)-1, (u32)g_s16(ctx, r16 + 8), (u32)-1) != 0 &&
                        guest_call(ctx, K_Playable, sp + CTX_B, playable_out, sp + OUT_28) != 0) {
                        if (guest_call(ctx, K_Cond22, playable_out, sp + CTX_B) == 0) {
                            r14 = 1;
                        } else if (guest_call(ctx, K_Cond22, playable_out, sp + CTX_C) == 0) {
                            guest_call(ctx, K_Prepare, sp + CTX_E);
                            for (r23 = 1; r23 < 7; r23++) {
                                const u32 other = guest_call(ctx, K_SlotGet, r23, player, base);
                                if (other != 0 &&
                                    guest_call(ctx, K_Setup, sp + CTX_E, list, (u32)g_s16(ctx, rec + CREC_CARD_ID), (u32)g_s16(ctx, r16 + 8), (u32)g_s16(ctx, other + 8)) != 0 &&
                                    guest_call(ctx, K_Playable, sp + CTX_E, playable_out, sp + OUT_24) != 0 &&
                                    guest_call(ctx, K_Cond22, playable_out, sp + CTX_E) == 0) {
                                    r14 = 1;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            if (r14 != 0) {
                g_w32(ctx, rec + CREC_FLAGS, g_u32(ctx, rec + CREC_FLAGS) | CREC_FLAG_USABLE);
                g_w8(ctx, rec + CREC_COST_BYTE, g_u32(ctx, sp + OUT_28));
            }
        } else {
            /* ---- no rule controller: use the cost/affordability test of the AI ---- */
            r14 = 0;
            r25 = 0;
            r23 = g_u32(ctx, base + rec_off + 8);
            r24 = 0;
            ctx->gpr[3] = base + rec_off;
            if (g_u32(ctx, base + rec_off + PBLK_FIELD_28) == 0) {
                r24 = guest_call(ctx, K_SlotGet, 0, player, base);
                for (u32 slot = 7; slot < 0xF; slot++) {
                    const u32 other = guest_call(ctx, K_SlotGet, slot, player, base);
                    if (other != 0 && guest_call(ctx, K_CanAct, other, arg4, base, 0) != 0) { r25 = 1; break; }
                }
                if (g_s8(ctx, rec + CREC_SLOT) == 0) {
                    int melee = 0;
                    if (list != 0) {
                        ctx->gpr[3] = g_u8(ctx, list + CLIST_COUNT);
                        if (g_s8(ctx, list + CLIST_COUNT) > 0) {
                            const s32 cnt = g_s8(ctx, list + CLIST_COUNT);
                            ctx->gpr[3] = (u32)g_s16(ctx, list + (u32)(cnt * 2) + 6);
                            melee = guest_call(ctx, K_Melee, ctx->gpr[3]) != 0;
                        }
                    }
                    if (!melee) r14 = r25;
                }
            }
            r26 = 0;
            tmp = (u32)g_s8(ctx, rec + CREC_SLOT);
            if ((s32)tmp >= 1 && (s32)tmp < 7 && guest_call(ctx, K_CanAct, rec, arg4, base, 0x500) != 0) {
                for (r30 = 7; r30 < 0xF; r30++) {
                    const u32 other = guest_call(ctx, K_SlotGet, r30, player, base);
                    if (other != 0 && guest_call(ctx, K_CanAct, other, arg4, base, 0x500) != 0 &&
                        guest_call(ctx, K_CanEquip, other, (u32)g_s16(ctx, rec + CREC_CARD_ID), base, list) != 0) {
                        g_w32(ctx, sp + STK_AFFORD_ARG9, r24);
                        g_w32(ctx, sp + STK_AFFORD_ARG10, rec + CREC_COST_BYTE);
                        g_w32(ctx, sp + STK_AFFORD_ARG11, list);
                        g_w32(ctx, sp + STK_AFFORD_ARG12, ctrl);
                        if (guest_call(ctx, K_CanAfford, other, (u32)g_s16(ctx, rec + CREC_CARD_ID), arg4, base, r23, r20, r29, r28) != 0) {
                            r26 = 1;
                            break;
                        }
                    }
                }
                {
                    const u32 slot0 = guest_call(ctx, K_SlotGet, 0, player, base);
                    int go = 1;
                    if (r25 != 0 && guest_call(ctx, K_Melee, (u32)g_s16(ctx, rec + CREC_CARD_ID)) == 0) go = 0;
                    if (go && slot0 != 0 && guest_call(ctx, K_CanAct, slot0, arg4, base, 0x500) != 0 &&
                        guest_call(ctx, K_CanEquip, slot0, (u32)g_s16(ctx, rec + CREC_CARD_ID), base, list) != 0) {
                        g_w32(ctx, sp + STK_AFFORD_ARG9, r24);
                        g_w32(ctx, sp + STK_AFFORD_ARG10, rec + CREC_COST_BYTE);
                        g_w32(ctx, sp + STK_AFFORD_ARG11, list);
                        g_w32(ctx, sp + STK_AFFORD_ARG12, ctrl);
                        if (guest_call(ctx, K_CanAfford, slot0, (u32)g_s16(ctx, rec + CREC_CARD_ID), arg4, base, r23, r20, r29, r28) != 0)
                            r26 = 1;
                    }
                }
            }
            ctx->gpr[3] = g_u8(ctx, rec + CREC_SLOT);
            tmp = (u32)g_s8(ctx, rec + CREC_SLOT);
            if (tmp == 0 || ((s32)tmp >= 7 && (s32)tmp < 0xF)) {
                if (guest_call(ctx, K_CanAct, rec, arg4, base, 0x500) != 0 &&
                    guest_call(ctx, K_CanEquip, rec, (u32)-1, base, list) != 0) {
                    g_w32(ctx, sp + STK_AFFORD_ARG9, r24);
                    g_w32(ctx, sp + STK_AFFORD_ARG10, rec + CREC_COST_BYTE);
                    g_w32(ctx, sp + STK_AFFORD_ARG11, list);
                    g_w32(ctx, sp + STK_AFFORD_ARG12, ctrl);
                    if (guest_call(ctx, K_CanAfford, rec, (u32)-1, arg4, base, r23, r20, r29, r28) != 0)
                        r26 = 1;
                }
            }
            if (r26 != 0 && r14 == 0)
                g_w32(ctx, rec + CREC_FLAGS, g_u32(ctx, rec + CREC_FLAGS) | CREC_FLAG_USABLE);
        }
    }

    /* mode 5: the record's card is in the caller's id array */
    if ((s32)mode == 5) {
        const s32 count = (s32)arg_count;
        s32 found = 0;
        u32 off = 0;
        if (count > 0) {
            for (s32 i = 0; i < count; i++, off += 2) {
                const u32 listp = g_u32(ctx, caller_sp + CALLER_ARG_IDS);
                if (listp != 0) {
                    ctx->gpr[3] = listp;
                    if (g_s16(ctx, rec + CREC_CARD_ID) == g_s16(ctx, listp + off)) { found = 1; break; }
                }
                found = 0;
            }
        }
        if (found) g_w32(ctx, rec + CREC_FLAGS, g_u32(ctx, rec + CREC_FLAGS) | CREC_FLAG_USABLE);
    }
    /* mode >= 3: copy the saved values into the record */
    if ((s32)mode >= 3 && g_s8(ctx, rec) == (s32)player && g_u32(ctx, sp + STK_SAVED_A6) != 0) {
        const u32 type_byte = g_u8(ctx, rec + CREC_SLOT);
        ctx->gpr[3] = (u32)(s32)(s8)type_byte;
        if (g_u32(ctx, sp + STK_SAVED_A8) == (u32)(s32)(s8)type_byte ||
            (ctx->gpr[3] = base + rec_off, g_u32(ctx, base + rec_off + PBLK_FIELD_28) == 0 && (s8)type_byte == 0)) {
            g_w8(ctx, rec + CREC_BYTE_15, g_u32(ctx, sp + STK_SAVED_A6));
            g_w8(ctx, rec + CREC_BYTE_14, g_u32(ctx, sp + STK_SAVED_A7));
        }
    }
    /* a record with ability flags that is not usable is pending */
    if (rec != 0 && (g_u32(ctx, rec + CREC_ABILITY_FLAGS) & CREC_ABILITY_MASK) != 0) {
        const u32 flags = g_u32(ctx, rec + CREC_FLAGS);
        ctx->gpr[3] = flags;
        if ((flags & CREC_FLAG_USABLE) == 0) g_w32(ctx, rec + CREC_FLAGS, flags | CREC_FLAG_PENDING);
    }
}

enum { OBJ_VTABLE = 0x18, CDK_ENTRY_TABLE = 0x70, CDK_ENTRY_STRIDE = 0x10 };   /* TObject vtable pointer; player entry: ability entries (stride 0x10) */

/* helper from draft 2 */
static u32 h109_g2_vcall18(CPUState* ctx, u32 self, u32 vtOff, u32 arg4) {
    const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + vtOff);
    ctx->gpr[12] = method; ctx->ctr = method;
    return guest_call(ctx, method, self, arg4);
}

/* PSO3_Card_ValidateSet: result codes, the card-state object (self), the player block and the card record */
enum { SETERR_INVALID = 0x7D, SETERR_NOT_ALLOWED = 0x76, SETERR_NO_HANDLE = 0x5E, SETERR_CARD_UNUSABLE = 0x75, SETERR_NOT_ENOUGH_POINTS = 0x80,
       SETERR_TOO_MANY_SLOTS = 0x77, SETERR_BAD_SQUARE = 0x7E, SETERR_NO_DIRECTION = 0x78 };   /* returned negated */
enum { BCTX_PLAYER_ARRAY = 0x1C, CDK_PLAYER_ENTRY = 0x2C, VSET_BOARD = 0x6C, CDK_ASSIST_LIST = 0x74, VSET_DIRECTION = 0x78 };   /* self: per-player pointer arrays (stride 4), board, assist list */
enum { CDK_OBJECT_MOVE = 2, CDK_OBJECT_FLAGS = 8 };
enum { CDK_RECORD_KIND = 0x44, REC_SET_COST = 0x45, VREC_KIND_2 = 2, VREC_KIND_3 = 3 };   /* card record: s8 type (3 = placed on the board, 2 and 3 count against the slot budget), s8 cost */
/* body of PSO3_Card_ValidateSet; returns the result code (r3), `sp` is the function's frame */
static s32 h109_g2_validate(CPUState* ctx, u32 sp, u32 self, u32 a4, u32 a5, u32 a6, u32 a7) {
    /* checks, in the original order, whether the player may set the card; the result is 0 or a SETERR_ code */
    const s32 player = (s32)(s16)a4;
    if (player < 0 || player >= 4) return -SETERR_INVALID;
    const u32 off4 = (u32)player << 2;                  /* r30 */
    const u32 pl = g_u32(ctx, self + off4 + BCTX_PLAYER_ARRAY);      /* r29 */
    if (pl == 0) return -SETERR_INVALID;
    if (g_u32(ctx, pl + CDK_OBJECT_FLAGS) & 0x80) return -SETERR_NOT_ALLOWED;
    if (guest_call(ctx, PSO3_CardHandle_GetPlayerState1C, self, a5) == 0) return -SETERR_NO_HANDLE;
    if (g_u32(ctx, pl + CDK_OBJECT_FLAGS) & 0x200) {
        const u32 h = h109_g2_vcall18(ctx, self, 0x18, a5);            /* r31 */
        if ((s32)(s16)h != -1) {
            int clash = 0;                              /* r28 */
            for (u32 i = 0; i < 4; i++) {               /* r27 */
                const u32 other = g_u32(ctx, self + i * 4 + BCTX_PLAYER_ARRAY);     /* r19 */
                if (other == 0) continue;
                const s32 want = (s32)(s16)h;           /* r20 */
                for (u32 k = 0; k < 8; k++) {
                    const u32 arg = (u32)g_s16(ctx, other + 0x38 + k * 2);
                    const u32 r = h109_g2_vcall18(ctx, self, 0x18, arg);
                    if (want == (s32)(s16)r) { clash = 1; i = 4; break; }
                }
                {
                    const u32 r = h109_g2_vcall18(ctx, self, 0x18, (u32)g_s16(ctx, other + 0x48));
                    if ((s32)(s16)h == (s32)(s16)r) { clash = 1; break; }
                }
            }
            if (clash) return -SETERR_NOT_ALLOWED;
        }
    }
    /* the card record, by the handle's id */
    const u32 id18 = h109_g2_vcall18(ctx, self, 0x18, a5);
    const u32 rec = h109_g2_vcall18(ctx, self, 0x1C, id18);            /* r31 */
    if (rec == 0) return -SETERR_INVALID;
    const s32 type = (s32)(s8)g_u8(ctx, rec + CDK_RECORD_KIND);
    if (type == VREC_KIND_2 || type == VREC_KIND_3) {
        if (g_u32(ctx, pl + CDK_OBJECT_FLAGS) & 0x400) return -SETERR_NOT_ALLOWED;
    } else if (type == 5) {
        const u32 list = g_u32(ctx, self + CDK_ASSIST_LIST);
        const s32 n = (s32)guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, list, a4);
        for (s32 i = 0; i < n; i++) {
            if (guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, self + CDK_ASSIST_LIST), (u32)i) == 0xB) return -SETERR_NOT_ALLOWED;
        }
        const u32 code = guest_call(ctx, PSO3_AssistCodeForCard_802691FC, (u32)g_s16(ctx, rec));
        if (code == 0x19 || code == 0xF) {
            const u32 idx = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, a5);
            const s32 want = (s32)(s16)a7;
            if (want != -1 && want != (s32)(s16)idx) return -SETERR_CARD_UNUSABLE;
        }
    } else {
        return -SETERR_INVALID;                                   /* types 0, 1, 4 and >= 6 */
    }
    /* 80274A84: the cost */
    const s32 cost = (s32)guest_call(ctx, PSO3_Card_ComputeSetCost, self, a4, a5);
    if (cost < 0) return cost;
    if ((s32)(s8)g_u8(ctx, pl + CDK_OBJECT_MOVE) < cost) return -SETERR_NOT_ENOUGH_POINTS;
    const u32 ent = g_u32(ctx, self + off4 + CDK_PLAYER_ENTRY);     /* r27 */
    if (g_s16(ctx, ent) == -1) return -SETERR_CARD_UNUSABLE;
    if (guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, self, ent) == 0) return -SETERR_CARD_UNUSABLE;
    if (guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles_802788F0, self, a5, (u32)g_s16(ctx, ent), 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu) == 0)
        return -SETERR_CARD_UNUSABLE;                                   /* PSO3_StatusSlot_EvalConditionByHandles */
    {
        int member = 0;
        const s32 h16 = (s32)(s16)a5;
        for (u32 k = 0; k < 6; k++) {
            if (h16 == g_s16(ctx, ent + 0x10 + k * CDK_ENTRY_STRIDE)) { member = 1; break; }
        }
        if (!member) return -SETERR_INVALID;
    }
    const s32 t2 = (s32)(s8)g_u8(ctx, rec + CDK_RECORD_KIND);
    if (t2 == VREC_KIND_2 || t2 == VREC_KIND_3) {
        s32 used = 0;                                   /* r18 */
        for (u32 j = 7; j < 0xF; j++) {                 /* r19, offset r24 = 0x70 + (j-7)*0x10 */
            const u32 e = ent + CDK_ENTRY_TABLE + (j - 7) * CDK_ENTRY_STRIDE;  /* r20 */
            if (g_s16(ctx, e) == -1) continue;
            if (guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, self, e) == 0) continue;
            const u32 r = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, self, (u32)g_s16(ctx, e));
            if (r == 0) return -SETERR_INVALID;
            if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, (u32)g_s16(ctx, ent), 0x68, 0, 0, 0) != 0)
                used += 2;
            else
                used += (s32)(s8)g_u8(ctx, r + REC_SET_COST);
        }
        if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, (u32)g_s16(ctx, ent), 0x68, 0, 0, 0) != 0) {
            if (used + 2 > 8) return -SETERR_TOO_MANY_SLOTS;
        } else {
            if (used + (s32)(s8)g_u8(ctx, rec + REC_SET_COST) > 8) return -SETERR_TOO_MANY_SLOTS;
        }
    }
    if (g_u8(ctx, rec + CDK_RECORD_KIND) != VREC_KIND_3) return 0;
    /* type 3: placement on the board; reach = how far from the start edge it may go */
    s32 reach = (s32)(s8)g_u8(ctx, rec + REC_SET_COST);        /* r27 */
    {
        const s32 n = (s32)guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, self + CDK_ASSIST_LIST), a4);
        for (s32 i = 0; i < n; i++) {
            if (guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, self + CDK_ASSIST_LIST), (u32)i) == 0x33) reach = 0;
        }
    }
    if (a6 != 0) {
        const u32 x = (u32)(s32)(s8)g_u8(ctx, a6), y = (u32)(s32)(s8)g_u8(ctx, a6 + 1);
        if (guest_call(ctx, PSO3_Board_IsSquareFree, g_u32(ctx, self + VSET_BOARD), x, y) == 0) return -SETERR_BAD_SQUARE;
    }
    const s32 dirMode = (s32)g_u32(ctx, self + off4 + VSET_DIRECTION);           /* r18 */
    if (dirMode == -1) return -SETERR_NO_DIRECTION;
    if (a6 == 0) return 0;
    if (guest_call(ctx, PSO3_Board_GetPlayerStartPose, self, (u32)(s32)(s16)a4, sp + 0x14, sp + 0x10) != 0) {
        guest_call(ctx, PSO3_Board_HomeEdgeToStep, self, sp + 0x14, sp + 0xC, sp + 8);
        s32 stepX = g_s32(ctx, sp + 0xC);
        const s32 px = (s32)(s8)g_u8(ctx, a6);
        if (stepX == 0) {
            const s32 w = g_s16(ctx, g_u32(ctx, self + VSET_BOARD));
            if (!(px > 0) && !(px < w - 1)) return -SETERR_BAD_SQUARE;
        } else {
            s32 span = g_s32(ctx, sp + 0x10) - reach;   /* r5 */
            if (span < 0) span = 0;
            const s32 base = (s32)(s8)g_u8(ctx, sp + 0x14);
            if (stepX > 0) {
                if (!(px >= base && px <= base + span)) return -SETERR_BAD_SQUARE;
            } else {
                if (px > base || !(px >= base - span)) return -SETERR_BAD_SQUARE;
            }
        }
        const s32 stepY = g_s32(ctx, sp + 8);
        const s32 py = (s32)(s8)g_u8(ctx, a6 + 1);
        if (stepY == 0) {
            if (py > 0) return 0;
            const s32 h = g_s16(ctx, g_u32(ctx, self + VSET_BOARD) + 2);
            if (py < h - 1) return 0;
            return -SETERR_BAD_SQUARE;
        } else {
            s32 span = g_s32(ctx, sp + 0x10) - reach;
            if (span < 0) span = 0;
            const s32 base = (s32)(s8)g_u8(ctx, sp + 0x15);
            if (stepY > 0) {
                if (!(py >= base && py <= base + span)) return -SETERR_BAD_SQUARE;
            } else {
                if (py > base || !(py >= base - span)) return -SETERR_BAD_SQUARE;
            }
            return 0;
        }
    }
    {
        const s32 px = (s32)(s8)g_u8(ctx, a6);
        if (dirMode == 1) {
            if (px > 0) {
                const u32 b = g_u32(ctx, self + VSET_BOARD);
                if (px < g_s16(ctx, b) - 1) {
                    const s32 py = (s32)(s8)g_u8(ctx, a6 + 1);
                    if (py >= reach + 1) {
                        if (py < g_s16(ctx, b + 2) - 1) return 0;
                    }
                    if (py == g_s16(ctx, b + 2) - 2) return 0;
                }
            }
            return -SETERR_BAD_SQUARE;
        } else {
            if (px > 0) {
                const u32 b = g_u32(ctx, self + VSET_BOARD);
                if (px < g_s16(ctx, b) - 1) {
                    const s32 py = (s32)(s8)g_u8(ctx, a6 + 1);
                    if (py < (g_s16(ctx, b + 2) - reach) - 1) {
                        if (py > 0) return 0;
                    }
                    if (py == 1) return 0;
                }
            }
            return -SETERR_BAD_SQUARE;
        }
    }
}

/* helper from draft 3 */
/* ease helper */
enum { EASE_VALUE = 0x5C, EASE_FIELD_C_OBJ = 0xD8 };
#define EASE_FACTOR_TOWARD CONST_POOL_BELOW(0x4350)   /* f32 0.3: blend factor towards the target */
#define EASE_FACTOR_DECAY CONST_POOL_BELOW(0x4348)    /* f32 0.7: the value is multiplied by this when the check fails */
static void h109_g3_ease_field(CPUState* ctx, u32 self, u32 target_off) {
    if (guest_call(ctx, PSO3_Object_CheckFieldC, self + EASE_FIELD_C_OBJ) == 0) {
        set_fpr(ctx, 2, g_f32(ctx, self + EASE_VALUE));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - target_off));
        set_fpr(ctx, 1, g_f32(ctx, EASE_FACTOR_TOWARD));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[2]));
        fmadds_to_fpr(ctx, 0, 1, 0, 2);
        write_f32(ctx, self + EASE_VALUE, ctx->fpr[0]);
    } else {
        set_fpr(ctx, 1, g_f32(ctx, self + EASE_VALUE));
        set_fpr(ctx, 0, g_f32(ctx, EASE_FACTOR_DECAY));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] * ctx->fpr[0]));
        write_f32(ctx, self + EASE_VALUE, ctx->fpr[0]);
    }
}

enum { PKTMGR_LISTENERS = 0x10, PKTMGR_IDS = 0x84, PKTMGR_AGES = 0xC4, PKTMGR_COUNT = 0x104, PKTMGR_REPLIES = 0x108 };   /* packet manager */

/* helper from draft 4 */
static u32 h109_g4_DropId(CPUState* ctx, u32 list, u32 id_addr) {
    u32 kept = 0, i = 0;
    while ((s32)i < g_s32(ctx, list + PKTMGR_COUNT)) {
        const u32 id = g_u32(ctx, list + PKTMGR_IDS + i * 4);
        if (id != g_u32(ctx, id_addr)) {
            g_w32(ctx, list + PKTMGR_IDS + kept * 4, id);
            kept++;
        }
        i++;
    }
    g_w32(ctx, list + PKTMGR_COUNT, kept);
    return kept * 4;
}

/* helper from draft 4 */
static void h109_g4_RandOffset(CPUState* ctx, u32 sp, u32 tmp, s32 factor_off, int subtract, u32 out) {
    const u32 r = guest_call(ctx, SDK_rand) ^ 0x80000000u;
    ctx->gpr[3] = r;
    g_w32(ctx, sp + tmp + 4, r);
    ctx->gpr[0] = 0x43300000u;
    ctx->fpr[3] = read_f64(ctx, G_BIAS_80422708);          /* lis -0x7fbe; addi 0x2708: the 2^52 + 2^31 bias double */
    g_w32(ctx, sp + tmp, 0x43300000u);
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x3548));
    ctx->fpr[0] = read_f64(ctx, sp + tmp);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x355C));
    set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[3]));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 + (u32)factor_off));
    double value;
    if (ppc_fma(ctx, ctx->fpr[2], ctx->fpr[3], ctx->fpr[1], true, subtract != 0, false, &value)) set_fpr(ctx, 1, value);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
    write_f32(ctx, sp + out, ctx->fpr[0]);
}

/* helper from draft 5 */
static void h109_g5_restore_fpr(CPUState* ctx, u32 r, double ps0, double ps1) {
    ctx->fpr[r] = ps0;
    ctx->ps1[r] = (double)(float)ps1;
}

/** 80027FF4 PSO3_GetGlobal58B8_Thunk (48 instructions). Collects up to 255 entries of the global object's list
 *  (list at object + 0x1C, zero terminated) whose flag word (+0x14) shares a bit with `mask` (r4) and whose
 *  squared distance in X/Z to `pos` (r3) is within the entry's squared radius (+0x10). The hits are written,
 *  zero terminated, to the table at 0x80496B58; returns the first table entry. */
/* GetGlobal58B8_Thunk: entries of the global object's list */
#define HIT_TABLE G_COLL_CANDIDATES   /* output table of entry pointers, zero terminated */
enum { HIT_POS = 4, HIT_RADIUS = 0x10, HIT_FLAGS = 0x14, HIT_TABLE_MAX = 0x100 };   /* entry: vec3 position (x +4, z +0xC), squared radius, flag word */
void port_GetGlobal58B8_Thunk(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], mask = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    const u32 table = HIT_TABLE;                                  /* lis -0x7fb7; addi 0x6b58 */
    ctx->gpr[29] = pos; ctx->gpr[30] = mask; ctx->gpr[31] = 0;
    u32 list = guest_call(ctx, PSO3_GetGlobal58B8);                        /* PSO3_GetGlobal58B8 (lwz -0x58b8(r13)) */
    list = guest_call(ctx, PSO3_Object_GetAt1c, list);                      /* PSO3_Object_GetAt1c (+0x1C) */
    u32 out = table;
    u32 count = 0;
    /* collect the zero-terminated list entries that match the mask and are within their radius */
    for (;;) {
        const u32 ent = g_u32(ctx, list);
        list += 4;
        ctx->gpr[3] = list; ctx->gpr[4] = ent; ctx->gpr[5] = out;
        if (ent == 0) break;
        if ((g_u32(ctx, ent + HIT_FLAGS) & mask) == 0) continue;
        set_fpr(ctx, 1, g_f32(ctx, ent + HIT_POS + 8));
        set_fpr(ctx, 0, g_f32(ctx, pos + 8));
        set_fpr(ctx, 2, g_f32(ctx, ent + HIT_RADIUS));
        set_fpr(ctx, 3, (float)(ctx->fpr[1] - ctx->fpr[0]));
        set_fpr(ctx, 1, g_f32(ctx, ent + HIT_POS));
        set_fpr(ctx, 0, g_f32(ctx, pos));
        set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[2]));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[0]));
        set_fpr(ctx, 0, (float)(ctx->fpr[3] * ctx->fpr[3]));
        fmadds_to_fpr(ctx, 0, 1, 1, 0);
        if (!(ctx->fpr[0] < ctx->fpr[2] || ctx->fpr[0] == ctx->fpr[2])) continue;   /* fcmpo; cror eq,lt,eq; bne */
        count++;
        ctx->gpr[31] = count;
        if ((s32)count >= HIT_TABLE_MAX) break;
        g_w32(ctx, out, ent);
        out += 4;
    }
    g_w32(ctx, out, 0);
    ctx->gpr[0] = 0;
    ctx->gpr[3] = g_u32(ctx, table);
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

#define CSN_GROUND_RESULT (G_OS_LIS_LEFTOVER + 0x6F58u)   /* returned when there is ground below the object */
#define CSN_STUB_FP_ARG (0x803E0000u + 0x7378u)     /* argument of the empty stub Stub_Nop_FP */

/** 80028818 PSO3_csnVecterUnder (37 instructions). Returns the address 0x80496F58 when the object (arg r3, arg r4) has
 *  ground below it: GetGlobal58B8_Thunk(r3, r4) and the floor probe (against 0x80496B58) must both succeed, otherwise 0.
 *  The Stub_Nop calls are empty functions kept for call-order fidelity. */
void port_csnVecterUnder(CPUState* ctx) {
    const u32 arg_a = ctx->gpr[3], arg_b = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* the three empty stubs below are kept so the call order matches the original */
    ctx->gpr[29] = arg_a;
    ctx->gpr[30] = arg_b;
    guest_call(ctx, PSO3_Stub_Nop_FT);                       /* Stub_Nop_FT */
    guest_call(ctx, PSO3_Stub_Nop_FO);                       /* Stub_Nop_FO */
    guest_call(ctx, PSO3_Stub_Nop_FN, arg_a);                /* Stub_Nop_FN */
    u32 result = CSN_GROUND_RESULT;
    ctx->gpr[31] = result;
    /* ground exists only when both the global check and the floor probe succeed */
    if (guest_call(ctx, PSO3_GetGlobal58B8_Thunk, arg_a, arg_b) == 0) {
        result = 0;
    } else if (guest_call(ctx, PSO3_Collision_FloorProbe, arg_a, arg_b, HIT_TABLE) == 0) {
        result = 0;
    }
    ctx->gpr[31] = result;
    guest_call(ctx, PSO3_Stub_Nop_FP, CSN_STUB_FP_ARG); /* lis -0x7fc2; addi 0x7378 -> 0x803E7378, Stub_Nop_FP */
    ctx->gpr[3] = result;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80031C08 PSO3_Float_Ceil (9 instructions). Calls the C library ceil (0x8034BE90) on f1 and rounds the result to single. */
void port_Float_Ceil(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, SDK_atan);
    set_fpr(ctx, 1, (float)ctx->fpr[1]);                              /* frsp f1,f1 */
    port_frame_leave(ctx, 0x10);
}

/* TODragonfly fields */
enum { DFLY_STATE = 0xAC, DFLY_BOB_AMPLITUDE = 0xEC, DFLY_BOB_OFFSET = 0xF0, DFLY_PHASE_STEP = 0xF8, DFLY_PHASE = 0xFC };
enum { DFLY_STATE_IDLE = 0, DFLY_STATE_FLY_TO_POINT = 1, DFLY_STATE_PERCH = 2, DFLY_STATE_FLEE = 3 };

/** 800B4130 PSO3_TODragonfly_Update (52 instructions). Per-frame update of a dragonfly object (r3 = self): advances the
 *  phase at +0xFC by the step at +0xF8, sets the bob offset +0xF0 = amplitude(+0xEC) * sin(phase), then either calls the
 *  object's virtual method 14 (+0x38 of the vtable at +0x18) when the global state check says 1, or advances the wing
 *  animation and runs the state handler selected by the state at +0xAC (0 idle, 1 fly to point, 2 perch, 3 flee). */
void port_TODragonfly_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* phase += step */
    g_w32(ctx, self + DFLY_PHASE, g_u32(ctx, self + DFLY_PHASE) + g_u32(ctx, self + DFLY_PHASE_STEP));
    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + DFLY_PHASE));          /* Nj_Sin(phase) -> f1 */
    /* bob offset = amplitude * sin(phase) */
    {
        const double bob = (float)((double)g_f32(ctx, self + DFLY_BOB_AMPLITUDE) * ctx->fpr[1]);
        set_fpr(ctx, 0, bob);
        write_f32(ctx, self + DFLY_BOB_OFFSET, bob);
    }
    /* global state 1: only the vtable method; otherwise animate and run the state handler */
    if (guest_call(ctx, PSO3_Global5CF4_ActiveAndModeNot2or4) == 1) {
        const u32 vtable = g_u32(ctx, self + OBJ_VTABLE);
        const u32 method = g_u32(ctx, vtable + 0x38);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self);
    } else {
        guest_call(ctx, PSO3_TODragonfly_AdvanceWingAnim, self);                          /* AdvanceWingAnim */
        const s32 state = g_s32(ctx, self + DFLY_STATE);
        if (state == DFLY_STATE_IDLE) guest_call(ctx, PSO3_TODragonfly_State0_Idle, self);          /* State0_Idle */
        else if (state == DFLY_STATE_FLY_TO_POINT) guest_call(ctx, PSO3_TODragonfly_State1_FlyToPoint, self);     /* State1_FlyToPoint */
        else if (state == DFLY_STATE_PERCH) guest_call(ctx, PSO3_TODragonfly_State2_Perch, self);     /* State2_Perch */
        else if (state == DFLY_STATE_FLEE) guest_call(ctx, PSO3_TODragonfly_State3_FleeToPoint, self);     /* State3_FleeToPoint */
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TObjRain: a table of 32-byte drop records inside the object */
enum { RAIN_DROPS = 0x1C, RAIN_DROP_COUNT = 0x21C };
enum { RAIN_DROP_ACTIVE = 0, RAIN_DROP_POS = 4, RAIN_DROP_POS_Z = 8, RAIN_DROP_VELOCITY = 0x10, RAIN_DROP_Z_LIMIT = 0x1C, RAIN_DROP_STRIDE = 0x20 };

/** 800C0010 PSO3_TObjRain_UpdateDrops (37 instructions). Per-frame update of a rain object: every active drop (32-byte
 *  records from +0x1C, count at +0x21C) moves by its velocity (Nj_Vec3_Add of position += velocity); a drop whose new Z
 *  is below its limit (+0x1C of the record) is deactivated. When no drop is left the object is marked for deletion.
 *  Argument: r3 = rain object. */
void port_TObjRain_UpdateDrops(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self;
    ctx->gpr[30] = 0;                               /* drops still alive */
    ctx->gpr[28] = 0;                               /* drop index */
    ctx->gpr[29] = self + RAIN_DROPS;                     /* current drop record */
    ctx->gpr[31] = 0;
    while (ctx->gpr[28] < g_u32(ctx, self + RAIN_DROP_COUNT)) {
        const u32 drop = ctx->gpr[29];
        if (g_u32(ctx, drop + RAIN_DROP_ACTIVE) != 0) {
            guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, drop + RAIN_DROP_POS, drop + RAIN_DROP_VELOCITY);       /* PSO3_Nj_Vec3_Add: position += velocity */
            set_fpr(ctx, 1, g_f32(ctx, drop + RAIN_DROP_POS_Z));
            set_fpr(ctx, 0, g_f32(ctx, drop + RAIN_DROP_Z_LIMIT));
            if (ctx->fpr[1] < ctx->fpr[0]) g_w32(ctx, drop + RAIN_DROP_ACTIVE, 0);        /* below its limit: deactivate */
            else ctx->gpr[30]++;
        }
        ctx->gpr[29] += RAIN_DROP_STRIDE;
        ctx->gpr[28]++;
    }
    if (ctx->gpr[30] == 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800C0318 PSO3_TObjRain_Update (8 instructions). Per-frame update of the rain object: runs the drop update on it. */
void port_TObjRain_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TObjRain_UpdateDrops, self);                 /* PSO3_TObjRain_UpdateDrops(self) */
    port_frame_leave(ctx, 0x10);
}

enum { PADOBJ_STATE_WORD = 0x4C };   /* pad object: current pad-state bit word */

/** 800CA61C PSO3_Pad_IsPressedWithStickB (16 instructions). Returns 1 when the pad-state word at +0x4C of `self` has
 *  any bit in common with the mask PSO3_Pad_MaskWithStickB (0x800CA544) returns for `self`, else 0. */
void port_Pad_IsPressedWithStickB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* mask of the buttons that count for this object (stick B folded in) */
    const u32 mask = guest_call(ctx, PSO3_Pad_MaskWithStickB, self);
    ctx->gpr[3] = (g_u32(ctx, self + PADOBJ_STATE_WORD) & mask) != 0 ? 1 : 0;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum { BITSOBJ_WORD = 0x424 };   /* object word that enables the bit test (0 = disabled) */

/** 800D27E8 PSO3_Bits32_Test_Thunk15_Thunk (26 instructions). r3 = object; when the word at +0x424 is 0 returns 0,
 * otherwise runs the bit test 0x800D2B14(object, 0), ignores its result (every branch of the original's compare
 * chain leads to the same exit) and returns 0. */
void port_Bits32_Test_Thunk15_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, self + BITSOBJ_WORD) == 0) {
        ctx->gpr[3] = 0;
    } else {
        guest_call(ctx, PSO3_Bits32_Test_Thunk15, self, 0);
        ctx->gpr[3] = 0;                            /* every value of the 16-bit result gives 0 */
    }
    port_frame_leave(ctx, 0x10);
}

/* SE_PlayKeyed: 40 channel entries of 0x28 bytes at 0x804A8968 */
#define SE_CHANNEL_TABLE (0x804B0000u - 0x7698u)
enum { SE_CHANNEL_COUNT = 0x28, SE_CHANNEL_SIZE = 0x28 };
enum { SE_CH_KEY = 4, SE_CH_POS = 8, SE_CH_STATE = 0x18, SE_CH_VOLUME = 0x1A, SE_CH_SOUND = 0x1C };
enum { SE_CH_IN_USE = 0x400, SE_CH_FLAG_2000 = 0x2000, SE_CH_FLAGS_STARTED = 0x1600 };
#define SE_KEY_NONE 0x000F0000u   /* a key that is never played */

/** 80130424 PSO3_SE_PlayKeyed (121 instructions). Plays a sound effect identified by a key (r3 = key, r4 = sound,
 *  r5 = position pointer or 0, r6 = volume/pan word, r7 = flags). If a channel (40 entries of 0x28 bytes at 0x804A8968,
 *  flag 0x400 set) already holds the key it is re-kicked / re-played, otherwise a new sound is started with
 *  SE_PlayWithFlags and the channel's entry filled in. Stores the channel index in the global at r13-0x791C. Returns the
 *  channel index or -1. Host side effect: sound playback. */
void port_SE_PlayKeyed(CPUState* ctx) {
    const u32 key = ctx->gpr[3], sound = ctx->gpr[4], pos = ctx->gpr[5], vol = ctx->gpr[6], flags = ctx->gpr[7];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 table = SE_CHANNEL_TABLE;            /* lis -0x7fb5; addi -0x7698 -> 0x804A8968 */
    s32 chan = -1;
    ctx->gpr[26] = key; ctx->gpr[27] = sound; ctx->gpr[28] = pos; ctx->gpr[29] = vol; ctx->gpr[30] = flags;
    ctx->gpr[31] = (u32)-1;
    ctx->gpr[8] = (u32)-1;
    g_w32(ctx, G_SE_LAST_CHANNEL, (u32)-1);
    if (g_u32(ctx, G_SND_SYSTEM_ON) == 0) { ctx->gpr[3] = (u32)-1; goto out; }
    if (key == SE_KEY_NONE) { ctx->gpr[3] = (u32)-1; goto out; }        /* addis r0,r26,-0xf == 0 */
    for (s32 i = 0; i < SE_CHANNEL_COUNT; i++) {
        const u32 e = table + (u32)i * SE_CHANNEL_SIZE;
        if ((g_u32(ctx, e) & SE_CH_IN_USE) && g_u32(ctx, e + SE_CH_KEY) == key) { chan = i; break; }
    }
    ctx->gpr[31] = (u32)chan;
    if (chan >= 0) {
        const u32 e = table + (u32)chan * SE_CHANNEL_SIZE;
        u32 ok;
        if (pos != 0) ok = guest_call(ctx, PSO3_DistXZSqToSqrt_Thunk, pos, g_u32(ctx, e));        /* DistXZSqToSqrt_Thunk */
        else ok = guest_call(ctx, PSO3_SE_ChannelKick, (u32)chan, 1);                       /* SE_ChannelKick */
        g_w32(ctx, G_SE_LAST_CHANNEL, (u32)chan);
        if (ok != 0) {
            g_w32(ctx, e + SE_CH_POS, pos);
            g_w16(ctx, e + SE_CH_VOLUME, vol);
            g_w16(ctx, e + SE_CH_STATE, 5);
            const u32 r4 = g_u32(ctx, e + SE_CH_SOUND), r5 = g_u32(ctx, e + SE_CH_POS);
            const u32 r6 = (u32)g_s16(ctx, e + SE_CH_VOLUME);
            chan = (s32)guest_call(ctx, PSO3_SE_PlayWithFlags, key, r4, r5, r6, flags);       /* SE_PlayWithFlags */
            ctx->gpr[31] = (u32)chan;
        }
        ctx->gpr[3] = (u32)chan;
        goto out;
    }
    if (guest_call(ctx, PSO3_DistXZSqToSqrt_Thunk, pos, flags) == 0) { ctx->gpr[3] = (u32)chan; goto out; }
    chan = (s32)guest_call(ctx, PSO3_SE_PlayWithFlags, key, sound, pos, vol, flags);          /* SE_PlayWithFlags */
    ctx->gpr[31] = (u32)chan;
    g_w32(ctx, G_SE_LAST_CHANNEL, (u32)chan);
    if (chan < 0) { ctx->gpr[3] = (u32)-1; goto out; }
    {
        const u32 e = table + (u32)chan * SE_CHANNEL_SIZE;
        u32 word = g_u32(ctx, e) & g_u32(ctx, GUEST_R2 - 0x6560);   /* clear the flags in the mask word */
        g_w32(ctx, e, word);
        if (flags & 1) g_w32(ctx, e, g_u32(ctx, e) | SE_CH_FLAG_2000);
        g_w32(ctx, e + SE_CH_POS, pos);
        g_w16(ctx, e + SE_CH_VOLUME, vol);
        g_w32(ctx, e + SE_CH_KEY, key);
        g_w32(ctx, e + SE_CH_SOUND, sound);
        g_w16(ctx, e + SE_CH_STATE, 5);
        g_w32(ctx, e, g_u32(ctx, e) | SE_CH_FLAGS_STARTED);
    }
    ctx->gpr[3] = (u32)chan;
out:
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

enum { BATTLE_PLAYER_COUNT = 4 };

/** 8014DF58 PSO3_Battle_GetParticipatingPlayerObj2 (40 instructions). Finds the player slot (0..3) whose object is
 *  active, not "participating" (IsPlayerParticipating == 0) and whose virtual method 0x44 returns the argument. The
 *  first match is skipped (counter starts at 0), the second match's slot is returned; 0xFFFF when there is none. */
void port_Battle_GetParticipatingPlayerObj2(CPUState* ctx) {
    const u32 wanted = ctx->gpr[3];                     /* r28: value compared with the virtual call's result */
    port_frame_enter(ctx, 0x20);
    s32 matches = 0;                                    /* r30 */
    u32 result = 0xFFFFu;                               /* lis r3,1; addi r3,r3,-1 when nothing matched */
    for (s32 slot = 0; slot < BATTLE_PLAYER_COUNT; slot++) {              /* r31 */
        if (guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, (u32)slot) == 0) continue;
        const u32 obj = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, (u32)slot);
        if (obj == 0) continue;
        if (guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, obj) != 0) continue;           /* PSO3_Battle_IsPlayerParticipating(obj) */
        const u32 method = g_u32(ctx, g_u32(ctx, obj + 8) + 0x44);      /* vtable slot 0x44 */
        ctx->gpr[12] = method; ctx->ctr = method;
        const u32 value = guest_call(ctx, method, obj);
        if ((s32)wanted != (s32)value) continue;
        if (matches >= 1) { result = (u32)slot; break; }
        matches++;
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/** 8014E004 PSO3_Battle_GetActivePlayerObj (36 instructions). Like 8014DF58 but the first match wins: the slot (0..3)
 *  of the first active, non-participating player whose virtual method 0x44 returns the argument; 0xFFFF if none. */
void port_Battle_GetActivePlayerObj(CPUState* ctx) {
    const u32 wanted = ctx->gpr[3];                     /* r29 */
    port_frame_enter(ctx, 0x20);
    u32 result = 0xFFFFu;                               /* lis r3,1; addi r3,r3,-1 */
    for (s32 slot = 0; slot < BATTLE_PLAYER_COUNT; slot++) {              /* r31 */
        if (guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, (u32)slot) == 0) continue;
        const u32 obj = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, (u32)slot);
        if (obj == 0) continue;
        if (guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, obj) != 0) continue;           /* PSO3_Battle_IsPlayerParticipating(obj) */
        const u32 method = g_u32(ctx, g_u32(ctx, obj + 8) + 0x44);      /* vtable slot 0x44 */
        ctx->gpr[12] = method; ctx->ctr = method;
        const u32 value = guest_call(ctx, method, obj);
        if ((s32)wanted != (s32)value) continue;
        result = (u32)slot;
        break;
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/** 801B3D80 PSO3_Thunk_801960f0 (8 instructions). Thunk: tail-style call of TEffIndirectCtrl_CreateAndSetup (r3 passed
 *  through); returns its result. */
void port_Thunk_801960f0(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* forward the argument; the callee leaves its result in r3 */
    guest_call(ctx, PSO3_TEffIndirectCtrl_CreateAndSetup, arg);
    port_frame_leave(ctx, 0x10);
}

enum { FADEARR_COUNT = 0xB0 };   /* the global object holds a 32-entry array from +0x30; its element count is at +0xB0 */

/** 801D6FF0 PSO3_TableB0_EnsureInitAndSet (19 instructions). Pushes the value in r3 onto the 32-entry array held by the
 *  global object at r13-0x4958 (count at +0xB0, entries from +0x30); the array is first initialised (32 x -1, count 0)
 *  when its count is 0. Argument: r3 = value to push. */
void port_TableB0_EnsureInitAndSet(CPUState* ctx) {
    const u32 value = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = value;
    /* an empty array (count 0) is initialised first: 32 entries of -1 */
    ctx->gpr[4] = g_u32(ctx, G_GAME_MAG_FADE_STATE);
    if (g_u32(ctx, ctx->gpr[4] + FADEARR_COUNT) == 0)
        guest_call(ctx, PSO3_Array30_Init32xMinus1, ctx->gpr[4]);
    /* then push the value */
    ctx->gpr[3] = g_u32(ctx, G_GAME_MAG_FADE_STATE);
    guest_call(ctx, PSO3_Array_Push30, ctx->gpr[3], value);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* Pending-packet table of PSO3_PendingPackets_CheckTimeouts: four parallel 64-entry word arrays at 0x804D5D88. */
#define H109_G4_PKT_IDS   G_H109_G4_PKT_IDS               /* lis -0x7fb3; addi 0x5d88: packet id */
#define H109_G4_PKT_CODES (H109_G4_PKT_IDS + 0x100) /* result code reported to the listeners */
#define H109_G4_PKT_ARGS  (H109_G4_PKT_IDS + 0x200) /* second value; 0 = still waiting */
#define H109_G4_PKT_AGES  (H109_G4_PKT_IDS + 0x300) /* frames waited */

/* Removes every id equal to the word at id_addr from the object's id list (ids from +0x84, count at +0x104, signed).
 * Compacts in place, reading the compare word from memory every time (it may sit inside the list). Returns kept * 4
 * (the value the original leaves in r3). */

enum { TOBJ_VTABLE = 0x18, TOBJ_VF12 = 0x30, TOBJ_VF13 = 0x34 };   /* TObject: vtable pointer; virtual method 12 / 13 offsets */

/** 801DD254 PSO3_TObject_CallVf12 (12 instructions). Calls the virtual method 0x30 of the vtable found at inner+0x18,
 *  where inner = *self; the remaining argument registers are passed through unchanged. Returns the method's r3. */
void port_TObject_CallVf12(CPUState* ctx) {
    const u32 a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    port_frame_enter(ctx, 0x10);
    const u32 inner = g_u32(ctx, ctx->gpr[3]);          /* lwz r3,0(r3) */
    /* virtual call: method = vtable[0x30] of inner; r3..r6 = (inner, a4, a5, a6) */
    const u32 method = g_u32(ctx, g_u32(ctx, inner + TOBJ_VTABLE) + TOBJ_VF12);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, inner, a4, a5, a6);
    port_frame_leave(ctx, 0x10);
}

/** 801DD284 PSO3_TObject_CallVf13 (12 instructions). Calls virtual method 14 (vtable +0x34) of the object that r3 points
 *  to (obj = *(r3), vtable = *(obj+0x18)) with obj as argument; returns its result. */
void port_TObject_CallVf13(CPUState* ctx) {
    const u32 holder = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the holder points at the object; call its virtual method 13 with the object */
    const u32 obj = g_u32(ctx, holder);
    const u32 method = g_u32(ctx, g_u32(ctx, obj + TOBJ_VTABLE) + TOBJ_VF13);
    ctx->gpr[3] = obj;
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, obj);
    port_frame_leave(ctx, 0x10);
}

/** 801DD2B4 PSO3_ObjRef_GetA8 (9 instructions). r3 = reference; returns PSO3_Obj_GetA8(*reference). */
void port_ObjRef_GetA8(CPUState* ctx) {
    const u32 ref = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* dereference the reference and return Obj_GetA8 of the object (result stays in r3) */
    guest_call(ctx, PSO3_Obj_GetA8, g_u32(ctx, ref));
    port_frame_leave(ctx, 0x10);
}

/* the epilogue's psq_l / lfd of a callee-saved FPR: ps0 comes back exact, ps1 through a single */

enum { NOOP_CHILDREN = 0x1C, NOOP_CHILD_COUNT = 0x20, NOOP_CHILD_VTABLE = 0x0C, NOOP_CHILD_VF9 = 0x24 };   /* 32 child pointers from +0x1C; child vtable at +0xC, method at +0x24 */

/** 801DF174 PSO3_Stub_NoOp_Thunk (30 instructions). For each of the 32 child pointers at self + 0x1C (stride 4) that
 *  is non-null, calls vtable method +0x24 of the child with (child, arg4, arg5), then the empty stub 0x801E58C8. */
void port_Stub_NoOp_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self; ctx->gpr[28] = arg4; ctx->gpr[29] = arg5;
    guest_call(ctx, PSO3_Stub_NoOp);
    for (u32 i = 0; i < NOOP_CHILD_COUNT; i++) {
        ctx->gpr[30] = i; ctx->gpr[31] = i * 4;
        const u32 child = g_u32(ctx, self + NOOP_CHILDREN + i * 4);
        ctx->gpr[3] = child;
        if (child == 0) continue;                   /* empty slot */
        /* virtual call on the child: (child, arg4, arg5) */
        const u32 method = g_u32(ctx, g_u32(ctx, child + NOOP_CHILD_VTABLE) + NOOP_CHILD_VF9);
        ctx->gpr[12] = method; ctx->ctr = method;
        ctx->gpr[3] = guest_call(ctx, method, child, arg4, arg5);
        guest_call(ctx, PSO3_Stub_NoOp, ctx->gpr[3]);
    }
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* DistAndAngle */
#define DIST_MIN_LENGTH CONST_POOL_BELOW(0x4850)   /* f32 0.1: shorter vectors have no direction */
#define DIST_F32_ZERO CONST_POOL_BELOW(0x4868)     /* f32 0.0 */
#define DIST_ANGLE_SCALE (0x80410000u + 0x49F8u)   /* f64 10430.378: 65536 / 2pi, 16-bit angle units per radian */

/** 801E1334 PSO3_DistAndAngle (37 instructions). r3 = vector (x at +0, z at +8), r4 = out s32 angle,
 * r5 = out float distance. Distance = length of the vector; when it is below the constant at r2-0x4850 the angle is 0
 * and the distance the constant at r2-0x4868; otherwise angle = (s32)(constant at 0x804149F8 * atan2f(x, z)) and the
 * distance is the length. */
void port_DistAndAngle(CPUState* ctx) {
    const u32 vec = ctx->gpr[3], out_angle = ctx->gpr[4], out_dist = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const double s0 = ctx->fpr[31], s1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, sp + 0x20, 31);
    ctx->gpr[29] = vec;
    ctx->gpr[30] = out_angle;
    ctx->gpr[31] = out_dist;
    guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, vec);
    const double length = ctx->fpr[1];                              /* f31 */
    ctx->fpr[31] = length;
    if (length < (double)g_f32(ctx, DIST_MIN_LENGTH)) {
        write_f32(ctx, out_dist, g_f32(ctx, DIST_F32_ZERO));
        g_w32(ctx, out_angle, 0);
    } else {
        set_fpr(ctx, 1, g_f32(ctx, vec));
        set_fpr(ctx, 2, g_f32(ctx, vec + 8));
        guest_call(ctx, PSO3_atan2f_8001594C);                               /* PSO3_atan2f(x, z) */
        ctx->gpr[3] = 0x80410000u;                                  /* lis r3, -0x7fbf */
        const double scaled = read_f64(ctx, DIST_ANGLE_SCALE) * ctx->fpr[1];   /* fmul (double) */
        u64 bits = 0;
        if (!ppc_fctiw(ctx, scaled, true, &bits)) bits = 0;         /* CHECK: fctiwz result bits when ppc_fctiw reports invalid */
        g_w32(ctx, sp + 8, (u32)(bits >> 32));
        g_w32(ctx, sp + 0xC, (u32)bits);
        g_w32(ctx, out_angle, g_u32(ctx, sp + 0xC));
        write_f32(ctx, out_dist, length);
    }
    h109_g5_restore_fpr(ctx, 31, s0, s1);
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

#define VELOCITY_CONSTANT_VEC G_VELOCITY_CONSTANT_VEC   /* vec3 (0.0, 0.0, -1.5) */

/** 801E196C PSO3_TVelocityConstant_GetConstantVector (11 instructions). r5 = out vector; copies the constant vector at
 * 0x8046D34C into it. */
void port_TVelocityConstant_GetConstantVector(CPUState* ctx) {
    const u32 out = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    /* copy the constant vector into the output */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, out, VELOCITY_CONSTANT_VEC);
    port_frame_leave(ctx, 0x10);
}

/* TWaveEmitter */
enum { WAVE_POS = 4, WAVE_AGE = 0x10, WAVE_RING_RADIUS = 0x14, WAVE_RING_WIDTH = 0x18, WAVE_FADE_IN_AGE = 0x1E };
#define WAVE_F32_ZERO CONST_POOL_BELOW(0x4868)                  /* f32 0.0 */
#define WAVE_F32_180 CONST_POOL_BELOW(0x483C)                   /* f32 180.0 */
#define WAVE_F32_ANGLE_UNITS_PER_DEG CONST_POOL_BELOW(0x4840)   /* f32 182.0444: 65536 / 360 */
#define WAVE_F32_360 CONST_POOL_BELOW(0x4838)                   /* f32 360.0 */
#define WAVE_F32_ONE CONST_POOL_BELOW(0x4870)                   /* f32 1.0 */
#define WAVE_F32_HALF CONST_POOL_BELOW(0x4858)                  /* f32 0.5 */
#define WAVE_F32_FADE_FRAMES CONST_POOL_BELOW(0x4834)           /* f32 30.0: a young wave fades in over this many frames */
#define WAVE_F32_FOUR SMALL_DATA(-0x70D0)                       /* f32 4.0 (r13-0x70D0) */
#define WAVE_F32_TENTH SMALL_DATA(-0x70D4)                      /* f32 0.1 (r13-0x70D4) */

/** 801E1B4C PSO3_TWaveEmitter_CalcWaveOffset (102 instructions). r3 = emitter (position +4, ring radius +0x14, ring
 * width +0x18, age +0x10), r4 = point, r5 = out vector. For a point inside the wave ring writes the offset
 * (point - emitter position) rescaled to a length of sin(...)*sin(...) wave height, otherwise a zero vector. */
void port_TWaveEmitter_CalcWaveOffset(CPUState* ctx) {
    const u32 emitter = ctx->gpr[3], point = ctx->gpr[4], out = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const double s31_0 = ctx->fpr[31], s31_1 = ctx->ps1[31], s30_0 = ctx->fpr[30], s30_1 = ctx->ps1[30];
    const u32 sp = port_frame_enter(ctx, 0x50);
    port_save_fpr(ctx, sp + 0x40, 31);
    port_save_fpr(ctx, sp + 0x30, 30);
    ctx->gpr[29] = emitter;
    ctx->gpr[30] = point;
    ctx->gpr[31] = out;
    guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, point, emitter + WAVE_POS);
    const double ring_radius = g_f32(ctx, emitter + WAVE_RING_RADIUS);
    double f1 = (float)(ctx->fpr[1] - ring_radius);                  /* fsubs: distance past the ring radius */
    ctx->fpr[1] = ctx->ps1[1] = f1;
    const double zero = g_f32(ctx, WAVE_F32_ZERO);
    if (!(f1 > zero) || !(f1 < (double)g_f32(ctx, emitter + WAVE_RING_WIDTH))) {
        write_f32(ctx, out, zero);
        write_f32(ctx, out + 4, zero);
        write_f32(ctx, out + 8, zero);
    } else {
        double f30 = (float)(f1 / (double)g_f32(ctx, emitter + WAVE_RING_WIDTH));   /* fdivs */
        ctx->fpr[30] = f30;
        double f0 = (float)((double)g_f32(ctx, WAVE_F32_180) * f30);
        f0 = (float)((double)g_f32(ctx, WAVE_F32_ANGLE_UNITS_PER_DEG) * f0);
        u64 bits = 0;
        if (!ppc_fctiw(ctx, f0, true, &bits)) bits = 0;              /* CHECK: fctiwz result bits when ppc_fctiw reports invalid */
        g_w32(ctx, sp + 8, (u32)(bits >> 32));
        g_w32(ctx, sp + 0xC, (u32)bits);
        guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, sp + 0xC));
        double f31 = ctx->fpr[1];
        ctx->fpr[31] = f31;
        f0 = g_f32(ctx, WAVE_F32_FOUR);
        f1 = (float)((double)g_f32(ctx, WAVE_F32_360) * f30);
        f0 = (float)(f1 * f0);
        f0 = (float)((double)g_f32(ctx, WAVE_F32_ANGLE_UNITS_PER_DEG) * f0);
        if (!ppc_fctiw(ctx, f0, true, &bits)) bits = 0;              /* CHECK: fctiwz result bits when ppc_fctiw reports invalid */
        g_w32(ctx, sp + 0x10, (u32)(bits >> 32));
        g_w32(ctx, sp + 0x14, (u32)bits);
        guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, sp + 0x14));
        const double c_base = g_f32(ctx, WAVE_F32_ONE);
        const double f3 = g_f32(ctx, WAVE_F32_TENTH);
        f1 = (float)(c_base + ctx->fpr[1]);
        const double f2 = g_f32(ctx, WAVE_F32_HALF);
        const u32 age = g_u32(ctx, emitter + WAVE_AGE);
        f0 = (float)(c_base - f3);
        f1 = (float)(f2 * f1);
        {
            double fused;
            if (ppc_fma(ctx, f1, f3, f0, true, false, false, &fused)) f0 = fused;   /* fmadds f0, f1, f3, f0 */
        }
        f31 = (float)(f31 * f0);
        if ((s32)age < WAVE_FADE_IN_AGE) {                                      /* young wave: fade in over 30 frames */
            g_w32(ctx, sp + 0x1C, age ^ 0x80000000u);               /* xoris r3, r0, 0x8000 */
            g_w32(ctx, sp + 0x18, 0x43300000u);
            const double bias = read_f64(ctx, 0x80410000u + 0x49F0u);  /* lis -0x7fbf; lfd 0x49f0 */
            f0 = g_f32(ctx, WAVE_F32_FADE_FRAMES);
            f1 = (float)(read_f64(ctx, sp + 0x18) - bias);
            f0 = (float)(f1 / f0);
            f31 = (float)(f31 * f0);
        }
        ctx->fpr[31] = f31;
        write_f32(ctx, out, (float)((double)g_f32(ctx, point) - (double)g_f32(ctx, emitter + WAVE_POS)));
        write_f32(ctx, out + 4, (float)((double)g_f32(ctx, point + 4) - (double)g_f32(ctx, emitter + WAVE_POS + 4)));
        write_f32(ctx, out + 8, (float)((double)g_f32(ctx, point + 8) - (double)g_f32(ctx, emitter + WAVE_POS + 8)));
        guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, out);
        f31 = (float)(f31 / ctx->fpr[1]);
        ctx->fpr[31] = f31;
        write_f32(ctx, out, (float)((double)g_f32(ctx, out) * f31));
        write_f32(ctx, out + 4, (float)((double)g_f32(ctx, out + 4) * f31));
        write_f32(ctx, out + 8, (float)((double)g_f32(ctx, out + 8) * f31));
    }
    h109_g5_restore_fpr(ctx, 31, s31_0, s31_1);
    h109_g5_restore_fpr(ctx, 30, s30_0, s30_1);
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x50);
}

/** 801E27E8 PSO3_CardReq_ExecAction_UpdateHandCardFlags (538 instructions). Updates the flag word (+0xC) of a
 *  card/action record after a card request. Arguments: r3 = mode, r4 = actor, r5 = player index, r6..r8 = values kept
 *  at sp+0x18/0x1C/0x20, r9 = compared card id, r10 = battle base (player stride 0x175C), stack: list pointer + count
 *  (mode 5), record (+0x10), r20 value, card list (+0x18), rule controller (+0x1C). Flags: 1 = usable, 2 = card already
 *  matches, 4 = pending. Calls the rule probes (ActionCtx setup, playable, affordability) in the original order. */
void port_CardReq_ExecAction_UpdateHandCardFlags(CPUState* ctx) {
    u32 saved[18];
    const u32 caller_sp = ctx->gpr[1];
    for (int i = 0; i < 18; i++) saved[i] = ctx->gpr[14 + i];
    const u32 sp = port_frame_enter(ctx, 0x270);
    h109_g1_UpdateHandCardFlags(ctx, sp, caller_sp);
    for (int i = 0; i < 18; i++) ctx->gpr[14 + i] = saved[i];
    port_frame_leave(ctx, 0x270);
}

#define REC64_UNSET 0xFFFF   /* halfword value of an unset entry */
enum { REC64_TABLE_A = 8, REC64_COUNT_A = 0x24, REC64_TABLE_B = 0x50, REC64_COUNT_B = 9, REC64_LAST = 0x62 };   /* 0x64-byte record layout */

/** 801E50D4 PSO3_Record64_InitMinus1 (23 instructions). Initialises a 0x64-byte record: halfwords at +0, +4, +6, +8..+0x4E,
 *  +0x50..+0x60 and +0x62 become -1, the bytes at +2 and +3 become 0. Returns the record (r3 untouched). */
void port_Record64_InitMinus1(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    /* head: halfwords -1, bytes 0 */
    g_w16(ctx, rec + 0, REC64_UNSET);
    g_w8(ctx, rec + 2, 0);
    g_w8(ctx, rec + 3, 0);
    g_w16(ctx, rec + 4, REC64_UNSET);
    g_w16(ctx, rec + 6, REC64_UNSET);
    /* the two halfword tables, then the last halfword */
    for (u32 i = 0; i < REC64_COUNT_A; i++) g_w16(ctx, rec + REC64_TABLE_A + i * 2, REC64_UNSET);
    g_w16(ctx, rec + REC64_LAST, REC64_UNSET);
    for (u32 i = 0; i < REC64_COUNT_B; i++) g_w16(ctx, rec + REC64_TABLE_B + i * 2, REC64_UNSET);
}

enum { PKTNODE_VTABLE = 8, PKTNODE_NEXT = 0x10, PKTVT_ON_REPLY = 0x28 };   /* listener node: vtable, next node; vtable method called on a reply */
enum { PKT_MANAGER_MAX_AGE = 0x708, PKT_TABLE_MAX_AGE = 0x1C20 };   /* frames before a waited-on id / a table entry is dropped */
#define PKT_TABLE_COUNT G_COUNT        /* number of entries in the global pending table */
#define PKT_MSG_ID_TIMEOUT G_PKT_MSG_ID_TIMEOUT             /* "TimeoutPacketID:%d" */
#define PKT_MSG_ID_CHECKED G_PKT_MSG_ID_CHECKED             /* "CheckedPacketID:%dType:%d" */
#define PKT_MSG_RECV_TIMEOUT G_PKT_MSG_RECV_TIMEOUT           /* "TimeOutRecvPacketID:%dType:%d" */

/** 801EAF54 PSO3_PendingPackets_CheckTimeouts (179 instructions). Called with r3 = packet manager object.
 *  Pass 1: every id the manager waits on (+0x84, count +0x104) has an age at +0xC4; below 0x708 it is incremented,
 *  above it the id is logged (OSReport) and dropped from the list.
 *  Pass 2: walks the global pending table (entry count at r13-0x48F0): an entry whose id is in the manager's list
 *  and whose second value is 0 has been answered: listeners are told (vtable +0x28 of the node chain at +0x10), cheat
 *  message 0x33 may be shown, the id is dropped from the list. Other entries age (+1); those older than 0x1C20 are logged
 *  and discarded, the rest are compacted to the front of the table. The new entry count is stored back. */
void port_PendingPackets_CheckTimeouts(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 old[10];
    for (int i = 0; i < 10; i++) old[i] = ctx->gpr[22 + i];
    port_frame_enter(ctx, 0x30);
    ctx->gpr[26] = self;
    ctx->gpr[31] = H109_G4_PKT_IDS;

    /* pass 1: expire ids that waited too long */
    ctx->gpr[23] = 0;                               /* index */
    ctx->gpr[24] = 0;                               /* index * 4 */
    while ((s32)ctx->gpr[23] < g_s32(ctx, self + PKTMGR_COUNT)) {
        const u32 entry = self + ctx->gpr[24];
        ctx->gpr[25] = entry;
        const s32 age = g_s32(ctx, entry + PKTMGR_AGES);
        ctx->gpr[3] = (u32)age;
        if (age > PKT_MANAGER_MAX_AGE) {
            ctx->cr &= ~0x02000000u;
            guest_call(ctx, SDK_OSReport, PKT_MSG_ID_TIMEOUT, g_u32(ctx, entry + PKTMGR_IDS));
            ctx->gpr[3] = h109_g4_DropId(ctx, self, entry + PKTMGR_IDS);
        } else {
            g_w32(ctx, entry + PKTMGR_AGES, (u32)age + 1);
        }
        ctx->gpr[23]++;
        ctx->gpr[24] += 4;
    }

    /* pass 2: the global pending table */
    ctx->gpr[30] = H109_G4_PKT_IDS;
    ctx->gpr[29] = H109_G4_PKT_ARGS;
    ctx->gpr[27] = 0;                               /* table index */
    ctx->gpr[24] = 0;                               /* index * 4 */
    ctx->gpr[28] = 0;                               /* entries kept */
    ctx->gpr[25] = 0;                               /* output offset (kept * 4) */
    while ((s32)ctx->gpr[27] < g_s32(ctx, PKT_TABLE_COUNT)) {
        const u32 k4 = ctx->gpr[24];
        const u32 id_addr = H109_G4_PKT_IDS + k4, code_addr = H109_G4_PKT_CODES + k4;
        const u32 arg_addr = H109_G4_PKT_ARGS + k4, age_addr = H109_G4_PKT_AGES + k4;

        /* is the entry's id still in the manager's list with a zero second value? */
        int found = 0;
        const s32 count = g_s32(ctx, self + PKTMGR_COUNT);
        for (s32 n = 0; n < count; n++) {
            if (g_u32(ctx, self + PKTMGR_IDS + (u32)n * 4) == g_u32(ctx, id_addr) && g_u32(ctx, arg_addr) == 0) { found = 1; break; }
        }

        if (found) {
            ctx->gpr[23] = H109_G4_PKT_CODES;
            const s32 code = g_s32(ctx, code_addr);
            /* a positive code or one of the cheat codes -0x80..-0x5D counts as a reply and may show cheat message 0x33 */
            if (code > 0 || (code >= -0x80 && code < -0x5C)) {
                g_w32(ctx, self + PKTMGR_REPLIES, g_u32(ctx, self + PKTMGR_REPLIES) + 1);
                const u32 game = guest_call(ctx, PSO3_Obj_Get61A0_80158288, self);
                if (game != 0) {
                    const s32 code2 = g_s32(ctx, code_addr);
                    if (code2 >= -0x80 && code2 < -0x5C) {
                        const u32 obj = guest_call(ctx, PSO3_Obj_Get61A0_80158288, self);
                        guest_call(ctx, PSO3_TCGame_SetCheatMessage33, obj, g_u32(ctx, code_addr), 1);
                    } else {
                        const u32 obj = guest_call(ctx, PSO3_Obj_Get61A0_80158288, self);
                        guest_call(ctx, PSO3_TCGame_SetCheatMessage33, obj, 0xFFFFFF81u /* -0x7f */, 1);
                    }
                }
            }
            /* tell every listener in the chain starting at +0x10 */
            ctx->gpr[22] = g_u32(ctx, self + PKTMGR_LISTENERS);
            while (ctx->gpr[22] != 0) {
                const u32 node = ctx->gpr[22];
                const u32 a = g_u32(ctx, id_addr), b = g_u32(ctx, code_addr);
                const u32 method = g_u32(ctx, g_u32(ctx, node + PKTNODE_VTABLE) + PKTVT_ON_REPLY);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, node, a, b);
                ctx->gpr[22] = g_u32(ctx, node + PKTNODE_NEXT);
            }
            ctx->cr &= ~0x02000000u;
            guest_call(ctx, SDK_OSReport, PKT_MSG_ID_CHECKED, g_u32(ctx, id_addr), g_u32(ctx, arg_addr));
            ctx->gpr[3] = h109_g4_DropId(ctx, self, id_addr);
        } else {
            const s32 age = g_s32(ctx, age_addr);
            ctx->gpr[3] = (u32)age;
            if (age > PKT_TABLE_MAX_AGE) {
                ctx->cr &= ~0x02000000u;
                guest_call(ctx, SDK_OSReport, PKT_MSG_RECV_TIMEOUT, g_u32(ctx, id_addr), g_u32(ctx, arg_addr));
            } else {
                const u32 code = g_u32(ctx, code_addr), id = g_u32(ctx, id_addr), arg = g_u32(ctx, arg_addr);
                const u32 out = ctx->gpr[25];
                ctx->gpr[28]++;
                g_w32(ctx, H109_G4_PKT_IDS + out, id);
                g_w32(ctx, H109_G4_PKT_CODES + out, code);
                g_w32(ctx, H109_G4_PKT_ARGS + out, arg);
                g_w32(ctx, H109_G4_PKT_AGES + out, (u32)age + 1);
                ctx->gpr[25] += 4;
                ctx->gpr[3] = H109_G4_PKT_ARGS;
            }
        }
        ctx->gpr[27]++;
        ctx->gpr[24] += 4;
    }
    g_w32(ctx, PKT_TABLE_COUNT, ctx->gpr[28]);
    for (int i = 0; i < 10; i++) ctx->gpr[22 + i] = old[i];
    port_frame_leave(ctx, 0x30);
}

/** 801ECA6C PSO3_BattlePlayer_SyncStateRecords (259 instructions). Rebuilds the per-player / per-slot card state
 *  records (4 players x 16 slots, player stride 0x175C, slot stride 0x4C, base +0x250) of a battle-player list node,
 *  then notifies every node of the list (vtable +0x30 per slot record, +0x38 per player block at +0x220). When the
 *  node is the last list entry of kind 2 and has no 0x21C owner, only the "dirty" bit 0x10 of each slot's flags is
 *  cleared and the last node is notified. */
void port_BattlePlayer_SyncStateRecords(CPUState* ctx) {
    enum { NEXT = 0x10, PLAYER_STRIDE = 0x175C, SLOT_STRIDE = 0x4C, SLOT_BASE = 0x250, BLOCK_BASE = 0x220 };
    enum { NODE_VTABLE = 8, VT_NOTIFY_SLOT = 0x30, VT_NOTIFY_PLAYER = 0x38 };                   /* list node: vtable, per-slot / per-player notification */
    enum { SLOT_REC_PLAYER = 0, SLOT_REC_SLOT = 1, SLOT_REC_KIND = 2, SLOT_FLAGS_OFF = SLOT_BASE + 0xC, SLOT_DIRTY = 0x10 };   /* slot record fields */
    enum { BLOCK_CARDSTATES = 0x710, BLOCK_ACTIONS = 0x1010, BLOCK_ASSIST_SLOTS = 0x1424 };      /* per-player block tables */
    const u32 self = ctx->gpr[3];
    u32 old[32];
    for (unsigned r = 20; r < 32; r++) old[r] = ctx->gpr[r];
    port_frame_enter(ctx, 0x40);
    /* find the end of the node chain; with no 0x21C owner and this being the last kind-2 node only the dirty bits are cleared */
    ctx->gpr[23] = self;
    u32 last = self;                                                /* r21: end of the NEXT chain */
    while (g_u32(ctx, last + NEXT) != 0) last = g_u32(ctx, last + NEXT);
    ctx->gpr[21] = last;
    bool lastOnly = false;
    if (guest_call(ctx, PSO3_Object_Get21c, self) == 0 && last != 0) {
        if (last == guest_call(ctx, PSO3_List_FindLastKind2_801E58CC, self)) lastOnly = true;
    }
    if (!lastOnly) {
        /* full rebuild: reset every slot record, then refill them from the source player data */
        guest_call(ctx, PSO3_BattlePlayer_Set21C, self, 0);
        for (u32 p = 0; p < 4; p++)
            for (u32 s = 0; s < 0x10; s++)
                guest_call(ctx, PSO3_CardSlotState_Init_801DEAC0, self + p * PLAYER_STRIDE + s * SLOT_STRIDE + SLOT_BASE);   /* CardSlotState_Init */
        for (u32 pl = 0; pl < 4; pl++) {
            ctx->gpr[30] = pl;
            const u32 block = self + pl * PLAYER_STRIDE;            /* r31 */
            u32 src = 0;                                            /* r27 */
            if (guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, pl) != 0)
                src = guest_call(ctx, PSO3_Battle_GetPlayerSub8C, (u32)(s32)(s16)pl);
            ctx->gpr[27] = src; ctx->gpr[31] = block;
            for (s32 slot = 0; slot < 0x10; slot++) {
                const u32 srcOff = (u32)slot * 0x10;                /* r21 */
                const u32 rec = block + (u32)slot * SLOT_STRIDE + SLOT_BASE;   /* r26 */
                s32 idx = -1;                                       /* r28: index into the 0x100-byte / 0x74-byte tables */
                if (slot == 0) idx = 0;
                else if (slot >= 7 && slot < 0xF) idx = slot - 6;
                if (src == 0) continue;
                if (slot >= 7 && slot < 0xF && (g_u32(ctx, src + srcOff + 4) & 2) != 0) continue;
                if ((g_u32(ctx, src + 4) & 2) != 0 && slot >= 1 && slot < 7) continue;
                g_w8(ctx, rec + SLOT_REC_SLOT, (u32)slot);
                u32 cardState = 0, actions = 0;                     /* r25, r24 */
                g_w8(ctx, rec + SLOT_REC_PLAYER, pl);
                if (idx >= 0) {
                    cardState = guest_call(ctx, PSO3_BattleSlot_GetSub1e4, (u32)(s32)(s16)pl);
                    actions = guest_call(ctx, PSO3_BattleSlot_GetSubAe4, (u32)(s32)(s16)pl);
                    if (cardState != 0 && actions != 0) {
                        const u32 off256 = (u32)idx << 8, off74 = (u32)idx * 0x74;
                        guest_call(ctx, PSO3_CardState_Copy, block + off256 + BLOCK_CARDSTATES, cardState + off256);
                        guest_call(ctx, PSO3_ActionRec_Copy_801ECE78, block + off74 + BLOCK_ACTIONS, actions + off74);
                    }
                    const u32 assist = guest_call(ctx, PSO3_Battle_FindAssistEntry, (u32)g_s16(ctx, src + srcOff));
                    if (assist != 0) {
                        const u32 slotObj = guest_call(ctx, PSO3_BattleSlotTable_Get_801E51F8, (u32)g_s8(ctx, assist + 3));
                        g_w32(ctx, block + ((u32)idx << 2) + BLOCK_ASSIST_SLOTS, slotObj);
                    } else {
                        g_w32(ctx, block + ((u32)idx << 2) + BLOCK_ASSIST_SLOTS, 0);
                    }
                }
                u32 kind = 0xF;
                if (slot == 0) kind = 0;
                else if (slot < 7) kind = 1;
                else if (slot < 0xF) kind = 7;
                g_w8(ctx, rec + SLOT_REC_KIND, kind);
                const u32 actionArg = actions != 0 ? actions + (u32)idx * 0x74 : 0;        /* r9 */
                const u32 cardArg = cardState != 0 ? cardState + ((u32)idx << 8) : 0;      /* r6 */
                ctx->gpr[24] = actions; ctx->gpr[25] = cardState;
                guest_call(ctx, PSO3_BattlePlayer_ComputeCardState, self, rec, src + srcOff, cardArg, src, pl, actionArg);
            }
        }
        /* rebuild the phase-4 lists, then notify every node of every slot record and every player block */
        guest_call(ctx, PSO3_Battle_ReadPhase4Block, self + BLOCK_BASE);
        for (u32 pl = 0; pl < 4; pl++)
            for (u32 s = 0; s < 0x10; s++)
                for (u32 node = self; node != 0; node = g_u32(ctx, node + NEXT)) {
                    const u32 method = g_u32(ctx, g_u32(ctx, node + NODE_VTABLE) + VT_NOTIFY_SLOT);
                    ctx->gpr[12] = method; ctx->ctr = method;
                    guest_call(ctx, method, node, self + pl * PLAYER_STRIDE + s * SLOT_STRIDE + SLOT_BASE);
                }
        for (u32 pl = 0; pl < 4; pl++)
            for (u32 node = self; node != 0; node = g_u32(ctx, node + NEXT)) {
                const u32 method = g_u32(ctx, g_u32(ctx, node + NODE_VTABLE) + VT_NOTIFY_PLAYER);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, node, self + BLOCK_BASE + pl * PLAYER_STRIDE);
            }
    } else {
        /* light update: clear the dirty bit of each slot and notify only the last node */
        for (u32 pl = 0; pl < 4; pl++)
            for (u32 s = 0; s < 0x10; s++) {
                const u32 rec = self + pl * PLAYER_STRIDE + s * SLOT_STRIDE;
                g_w32(ctx, rec + SLOT_FLAGS_OFF, g_u32(ctx, rec + SLOT_FLAGS_OFF) & ~(u32)SLOT_DIRTY);    /* rlwinm 0,28,26 */
                if (last != 0) {
                    const u32 method = g_u32(ctx, g_u32(ctx, last + NODE_VTABLE) + VT_NOTIFY_SLOT);
                    ctx->gpr[12] = method; ctx->ctr = method;
                    guest_call(ctx, method, last, rec + SLOT_BASE);
                }
            }
        for (u32 pl = 0; pl < 4; pl++)
            if (last != 0) {
                const u32 method = g_u32(ctx, g_u32(ctx, last + NODE_VTABLE) + VT_NOTIFY_PLAYER);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, last, self + pl * PLAYER_STRIDE + BLOCK_BASE);
            }
    }
    for (unsigned r = 20; r < 32; r++) ctx->gpr[r] = old[r];
    port_frame_leave(ctx, 0x40);
}

enum { P4_PLAYER_STRIDE = 0x175C, P4_COUNT = 0x1738, P4_SLOT_STRIDE = 0x4C, P4_SLOT_CARD = 0x30, P4_ACTION_STRIDE = 0x74, P4_ACTIONS = 0xDF0 };   /* battle record: per-player block */
enum { P4_OUT_KEY = 0x1228, P4_OUT_LIST = 0x122A, P4_OUT_LIST_COUNT = 0x123C, P4_OUT_CARD = 0x1240, P4_OUT_VALUE = 0x1242, P4_OUT_EXTRA = 0x1244 };   /* 0x24-byte output entry at +0x1228 + n * 0x24 */

/* Battle fields (named in readability round 3). */
enum {
    P4_ENTRY_LIST_COUNT = 0x18,   /* s8 number of s16 list words (at +8) copied to the output entry */
    P4_ACTION_KEYS = 0x64,   /* s16[] card handles of the action record, matched against the key */
    P4_ACTION_VALUES = 0x54,   /* s16[] values paired with P4_ACTION_KEYS, copied to P4_OUT_VALUE */
};

/** 801ECF20 PSO3_Battle_ReadPhase4Block (153 instructions). For each of the 4 players of the battle record `self`
 *  (stride 0x175C) rebuilds a list of up to 0x24 entries (0x24 bytes each, at +0x1228, count at +0x1738) from the
 *  player's card slots (9 candidates, stride 0x4C / 0x74) that are also named in the phase-4 state block.
 *  Returns the total number of entries over all players. */
void port_Battle_ReadPhase4Block(CPUState* ctx) {
    const u32 self = ctx->gpr[3];                       /* r22 */
    port_frame_enter(ctx, 0x40);
    const u32 stateInfo = G_GAME_TURN_SE_MODE;                  /* lis -0x7fb3; addi 0x6f40 */
    u32 block;                                          /* r31: phase-4 state block or 0 */
    s32 total = 0;                                      /* r25 */
    if ((s32)(s8)g_u8(ctx, stateInfo + 6) >= 4) block = 0;
    else block = guest_call(ctx, PSO3_Battle_GetStateBlockIfPhase4);
    for (s32 player = 0; player < 4; player++) {        /* r27 */
        /* per player: restart the entry list, then add an entry for each card slot named in the state block */
        const u32 rec = self + (u32)player * P4_PLAYER_STRIDE;   /* r26 */
        g_w32(ctx, rec + P4_COUNT, 0);
        for (s32 n = 0; block != 0 && n < 9; n++) {     /* r28 */
            const u32 slotNo = n > 0 ? (u32)(n + 6) : (u32)n;
            const u32 card = rec + slotNo * P4_SLOT_STRIDE + P4_SLOT_CARD;                /* r3 */
            if ((s32)(s8)g_u8(ctx, card + 1) < 0) continue;
            if (g_s16(ctx, card + 8) == -1) continue;
            const u32 src = rec + (u32)n * P4_ACTION_STRIDE + P4_ACTIONS;                /* r24 */
            const s32 id = g_s16(ctx, src);                             /* r4 */
            if (id == -1) continue;
            if (g_u32(ctx, card + 0x24) & 2) continue;
            const s32 count = (s32)g_u32(ctx, rec + P4_COUNT);            /* r5 */
            if (count >= 0x24) continue;
            int found = 0;
            for (u32 i = 0; i < 0x24; i++) {            /* search the block's id table (lhax block, 8 + 2*i) */
                if (g_s16(ctx, block + 8 + i * 2) == id) { found = 1; break; }
            }
            if (!found) continue;
            const u32 out = rec + (u32)count * 0x24;    /* r30: output entry, +0x1228 */
            int hit = 0;                                /* r29 */
            u32 entry = 0;                              /* r23 */
            guest_call(ctx, PSO3_Mem_ZeroThunkS, out + P4_OUT_KEY); /* PSO3_Mem_ZeroThunkS: memset 0x24 + 3 halfwords = -1 */
            g_w16(ctx, out + P4_OUT_CARD, (u32)g_s16(ctx, src));
            const s32 key = g_s16(ctx, block + 4);      /* r0 for the rest of the iteration */
            g_w16(ctx, out + P4_OUT_KEY, (u32)key);
            for (u32 other = 0; other < 4 && !hit; other++) {   /* r8, r4 = other * 0x175C */
                for (u32 k = 0; k < 9; k++) {
                    entry = self + other * P4_PLAYER_STRIDE + k * 0x100u + 0x4F0u;
                    if (g_s16(ctx, entry + 4) == key) { hit = 1; break; }
                }
            }
            if (hit) {
                if (entry != 0) {
                    const s32 cnt = (s32)(s8)g_u8(ctx, entry + P4_ENTRY_LIST_COUNT);
                    if (cnt > 0) {
                        s32 j = 0;
                        for (;;) {
                            const u32 off = (u32)j * 2;
                            const u32 v = (u32)g_s16(ctx, entry + off + 8);
                            j++;
                            g_w16(ctx, out + off + P4_OUT_LIST, v);
                            if (!(j < (s32)(s8)g_u8(ctx, entry + P4_ENTRY_LIST_COUNT))) break;
                        }
                        g_w32(ctx, out + P4_OUT_LIST_COUNT, (u32)(s32)(s8)g_u8(ctx, entry + P4_ENTRY_LIST_COUNT));
                    }
                }
                g_w32(ctx, out + P4_OUT_EXTRA, (u32)(s32)(s8)g_u8(ctx, entry + 3));
            }
            {
                const s32 m = (s32)(s8)g_u8(ctx, src + 3);
                for (u32 j = 0; (s32)j < m; j++) {
                    const u32 p = src + j * 2;
                    if (key == g_s16(ctx, p + P4_ACTION_KEYS)) {
                        g_w16(ctx, out + P4_OUT_VALUE, (u32)g_s16(ctx, p + P4_ACTION_VALUES));
                        break;
                    }
                }
            }
            g_w32(ctx, rec + P4_COUNT, g_u32(ctx, rec + P4_COUNT) + 1);
        }
        total += (s32)g_u32(ctx, rec + P4_COUNT);
    }
    ctx->gpr[3] = (u32)total;
    port_frame_leave(ctx, 0x40);
}

enum { SUBOBJ_PTR = 0x30, SUBOBJ_VTABLE = 8, SUBOBJ_VF18 = 0x44 };   /* object: sub-object pointer, vtable, slot-index method */

/** 801EEF6C PSO3_Object_ProcessSub30 (23 instructions). If the object (r3) has a sub-object at +0x30, calls the
 *  object's virtual method 18 (vtable at +8, offset 0x44) to get a slot index and registers the object in the
 *  sub-object's table (Table_SetSlotIfFree(sub, self, slot)); returns its result, or 0 without a sub-object. */
void port_Object_ProcessSub30(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + SUBOBJ_PTR) != 0) {
        /* ask the object for its slot index (virtual method 18) and register it in the sub-object */
        const u32 method = g_u32(ctx, g_u32(ctx, self + SUBOBJ_VTABLE) + SUBOBJ_VF18);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        const u32 slot = guest_call(ctx, method, self);
        guest_call(ctx, PSO3_Table_SetSlotIfFree, g_u32(ctx, self + SUBOBJ_PTR), self, slot);
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801EFE50 PSO3_Mem_ZeroThunkO (10 instructions). Zeroes 0x108 bytes at r3 (memset(r3, 0, 0x108)); returns r3. */
void port_Mem_ZeroThunkO(CPUState* ctx) {
    const u32 dst = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* memset(dst, 0, 0x108); the result stays in r3 */
    guest_call(ctx, SDK_memset, dst, 0, 0x108);
    port_frame_leave(ctx, 0x10);
}

enum { HUI_MODE_SET_CARD = 1, HUI_MODE_5 = 5, HUI_MODE_ABILITY = 8 };   /* hand-UI modes */
enum { HUI_KIND_EFFECT = 5 };                                      /* card record type 5, next to VREC_KIND_2 / VREC_KIND_3 */
enum { STK_HUI_RULES = 0x38, STK_HUI_MODE5_ARG = 0x3E };           /* caller-frame stack arguments: rules context, s16 for mode 5 */

/* CREC fields (named in readability round 3). */
enum {
    CREC_FLAGS_28 = 0x28,   /* u32 card slot flags; 0x20000000 = ability usable flag */
};

/** 801F2D28 PSO3_HandUI_MarkPlayableCard (226 instructions). Decides whether a hand-UI card slot is playable for the
 *  current UI mode and, if so, sets bit 0 of the slot's flag word (+0xC).
 *  Args: r3 = mode (1 = set card, 5 = ..., 8 = ability), r4 = card ref, r5 = skip-validate flag, r6/r10 = passed to
 *  the board marker, r7 = cost limit (no-context path), r8 = battle context, r9 = hand slot record,
 *  stack (+8 of the caller frame) = rules context (may be 0), (+0xE) = s16 used in mode 5. */
void port_HandUI_MarkPlayableCard(CPUState* ctx) {
    const u32 mode = ctx->gpr[3], card = ctx->gpr[4], skip_validate = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 battle = ctx->gpr[8], slot = ctx->gpr[9], arg10 = ctx->gpr[10];
    u32 old[10];
    for (int i = 0; i < 10; i++) old[i] = ctx->gpr[22 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 rules = g_u32(ctx, sp + STK_HUI_RULES);        /* r31: rules context, 0 when absent */
    const u32 mode5_arg = (u32)g_s16(ctx, sp + STK_HUI_MODE5_ARG);
    ctx->gpr[24] = card; ctx->gpr[23] = mode; ctx->gpr[28] = battle; ctx->gpr[25] = skip_validate;
    ctx->gpr[31] = rules; ctx->gpr[22] = mode5_arg; ctx->gpr[29] = slot; ctx->gpr[26] = arg6;
    ctx->gpr[27] = arg7; ctx->gpr[30] = arg10;
    const u32 card_s16 = (u32)(s32)(s16)card;

    const u32 owner_rec = guest_call(ctx, PSO3_CardSlotRec_Get_801EF58C, 0, (u32)g_s8(ctx, slot), battle);
    if (owner_rec != 0 && !(g_u32(ctx, owner_rec + CREC_ABILITY_FLAGS) & 0x13)) {
        /* mode 5: a type-0xF slot becomes playable when the card set validates */
        if (mode == HUI_MODE_5 && g_u8(ctx, slot + CREC_SLOT) == 0x0F) {
            const u32 target = rules != 0 ? rules : guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
            const u32 rc = guest_call(ctx, PSO3_Card_ValidateSet, target, card_s16, mode5_arg, 0, (u32)g_s8(ctx, slot));
            if (rc == 0) g_w32(ctx, slot + CREC_FLAGS, g_u32(ctx, slot + CREC_FLAGS) | CREC_FLAG_USABLE);
        }

        /* mode 1: a card of kind 1..6 owned by this slot */
        if (mode == HUI_MODE_SET_CARD && g_s8(ctx, slot) == (s32)card && !(g_u32(ctx, slot + CREC_ABILITY_FLAGS) & 0x13) &&
            g_s8(ctx, slot + CREC_SLOT) >= 1 && g_s8(ctx, slot + CREC_SLOT) < 7) {
            if (rules != 0) {
                const u32 rec = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, (u32)g_s16(ctx, slot + 6), 0xFFFFFFFFu);
                ctx->gpr[27] = rec;
                const u32 cost = guest_call(ctx, PSO3_Card_ComputeSetCost, rules, card_s16, (u32)g_s16(ctx, slot + CREC_CARD_ID));
                ctx->gpr[22] = cost;
                if (rec != 0 && (s32)cost >= 0) {
                    const s32 kind = g_s8(ctx, rec + CDK_RECORD_KIND);
                    if (kind == VREC_KIND_2 || kind == VREC_KIND_3) {
                        int apply;
                        if (skip_validate == 0 &&
                            guest_call(ctx, PSO3_Card_ValidateSet, rules, (u32)g_s8(ctx, slot), (u32)g_s16(ctx, slot + CREC_CARD_ID), 0, 0xFFFFFFFFu) == 0)
                            apply = 1;
                        else
                            apply = guest_call(ctx, PSO3_Board_MarkValidSetSquares, mode, (u32)g_s16(ctx, slot + CREC_CARD_ID), arg6, arg10, 0, rules) != 0;
                        if (apply) {
                            g_w8(ctx, slot + CREC_COST_BYTE, cost);
                            g_w32(ctx, slot + CREC_FLAGS, g_u32(ctx, slot + CREC_FLAGS) | CREC_FLAG_USABLE);
                        }
                    } else if (kind == HUI_KIND_EFFECT) {
                        if (guest_call(ctx, PSO3_Card_ValidateSet, rules, card_s16, (u32)g_s16(ctx, slot + CREC_CARD_ID), 0, 0xFFFFFFFFu) == 0) {
                            g_w8(ctx, slot + CREC_COST_BYTE, cost);
                            g_w32(ctx, slot + CREC_FLAGS, g_u32(ctx, slot + CREC_FLAGS) | CREC_FLAG_USABLE);
                        }
                    }
                }
            } else {
                const u32 rec = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, (u32)g_s16(ctx, slot + 6), 0xFFFFFFFFu);
                ctx->gpr[22] = rec;
                const u32 cost = guest_call(ctx, PSO3_Card_GetSetCostForUI, card, (u32)g_s16(ctx, slot + CREC_CARD_ID), battle);
                if (rec != 0) {
                    const s32 kind = g_s8(ctx, rec + CDK_RECORD_KIND);
                    if (kind == VREC_KIND_2 || kind == VREC_KIND_3) {
                        g_w8(ctx, slot + CREC_COST_BYTE, cost);
                        int apply;
                        if (skip_validate == 0) {
                            const u32 ctl = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
                            apply = guest_call(ctx, PSO3_Card_ValidateSet, ctl, (u32)g_s8(ctx, slot), (u32)g_s16(ctx, slot + CREC_CARD_ID), 0, 0xFFFFFFFFu) == 0;
                        } else {
                            apply = 0;
                        }
                        if (!apply)
                            apply = guest_call(ctx, PSO3_Board_MarkValidSetSquares, mode, (u32)g_s16(ctx, slot + CREC_CARD_ID), arg6, arg10, 0, rules) != 0;
                        if (apply) g_w32(ctx, slot + CREC_FLAGS, g_u32(ctx, slot + CREC_FLAGS) | CREC_FLAG_USABLE);
                    } else if (kind == HUI_KIND_EFFECT) {
                        g_w8(ctx, slot + CREC_COST_BYTE, cost);
                        if (!((s32)cost > (s32)arg7)) {
                            const u32 ctl = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
                            if (guest_call(ctx, PSO3_Card_ValidateSet, ctl, card_s16, (u32)g_s16(ctx, slot + CREC_CARD_ID), 0, 0xFFFFFFFFu) == 0)
                                g_w32(ctx, slot + CREC_FLAGS, g_u32(ctx, slot + CREC_FLAGS) | CREC_FLAG_USABLE);
                        }
                    }
                }
            }
        }

        /* mode 8: an ability entry that is live (rules context) or flagged for this slot (no context) */
        if (mode == HUI_MODE_ABILITY) {
            if (rules != 0) {
                if (guest_call(ctx, PSO3_AbilityCtx_IsEntryLive_Thunk, rules, (u32)g_s8(ctx, slot), (u32)g_s16(ctx, slot + CREC_CARD_ID)) != 0)
                    g_w32(ctx, slot + CREC_FLAGS, g_u32(ctx, slot + CREC_FLAGS) | CREC_FLAG_USABLE);
            } else if ((g_u32(ctx, slot + CREC_FLAGS_28) & 0x20000000u) && g_s8(ctx, slot) == (s32)card) {
                g_w32(ctx, slot + CREC_FLAGS, g_u32(ctx, slot + CREC_FLAGS) | CREC_FLAG_USABLE);
            }
        }
    }
    for (int i = 0; i < 10; i++) ctx->gpr[22 + i] = old[i];
    port_frame_leave(ctx, 0x30);
}

/** 801F4240 PSO3_csnVecterUnder_Thunk (9 instructions). Calls PSO3_csnVecterUnder(r3, 0x16EF) and returns its result. */
void port_csnVecterUnder_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* the second argument 0x16EF is passed unchanged to every call; the result stays in r3 */
    guest_call(ctx, PSO3_csnVecterUnder, self, 0x16EF);
    port_frame_leave(ctx, 0x10);
}

enum { OWNSYNC_INPUT = 0xB8, OWNSYNC_COUNTDOWN = 0xDB8, OWNSYNC_CHILD = 0x10, OWNSYNC_RGBA = 0x624, OWNSYNC_VTABLE = 0x18, OWNSYNC_VF_GET_RGBA = 0xD4 };
enum { STK_RGBA_R = 8, STK_RGBA_G = 0xC, STK_RGBA_B = 0x10, STK_RGBA_A = 0x14 };                 /* output colour: four floats */
enum { STK_CONV_R = 0x18, STK_CONV_G = 0x20, STK_CONV_B = 0x28, STK_CONV_A = 0x30 };             /* int-to-float scratch doubles (high word, then low word) */
#define OWNSYNC_INT2F_BIAS G_OWNSYNC_INT2F_BIAS                /* f64 4503599627370496.0 (2^52): int-to-float bias */
#define OWNSYNC_F32_1_256 (GUEST_R2 - 0x475C)         /* f32 0.00390625: colour byte to 0..1 scale */

/** 801F4E10 PSO3_TOwnerStateSync_Update (77 instructions). Per-frame update of an owner-synced object: while owner flag
 *  0x10 is set, keeps the halfword at +0xB8 following PSO3_TObjPlayer_GetInputByDeviceKind(self, 1) (a countdown at
 *  +0xDB8 delays the change); updates the hit centre and owner state; then, if the child at +0x10 exists, fetches its
 *  packed RGBA colour (vtable +0xD4 of its +0x18 class) and stores it as four floats (0..1 scale) to +0x624. */
void port_TOwnerStateSync_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TOwnerStateSync_Get_B0, self) & 0x10) {
        const s32 input = (s16)guest_call(ctx, PSO3_TObjPlayer_GetInputByDeviceKind, self, 1);
        if (g_s16(ctx, self + OWNSYNC_INPUT) != input) {
            const s32 countdown = g_s32(ctx, self + OWNSYNC_COUNTDOWN);
            if (countdown > 0) g_w32(ctx, self + OWNSYNC_COUNTDOWN, (u32)(countdown - 1));
            else if (countdown == 0) g_w16(ctx, self + OWNSYNC_INPUT, guest_call(ctx, PSO3_TObjPlayer_GetInputByDeviceKind, self, 1));
        }
    }
    /* refresh the hit centre and the owner state */
    guest_call(ctx, PSO3_TObjEnemyBase_UpdateHitCenter, self);
    guest_call(ctx, PSO3_TOwnerStateSync_SyncOwnerState, self);
    ctx->gpr[3] = g_u32(ctx, self + OWNSYNC_CHILD);
    if (ctx->gpr[3] != 0) {
        const u32 child = ctx->gpr[3];
        const u32 method = g_u32(ctx, g_u32(ctx, child + OWNSYNC_VTABLE) + OWNSYNC_VF_GET_RGBA);
        ctx->gpr[12] = method; ctx->ctr = method;
        const u32 rgba = guest_call(ctx, method, child);
        /* unpack the four colour bytes into floats 0..1 using the int-to-float bias trick (high word 0x43300000) */
        const u32 hi = 0x43300000u;
        g_w32(ctx, sp + STK_CONV_R + 4, rgba >> 24);        g_w32(ctx, sp + STK_CONV_R, hi);
        g_w32(ctx, sp + STK_CONV_G + 4, (rgba >> 16) & 0xFF); g_w32(ctx, sp + STK_CONV_G, hi);
        g_w32(ctx, sp + STK_CONV_B + 4, (rgba >> 8) & 0xFF);  g_w32(ctx, sp + STK_CONV_B, hi);
        g_w32(ctx, sp + STK_CONV_A + 4, rgba & 0xFF);         g_w32(ctx, sp + STK_CONV_A, hi);
        const double bias = read_f64(ctx, OWNSYNC_INT2F_BIAS);
        const float scale = g_f32(ctx, OWNSYNC_F32_1_256);
        set_fpr(ctx, 5, bias);
        set_fpr(ctx, 0, read_f64(ctx, sp + STK_CONV_R));
        set_fpr(ctx, 1, (float)(ctx->fpr[0] - ctx->fpr[5]));
        set_fpr(ctx, 4, scale);
        set_fpr(ctx, 3, (float)(ctx->fpr[1] * ctx->fpr[4]));
        set_fpr(ctx, 0, read_f64(ctx, sp + STK_CONV_G));
        set_fpr(ctx, 1, (float)(ctx->fpr[0] - ctx->fpr[5]));
        set_fpr(ctx, 2, (float)(ctx->fpr[1] * ctx->fpr[4]));
        set_fpr(ctx, 0, read_f64(ctx, sp + STK_CONV_B));
        set_fpr(ctx, 1, (float)(ctx->fpr[0] - ctx->fpr[5]));
        set_fpr(ctx, 0, read_f64(ctx, sp + STK_CONV_A));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[4]));
        write_f32(ctx, sp + STK_RGBA_R, ctx->fpr[3]);
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[5]));
        write_f32(ctx, sp + STK_RGBA_G, ctx->fpr[2]);
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[4]));
        write_f32(ctx, sp + STK_RGBA_B, ctx->fpr[1]);
        write_f32(ctx, sp + STK_RGBA_A, ctx->fpr[0]);
        guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, self + OWNSYNC_RGBA, sp + STK_RGBA_R);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/* Ease the field at +0x5C of a BigCard frame toward `target` (or shrink it) depending on PSO3_Object_CheckFieldC. */

enum { TCAEFRM_ITEM = 0x20, TCAEFRM_INDEX = 0x28, TCAEFRM_ANIM_ID = 0x4C, TCAEFRM_TINT = 0x58 };   /* big-card style frame: frame item, s16 player index, current sprite/animation id, tint word */
enum { HOLDER_VTABLE = 8, VT_GET_STATE = 0x14 };   /* object a frame item returns: vtable, method returning its state */

/** 80213124 PSO3_Object_GetSlotFromIndex (11 instructions). Returns PSO3_Table_GetSlot5dd4(self->+0x20, (s16)self->+0x28). */
void port_Object_GetSlotFromIndex(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    const u32 table = g_u32(ctx, self + TCAEFRM_ITEM);
    const u32 index = (u32)g_s16(ctx, self + TCAEFRM_INDEX);     /* lha */
    guest_call(ctx, PSO3_Table_GetSlot5dd4, table, index);
    port_frame_leave(ctx, 0x10);
}

enum { BIGCARD_OWNER_STATE = 0x184, BIGCARD_SPRITE_OWNER = 0x188, BIGCARD_NAME_TEXTS = 0x18C, BIGCARD_HAS_CARD = 0x194, BIGCARD_CARD_OWNER = 0x198,
       BIGCARD_FIELD_48 = 0x48, BIGCARD_FIELD_64 = 0x64 };   /* TCAeFrmBigCard fields */
#define BIGCARD_TARGET_POS 0x4344                 /* r2 offset of f32 320.0: ease target */
#define BIGCARD_TARGET_NEG 0x434C                 /* r2 offset of f32 -320.0: ease target */
#define BIGCARD_F32_0_995 (GUEST_R2 - 0x4340)     /* f32 0.995 */

/** 80213418 PSO3_TCAeFrmBigCard_Update (194 instructions). Per-frame update of the big card frame: updates the
 *  base frame, tracks the owner state at +0x184 (resetting the page when it enters or leaves 8), eases the scale
 *  at +0x5C according to the card-state of the frame item, refreshes the flip, the two name texts (+0x18C) and the
 *  sprite / secondary owner (+0x188), and resets +0x48 / +0x64. */
void port_TCAeFrmBigCard_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self;
    guest_call(ctx, PSO3_TCAeFrm_Update_8021DAD0, self);
    const u32 anim = guest_call(ctx, PSO3_Object_ProcessM_80214604, self);
    ctx->gpr[30] = anim;
    const u32 rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
    ctx->gpr[31] = (u32)g_s16(ctx, rect + 4);
    u32 item = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
    const s32 mode = (s32)guest_call(ctx, PSO3_Object_GetAt5e08_801E06D0, item, ctx->gpr[31]);
    ctx->gpr[31] = (u32)mode;
    item = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
    u32 state = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, item, 0xFFFFFFFFu);
    if (state != 0) {
        item = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
        const u32 obj = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, item, 0xFFFFFFFFu);
        const u32 method = g_u32(ctx, g_u32(ctx, obj + HOLDER_VTABLE) + VT_GET_STATE);
        ctx->gpr[12] = method; ctx->ctr = method;
        state = guest_call(ctx, method, obj);
    } else {
        state = 0;
    }
    /* when the owner state enters or leaves 8, reset the page */
    ctx->gpr[3] = state;
    const u32 oldState = g_u32(ctx, self + BIGCARD_OWNER_STATE);
    if (state != oldState && (state == 8 || oldState == 8)) {
        g_w32(ctx, self + BIGCARD_OWNER_STATE, state);
        guest_call(ctx, PSO3_TCAeFrmBigCard_Reset, self);
        guest_call(ctx, PSO3_TCAeFrmBigCard_CommitPage, self + EASE_FIELD_C_OBJ);
    }
    u32 spriteA = 0x1A8, kind2 = 0xFFFFFFFFu;                       /* r29, r28 */
    ctx->gpr[28] = kind2; ctx->gpr[29] = spriteA;
    /* ease the scale towards +-320 depending on the card mode and pick the sprite / kind ids */
    switch (mode) {
    case 1: case 3:
        kind2 = 0x1AA;
        ctx->gpr[28] = kind2;
        h109_g3_ease_field(ctx, self, BIGCARD_TARGET_POS);
        break;
    case 7:
        kind2 = 0x29F; spriteA = 0x29E;
        ctx->gpr[28] = kind2; ctx->gpr[29] = spriteA;
        h109_g3_ease_field(ctx, self, BIGCARD_TARGET_NEG);
        break;
    case 8:
        kind2 = 0x29C; spriteA = 0x29B;
        ctx->gpr[28] = kind2; ctx->gpr[29] = spriteA;
        h109_g3_ease_field(ctx, self, BIGCARD_TARGET_POS);
        break;
    default:
        break;
    }
    /* refresh the animation, the card flip and the two name texts */
    if (anim != 0) guest_call(ctx, PSO3_AeAnim_ResetChannelFrames_8024EEAC, anim);
    guest_call(ctx, PSO3_TCAeFrmBigCard_UpdateCardFlip, self + EASE_FIELD_C_OBJ);
    if (g_u32(ctx, self + BIGCARD_NAME_TEXTS) != 0 &&
        guest_call(ctx, PSO3_Object_CheckFieldC, self + EASE_FIELD_C_OBJ) != 0 &&
        g_s32(ctx, self + BIGCARD_HAS_CARD) != 0) {
        const u32 owner = g_u32(ctx, self + BIGCARD_CARD_OWNER);
        ctx->gpr[31] = owner;
        const u32 pobj = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, owner);
        if (pobj != 0 && guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, pobj) != 0) {
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + BIGCARD_NAME_TEXTS), 0x271, 0x98);
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + BIGCARD_NAME_TEXTS), 0x26F, 0x9F);
        } else {
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + BIGCARD_NAME_TEXTS), 0x271, owner + 0x94);
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + BIGCARD_NAME_TEXTS), 0x26F, owner + 0x9A);
        }
    }
    if (g_u32(ctx, self + BIGCARD_SPRITE_OWNER) != 0) {
        guest_call(ctx, PSO3_TCAeFrm_SetSecondaryOwner_80212A30, self, 0);
        g_w32(ctx, self + TCAEFRM_TINT, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_LayoutElem_SetAeSprite, anim, spriteA, g_u32(ctx, self + BIGCARD_SPRITE_OWNER), 0);
        if (g_s32(ctx, self + BIGCARD_HAS_CARD) != 0 && (s32)kind2 >= 0 &&
            guest_call(ctx, PSO3_Object_CheckFieldC, self + EASE_FIELD_C_OBJ) != 0)
            guest_call(ctx, PSO3_LayoutElem_SetKind2_8024EFA4, anim, kind2, 0x214);
    } else {
        guest_call(ctx, PSO3_TCAeFrm_SetSecondaryOwner_80212A30, self, 1);
        ctx->gpr[3] = 0x01000000u;                                  /* lis r3,0x100 */
        g_w32(ctx, self + TCAEFRM_TINT, 0x00FFFFFFu);
    }
    /* finally reset the two scale fields to 0.995 */
    set_fpr(ctx, 0, g_f32(ctx, BIGCARD_F32_0_995));
    write_f32(ctx, self + BIGCARD_FIELD_48, ctx->fpr[0]);
    write_f32(ctx, self + BIGCARD_FIELD_64, ctx->fpr[0]);
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

enum { BIGCARD_SHOW_MODE = 0x190, BIGCARD_FIELD_178 = 0x178 };
enum { ANIMREC_OWNER = 0x50, ANIMREC_KIND = 0x52, ANIMREC_CARD_REF = 0x58, ANIMREC_FLAGS = 0x78 };   /* action record of the playing animation */
enum { STK_SLOTSTATE = 8, STK_SLOTSTATE_CARD_ID = 0xE, STK_SLOTSTATE_CARD_REF = 0x10, STK_SLOTSTATE_FLAGS = 0x30 };   /* local card slot state */

enum { ACT_CARD_ID = 0xC, ACTIVEFIELD_6C = 0x6C };   /* active field record (ActionList_GetActiveField194): card ref (s16); +0x6C selects the animation (nonzero = sprite 0x106) */
/** 80213768 PSO3_TCAeFrmBigCard_FindCardToShow (201 instructions). Finds the card the big-card frame should show.
 *  Args: r3 = frame object, r4 = card slot state to fill (CardSlotState_Copy target), r5 = int* cleared on success.
 *  First looks at the animation the frame item plays (rect kind 4: action record kind 7/0xF holding a card ref); else at
 *  the frame's last kind-2 list element with an active action (kinds 1,7,9,5,0,0xB) and takes its card from the battle
 *  context. Sets +0x190/+0x194/+0x198 of the frame. Returns 1 when a card was found, else 0 (+0x198 = -1). */
void port_TCAeFrmBigCard_FindCardToShow(CPUState* ctx) {
    const u32 self = ctx->gpr[3], out_slot = ctx->gpr[4], out_flag = ctx->gpr[5];
    u32 old[6];
    for (int i = 0; i < 6; i++) old[i] = ctx->gpr[26 + i];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[28] = self; ctx->gpr[29] = out_slot; ctx->gpr[30] = out_flag;

    u32 rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
    ctx->gpr[26] = (u32)g_s16(ctx, rect + 4);
    u32 item = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
    u32 element = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, item, ctx->gpr[26]);
    if (element != 0) element = guest_call(ctx, PSO3_List_FindLastKind2_801E58CC, element);
    else ctx->gpr[3] = 0;
    const u32 list = element;
    ctx->gpr[31] = list;
    u32 result = 0;
    int done = 0;

    /* 1) a card held by the playing animation (rect kind 4) */
    rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
    if (g_s16(ctx, rect + 4) == 4) {
        const u32 anim = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self));
        ctx->gpr[26] = anim;
        if (anim != 0 && (guest_call(ctx, PSO3_AnimCtl_IsPlaying_8021767C, anim, 2) != 0 || guest_call(ctx, PSO3_AnimCtl_IsPlaying_8021767C, anim, 4) != 0)) {
            const u32 rec = guest_call(ctx, PSO3_ActionPool_GetRecord_802175C8, anim, 0);
            ctx->gpr[26] = rec;
            if (rec != 0 && (g_s8(ctx, rec + ANIMREC_KIND) == 7 || g_s8(ctx, rec + ANIMREC_KIND) == 0x0F)) {
                const u32 card_id = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, (u32)g_s16(ctx, rec + ANIMREC_CARD_REF));
                ctx->gpr[27] = card_id;
                if ((s16)card_id != -1) {
                    guest_call(ctx, PSO3_CardSlotState_Init_801DEAC0, sp + STK_SLOTSTATE);
                    g_w16(ctx, sp + STK_SLOTSTATE_CARD_ID, card_id);
                    g_w16(ctx, sp + STK_SLOTSTATE_CARD_REF, g_u16(ctx, rec + ANIMREC_CARD_REF));
                    if ((s16)card_id != 0x10C) {
                        const u32 bits = g_u32(ctx, rec + ANIMREC_FLAGS) & 0x40000000u;
                        g_w32(ctx, sp + STK_SLOTSTATE_FLAGS, g_u32(ctx, sp + STK_SLOTSTATE_FLAGS) | bits);
                    }
                    g_w32(ctx, self + BIGCARD_HAS_CARD, 1);
                    g_w32(ctx, self + BIGCARD_SHOW_MODE, 0);
                    guest_call(ctx, PSO3_CardSlotState_Copy_801EDB50, out_slot, sp + STK_SLOTSTATE);
                    g_w32(ctx, out_flag, 0);
                    g_w32(ctx, self + BIGCARD_CARD_OWNER, (u32)g_s8(ctx, rec + ANIMREC_OWNER));
                    result = 1;
                    done = 1;
                }
            }
        }
    }

    /* 2) the card of the list element's active action */
    if (!done) {
        do {
            if (list == 0) break;
            rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
            if (g_s16(ctx, rect + 4) >= 4) break;
            const u32 anim = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self));
            ctx->gpr[26] = anim;
            if (anim != 0 && (guest_call(ctx, PSO3_AnimCtl_IsPlaying_8021767C, anim, 2) != 0 || guest_call(ctx, PSO3_AnimCtl_IsPlaying_8021767C, anim, 4) != 0)) {
                const u32 rec = guest_call(ctx, PSO3_ActionPool_GetRecord_802175C8, anim, 0);
                if (rec != 0 && (g_s8(ctx, rec + ANIMREC_KIND) == 7 || g_s8(ctx, rec + ANIMREC_KIND) == 0x0F)) break;
            }
            /* the active action must be one of kinds 1, 7, 9, 5, 0, 0xB */
            static const u32 kinds[6] = { 1, 7, 9, 5, 0, 0x0B };
            int kind_ok = 0;
            for (int i = 0; i < 6 && !kind_ok; i++) {
                const u32 act = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, list);
                if (g_u32(ctx, act) == kinds[i]) kind_ok = 1;
            }
            if (!kind_ok) break;
            const u32 field = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, list);
            const u32 card_ref = (u32)g_s16(ctx, field + ACT_CARD_ID);
            ctx->gpr[26] = card_ref;
            if ((s32)card_ref == -1) break;
            if ((s16)guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, card_ref) <= 0) break;
            const u32 entry = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self), card_ref);
            if (entry == 0) break;
            const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, entry);
            ctx->gpr[26] = sub;
            if (sub == 0) break;
            g_w32(ctx, self + BIGCARD_CARD_OWNER, (u32)g_s8(ctx, sub));
            const u32 act = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, list);
            if (g_u32(ctx, act) == 0x0B) {
                g_w32(ctx, self + BIGCARD_SHOW_MODE, 1);
                guest_call(ctx, PSO3_CardSlotState_Copy_801EDB50, out_slot, sub);
                if ((s32)g_u32(ctx, self + BIGCARD_FIELD_178) < 0) g_w32(ctx, self + BIGCARD_FIELD_178, 0);
            } else {
                g_w32(ctx, self + BIGCARD_SHOW_MODE, 1);
                guest_call(ctx, PSO3_CardSlotState_Copy_801EDB50, out_slot, sub);
            }
            g_w32(ctx, self + BIGCARD_HAS_CARD, 0);
            result = 1;
            done = 1;
        } while (0);
    }

    if (!done) {                                    /* nothing to show */
        g_w32(ctx, self + BIGCARD_CARD_OWNER, 0xFFFFFFFFu);
        g_w32(ctx, self + BIGCARD_HAS_CARD, 0);
        g_w32(ctx, self + BIGCARD_SHOW_MODE, 0);
    }
    ctx->gpr[3] = result;
    for (int i = 0; i < 6; i++) ctx->gpr[26 + i] = old[i];
    port_frame_leave(ctx, 0x70);
}

/** 80218B40 PSO3_Object_CallVf13_Thunk (23 instructions). For i = 0..3 calls PSO3_TObject_CallVf13(obj, i); every non-null
 *  result r adds r->+0x7C to a sum. Returns sum + 1. Argument: r3 = object. */
void port_Object_CallVf13_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[31] = 0;
    ctx->gpr[30] = 0;
    /* for i = 0..3: add the +0x7C value of each existing sub-object */
    do {
        const u32 result = guest_call(ctx, PSO3_TObject_CallVf13_801DD284, self, ctx->gpr[30]);
        if (result != 0) {
            const u32 value = guest_call(ctx, PSO3_Object_Get7c, result);
            ctx->gpr[31] += value;
        }
        ctx->gpr[30]++;
    } while ((s32)ctx->gpr[30] < 4);
    ctx->gpr[3] = ctx->gpr[31] + 1;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80218B9C PSO3_Object_CallVf13_Thunk2 (13 instructions). Reads the global object pointer at r13-0x44A8; when it is
 * set returns PSO3_Object_CallVf13_Thunk(object), otherwise 0. */
void port_Object_CallVf13_Thunk2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* only when the global object exists */
    const u32 object = g_u32(ctx, G_HOST_OWNER);
    ctx->gpr[3] = object;
    if (object != 0) guest_call(ctx, PSO3_Object_CallVf13_Thunk, object);
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

enum { DEF_ATTACKER_COUNT = 0x3120, DEF_ATTACKER_STRIDE = 0x15C, DEF_ATK_CARD_A = 0x3C, DEF_ATK_CARD_B = 0x88, DEF_ATK_CARD_C = 0x120,
       DEF_ATK_TARGET_COUNT = 0x17C, DEF_ATK_TARGETS = 0x16A };   /* the object's sub-object: attacker list (stride 0x15C) */
enum { DEF_SUB_ACTION_REC = 0x24, DEF_SUB_COUNT = 0x28, DEF_REC_CARD_A = 0xC, DEF_REC_CARD_B = 0x58, DEF_REC_CARD_C = 0xF0,
       DEF_REC_TARGET_COUNT = 0x14C, DEF_REC_TARGETS = 0x13A, DEF_REC_KIND = 0x52 };   /* current action record: three card fields, target list */

/** 802190C4 PSO3_ActionPool_ResolveDefenseTargets (214 instructions). r3 = battle object, r4 = card (s16 in the low
 * half). Returns 1 when the card is one of the defence targets of the object's current action, else 0. */
void port_ActionPool_ResolveDefenseTargets(CPUState* ctx) {
    const u32 self = ctx->gpr[3], card = ctx->gpr[4];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 result = 0;
    ctx->gpr[31] = card;
    ctx->gpr[30] = self;
    {
        const u32 holder = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, self, 0xFFFFFFFFu);
        u32 method = g_u32(ctx, g_u32(ctx, holder + HOLDER_VTABLE) + VT_GET_STATE);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        const s32 kind = (s32)guest_call(ctx, method, holder);
        if (kind == 0xA) {
            const u32 owner = (u32)(s32)(s16)guest_call(ctx, PSO3_CardHandle_GetSlotOwner_801E9B7C, card);
            if ((s32)owner == -1) {
                ctx->gpr[3] = 0;
                goto done;
            }
            result = guest_call(ctx, PSO3_TObject_CallVf13_801DD284, self, owner) != 0;
            ctx->gpr[3] = result;
            goto done;
        }
    }
    /* 1) the teammate of the figure named by the defence-target query */
    if (guest_call(ctx, PSO3_ActionPool_FindDefenseTargets, guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self), sp + 0xA, sp + 8) != 0) {   /* FindDefenseTargets(Sub20, &a, &b) */
        const u32 figure = guest_call(ctx, PSO3_TCFigure_Get6930_80212988, self);
        const u32 mate = guest_call(ctx, PSO3_Ctx_GetTeammateSC_80272F2C, figure, (u32)g_s16(ctx, sp + 8));
        if ((s16)card == (s16)mate) { ctx->gpr[3] = 1; goto done; }
    }
    /* 2) with attackers: the card must be one of their cards or targets */
    if ((s32)g_u32(ctx, guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self) + DEF_ATTACKER_COUNT) != 0) {
        /* list of attackers at sub+0x3c / 0x88 / 0x120 (stride 0x15c), each with a target list at +0x16a */
        u32 index = 0, stride = 0;
        for (;;) {
            if ((s32)index >= (s32)g_u32(ctx, guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self) + DEF_ATTACKER_COUNT)) break;
            u32 sub = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self);
            if (guest_call(ctx, PSO3_BattleCtx_IsSameOrLinkedCard, self, (u32)g_s16(ctx, sub + stride + DEF_ATK_CARD_A), card)) { ctx->gpr[3] = 1; goto done; }
            sub = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self);
            if (guest_call(ctx, PSO3_BattleCtx_IsSameOrLinkedCard, self, (u32)g_s16(ctx, sub + stride + DEF_ATK_CARD_B), card)) { ctx->gpr[3] = 1; goto done; }
            sub = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self);
            if (guest_call(ctx, PSO3_BattleCtx_IsSameOrLinkedCard, self, (u32)g_s16(ctx, sub + stride + DEF_ATK_CARD_C), card)) { ctx->gpr[3] = 1; goto done; }
            u32 n = 0, off = 0;
            for (;;) {
                const u32 cnt_sub = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self);
                if ((s32)n >= (s32)g_u32(ctx, cnt_sub + DEF_ATK_TARGET_COUNT + stride)) break;
                sub = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self);
                if (guest_call(ctx, PSO3_BattleCtx_IsSameOrLinkedCard, self, (u32)g_s16(ctx, stride + sub + off + DEF_ATK_TARGETS), card)) { ctx->gpr[3] = 1; goto done; }
                n++;
                off += 2;
            }
            index++;
            stride += DEF_ATTACKER_STRIDE;
        }
        ctx->gpr[3] = 0;
        goto done;
    }
    {
        const u32 sub = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self);
        if ((s32)g_u32(ctx, sub + DEF_SUB_COUNT) <= 0) { ctx->gpr[3] = 1; goto done; }
    }
    {
        u32 rec = g_u32(ctx, guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self) + DEF_SUB_ACTION_REC);
        if (guest_call(ctx, PSO3_BattleCtx_IsSameOrLinkedCard, self, (u32)g_s16(ctx, rec + DEF_REC_CARD_A), card)) { ctx->gpr[3] = 1; goto done; }
        rec = g_u32(ctx, guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self) + DEF_SUB_ACTION_REC);
        if (guest_call(ctx, PSO3_BattleCtx_IsSameOrLinkedCard, self, (u32)g_s16(ctx, rec + DEF_REC_CARD_B), card)) { ctx->gpr[3] = 1; goto done; }
        rec = g_u32(ctx, guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self) + DEF_SUB_ACTION_REC);
        if (guest_call(ctx, PSO3_BattleCtx_IsSameOrLinkedCard, self, (u32)g_s16(ctx, rec + DEF_REC_CARD_C), card)) { ctx->gpr[3] = 1; goto done; }
    }
    {
        u32 n = 0, off = 0;
        for (;;) {
            const u32 cnt_rec = g_u32(ctx, guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self) + DEF_SUB_ACTION_REC);
            if ((s32)n >= (s32)g_u32(ctx, cnt_rec + DEF_REC_TARGET_COUNT)) break;
            const u32 rec = g_u32(ctx, guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self) + DEF_SUB_ACTION_REC);
            if (guest_call(ctx, PSO3_BattleCtx_IsSameOrLinkedCard, self, (u32)g_s16(ctx, rec + off + DEF_REC_TARGETS), card)) { ctx->gpr[3] = 1; goto done; }
            n++;
            off += 2;
        }
    }
    {
        u32 rec = g_u32(ctx, guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self) + DEF_SUB_ACTION_REC);
        u32 phase = g_u32(ctx, rec);
        if (phase != 2) {
            rec = g_u32(ctx, guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self) + DEF_SUB_ACTION_REC);
            phase = g_u32(ctx, rec);
        }
        if (phase == 2 || phase == 4) {
            rec = g_u32(ctx, guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self) + DEF_SUB_ACTION_REC);
            if (g_u8(ctx, rec + DEF_REC_KIND) == 0xF) { ctx->gpr[3] = 1; goto done; }
        }
    }
    {
        const u32 sub = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, self);
        if (guest_call(ctx, PSO3_AnimCtl_IsPlaying_8021767C, sub, 0xFFFFFFFFu) == 0) { ctx->gpr[3] = 1; goto done; }
        const u32 holder = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, self, 0xFFFFFFFFu);
        const u32 method = g_u32(ctx, g_u32(ctx, holder + HOLDER_VTABLE) + VT_GET_STATE);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        if ((s32)guest_call(ctx, method, holder) == 5) ctx->gpr[3] = 1;
        else ctx->gpr[3] = 0;
    }
done:
    ctx->gpr[26] = old26;
    ctx->gpr[27] = old27;
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 80221304 PSO3_Object_CallVf13ViaThunk2 (9 instructions). Returns the low 2 bits of PSO3_Object_CallVf13_Thunk2(). */
void port_Object_CallVf13ViaThunk2(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    const u32 r = guest_call(ctx, PSO3_Object_CallVf13_Thunk2, a3, a4, a5);
    /* keep only the low two bits of the sum */
    ctx->gpr[3] = r & 3u;
    port_frame_leave(ctx, 0x10);
}

/* virtual call: method = *(*(self + OBJ_VTABLE) + vtOff); called with (self, arg4) */

enum { TABLE_SLOTS_BEGIN = 0x30, TABLE_SLOTS_END = 0x40 };   /* four slot words */

/** 80229484 PSO3_Table_ClearSlot (12 instructions). Clears (writes 0 to) every one of the four words at +0x30..+0x3C of
 *  the table r3 that equal r4. Leaf function. */
void port_Table_ClearSlot(CPUState* ctx) {
    const u32 table = ctx->gpr[3], value = ctx->gpr[4];
    for (u32 off = TABLE_SLOTS_BEGIN; off < TABLE_SLOTS_END; off += 4)
        if (g_u32(ctx, table + off) == value) g_w32(ctx, table + off, 0);
}

/* One random component of the positional-SE offset: f1 = scale * ((rand ^ 0x80000000 as int) - bias) -/+ shift, then
 * f0 = factor * f1 is stored as a float at sp + out. The int-to-float bias words are left on the stack at sp + tmp. */

/** 8022BAC0 PSO3_AssistList_GetEffectCodeAtGlobal (10 instructions). Returns PSO3_AssistList_GetEffectCodeAt(global at
 *  -0x441C(r13), index). */
void port_AssistList_GetEffectCodeAtGlobal(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* the global assist list is the first argument; the effect code stays in r3 */
    guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, G_CARD_ASSIST_CLIENT), index);
    port_frame_leave(ctx, 0x10);
}

#define SORTED_ID_TABLE G_SORTED_ID_TABLE   /* ascending s16 ids (5, 7, 0x113, 0x110, ...) */

/** 802308C4 PSO3_Table_ContainsSortedId (19 instructions). r3 = pointer to a word holding the id; scans the ascending
 * s16 table at 0x8047A4E0 (lis -0x7fb8; addi -0x5b20) and returns 1 when the id is in it, 0 when not (or r3 is 0). */
void port_Table_ContainsSortedId(CPUState* ctx) {
    const u32 idp = ctx->gpr[3];
    if (idp == 0) { ctx->gpr[3] = 0; return; }
    const s32 id = g_s32(ctx, idp);
    u32 offset = 0;
    for (;;) {
        const s32 entry = g_s16(ctx, SORTED_ID_TABLE + offset);
        /* ascending table: stop as soon as an entry is larger */
        if (id < entry) { ctx->gpr[3] = 0; return; }
        if (id == entry) { ctx->gpr[3] = 1; return; }
        offset += 2;
    }
}

#define THRESHOLD_COUNTER_TABLE (0x804F0000u - 0x6380u)   /* 0x804E9C80: word counters, one per index */
enum { THRESHOLD_LIMIT = 0x3C };                          /* 60 */

/** 802537A0 PSO3_CheckThresholdForIndex (24 instructions). Returns 1 when the table entry state for index r3 is 2, or is 1
 *  while the counter in the word table at 0x804E9C80 (lis -0x7fb1; addi -0x6380) is below 60; otherwise 0. */
void port_CheckThresholdForIndex(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = index;
    const s32 state = (s32)guest_call(ctx, PSO3_Table_GetEntry20, index);     /* Table_GetEntry20 */
    u32 result = 0;
    /* state 2 always passes; state 1 only while its counter is below the limit */
    if (state == 2) {
        result = 1;
    } else if (state == 1) {
        const u32 counter_table = THRESHOLD_COUNTER_TABLE;
        if (g_s32(ctx, counter_table + index * 4) < THRESHOLD_LIMIT) result = 1;
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum { EPANEL_CONTROLLER = 0x88, EPANEL_LAYOUT = 0x90, EPANEL_SEAT_SLOT = 0xD8, EPANEL_CHILD = 0xDC, EPANEL_VF_GET_OWNER = 0x4C, VT_DELETE = 8 };   /* TCAeLayEPanel fields; vtable +8 = deleting destructor */

/** 802632F4 PSO3_TCAeLayEPanel_Update (224 instructions). r3 = panel. Updates the frame, works out which of the
 * player's seats this panel shows (own team first, then the other team), asks the panel's controller (vtable +0x4c of
 * the object at +0x88) for the owner and rebuilds the sprite when it changed, refreshes the layout texts / draw
 * callbacks / gauges and releases the child object at +0xDC when it is no longer needed. */
void port_TCAeLayEPanel_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 old[10];
    for (u32 i = 0; i < 10; i++) old[i] = ctx->gpr[22 + i];
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* update the base frame, then find which of the four seats this panel shows */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCAeFrm_Update_8021DAD0, self);
    const u32 card = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self), 0xFFFFFFFFu);   /* Get_20, CallVf12 */
    ctx->gpr[29] = card;
    u32 rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
    const u32 player = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, (u32)g_s16(ctx, rect + 4));
    ctx->gpr[28] = player;
    u32 flag = 0;                                                            /* r22 */
    const u32 team = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, card, 0xFFFFFFFFu);
    ctx->gpr[30] = team;
    const s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, card);
    ctx->gpr[25] = (u32)seat;
    g_w32(ctx, sp + 0xC, 0xFFFFFFFFu);
    u32 others = 0;                                                          /* r23: players on the other team so far */
    s32 slot = -1;                                                           /* r24 */
    rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
    if (seat == g_s16(ctx, rect + 4)) { flag = 0; slot = 0; }
    u32 same = 1;                                                            /* r26: own team count + 1 */
    for (s32 i = 0; i < 4; i++) {
        if ((s32)guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, card, (u32)i) == -1) continue;
        if (seat == i) continue;
        if (team == guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, card, (u32)i)) {
            rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
            if (i == g_s16(ctx, rect + 4)) { flag = 0; slot = (s32)same; }
            same++;
        } else {
            rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
            if (i == g_s16(ctx, rect + 4)) { flag = 1; slot = (s32)others; }
            others++;
        }
    }
    /* own team fills slots from 0, the other team continues after it */
    if (flag != 0) slot += (s32)same;
    guest_call(ctx, PSO3_Object_CallVf12ForPlayerTeam, guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self));        /* PSO3_Object_CallVf12ForPlayerTeam(Get_20) */
    g_w32(ctx, sp + 8, 0xFFFFFFFFu);
    flag = 0;
    g_w32(ctx, self + EPANEL_SEAT_SLOT, (u32)slot);
    if (slot >= 0 && slot < 4) {
        u32 method = g_u32(ctx, g_u32(ctx, self + EPANEL_CONTROLLER) + EPANEL_VF_GET_OWNER);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self, same, others, (u32)slot, sp + 0xC, sp + 8);
        /* rebuild the sprite when the controller reports a new owner */
        ctx->gpr[3] = g_u32(ctx, sp + 0xC);
        if (g_u32(ctx, sp + 0xC) != g_u32(ctx, self + TCAEFRM_ANIM_ID)) {
            guest_call(ctx, PSO3_TCAeFrm_SetSecondaryOwner_80212A30, self, 0);
            g_w32(ctx, self + TCAEFRM_TINT, 0xFFFFFFFFu);
            g_w32(ctx, self + TCAEFRM_ANIM_ID, g_u32(ctx, sp + 0xC));
            guest_call(ctx, PSO3_TCAeFrm_RebuildSprite_8021DFF4, self, 0x10);
        }
        ctx->gpr[3] = g_u32(ctx, self + EPANEL_LAYOUT);
        if (g_u32(ctx, self + EPANEL_LAYOUT) != 0) {
            guest_call(ctx, PSO3_AeAnim_ResetChannelFrames_8024EEAC, g_u32(ctx, self + EPANEL_LAYOUT));
            rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + EPANEL_LAYOUT), 0x93, (u32)(g_s16(ctx, rect + 4) + 0x38));   /* SetTextByIndex */
            rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + EPANEL_LAYOUT), 0x94, (u32)(g_s16(ctx, rect + 4) + 0x3C));
            rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
            const u32 index = (u32)g_s16(ctx, rect + 4);
            ctx->gpr[30] = index;
            const u32 kind = guest_call(ctx, PSO3_Object_GetAt5e08_801E06D0, guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self), index);
            if (kind == 1 || kind == 3 || (kind >= 7 && kind < 9)) {
                if (player != 0 && guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, player) != 0) {
                    guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, g_u32(ctx, self + EPANEL_LAYOUT), 0x2C4, 0xC, 0xEC, 0);   /* SetPackedDrawCallback */
                } else {
                    rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
                    guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, g_u32(ctx, self + EPANEL_LAYOUT), 0x2C4, 0xC, (u32)(g_s16(ctx, rect + 4) + 0xE8), 0);
                }
            }
            if (guest_call(ctx, PSO3_TCAeLayEPanel_IsBlinkOn, self) != 0) guest_call(ctx, PSO3_TCAeLayEPanel_FillHpGauge, self);       /* IsBlinkOn -> FillHpGauge */
            else guest_call(ctx, PSO3_TCAeLayEPanel_FillPlayerCounters, self);                                               /* FillPlayerCounters */
        }
        if (guest_call(ctx, PSO3_Object_GetSlotFromIndex_80213124, self) != 0) {
            rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
            const u32 index = (u32)g_s16(ctx, rect + 4);
            ctx->gpr[30] = index;
            const u32 target = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self), index);
            if (guest_call(ctx, PSO3_Object_Check50Is2_80214F58, target) == 0) flag = 1;
        }
    }
    /* release the child object when it is no longer needed */
    if (flag != 0) {
        if (g_s32(ctx, sp + 8) < 0) {
            const u32 child = g_u32(ctx, self + EPANEL_CHILD);
            ctx->gpr[3] = child;
            if (child != 0) {
                const u32 method = g_u32(ctx, g_u32(ctx, child) + VT_DELETE);
                ctx->gpr[12] = method;
                ctx->ctr = method;
                guest_call(ctx, method, child, 1);                           /* virtual destructor (delete) */
                g_w32(ctx, self + EPANEL_CHILD, 0);
            }
        }
    } else {
        const u32 child = g_u32(ctx, self + EPANEL_CHILD);
        ctx->gpr[3] = child;
        if (child != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, child) + VT_DELETE);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, child, 1);
            g_w32(ctx, self + EPANEL_CHILD, 0);
        }
    }
    for (u32 i = 0; i < 10; i++) ctx->gpr[22 + i] = old[i];
    port_frame_leave(ctx, 0x40);
}

/** 80267BA8 PSO3_Obj_GetSub20_Thunk (9 instructions). Loads the pointer at +0x20 of the object (r3) and returns
 *  Obj_GetSub20 of it (that pointer + 0x20). */
void port_Obj_GetSub20_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* pass the object's +0x20 pointer on; the result stays in r3 */
    guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, g_u32(ctx, self + 0x20));
    port_frame_leave(ctx, 0x10);
}

enum { CURSOR_TICKS = 0x90, CURSOR_TGT0 = 0x94, CURSOR_TGT1 = 0xA0, CURSOR_TGT2 = 0xAC, CURSOR_TGT3 = 0xB8,
       CURSOR_SHOWN0 = 0xC4, CURSOR_SHOWN1 = 0xD0, CURSOR_SHOWN2 = 0xDC, CURSOR_SHOWN3 = 0xE8 };   /* four corner vec3 targets and the four shown (lerped) corners */
enum { CURSOR_SLOT_CTRL = 0x88 };                                      /* the slot's controller object (its vtable holds the position queries) */
enum { STK_CURSOR_W = 8, STK_CURSOR_H = 0xC, STK_CURSOR_X = 0x14, STK_CURSOR_Y = 0x18, STK_CURSOR_DEPTH = 0x1C };   /* queried size, position, depth scratch */
#define CURSOR_F32_2 (GUEST_R2 - 0x3D88)        /* f32 2.0: minimum size */
#define CURSOR_F32_0_995 (GUEST_R2 - 0x3D84)    /* f32 0.995 */
#define CURSOR_F32_0_001 (GUEST_R2 - 0x3D80)    /* f32 0.001 */
#define CURSOR_F32_19 (GUEST_R2 - 0x3D7C)       /* f32 19.0 */
#define CURSOR_F32_0_3 (GUEST_R2 - 0x3D78)      /* f32 0.3: lerp factor */

/* TCardCursorFrame fields (named in readability round 3). */
enum {
    CURSOR_CTRL_VSLOT_POSITION = 0xC,   /* vtable byte offset of the slot controller's position query (out vec3) */
    CURSOR_CTRL_VSLOT_SIZE = 0x14,   /* vtable byte offset of the slot controller's size query (out w,h) */
};

/** 80268D7C PSO3_TCardCursorFrame_UpdateCursorTarget (160 instructions). Updates the cursor frame: finds the card slot
 *  whose flag matches (FindSlotWithFlag), and when it is a valid, visible, unowned target (and no card animation is
 *  playing) sets the four corner points of the cursor box at +0x94..+0xC0 around the slot's position and index
 *  +0x58 to -1; otherwise +0x58 = 0xFFFFFF. A newly gained target snaps the four displayed corners (+0xC4..+0xF4) to
 *  the target, otherwise they lerp toward it. */
void port_TCardCursorFrame_UpdateCursorTarget(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = self;
    /* update the base frame and tick the frame counter */
    guest_call(ctx, PSO3_TCFrameItem_Update_80212A7C, self);
    g_w32(ctx, self + CURSOR_TICKS, g_u32(ctx, self + CURSOR_TICKS) + 1);
    ctx->gpr[31] = 0;
    const u32 slot = guest_call(ctx, PSO3_TCardCursorFrame_FindSlotWithFlag, self);
    ctx->gpr[30] = slot;
    const u32 item = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
    const u32 playing = guest_call(ctx, PSO3_TCFigure_IsAnimPlaying_8021CB48, item);
    /* the cursor is placed only on a visible, unowned slot of the right kind while no animation plays */
    bool placed = false;
    u32 snap = 0;                                                   /* r31 */
    if (playing == 0 && slot != 0) {
        do {
            const u32 it2 = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
            const u32 obj = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, it2, (u32)g_s16(ctx, self + TCAEFRM_INDEX));
            u32 method = g_u32(ctx, g_u32(ctx, obj + HOLDER_VTABLE) + VT_GET_STATE);
            ctx->gpr[12] = method; ctx->ctr = method;
            const u32 state = guest_call(ctx, method, obj);
            if (state != 8) {
                const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, slot);
                const s32 level = g_s8(ctx, sub + 1);
                if (level < 7) {
                    const u32 sub2 = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, slot);
                    if (g_s8(ctx, sub2 + 1) >= 1) break;
                }
            }
            method = g_u32(ctx, g_u32(ctx, slot + CURSOR_SLOT_CTRL) + CURSOR_CTRL_VSLOT_POSITION);
            ctx->gpr[12] = method; ctx->ctr = method;
            if (guest_call(ctx, method, slot, sp + STK_CURSOR_X) == 0) break;
            method = g_u32(ctx, g_u32(ctx, slot + CURSOR_SLOT_CTRL) + CURSOR_CTRL_VSLOT_SIZE);
            ctx->gpr[12] = method; ctx->ctr = method;
            if (guest_call(ctx, method, slot, sp + STK_CURSOR_W) == 0) break;
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CURSOR_W));
            set_fpr(ctx, 1, g_f32(ctx, CURSOR_F32_2));
            if (!(ctx->fpr[0] > ctx->fpr[1])) break;
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CURSOR_H));
            if (!(ctx->fpr[0] > ctx->fpr[1])) break;
            if (guest_call(ctx, PSO3_Object_Check6cPositive, slot) != 0) break;
            if (guest_call(ctx, PSO3_TCAeFrm_HasOwner_802132EC, slot) != 0) break;
            if ((g_u32(ctx, self + TCAEFRM_TINT) & 0xFF000000u) == 0) { snap = 1; ctx->gpr[31] = 1; }
            set_fpr(ctx, 0, g_f32(ctx, CURSOR_F32_0_995));
            set_fpr(ctx, 2, g_f32(ctx, sp + STK_CURSOR_W));
            write_f32(ctx, sp + STK_CURSOR_DEPTH, ctx->fpr[0]);
            set_fpr(ctx, 5, g_f32(ctx, sp + STK_CURSOR_H));
            set_fpr(ctx, 1, g_f32(ctx, sp + STK_CURSOR_X));
            set_fpr(ctx, 0, g_f32(ctx, CURSOR_F32_19));
            write_f32(ctx, self + CURSOR_TGT0, ctx->fpr[1]);
            set_fpr(ctx, 3, g_f32(ctx, CURSOR_F32_0_001));
            set_fpr(ctx, 2, (float)(ctx->fpr[2] - ctx->fpr[0]));
            set_fpr(ctx, 4, g_f32(ctx, sp + STK_CURSOR_Y));
            set_fpr(ctx, 1, (float)(ctx->fpr[5] - ctx->fpr[0]));
            write_f32(ctx, self + CURSOR_TGT0 + 4, ctx->fpr[4]);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CURSOR_DEPTH));
            set_fpr(ctx, 0, (float)(ctx->fpr[3] + ctx->fpr[0]));
            write_f32(ctx, self + CURSOR_TGT0 + 8, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CURSOR_X));
            set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[0]));
            write_f32(ctx, self + CURSOR_TGT1, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CURSOR_Y));
            write_f32(ctx, self + CURSOR_TGT1 + 4, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CURSOR_DEPTH));
            set_fpr(ctx, 0, (float)(ctx->fpr[3] + ctx->fpr[0]));
            write_f32(ctx, self + CURSOR_TGT1 + 8, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CURSOR_X));
            write_f32(ctx, self + CURSOR_TGT2, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CURSOR_Y));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, self + CURSOR_TGT2 + 4, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CURSOR_DEPTH));
            set_fpr(ctx, 0, (float)(ctx->fpr[3] + ctx->fpr[0]));
            write_f32(ctx, self + CURSOR_TGT2 + 8, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CURSOR_X));
            set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[0]));
            write_f32(ctx, self + CURSOR_TGT3, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CURSOR_Y));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, self + CURSOR_TGT3 + 4, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CURSOR_DEPTH));
            set_fpr(ctx, 0, (float)(ctx->fpr[3] + ctx->fpr[0]));
            write_f32(ctx, self + CURSOR_TGT3 + 8, ctx->fpr[0]);
            g_w32(ctx, self + TCAEFRM_TINT, 0xFFFFFFFFu);
            placed = true;
        } while (0);
    }
    /* otherwise hide the cursor (tint 0x00FFFFFF) */
    if (!placed) {
        ctx->gpr[3] = 0x01000000u;                                  /* lis r3,0x100 */
        g_w32(ctx, self + TCAEFRM_TINT, 0x00FFFFFFu);
    }
    /* a newly gained target snaps the shown corners to it, otherwise they lerp (factor 0.3) */
    if (snap != 0) {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CURSOR_SHOWN0, self + CURSOR_TGT0);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CURSOR_SHOWN1, self + CURSOR_TGT1);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CURSOR_SHOWN2, self + CURSOR_TGT2);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CURSOR_SHOWN3, self + CURSOR_TGT3);
    } else {
        set_fpr(ctx, 1, g_f32(ctx, CURSOR_F32_0_3));
        guest_call(ctx, PSO3_Vec3_LerpInPlace, self + CURSOR_SHOWN0, self + CURSOR_TGT0);
        set_fpr(ctx, 1, g_f32(ctx, CURSOR_F32_0_3));
        guest_call(ctx, PSO3_Vec3_LerpInPlace, self + CURSOR_SHOWN1, self + CURSOR_TGT1);
        set_fpr(ctx, 1, g_f32(ctx, CURSOR_F32_0_3));
        guest_call(ctx, PSO3_Vec3_LerpInPlace, self + CURSOR_SHOWN2, self + CURSOR_TGT2);
        set_fpr(ctx, 1, g_f32(ctx, CURSOR_F32_0_3));
        guest_call(ctx, PSO3_Vec3_LerpInPlace, self + CURSOR_SHOWN3, self + CURSOR_TGT3);
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

enum { DICE_FLAGS = 0x54, DICE_CARD_ID = 0xD8, DICE_ROLL = 0xDC, DICE_ROLL_TICKS = 0xE0, DICE_TEXT_BUF = 0xE4, DICE_TEXT_OBJ = 0x1E4, DICE_TRACKER = 0x1E8 };   /* TDiceFrameAnim fields */
enum { DICE_ANIM_106 = 0x106, DICE_ANIM_11B = 0x11B, DICE_TEXT_OBJ_SIZE = 0x238 };   /* sprite ids (0x106 when field +0x6C is set); size of the dice text object */

/** 8026B3F8 PSO3_TDiceFrameAnim_Update (170 instructions). r3 = dice frame. Updates the frame, finds the active action
 * record of the player's card, picks the animation id (0x106 / 0x11b, or -1 when none), rebuilds the sprite when it
 * changes, and fills the layout text / roll tracker / card dice text object. */
void port_TDiceFrameAnim_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_TCAeFrm_Update_8021DAD0, self);
    u32 rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
    const u32 index = (u32)g_s16(ctx, rect + 4);
    ctx->gpr[30] = index;
    const u32 card = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self), index);
    ctx->gpr[30] = card;
    guest_call(ctx, PSO3_Obj_GetSub20_Thunk, self);
    const u32 list = guest_call(ctx, PSO3_List_FindLastKind2_801E58CC, card);
    ctx->gpr[31] = list;
    s32 anim = -1;                                                            /* r28 */
    int found = 0;
    if (list != 0) {
        u32 rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, list);
        if (g_u32(ctx, rec) == 0xA) {
            rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, list);
            if (g_u32(ctx, rec + ANIMREC_FLAGS) != 0) {
                g_w32(ctx, self + TCAEFRM_TINT, 0xFFFFFFFFu);
                const u32 field = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, list);
                anim = g_u32(ctx, field + ACTIVEFIELD_6C) != 0 ? DICE_ANIM_106 : DICE_ANIM_11B;
                found = 1;
            }
        }
    }
    if (!found) {
        ctx->gpr[3] = 0x01000000u;                                            /* lis r3, 0x100 */
        anim = -1;
        g_w32(ctx, self + TCAEFRM_TINT, 0x00FFFFFFu);
    }
    /* rebuild the sprite when the animation changed */
    ctx->gpr[28] = (u32)anim;
    if ((s32)g_u32(ctx, self + TCAEFRM_ANIM_ID) != anim && (anim >= 0 || (g_u32(ctx, self + DICE_FLAGS) & 0xF0000000u) == 0)) {
        g_w32(ctx, self + DICE_ROLL_TICKS, 0);
        g_w32(ctx, self + TCAEFRM_ANIM_ID, (u32)anim);
        guest_call(ctx, PSO3_TCAeFrm_RebuildSprite_8021DFF4, self, anim == DICE_ANIM_106 ? 1u : 0x10u);
    }
    /* fill the layout: roll text, roll tracker and the dice text object */
    const u32 layout = guest_call(ctx, PSO3_Object_ProcessM_80214604, self);
    ctx->gpr[30] = layout;
    if (layout != 0 && anim >= 0) {
        const u32 field = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, list);
        g_w32(ctx, self + DICE_ROLL, g_u32(ctx, field + 8));
        g_w32(ctx, self + DICE_ROLL_TICKS, g_u32(ctx, self + DICE_ROLL_TICKS) + 1);
        guest_call(ctx, PSO3_AeAnim_ResetChannelFrames_8024EEAC, layout);
        const s32 roll = g_s32(ctx, self + DICE_ROLL);
        if (roll >= 0) guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layout, 0x11F, (u32)roll + 0xD0);   /* SetTextByIndex */
        guest_call(ctx, PSO3_DiceFrame_TrackRoll_8021462C, self + DICE_TRACKER, g_u32(ctx, self + DICE_ROLL), self);
        guest_call(ctx, SDK_strcpy, self + DICE_TEXT_BUF, GUEST_R2 - 0x3D48u);
        u32 rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, list);
        if ((s32)g_u32(ctx, self + DICE_CARD_ID) != (s32)g_u32(ctx, rec + 8)) {
            const u32 text = g_u32(ctx, self + DICE_TEXT_OBJ);
            if (text != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, text);
                g_w32(ctx, self + DICE_TEXT_OBJ, 0);
            }
            rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, list);
            g_w32(ctx, self + DICE_CARD_ID, g_u32(ctx, rec + 8));
        }
        if (guest_call(ctx, PSO3_Table_ContainsId100, g_u32(ctx, self + DICE_CARD_ID)) != 0) {
            const u32 text = g_u32(ctx, self + DICE_TEXT_OBJ);
            if (text != 0) {
                u32 part = guest_call(ctx, PSO3_Object_GetAt20B, text, 0);
                if (part != 0) {
                    guest_call(ctx, SDK_strcat, self + DICE_TEXT_BUF, part);
                    if (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) != 0) guest_call(ctx, SDK_strcat, self + DICE_TEXT_BUF, GUEST_R2 - 0x3D44u);
                    else guest_call(ctx, SDK_strcat, self + DICE_TEXT_BUF, GUEST_R2 - 0x3D40u);
                }
                part = guest_call(ctx, PSO3_Object_GetAt20B, g_u32(ctx, self + DICE_TEXT_OBJ), 1);
                if (part != 0) guest_call(ctx, SDK_strcat, self + DICE_TEXT_BUF, part);
            } else {
                u32 object = guest_call(ctx, PSO3_Heap_Alloc_80134514, DICE_TEXT_OBJ_SIZE);
                ctx->gpr[0] = object;
                if (object != 0) object = guest_call(ctx, PSO3_TCardPsoTextDice_Ctor, object, g_u32(ctx, self + DICE_CARD_ID));
                g_w32(ctx, self + DICE_TEXT_OBJ, object);
            }
        }
        guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk8, layout, 0x11D, self + DICE_TEXT_BUF);
    } else {
        const u32 text = g_u32(ctx, self + DICE_TEXT_OBJ);
        ctx->gpr[3] = text;
        if (text != 0 && (g_u32(ctx, self + DICE_FLAGS) & 0xF0000000u) == 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, text);
            g_w32(ctx, self + DICE_TEXT_OBJ, 0);
        }
    }
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8026B79C PSO3_TCardAssistClient_GetCardRecord (9 instructions). r4 = card id; returns the card table record
 * (PSO3_CardTable_GetRecordById_Thunk(id)). */
void port_TCardAssistClient_GetCardRecord(CPUState* ctx) {
    const u32 id = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    /* look the card up in the card table; the record stays in r3 */
    guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, id);
    port_frame_leave(ctx, 0x10);
}

/** 802747FC PSO3_Card_ValidateSet (469 instructions). Checks whether player `a4` may play card handle `a5` on the
 *  board (a6 = optional (x,y) square, a7 = required player index or -1). Returns 0 when legal, otherwise a negative
 *  error code (-0x7D bad argument/type, -0x76 blocked, -0x75 target invalid, -0x80 too costly, -0x77 too many
 *  uses, -0x7E bad square, -0x78 no direction, -0x5E no state). */
void port_Card_ValidateSet(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7];
    const u32 sp = port_frame_enter(ctx, 0x50);
    /* all the rule checks live in the helper; r3 = 0 when legal, else a negative error code */
    ctx->gpr[3] = (u32)h109_g2_validate(ctx, sp, self, a4, a5, a6, a7);
    port_frame_leave(ctx, 0x50);
}

enum { PSE_SOUND = 0x1C, PSE_POS = 0x20, PSE_CHANCE = 0x2C, PSE_FLAGS = 0x30 };   /* TPositionalSE fields: sound id, position vec3, play chance (float), flag word */
enum { PSE_FLAG_RANDOM_OFFSET = 1, PSE_FLAG_KEYED = 2, PSE_FLAG_POS_FROM_OBJ = 4, PSE_FLAGS_HAS_POS = 5 };
#define PSE_DEFAULT_POS G_PSE_DEFAULT_POS               /* vec3 (0.0, 0.0, 0.0) */
#define PSE_F32_1_32768 (GUEST_R2 - 0x3548)       /* f32 3.0517578125e-05 = 1/32768: random roll scale */

/** 802D10F0 PSO3_TPositionalSE_Update (120 instructions). Plays the sound of a positional sound object (r3).
 *  Flags at +0x30: bit0 = random offset, bit2 = position copied from +0x20, bit1 = play at once (keyed), else a random
 *  chance (+0x2C) per call; bits 0|2 (mask 5) pass the position vector to the sound call. The sound id is at +0x1C. */
void port_TPositionalSE_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    /* start from the default position, optionally randomised / taken from the object */
    {   /* default position vector from the table at 0x80422668 (lis -0x7fbe; addi 0x2668) */
        const u32 table = PSE_DEFAULT_POS;
        const u32 x = g_u32(ctx, table), y = g_u32(ctx, table + 4), z = g_u32(ctx, table + 8);
        ctx->gpr[4] = x; ctx->gpr[3] = y; ctx->gpr[0] = z;
        g_w32(ctx, sp + 8, x); g_w32(ctx, sp + 0x0C, y); g_w32(ctx, sp + 0x10, z);
    }
    if (g_u32(ctx, self + PSE_FLAGS) & PSE_FLAG_RANDOM_OFFSET) {              /* random offset */
        h109_g4_RandOffset(ctx, sp, 0x18, -0x34BC, 1, 8);
        h109_g4_RandOffset(ctx, sp, 0x20, -0x34E4, 0, 0x0C);
        h109_g4_RandOffset(ctx, sp, 0x28, -0x34BC, 1, 0x10);
    }
    if (g_u32(ctx, self + PSE_FLAGS) & PSE_FLAG_POS_FROM_OBJ)                /* take the position from the object */
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + 8, self + PSE_POS);
    const u32 flags = g_u32(ctx, self + PSE_FLAGS);
    ctx->gpr[3] = flags;
    /* play the sound: keyed (always) or with a random chance */
    if (flags & PSE_FLAG_KEYED) {                                /* keyed play */
        guest_call(ctx, PSO3_SE_PlayKeyed_80130424, g_u32(ctx, self + PSE_SOUND), self, (flags & PSE_FLAGS_HAS_POS) ? sp + 8 : 0, 0, 0);
    } else {                                        /* play with probability */
        const u32 r = guest_call(ctx, SDK_rand) ^ 0x80000000u;
        ctx->gpr[3] = r;
        g_w32(ctx, sp + 0x2C, r);
        ctx->gpr[0] = 0x43300000u;
        ctx->fpr[3] = read_f64(ctx, G_BIAS_80422708);
        g_w32(ctx, sp + 0x28, 0x43300000u);
        set_fpr(ctx, 1, g_f32(ctx, PSE_F32_1_32768));
        ctx->fpr[2] = read_f64(ctx, sp + 0x28);
        set_fpr(ctx, 0, g_f32(ctx, self + PSE_CHANCE));
        set_fpr(ctx, 2, (float)(ctx->fpr[2] - ctx->fpr[3]));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
        if (ctx->fpr[0] >= ctx->fpr[1]) {           /* f0 > f1 or f0 == f1 (NaN: no sound) */
            const u32 pos = (g_u32(ctx, self + PSE_FLAGS) & 5) ? sp + 8 : 0;
            guest_call(ctx, PSO3_SE_Play_80130608, g_u32(ctx, self + PSE_SOUND), pos, 0, 0);
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

enum { SPEECH_QUEUE = 0x1C, SPEECH_TIMERS = 0x80, SPEECH_TIMER_RESTART = 0x1E, SPEECHQ_COUNT = 0x50, RULES_SPEECH_OFF = 0xA };   /* speech object: queue, four player timers; rules flag that disables speech */
enum { STK_SPEECH_POPPED = 8, STK_SPEECH_ENTRIES = 0x10 };   /* popped entry; four 8-byte per-player entries */

/** 802F19C0 PSO3_Speech_Update (75 instructions). Per-frame update of the speech object: unless the rules disable it
 *  (rules+0xA != 0, which clears the queue count at +0x50 of the queue at self+0x1C), it ticks down the four per-player
 *  timers (self+0x80..0x8C), drains the queue keeping the last entry per valid player, and posts a chat line for every
 *  player with an entry, restarting that player's timer at 0x1E. */
void port_Speech_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];                       /* r31 */
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 rules = guest_call(ctx, PSO3_RuleMenu_GetCurrentRules);
    if (rules != 0 && (s8)g_u8(ctx, rules + RULES_SPEECH_OFF) != 0) {
        guest_call(ctx, PSO3_Object_Clear50, self + SPEECH_QUEUE);
        port_frame_leave(ctx, 0x50);
        return;
    }
    /* clear the four per-player entries and tick the four timers down */
    for (u32 k = 0; k < 4; k++) {
        guest_call(ctx, PSO3_Struct_InitMinus1, sp + STK_SPEECH_ENTRIES + k * 8);
        g_w32(ctx, self + SPEECH_TIMERS + k * 4, g_u32(ctx, self + SPEECH_TIMERS + k * 4) - 1);
    }
    /* drain the queue: the last entry of each valid player wins */
    while (guest_call(ctx, PSO3_SpeechQueue_Pop, self + SPEECH_QUEUE, sp + STK_SPEECH_POPPED) != 0) {
        if (guest_call(ctx, PSO3_AI_Sim_IsValidPlayerIndex_Thunk, (u32)g_s16(ctx, sp + STK_SPEECH_POPPED)) == 0) continue;   /* IsValidPlayerIndex_Thunk */
        const u32 dst = sp + STK_SPEECH_ENTRIES + ((u32)g_s16(ctx, sp + STK_SPEECH_POPPED) << 3);
        guest_call(ctx, PSO3_Struct_Copy6B, dst, sp + STK_SPEECH_POPPED);
    }
    for (u32 k = 0; k < 4; k++) {
        /* post a chat line for each player that has an entry and restart that player's timer */
        const u32 entry = sp + STK_SPEECH_ENTRIES + k * 8;            /* r27 */
        if (g_s32(ctx, entry + 4) == -1) continue;
        const u32 line = guest_call(ctx, PSO3_Speech_PickLine, self, entry);
        if (line == 0) continue;
        guest_call(ctx, PSO3_ChatLog_Post_Thunk, (u32)g_s16(ctx, entry) & 0xFFFFu, line);
        g_w32(ctx, self + ((u32)g_s16(ctx, entry) << 2) + SPEECH_TIMERS, SPEECH_TIMER_RESTART);
    }
    port_frame_leave(ctx, 0x50);
}

/** 802F201C PSO3_SpeechQueue_Pop (21 instructions). Pops the last entry (8 bytes) of the queue `self` (count at +0x50)
 *  into the buffer r4; returns 1 if an entry was copied, 0 if the queue was empty. */
void port_SpeechQueue_Pop(CPUState* ctx) {
    const u32 self = ctx->gpr[3], dst = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    const s32 count = g_s32(ctx, self + SPEECHQ_COUNT);
    if (count <= 0) {
        ctx->gpr[3] = 0;
    } else {
        g_w32(ctx, self + SPEECHQ_COUNT, (u32)(count - 1));
        const u32 src = self + (g_u32(ctx, self + SPEECHQ_COUNT) << 3);
        guest_call(ctx, PSO3_Struct_Copy6B, dst, src);
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x10);
}
