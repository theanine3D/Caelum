/* Hot-function batch116 (2026-11-25 recordings audit): next 50 most-called unported functions (pso_ep3_ports_batch116.md). */
#include "port.h"
/* DeckCardRow fields (named in readability round 3). */
enum {
    DECK_ROW_CARD_DATA = 0xC,   /* card data (0x3E bytes) of a deck card table row */
};

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Offsets in the TCardEntryMenu object and in the deck-selection packet used by 8028BAF8. */
enum {
    H116_MENU_FLAGS_A8 = 0xA8,      /* byte copied into packet +0x11 */
    H116_MENU_STAGE_B0 = 0xB0,
    H116_MENU_SLOT_B4 = 0xB4,       /* byte copied into packet +0x46 */
    H116_MENU_STAGE_C0 = 0xC0,
    H116_MENU_STAGE_D8 = 0xD8,
    H116_MENU_PENDING = 0x158       /* pending-send counter (int); cleared once the packet is sent */
};

/* PSO3_TCardEntryMenu_SendDeckSelection: the int-to-float magic high word (see port_Rand_SignedRange). */
#define I2F_MAGIC_HI 0x43300000u
/* The packet built on the stack by PSO3_TCardEntryMenu_SendDeckSelection (header at sp+8, body at sp+0x14). */
enum {
    STK_DECK_HEADER = 0x8,          /* packet header, filled by GetGlobalByte6CC8_ThunkE */
    STK_DECK_NOT_BATTLE = 0x10,     /* byte: 1 outside card battles */
    STK_DECK_MENU_FLAGS = 0x11,     /* byte: copy of the menu's H116_MENU_FLAGS_A8 */
    STK_DECK_OBJECT = 0x12,         /* byte: the menu's object id */
    STK_DECK_BODY = 0x14,           /* start of the 0x80-byte body (cleared first) */
    STK_DECK_KIND_A = 0x14,         /* body bytes 0/1: kind of the selection */
    STK_DECK_KIND_B = 0x15,
    STK_DECK_PLAYER = 0x16,         /* byte: player index (r30) */
    STK_DECK_LOCAL_PLAYER = 0x17,   /* byte: the local player index */
    STK_DECK_PLAYER_NAME = 0x18,    /* 0x14 chars */
    STK_DECK_CARD_NAME = 0x2C,      /* 0x19 chars */
    STK_DECK_CARD_TYPE = 0x45,      /* byte from the card table */
    STK_DECK_SLOT = 0x46,           /* byte: copy of the menu's H116_MENU_SLOT_B4 */
    STK_DECK_BYTE_47 = 0x47,
    STK_DECK_HALF_48 = 0x48,
    STK_DECK_HALF_4A = 0x4A,
    STK_DECK_CARD_DATA = 0x4C,      /* 0x3E bytes of card data */
    STK_DECK_WORD_8C = 0x8C,
    STK_DECK_HALF_90 = 0x90,
    STK_DECK_HALF_92 = 0x92,
    STK_DECK_I2F_HI = 0x98,         /* int-to-float scratch double of the pending counter */
    STK_DECK_I2F_LO = 0x9C,
    DECKMODE_PLAYER_ONLY = 0,       /* only the player (name) is sent */
    DECKMODE_STAGE_RECORD = 1,      /* a stage record */
    DECKMODE_COPY_BLOCK = 2,        /* a copied record block */
    DECKMODE_CARD_ENTRY = 3,        /* battle stats / deck-edit card */
    DECKMODE_EMPTY = 4,             /* empty selection */
    DECK_BODY_SIZE = 0x80,
    DECK_NAME_LEN = 0x14,
    DECK_CARD_NAME_LEN = 0x19,
    DECK_CARD_DATA_SIZE = 0x3E,
    DECK_SEND_COOLDOWN = 0x96,      /* frames */
    DECK_CARD_ROW = 0x70,           /* stride of the card table rows */
};
#define DECK_RECORD_SOURCE G_DECK_RECORD_SOURCE  /* record block copied for mode 2 */
#define DECK_CARD_TABLE G_USERDECK_TABLE     /* rows of 0x70 bytes: +0 text id, +0xC card data */

/* Names shared with the other port files (same field of the same class = same name). */
enum {
    CEM_DECK_WIN = 0x74,            /* TCardEntryMenu: deck window */
    CEM_OPP_WIN = 0x78,             /* TCardEntryMenu: opponent window */
    DECKLIST_CARDS = 0x14,          /* GetBattleStats result: card list of the deck */
    GAMEDATA_TIME_PLAYED = 0xC,     /* current game data: play time */
    CINFO_GD_CARD_SHORTS = 0x1148,  /* current game data: 7 shorts of the card record */
    RULEREC_OPT_B = 0x5A11,         /* global rule record: s8 rule options, 2 bytes per slot */
    PLAYER_STATE = 0x324,           /* TObjPlayer: s16 state */
    OBJ_VTABLE = 0x18,              /* every game object: vtable pointer */
    VT_ACTIVATE = 0x20              /* vtable slot: activate(self) */
};

/* helper from draft 1 */
/* body of PSO3_TCardEntryMenu_SendDeckSelection; the caller saves and restores r26..r31 */
static void h116_g1_SendDeckBody(CPUState* ctx, const u32 sp, const u32 self, const u32 mode, const u32 arg5,
                                 const u32 arg6, const u32 arg7) {
    u32 r26 = arg5, r27 = 0, r28 = arg6, r29 = mode, r30 = 0;
    ctx->gpr[31] = self; ctx->gpr[29] = mode; ctx->gpr[26] = arg5; ctx->gpr[28] = arg6;

    /* in a card battle wait until the pending counter reaches the limit (30), unless forced (arg7) */
    if (arg7 == 0 && guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
        g_w32(ctx, sp + STK_DECK_I2F_HI, I2F_MAGIC_HI);
        g_w32(ctx, sp + STK_DECK_I2F_LO, g_u32(ctx, self + H116_MENU_PENDING) ^ 0x80000000u);
        const double bias = read_f64(ctx, G_CARDENTRY_INT_TO_DOUBLE_BIAS);                      /* lis -0x7fbe; lfd -0x1d68 */
        const float limit = g_f32(ctx, GUEST_R2 - 0x3B80u);
        set_fpr(ctx, 2, bias);
        set_fpr(ctx, 0, limit);
        const float pending = (float)(read_f64(ctx, sp + STK_DECK_I2F_HI) - bias);     /* fsubs f1, f1, f2 */
        set_fpr(ctx, 1, pending);
        ctx->gpr[3] = 0x80420000u;                                        /* lis r3,-0x7fbe */
        if (pending < limit) return;                                      /* fcmpo + blt: nothing to send yet */
    }

    /* packet header and common fields: who sends, the object id, the player name */
    r30 = guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) ? (u32)(s32)(s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex) : arg5;  /* local player index */
    ctx->gpr[30] = r30;
    r26 = guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) == 0;                              /* not a card battle */
    ctx->gpr[26] = r26;
    guest_call(ctx, PSO3_GetGlobalByte6CC8_ThunkE, sp + STK_DECK_HEADER);                                 /* PSO3_GetGlobalByte6CC8_ThunkE: packet header */
    r27 = sp + STK_DECK_BODY;
    ctx->gpr[27] = r27;
    guest_call(ctx, SDK_memset, r27, 0, DECK_BODY_SIZE);                           /* memset(packet body, 0, 0x80) */
    g_w8(ctx, sp + STK_DECK_OBJECT, guest_call(ctx, PSO3_Object_Get1c, self));
    g_w8(ctx, sp + STK_DECK_NOT_BATTLE, guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) == 0);
    g_w8(ctx, sp + STK_DECK_MENU_FLAGS, g_u32(ctx, self + H116_MENU_FLAGS_A8));
    g_w8(ctx, sp + STK_DECK_PLAYER, r30);
    g_w8(ctx, sp + STK_DECK_LOCAL_PLAYER, r29 == DECKMODE_CARD_ENTRY ? r30 : (u32)(s32)(s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex));

    u32 name = 0;
    if (r29 == DECKMODE_PLAYER_ONLY || r29 == DECKMODE_CARD_ENTRY) name = guest_call(ctx, PSO3_NameString_Get, r26, r30);
    ctx->gpr[3] = name;
    if (name) guest_call(ctx, SDK_strncpy, sp + STK_DECK_PLAYER_NAME, name, DECK_NAME_LEN);        /* strncpy(player name) */
    else guest_call(ctx, SDK_strncpy, sp + STK_DECK_PLAYER_NAME, g_u32(ctx, G_DECK_PLAYER_NAME_DEFAULT), DECK_NAME_LEN);

    /* the per-mode part of the packet */
    switch ((s32)r29) {
    case DECKMODE_PLAYER_ONLY:
        g_w8(ctx, sp + STK_DECK_KIND_A, 1);
        g_w8(ctx, sp + STK_DECK_KIND_B, 1);
        break;
    case DECKMODE_STAGE_RECORD: {
        r28 = guest_call(ctx, PSO3_Stage_GetRecordPtr, self, g_u32(ctx, self + H116_MENU_STAGE_D8),
                         g_u32(ctx, self + H116_MENU_STAGE_C0), g_u32(ctx, self + H116_MENU_STAGE_B0)); /* PSO3_Stage_GetRecordPtr */
        ctx->gpr[28] = r28;
        if (r28 == 0) return;
        g_w8(ctx, sp + STK_DECK_KIND_A, 2);
        g_w8(ctx, sp + STK_DECK_KIND_B, 2);
        const u32 half = guest_call(ctx, PSO3_Object_GetSignedHalf4C, r28);               /* PSO3_Object_GetSignedHalf4C (r3 = record) */
        g_w8(ctx, sp + STK_DECK_CARD_TYPE, guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk4, half));
        g_w16(ctx, sp + STK_DECK_HALF_4A, (u32)g_s16(ctx, r28 + 0x6A));
        g_w16(ctx, sp + STK_DECK_HALF_48, (u32)g_s8(ctx, r28 + 0x68));
        const u32 text = guest_call(ctx, PSO3_Text_GetGroup34Safe, g_u32(ctx, r28));
        guest_call(ctx, SDK_strncpy, sp + STK_DECK_CARD_NAME, text, DECK_CARD_NAME_LEN);              /* strncpy(card name) */
        guest_call(ctx, SDK_memmove, sp + STK_DECK_CARD_DATA, r28 + 4, DECK_CARD_DATA_SIZE);           /* memmove(card data) */
        break;
    }
    case DECKMODE_COPY_BLOCK:
        guest_call(ctx, PSO3_Record_CopyBlockAlt, r27, DECK_RECORD_SOURCE);                   /* lis -0x7fb1; addi 0x2490 */
        break;
    case DECKMODE_EMPTY:
        ctx->gpr[3] = 0;
        g_w8(ctx, sp + STK_DECK_KIND_A, 0);
        g_w8(ctx, sp + STK_DECK_KIND_B, 1);
        break;
    case DECKMODE_CARD_ENTRY: {
        r26 = 0; r29 = 0; r27 = 0;
        u32 r3;
        if ((s32)r28 < 0x19) {
            r3 = 0;
            if ((s32)r28 >= 0) {
                r3 = guest_call(ctx, PSO3_GetBattleStats_Thunk3, r30, r28);
                r29 = g_u32(ctx, r3 + 0x78);
                r27 = r3;
                r26 = r3 + DECKLIST_CARDS;
            }
            if (r3 == 0) {
                r26 = 0xFFFFFFFFu;
                r3 = guest_call(ctx, PSO3_Global_GetLoadedStruct35b0);
                if (r3 != 0) {
                    r3 = g_u8(ctx, r3 + 0x1C0);
                    if ((s8)r3 >= 0) {
                        r29 = (u32)(s32)(s8)r3;
                        if ((s32)r29 < 4) {
                            r3 = guest_call(ctx, PSO3_GetGlobal4150);
                            r28 = r3;
                            if (r29 != 0xFFFFFFFFu && r28 != 0) {
                                r3 = guest_call(ctx, PSO3_TCDeckEdit_Get5A44, r28);
                                if (r3 != 0) r26 = (u32)(s32)g_s8(ctx, r28 + r29 * 2 + RULEREC_OPT_B);
                            }
                        }
                    }
                }
                const u32 table = DECK_CARD_TABLE;                            /* lis -0x7fbe; addi 0x468c */
                if (r26 == 0xFFFFFFFFu || r26 == 0) {
                    r29 = 0;
                    r26 = table + DECK_ROW_CARD_DATA;
                    r27 = guest_call(ctx, PSO3_Text_GetGroup34Safe, g_u32(ctx, table));
                } else {
                    r29 = 0;
                    r26 = table + 0x7C;
                    r27 = guest_call(ctx, PSO3_Text_GetGroup34Safe, g_u32(ctx, table + DECK_CARD_ROW));
                }
            }
        } else {
            const u32 row = DECK_CARD_TABLE + (r28 - 0x19) * DECK_CARD_ROW;            /* lis -0x7fbe; addi 0x468c */
            r29 = 0;
            r26 = row + DECK_ROW_CARD_DATA;
            r27 = guest_call(ctx, PSO3_Text_GetGroup34Safe, g_u32(ctx, row));
        }
        ctx->gpr[26] = r26; ctx->gpr[27] = r27; ctx->gpr[28] = r28; ctx->gpr[29] = r29;
        r28 = 0;
        ctx->gpr[28] = 0;
        r3 = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, r30);
        if (r3 != 0) r28 = guest_call(ctx, PSO3_Status_GetRatingDisplay, r3);
        g_w8(ctx, sp + STK_DECK_KIND_A, 2);
        g_w8(ctx, sp + STK_DECK_KIND_B, 1);
        g_w8(ctx, sp + STK_DECK_SLOT, g_u32(ctx, self + H116_MENU_SLOT_B4));
        g_w8(ctx, sp + STK_DECK_CARD_TYPE, guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk4, (u32)g_s16(ctx, r26)));
        g_w8(ctx, sp + STK_DECK_BYTE_47, r29);
        g_w16(ctx, sp + STK_DECK_HALF_4A, r28);
        guest_call(ctx, SDK_memmove, sp + STK_DECK_CARD_DATA, r26, DECK_CARD_DATA_SIZE);               /* memmove(card data) */
        guest_call(ctx, SDK_strncpy, sp + STK_DECK_CARD_NAME, r27, DECK_CARD_NAME_LEN);               /* strncpy(card name) */
        r3 = guest_call(ctx, PSO3_GetCurrentGameData, r30);
        if (r3 != 0) {
            g_w32(ctx, sp + STK_DECK_WORD_8C, g_u32(ctx, r3 + GAMEDATA_TIME_PLAYED));
            g_w16(ctx, sp + STK_DECK_HALF_90, g_u16(ctx, r3 + CINFO_GD_CARD_SHORTS));
            g_w16(ctx, sp + STK_DECK_HALF_92, g_u16(ctx, r3 + CINFO_GD_CARD_SHORTS + 2));
        }
        break;
    }
    default:
        return;                                                           /* unknown mode: nothing is sent */
    }

    /* send it, flag the child windows, start the send cooldown, clear the pending counter */
    guest_call(ctx, PSO3_Object_ProcessSub4268);
    u32 child = g_u32(ctx, self + 0x6C);
    if (child) guest_call(ctx, PSO3_TWindowBase_SetFlag40, child);
    child = g_u32(ctx, self + CEM_DECK_WIN);
    if (child) guest_call(ctx, PSO3_TWindowBase_SetFlag40, child);
    child = g_u32(ctx, self + CEM_OPP_WIN);
    if (child) guest_call(ctx, PSO3_TWindowBase_SetFlag40, child);
    guest_call(ctx, PSO3_TCardEntryMenu_SetSendCooldown, self, DECK_SEND_COOLDOWN);
    guest_call(ctx, PSO3_Net_SendPacketTraced_Thunk9, sp + STK_DECK_HEADER);
    g_w32(ctx, self + H116_MENU_PENDING, 0);
}

/* helper from draft 4 */
/* ---- batch116 group 4 helpers ---- */

/* fmadds a*b+add (single precision, fused) */
static float h116_g4_fma(CPUState* c, float a, float b, float add) {
    double value = 0.0;
    ppc_fma(c, a, b, add, true, false, false, &value);   /* CHECK: a trapping FP exception (FPSCR VE) would leave the destination unchanged in the original */
    return (float)value;
}

/* The int-to-float idiom: writes the 0x43300000 bias words at off(sp) / off+4(sp) (low word = value ^ 0x80000000)
 * and returns (float)(double - bias) like lfd + fsubs. */
static float h116_g4_i2f(CPUState* c, u32 sp, u32 off, u32 value, int low_first) {
    const double bias = read_f64(c, G_INT2F_SIGNED_CDA8);              /* lis r4,-0x7fbe; lfd -0x3258(r4) */
    if (low_first) {
        g_w32(c, sp + off + 4, value ^ 0x80000000u);
        g_w32(c, sp + off, 0x43300000u);
    } else {
        g_w32(c, sp + off, 0x43300000u);
        g_w32(c, sp + off + 4, value ^ 0x80000000u);
    }
    return (float)(read_f64(c, sp + off) - bias);
}

/* fctiwz f0 -> stfd at off(sp); returns the low word (lwz off+4) */
static u32 h116_g4_fctiwz_store(CPUState* c, u32 sp, u32 off, float value) {
    union { double d; u64 u; } x = { value };
    u64 bits = x.u;
    ppc_fctiw(c, value, true, &bits);
    g_w32(c, sp + off, (u32)(bits >> 32));
    g_w32(c, sp + off + 4, (u32)bits);
    return g_u32(c, sp + off + 4);
}

/* helper from draft 5 */
/* PSO3_CardReq_ExecAction_SetEventCode: writes `value` (width 4) at +off of the active action record */
static void h116_g5_rec_w32(CPUState* ctx, u32 self, u32 off, u32 value) {
    const u32 rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, self);
    g_w32(ctx, rec + off, value);
}
static void h116_g5_rec_w16(CPUState* ctx, u32 self, u32 off, u32 value) {
    const u32 rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, self);
    g_w16(ctx, rec + off, value);
}

/* The int-to-float idiom (see I2F_MAGIC_HI): bias double and constants of PSO3_Rand_SignedRange. */
#define RAND_BIAS_F64 G_RAND_BIAS_F64               /* f64 4503601774854144.0 = 2^52 + 2^31: the int-to-float bias */
#define RAND_F32_SCALE (GUEST_R2 - 0x79BCu)     /* f32 2^-15 (3.0517578125e-05): maps rand() 0..32767 to 0..1 */
#define RAND_F32_ONE_HALF (GUEST_R2 - 0x79B4u)  /* f32 0.5 */
#define RAND_F32_TWO (GUEST_R2 - 0x79B8u)       /* f32 2.0 */
enum { STK_RAND_MAGIC_HI = 0x8, STK_RAND_MAGIC_LO = 0xC };   /* the magic double on the stack */

/** 8003B958 PSO3_Rand_SignedRange (21 instructions). Draws rand() and maps it to a float in -1..1:
 *  f1 = 2.0 * (rand * 2^-15 - 0.5), the constants coming from the float pool (the int-to-float magic double
 *  does the conversion). Arguments: none. Returns the float in f1 (r3 = rand ^ 0x80000000 as left by the idiom). */
void port_Rand_SignedRange(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* rand() 0..32767, biased so the signed int-to-float trick works */
    const u32 biased = guest_call(ctx, SDK_rand) ^ 0x80000000u;       /* rand(); xoris r3,r3,0x8000 */
    ctx->gpr[3] = biased;
    g_w32(ctx, sp + STK_RAND_MAGIC_HI, I2F_MAGIC_HI);                                      /* lis r0,0x4330 */
    g_w32(ctx, sp + STK_RAND_MAGIC_LO, biased);
    /* convert to float and map to the range -1..1 (f1 = 2 * (rand / 32768 - 0.5)) */
    ctx->gpr[4] = 0x803F0000u;                                            /* lis r4,-0x7fc1 */
    const double bias = read_f64(ctx, RAND_BIAS_F64);                          /* lis -0x7fc1; lfd -0x7d08 */
    set_fpr(ctx, 2, g_f32(ctx, RAND_F32_SCALE));
    const double magic = read_f64(ctx, sp + STK_RAND_MAGIC_HI);
    set_fpr(ctx, 1, g_f32(ctx, RAND_F32_ONE_HALF));
    set_fpr(ctx, 3, (float)(magic - bias));                                 /* fsubs f3, f0, f3 */
    set_fpr(ctx, 0, g_f32(ctx, RAND_F32_TWO));
    double value;
    if (ppc_fma(ctx, ctx->fpr[2], ctx->fpr[3], ctx->fpr[1], true, true, false, &value))
        set_fpr(ctx, 1, value);                                             /* fmsubs f1, f2, f3, f1 */
    set_fpr(ctx, 1, (float)(ctx->fpr[0] * ctx->fpr[1]));                    /* fmuls f1, f0, f1 */
    port_frame_leave(ctx, 0x10);
}

/* Offsets in a Bits32 holder object (a bit set followed by a 4-element array). */
enum {
    BITS32_BITS = 0x4,              /* the Bits32 sub-object */
    BITS32_ARRAY = 0x8,             /* the 4-element array (element size 4) */
};

/** 800DC170 PSO3_Bits32_ConstructArray (23 instructions). Constructs the Bits32 sub-object at +4, the 4-element array at +8
 *  (element size 4, constructor 0x800DC1CC, destructor 0x800DC074) and clears the bits. Returns self. */
void port_Bits32_ConstructArray(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* construct the bit set, the array, then clear the bits */
    guest_call(ctx, PSO3_Bits32_Ctor, self + BITS32_BITS);
    guest_call(ctx, SDK___construct_array, self + BITS32_ARRAY, PSO3_Object_ProcessC /* lis -0x7ff2; addi -0x3e34 */,
               PSO3_SysFree_Thunk33 /* lis -0x7ff2; addi -0x3f8c */, 4, 4);             /* __construct_array */
    guest_call(ctx, PSO3_Bits32_Clear_Thunk4, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Offsets in the player object (TObjPlayer) and the bits of its action flag set. */
enum {
    TOBJPLAYER_ACT_FLAGS = 0x5EC,   /* bit set of pending action flags */
    TOBJPLAYER_FLAG_FORCE_STOP = 0x4, /* bit 4: the action must be stopped */
};

/** 800E8124 PSO3_PlayerAct_Run_ForceStop (22 instructions). If the player object (r3) has flag bit 4 set in the
 * bit set at +0x5EC, clears it and calls PSO3_TObjPlayer_DoAction(self, 1, 0). Returns the last callee's r3
 * (0 when the flag was not set). */
void port_PlayerAct_Run_ForceStop(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* is the force-stop flag set? then clear it and run the action with (1, 0) */
    const u32 test = guest_call(ctx, PSO3_Bits32_Test_8001968C, self + TOBJPLAYER_ACT_FLAGS, TOBJPLAYER_FLAG_FORCE_STOP);
    if (test != 0) {
        guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + TOBJPLAYER_ACT_FLAGS, TOBJPLAYER_FLAG_FORCE_STOP);
        ctx->gpr[3] = guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 1, 0);
    } else {
        ctx->gpr[3] = test;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define STAT_CAP_TABLE G_CLASS_TABLE_STRIDE24      /* 12 rows of stat caps, one per class */
enum { STAT_CAP_ROW_SIZE = 0x24 };

/** 800EF3E8 PSO3_GetStatCapTable (13 instructions). Returns the address of the 0x24-byte stat-cap row of the
 *  (clamped 0..11) class index. Argument r3 = class index. Returns r3 = 0x803ED790 + index * 0x24. */
void port_GetStatCapTable(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* clamp the class index to 0..11 */
    const s32 index = (s8)guest_call(ctx, PSO3_TObjPlayer_ClampIndex0To11, arg);
    ctx->gpr[3] = STAT_CAP_TABLE + (u32)(index * STAT_CAP_ROW_SIZE);                      /* lis r3,-0x7fc1; addi r0,r3,-0x2870 */
    port_frame_leave(ctx, 0x10);
}

#define G_FLAGS4_OBJECT G_QUEST_FILE_MODE_RUN   /* r13-0x5490: pointer to the object whose flag word bit 1 gets cleared */

/** 8010004C PSO3_Flags4_ClearBit1_Thunk2 (11 instructions). If the global at -0x5490(r13) is non-null, calls
 *  PSO3_Flags4_ClearBit1 on it. Returns that call's result, or 0. */
void port_Flags4_ClearBit1_Thunk2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 object = g_u32(ctx, G_FLAGS4_OBJECT);
    ctx->gpr[3] = object;
    if (object != 0) guest_call(ctx, PSO3_Flags4_ClearBit1, object);
    port_frame_leave(ctx, 0x10);
}

/* Stack slots of port_QOp_CE_npc_crptalk_id: the converted position and angle, and the int-to-float scratch doubles. */
enum {
    STK_NPC_POS_X = 0x8, STK_NPC_POS_Y = 0xC, STK_NPC_POS_Z = 0x10,   /* f32 position handed to the callees */
    STK_NPC_CVT_X_HI = 0x18, STK_NPC_CVT_X_LO = 0x1C,                 /* int-to-float scratch double of x */
    STK_NPC_CVT_Y_HI = 0x20, STK_NPC_CVT_Y_LO = 0x24,
    STK_NPC_CVT_Z_HI = 0x28, STK_NPC_CVT_Z_LO = 0x2C,
    STK_NPC_CVT_ANGLE_HI = 0x30, STK_NPC_CVT_ANGLE_LO = 0x34,
    STK_NPC_ANGLE_HI = 0x38, STK_NPC_ANGLE_LO = 0x3C,                 /* fctiwz result: the angle as integer */
    NPC_OBJECT_SIZE = 0xDB8,        /* heap size of a TObjPlayer */
    NPC_TASK_SIZE = 0x48,           /* heap size of the wrapper task */
};
#define QOP_I2F_BIAS_F64 G_I2F_BIAS_SIGNED            /* f64 2^52 + 2^31: the int-to-float bias */
#define QOP_F32_ANGLE_UNITS (GUEST_R2 - 0x6770) /* f32 182.0444 = 65536 / 360: angle units per degree */

/** 8010850C PSO3_QOp_CE_npc_crptalk_id (114 instructions). Quest opcode: reads 7 script registers starting at the
 *  register index in the argument (x, y, z as floats, a facing angle scaled to an integer, a flag, a template id and
 *  an NPC id), creates an NPC player object (TObjPlayer) from the template, places and initialises it, optionally
 *  marks it as a deferred-flag NPC, and wraps it in a small task object. Argument: r3 = first register index. */
void port_QOp_CE_npc_crptalk_id(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    const u32 idx = arg & 0xFF;
    const u32 regs = g_u32(ctx, G_QOPC_REGS_PTR);                   /* script register file */
    const double bias = read_f64(ctx, QOP_I2F_BIAS_F64);                   /* lis -0x7fc1; lfd -0x88: 0x4330000080000000 */
    const float scale = g_f32(ctx, QOP_F32_ANGLE_UNITS);
    set_fpr(ctx, 1, scale);
    ctx->fpr[2] = bias;
    g_w32(ctx, sp + STK_NPC_CVT_X_HI, I2F_MAGIC_HI);
    g_w32(ctx, sp + STK_NPC_CVT_Y_HI, I2F_MAGIC_HI);
    g_w32(ctx, sp + STK_NPC_CVT_Z_HI, I2F_MAGIC_HI);
    g_w32(ctx, sp + STK_NPC_CVT_ANGLE_HI, I2F_MAGIC_HI);
    /* script registers idx..idx+6 = x, y, z, facing angle (degrees), flag, template id, NPC id.
     * x, y, z: register values converted to float and stored at sp+8, sp+0xC, sp+0x10 */
    g_w32(ctx, sp + STK_NPC_CVT_X_LO, g_u32(ctx, regs + idx * 4) ^ 0x80000000u);
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_NPC_CVT_X_HI) - bias));
    write_f32(ctx, sp + STK_NPC_POS_X, ctx->fpr[0]);
    g_w32(ctx, sp + STK_NPC_CVT_Y_LO, g_u32(ctx, regs + (idx + 1) * 4) ^ 0x80000000u);
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_NPC_CVT_Y_HI) - bias));
    write_f32(ctx, sp + STK_NPC_POS_Y, ctx->fpr[0]);
    g_w32(ctx, sp + STK_NPC_CVT_Z_LO, g_u32(ctx, regs + (idx + 2) * 4) ^ 0x80000000u);
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_NPC_CVT_Z_HI) - bias));
    write_f32(ctx, sp + STK_NPC_POS_Z, ctx->fpr[0]);
    /* the 4th register is the facing angle: converted to float, scaled to angle units, truncated to an int */
    const u32 slot3 = g_u32(ctx, regs + (idx + 3) * 4);
    const u32 flag = g_u32(ctx, regs + (idx + 4) * 4);             /* r27 */
    const u32 templ = g_u32(ctx, regs + (idx + 5) * 4);            /* r28 */
    const u32 npcId = g_u32(ctx, regs + (idx + 6) * 4);            /* r29 */
    g_w32(ctx, sp + STK_NPC_CVT_ANGLE_LO, slot3 ^ 0x80000000u);
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_NPC_CVT_ANGLE_HI) - bias));
    set_fpr(ctx, 0, (float)((double)scale * ctx->fpr[0]));
    {
        u64 conv;                                                  /* fctiwz */
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &conv)) {
            union { u64 u; double d; } v = { conv };
            ctx->fpr[0] = v.d;
        }
        union { double d; u64 u; } bits = { ctx->fpr[0] };
        g_w32(ctx, sp + STK_NPC_ANGLE_HI, (u32)(bits.u >> 32));
        g_w32(ctx, sp + STK_NPC_ANGLE_LO, (u32)bits.u);
    }
    const u32 angle = g_u32(ctx, sp + STK_NPC_ANGLE_LO);                       /* r30 */
    ctx->gpr[27] = flag; ctx->gpr[28] = templ; ctx->gpr[29] = npcId; ctx->gpr[30] = angle;

    /* build the NPC: select the template table, allocate and construct the player object */
    guest_call(ctx, PSO3_TAdDrawLineTask_SetFlag4_Thunk);                                  /* TAdDrawLineTask_SetFlag4_Thunk */
    ctx->gpr[3] = guest_call(ctx, PSO3_Table42_GetPtr1560, templ);             /* Table42_GetPtr1560 */
    guest_call(ctx, PSO3_Global_Set6978, ctx->gpr[3]);                     /* Global_Set6978 */
    u32 npc = guest_call(ctx, PSO3_Heap_Alloc_80134514, NPC_OBJECT_SIZE);                 /* Heap_Alloc */
    ctx->gpr[31] = npc;
    if (npc) {
        const u32 preset = guest_call(ctx, PSO3_NpcTemplate_LoadPreset, templ);    /* NpcTemplate_LoadPreset */
        npc = guest_call(ctx, PSO3_TObjPlayer_Ctor2, npc, g_u32(ctx, G_ADLINE_TREE_A), npcId, 6, preset); /* TObjPlayer_Ctor2 */
        ctx->gpr[31] = npc;
    }
    if (npc) {
        /* place it, register it in the table, run its virtual init */
        g_w16(ctx, npc + PLAYER_STATE, 6);
        guest_call(ctx, PSO3_TObjPlayer_SendSub24_WarpPos, npcId & 0xFFFF, sp + STK_NPC_POS_X, angle);   /* TObjPlayer_SendSub24_WarpPos */
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_NPC_POS_X));
        set_fpr(ctx, 2, g_f32(ctx, sp + STK_NPC_POS_Y));
        set_fpr(ctx, 3, g_f32(ctx, sp + STK_NPC_POS_Z));
        guest_call(ctx, PSO3_Table_SetEntry14, npcId & 0xFFFF, angle);           /* Table_SetEntry14 (f1..f3 = x, y, z) */
        const u32 method = g_u32(ctx, g_u32(ctx, npc + OBJ_VTABLE) + VT_ACTIVATE);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, npc);                                  /* virtual method +0x20 */
        if (flag == 1) {
            guest_call(ctx, PSO3_TObjPlayer_DeferredFlagTask_Create, npc);                         /* TObjPlayer_DeferredFlagTask_Create */
            guest_call(ctx, PSO3_TObjNpcPlayerChar_SetNpcFlag, npc);                         /* TObjNpcPlayerChar_SetNpcFlag */
        }
    }
    /* wrap the NPC in a small task object */
    if (npc) {
        const u32 task = guest_call(ctx, PSO3_Heap_Alloc_80134514, NPC_TASK_SIZE);           /* Heap_Alloc */
        if (task) guest_call(ctx, PSO3_Object_CtorThunk27, task, npc);             /* Object_CtorThunk27 */
    }
    /* undo the global selections made above */
    guest_call(ctx, PSO3_Global_Set6978_18);                                      /* Global_Set6978_18 */
    guest_call(ctx, PSO3_Flags4_ClearBit1_Thunk2);                                      /* Flags4_ClearBit1_Thunk2 */
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/* Offsets in the TTecZondeEff object (the Zonde lightning effect). */
enum {
    ZONDE_POINT_COUNT = 0x38,       /* s32: number of points of the bolt */
    ZONDE_BASE_POINTS = 0x3C,       /* f32 x,y,z * count (12 bytes each): the undisturbed bolt path */
    ZONDE_POINTS = 0xD8,            /* f32 x,y,z * count: current (animated) point positions */
    ZONDE_OFFSET_DIRS = 0x174,      /* f32 x,y,z * count: per-point displacement direction */
    ZONDE_POINT_SCALES = 0x210,     /* f32 * count: per-point displacement scale, fades towards 0 */
    ZONDE_SCREEN_SCALE = 0x244,     /* f32: factor applied to the projected scale of each point */
    ZONDE_AGE = 0x248,              /* s32: frames since the effect started */
    ZONDE_COLOUR_TIMER = 0x24C,     /* u32: colour (low bits) of the strip; also counts down the fade timer */
    ZONDE_TABLE_INDEX = 0x250,      /* u32: row of the render-info table */
    ZONDE_TIMER_STEP = 0x254,       /* u32: amount subtracted from the timer each frame */
    ZONDE_FADE_START_AGE = 0x258,   /* s32: age after which the timer starts to run down */
    ZONDE_VISIBLE = 0x25E           /* s16: non-zero when the effect is drawn */
};
#define ZONDE_F32_0_0 (GUEST_R2 - 0x6310u)   /* f32 0.0 */
#define ZONDE_F32_1_0 (GUEST_R2 - 0x630Cu)   /* f32 1.0 */
#define ZONDE_F32_480_0 (GUEST_R2 - 0x6308u) /* f32 480.0: screen height */
#define ZONDE_F32_1_8 (GUEST_R2 - 0x6304u)   /* f32 1.8 */
#define ZONDE_F32_FADE_STEP (GUEST_R2 - 0x62F8u) /* f32 0.05: per-frame fade of the point scale */
#define ZONDE_RENDER_INFO_TABLE G_ZONDE_RENDER_INFO_TABLE  /* pointer to the render-info table (12 bytes per row) */
enum { VSCR_CENTRE_X = 0x8, VSCR_CENTRE_Y = 0xC, VSCR_DISTANCE = 0x18, VSCR_WIDTH = 0x1C };   /* G_NJ_VIEW_SCREEN fields (as in render/sprite.c) */
enum {   /* BuildStrip output: one vertex pair (A = one side of the strip, B = the other) */
    STRIP_A_X = 0x00, STRIP_A_Y = 0x04, STRIP_A_Z = 0x08, STRIP_A_U = 0x0C, STRIP_A_V = 0x10, STRIP_A_COLOUR = 0x14,
    STRIP_B_X = 0x18, STRIP_B_Y = 0x1C, STRIP_B_Z = 0x20, STRIP_B_U = 0x24, STRIP_B_V = 0x28, STRIP_B_COLOUR = 0x2C,
    STRIP_PAIR_SIZE = 0x30
};
enum { STK_PROJ_VIEW = 0x8, STK_PROJ_VIEW_Y = 0xC, STK_PROJ_VIEW_Z = 0x10 };   /* ProjectPoints: the point in view space (Nj_CalcPoint output) */
#define ZONDE_FINISH_AGE 0x78                /* the effect is deleted when the age exceeds this */

/** 80148A74 PSO3_TTecZondeEff_BuildStrip (149 instructions). Builds the triangle strip (two vertices per point, 0x30 bytes
 *  per pair: x,y,z, u, v, colour) of the Zonde effect from the projected point list.
 *  r3 = effect, r4 = output vertices, r5 = points (x,y,z at +0, then x,y,z triplets from +0xC), r6/r7 = per-point
 *  half-width factors. Returns 1, or 0 when two consecutive points coincide (f1 then holds the squared distance). */
void port_TTecZondeEff_BuildStrip(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 out = ctx->gpr[4];             /* output vertex cursor, 0x30 bytes per point pair */
    const u32 points = ctx->gpr[5];
    const u32 widthA = ctx->gpr[6], widthB = ctx->gpr[7];
    port_frame_enter(ctx, 0xE0);
    const float f22c = g_f32(ctx, ZONDE_F32_0_0);
    const float f31 = g_f32(ctx, ZONDE_F32_1_0);
    const float f30 = f22c;                                  /* the "no distance" sentinel */
    const float f21 = f22c;                                  /* v of the first vertex pair */
    float f22 = f22c;                                        /* running v */
    float f29 = g_f32(ctx, points), f28 = g_f32(ctx, points + 4), f27 = g_f32(ctx, points + 8);
    const u32 colour = (g_u32(ctx, self + ZONDE_COLOUR_TIMER) | 0x00FF0000u) | 0xFFFFu;
    /* CHECK: f23/f24 are read after the loop even if it never ran; they then hold the caller's values */
    double f23 = ctx->fpr[23], f24 = ctx->fpr[24];
    u32 ret = 1;
    u32 p = points + 0xC;
    s32 i = 0;
    double f1d = 0;
    int have_f1 = 0;
    /* One vertex pair per segment: offset the start point sideways (perpendicular to the segment) by the widths. */
    while (i < g_s32(ctx, self + ZONDE_POINT_COUNT) - 1) {
        const float f25 = g_f32(ctx, p + 4), f26 = g_f32(ctx, p);
        const float d23 = f25 - f28, d24 = f26 - f29;
        const float sq = h116_g4_fma(ctx, d24, d24, d23 * d23);
        if (f30 == sq) { ret = 0; f1d = sq; have_f1 = 1; break; }
        set_fpr(ctx, 1, sq);
        guest_call(ctx, PSO3_sqrtf_80015100);                        /* PSO3_sqrtf (f1) */
        const float inv = f31 / (float)ctx->fpr[1];
        const float wa = g_f32(ctx, widthA + 4 * (u32)i), wb = g_f32(ctx, widthB + 4 * (u32)i);
        i++;
        const float n24 = d24 * inv, n23 = d23 * inv;
        f24 = n24; f23 = n23;
        const float na = -n24;
        const float t1 = f31 * (n23 * wa);
        const float t3 = f31 * (na * wb);
        const float x0 = f29 + t1, x1 = f29 - t1, y0 = f28 + t3, y1 = f28 - t3;
        write_f32(ctx, out + STRIP_A_X, x0);
        f29 = f26;
        write_f32(ctx, out + STRIP_A_Y, y0);
        f28 = f25;
        write_f32(ctx, out + STRIP_A_Z, f27);
        write_f32(ctx, out + STRIP_A_U, f21);
        write_f32(ctx, out + STRIP_A_V, f22);
        g_w32(ctx, out + STRIP_A_COLOUR, colour);
        write_f32(ctx, out + STRIP_B_X, x1);
        write_f32(ctx, out + STRIP_B_Y, y1);
        write_f32(ctx, out + STRIP_B_Z, f27);
        write_f32(ctx, out + STRIP_B_U, f31);
        write_f32(ctx, out + STRIP_B_V, f22);
        f22 = f22 + f31;
        g_w32(ctx, out + STRIP_B_COLOUR, colour);
        out += STRIP_PAIR_SIZE;
        f27 = g_f32(ctx, p + 8);
        p += 0xC;
    }
    if (ret) {
        /* the last point pair: uses the final direction (f23, f24) and the last width entries */
        const u32 count = g_u32(ctx, self + ZONDE_POINT_COUNT);
        const float na = (float)-f24;
        const float wa = g_f32(ctx, widthA + count * 4 - 4), wb = g_f32(ctx, widthB + count * 4 - 4);
        const float t3 = (float)(f23 * wa);
        const float t0 = na * wb;
        const float t1 = f31 * t3;
        const float t5 = f31 * t0;
        const float x0 = f29 + t1, y0 = f28 + t5, x1 = f29 - t1, y1 = f28 - t5;
        write_f32(ctx, out + STRIP_A_X, x0);
        write_f32(ctx, out + STRIP_A_Y, y0);
        write_f32(ctx, out + STRIP_A_Z, f27);
        write_f32(ctx, out + STRIP_A_U, f22c);
        write_f32(ctx, out + STRIP_A_V, f22);
        g_w32(ctx, out + STRIP_A_COLOUR, colour);
        write_f32(ctx, out + STRIP_B_X, x1);
        write_f32(ctx, out + STRIP_B_Y, y1);
        write_f32(ctx, out + STRIP_B_Z, f27);
        write_f32(ctx, out + STRIP_B_U, f31);
        write_f32(ctx, out + STRIP_B_V, f22);
        g_w32(ctx, out + STRIP_B_COLOUR, colour);
        set_fpr(ctx, 1, x1);                                   /* the last fsubs f1 */
    } else if (have_f1) {
        set_fpr(ctx, 1, f1d);
    }
    ctx->gpr[3] = ret;
    port_frame_leave(ctx, 0xE0);
}

/** 80148CC8 PSO3_TTecZondeEff_ProjectPoints (91 instructions). Transforms each of the effect's points (+0xD8, 12 bytes
 *  each, count at +0x38) with Nj_CalcPoint, clamps depth, and writes screen x/y/z to r4 (12 bytes per point) and two
 *  per-point scale values to r5 / r6 (4 bytes per point). Returns 1. */
void port_TTecZondeEff_ProjectPoints(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 out1 = ctx->gpr[4], out2 = ctx->gpr[5], out3 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    /* Per point: rotate/translate into view space, clamp the depth, then perspective-project to the screen. */
    const u32 table = G_NJ_VIEW_SCREEN;                           /* lis r7,-0x7fac; addi r7,r7,-0x2c58 */
    const float c1 = g_f32(ctx, ZONDE_F32_480_0);
    const float f26 = g_f32(ctx, ZONDE_F32_1_0);
    const float f27 = g_f32(ctx, ZONDE_F32_1_8);
    const float f31 = g_f32(ctx, table + VSCR_DISTANCE);
    const float f29 = g_f32(ctx, table + VSCR_CENTRE_X), f28 = g_f32(ctx, table + VSCR_CENTRE_Y);
    const float scale = c1 / (c1 * g_f32(ctx, table + VSCR_WIDTH));
    const float f30 = f31 * scale;
    float f1 = c1;
    for (s32 i = 0; i < g_s32(ctx, self + ZONDE_POINT_COUNT); i++) {
        const u32 off12 = (u32)i * 12u, off4 = (u32)i * 4u;
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, self + ZONDE_POINTS + off12, sp + STK_PROJ_VIEW);
        if (g_f32(ctx, sp + STK_PROJ_VIEW_Z) >= f26) write_f32(ctx, sp + STK_PROJ_VIEW_Z, f26);      /* fcmpo + cror: >= (NaN: not taken) */
        const float z = g_f32(ctx, sp + STK_PROJ_VIEW_Z);
        const float x = g_f32(ctx, sp + STK_PROJ_VIEW);
        const float negy = -g_f32(ctx, sp + STK_PROJ_VIEW_Y);
        const float f2 = f26 / -z;
        write_f32(ctx, sp + STK_PROJ_VIEW_Y, negy);
        const float f3 = f30 * f2, f4 = f31 * f2;
        write_f32(ctx, out1 + off12, h116_g4_fma(ctx, x, f3, f29));
        const float f0 = f27 * f4;
        const float yy = g_f32(ctx, sp + STK_PROJ_VIEW_Y);
        write_f32(ctx, out1 + off12 + 4, h116_g4_fma(ctx, yy, f4, f28));
        write_f32(ctx, out1 + off12 + 8, f2);
        f1 = f3 * g_f32(ctx, self + ZONDE_SCREEN_SCALE);
        write_f32(ctx, out2 + off4, f1);
        write_f32(ctx, out3 + off4, f0);
    }
    set_fpr(ctx, 1, f1);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0xA0);
}

/** 80149250 PSO3_TTecZondeEff_Render (60 instructions). Draws the Zonde effect strip when the effect is visible
 *  (+0x25E != 0), a scene sub-state other than 0/0xF is active and the object chain is alive: projects the points,
 *  builds the strip and draws it with alpha blending, saving/restoring the global render flags (-0x3194(r13)).
 *  Host effects: GX state changes and a draw. */
void port_TTecZondeEff_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x390);
    ctx->gpr[31] = self;
    /* Only draw when visible, in a scene sub-state other than 0 / 0xF, and the object chain is alive. */
    if (g_s16(ctx, self + ZONDE_VISIBLE) != 0 && guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) != 0
        && guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) != 0x0F && guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, self) != 0) {  /* IsAliveChain */
        const u32 flags = g_u32(ctx, G_NJ_RENDER_MODE);
        ctx->gpr[3] = flags;
        g_w32(ctx, G_GAME_SAVED_RENDER_MODE, flags);
        g_w32(ctx, G_NJ_RENDER_MODE, flags | 0x10);
        guest_call(ctx, PSO3_Fog_Disable_800FB938);
        guest_call(ctx, PSO3_Gfx_ResetZState_8009EFB0);
        if (guest_call(ctx, PSO3_TTecZondeEff_ProjectPoints, self, sp + 0x70, sp + ZONDE_BASE_POINTS, sp + 8) != 0            /* ProjectPoints */
            && guest_call(ctx, PSO3_TTecZondeEff_BuildStrip, self, sp + 0x10C, sp + 0x70, sp + ZONDE_BASE_POINTS, sp + 8) != 0) {  /* BuildStrip */
            guest_call(ctx, PSO3_Nj_SetAlphaBlendDefault_8009F5B8);
            const u32 count = g_u32(ctx, self + ZONDE_POINT_COUNT);
            guest_call(ctx, PSO3_Nj_DrawWithSetup, sp + 0x10C, count << 1, g_u32(ctx, G_ZONDE_RENDER_INFO_WORD), 1);
            guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha_8009F584);
        }
        guest_call(ctx, PSO3_Fog_Enable_800FB95C);
        guest_call(ctx, PSO3_Nj_SetConstantMaterial_8038D528, G_GAME_FIGURE_BASE_MATERIAL /* lis r3,-0x7fbc; addi r3,r3,0x6e10 */);
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
        guest_call(ctx, PSO3_Gx_ApplyAlphaZState_8009F09C);
    } else if (g_s16(ctx, self + ZONDE_VISIBLE) == 0) {
        ctx->gpr[3] = self;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x390);
}

/** 80149340 PSO3_TTecZondeEff_Update (100 instructions). Per-frame update of the Zonde (lightning) effect: publishes a
 * global word, fades the per-point values, rebuilds the point positions and advances the effect timer. r3 = effect. */
void port_TTecZondeEff_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Publish the first word of the row's render info. r4 = *(0x804AA558) + tableIndex * 12; ->8 ->0xC -> first word goes to -0x5000(r13) */
    const u32 table = g_u32(ctx, ZONDE_RENDER_INFO_TABLE /* lis -0x7fb5; addi -0x5aa8 */);
    u32 entry = g_u32(ctx, table + g_u32(ctx, self + ZONDE_TABLE_INDEX) * 12u + 8);
    entry = g_u32(ctx, entry + 0x0C);
    g_w32(ctx, G_ZONDE_RENDER_INFO_WORD, g_u32(ctx, entry));
    /* Effect finished: queue it for deletion. */
    if ((s32)g_u32(ctx, self + ZONDE_AGE) > ZONDE_FINISH_AGE) {          /* effect finished */
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        port_frame_leave(ctx, 0x10);
        return;
    }
    set_fpr(ctx, 2, g_f32(ctx, ZONDE_F32_FADE_STEP));         /* fade step */
    set_fpr(ctx, 0, g_f32(ctx, ZONDE_F32_1_0));         /* floor */
    /* Fade each point scale by 0.05 per frame, never below 0.0. */
    for (s32 i = 0; i < (s32)g_u32(ctx, self + ZONDE_POINT_COUNT); i++) {
        const u32 slot = self + ZONDE_POINT_SCALES + 4u * (u32)i;      /* per-point scale */
        set_fpr(ctx, 1, g_f32(ctx, slot));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
        write_f32(ctx, slot, ctx->fpr[1]);
        set_fpr(ctx, 1, g_f32(ctx, slot));
        if (ctx->fpr[1] <= ctx->fpr[0]) write_f32(ctx, slot, ctx->fpr[0]);   /* fcmpo + cror eq,lt,eq */
    }
    /* Rebuild the point positions: position = base path + displacement direction * scale. */
    for (s32 i = 0; i < (s32)g_u32(ctx, self + ZONDE_POINT_COUNT); i++) {
        const u32 p = self + 12u * (u32)i;
        set_fpr(ctx, 2, g_f32(ctx, self + ZONDE_POINT_SCALES + 4u * (u32)i));
        set_fpr(ctx, 1, g_f32(ctx, p + ZONDE_OFFSET_DIRS));
        set_fpr(ctx, 0, g_f32(ctx, p + ZONDE_BASE_POINTS));
        fmadds_to_fpr(ctx, 0, 1, 2, 0);
        write_f32(ctx, p + ZONDE_POINTS, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, p + ZONDE_OFFSET_DIRS + 4));
        set_fpr(ctx, 0, g_f32(ctx, p + ZONDE_BASE_POINTS + 4));
        fmadds_to_fpr(ctx, 0, 1, 2, 0);
        write_f32(ctx, p + ZONDE_POINTS + 4, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, p + ZONDE_OFFSET_DIRS + 8));
        set_fpr(ctx, 0, g_f32(ctx, p + ZONDE_BASE_POINTS + 8));
        fmadds_to_fpr(ctx, 0, 1, 2, 0);
        write_f32(ctx, p + ZONDE_POINTS + 8, ctx->fpr[0]);
    }
    g_w16(ctx, self + ZONDE_VISIBLE, 1);                  /* mark visible */
    /* After the fade-start age, run the timer down by the step; at or below zero the effect ends (age -> 0x79). */
    if ((s32)g_u32(ctx, self + ZONDE_AGE) > (s32)g_u32(ctx, self + ZONDE_FADE_START_AGE)) {
        const u32 time = g_u32(ctx, self + ZONDE_COLOUR_TIMER), step = g_u32(ctx, self + ZONDE_TIMER_STEP);
        if (time > step) {                                /* cmplw */
            const u32 left = time - step;
            g_w32(ctx, self + ZONDE_COLOUR_TIMER, left);
            set_fpr(ctx, 2, read_f64(ctx, G_F64_U32_BIAS_2310 /* lis -0x7fc1; addi 0x2310 (lfd offset) */));
            g_w32(ctx, sp + 8, 0x43300000u);
            g_w32(ctx, sp + 0xC, g_u32(ctx, self + ZONDE_COLOUR_TIMER));
            set_fpr(ctx, 0, g_f32(ctx, ZONDE_F32_0_0));
            set_fpr(ctx, 1, (float)(read_f64(ctx, sp + 8) - ctx->fpr[2]));
            if (ctx->fpr[1] <= ctx->fpr[0]) g_w32(ctx, self + ZONDE_COLOUR_TIMER, 0);
        } else {
            g_w32(ctx, self + ZONDE_COLOUR_TIMER, 0);
            g_w32(ctx, self + ZONDE_AGE, 0x79);
        }
    }
    g_w32(ctx, self + ZONDE_AGE, g_u32(ctx, self + ZONDE_AGE) + 1);   /* advance the age */
    port_frame_leave(ctx, 0x10);
}

/* Offsets in the TAdSelectMenu object (the player-slot buttons). Each of the 4 player slots has up to 4 buttons. */
enum {
    ADSEL_BTN_COUNT = 0x4DC,        /* u32[4] + slot*4: number of buttons of that slot */
    ADSEL_BTN_POS_X = 0x384,        /* Vec2 (x, y) per button: + count*0x18 + slot*8 */
    ADSEL_BTN_POS_Y = 0x388,
    ADSEL_BTN_POS_ROW = 0x18,       /* stride per button index of the position table */
    ADSEL_RECT_X0 = 0x24,           /* rectangle floats per button: + count*0x60 + slot*0x20 */
    ADSEL_RECT_Y0 = 0x28,
    ADSEL_RECT_X1 = 0x2C,
    ADSEL_RECT_Y1 = 0x30,
    ADSEL_RECT_ROW = 0x60,          /* stride per button index of the rectangle table */
    ADSEL_BTN_WIDTH = 0x4A4,        /* f32 */
    ADSEL_BTN_HEIGHT = 0x4A8,       /* f32 */
    ADSEL_FLAG_A = 0x444,           /* word per button: + count*0xC + slot*4 (set to 0) */
    ADSEL_FLAG_B = 0x500,           /* word per button: same stride (set to 1) */
    ADSEL_FLAG_ROW = 0xC,
    ADSEL_MAX_BUTTONS = 4,
};

/** 8019EACC PSO3_AdSelectMenu_AddPlayerButton (78 instructions). Adds a button for player slot `slot` (r5) to the
 * menu (r3): while the slot's count (+0x4DC + slot*4) is below 4 it copies a Vec2 (from r4) to
 * +0x384 + count*0x18 + slot*8, derives the 4 floats of the button rectangle at +0x24 + count*0x60 + slot*0x20
 * (x, y, x + [0x4A4], y + [0x4A8]), sets the two per-slot flag words (+0x444 = 0, +0x500 = 1, stride 0xC) and
 * increments the count. Returns r3 = the old count when a button was added, else r3 = the menu. */
void port_AdSelectMenu_AddPlayerButton(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], slot = ctx->gpr[5];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30],
              saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 slot4 = slot << 2, countAddr = self + slot4 + ADSEL_BTN_COUNT;
    ctx->gpr[28] = self; ctx->gpr[29] = slot4; ctx->gpr[27] = slot; ctx->gpr[30] = countAddr;
    u32 count = g_u32(ctx, countAddr);
    if (count >= ADSEL_MAX_BUTTONS) {                                                       /* cmplwi 4; bge */
        ctx->gpr[3] = self;
    } else {
        /* copy the position, then derive the rectangle: (x, y, x + width, y + height) */
        const u32 slot8 = slot << 3, slot32 = slot << 5;
        ctx->gpr[31] = slot8;
        guest_call(ctx, PSO3_Vec2_Copy_8002AE98, self + count * ADSEL_BTN_POS_ROW + slot8 + ADSEL_BTN_POS_X, arg4);
        count = g_u32(ctx, countAddr);
        u32 src = self + count * ADSEL_BTN_POS_ROW + slot8, dst = self + count * ADSEL_RECT_ROW + slot32;
        set_fpr(ctx, 0, g_f32(ctx, src + ADSEL_BTN_POS_X));
        write_f32(ctx, dst + ADSEL_RECT_X0, ctx->fpr[0]);
        count = g_u32(ctx, countAddr);
        src = self + count * ADSEL_BTN_POS_ROW + slot8; dst = self + count * ADSEL_RECT_ROW + slot32;
        set_fpr(ctx, 0, g_f32(ctx, src + ADSEL_BTN_POS_Y));
        write_f32(ctx, dst + ADSEL_RECT_Y0, ctx->fpr[0]);
        count = g_u32(ctx, countAddr);
        set_fpr(ctx, 0, g_f32(ctx, self + ADSEL_BTN_WIDTH));
        src = self + count * ADSEL_BTN_POS_ROW + slot8; dst = self + count * ADSEL_RECT_ROW + slot32;
        set_fpr(ctx, 1, g_f32(ctx, src + ADSEL_BTN_POS_X));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));                  /* fadds */
        write_f32(ctx, dst + ADSEL_RECT_X1, ctx->fpr[0]);
        count = g_u32(ctx, countAddr);
        set_fpr(ctx, 0, g_f32(ctx, self + ADSEL_BTN_HEIGHT));
        src = self + count * ADSEL_BTN_POS_ROW + slot8; dst = self + count * ADSEL_RECT_ROW + slot32;
        set_fpr(ctx, 1, g_f32(ctx, src + ADSEL_BTN_POS_Y));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));                  /* fadds */
        write_f32(ctx, dst + ADSEL_RECT_Y1, ctx->fpr[0]);
        count = g_u32(ctx, countAddr);
        /* the two per-button flag words, then count the button */
        g_w32(ctx, self + count * ADSEL_FLAG_ROW + slot4 + ADSEL_FLAG_A, 0);
        count = g_u32(ctx, countAddr);
        g_w32(ctx, self + count * ADSEL_FLAG_ROW + slot4 + ADSEL_FLAG_B, 1);
        count = g_u32(ctx, countAddr);
        g_w32(ctx, countAddr, count + 1);
        ctx->gpr[3] = count;
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Offsets in the TAdMultiSaveGC dialog and its states (memory-card save sequence). */
enum {
    MSAVE_STATE = 0x1C,             /* u32 state, see MSAVE_ST_* */
    MSAVE_WIN_DONE = 0x20,          /* "done" window (no card inserted yet) */
    MSAVE_WIN_SAVING = 0x24,        /* "saving" window */
    MSAVE_WIN_PROMPT = 0x28,        /* prompt window shown while the character file is written */
    MSAVE_WIN_SAVING2 = 0x2C,       /* second saving window (shown with the yes/no menu) */
    MSAVE_WIN_YESNO = 0x30,         /* yes/no menu */
    MSAVE_ST_WAIT_CARD = 0,         /* close all windows, wait for a card */
    MSAVE_ST_MOUNT = 1,             /* card present: mount and check it */
    MSAVE_ST_READ_FILES = 2,        /* read the system file, prepare the character file */
    MSAVE_ST_ASK = 3,               /* yes/no menu answer */
    MSAVE_ST_ENCRYPT = 4,           /* encrypt, show the prompt window */
    MSAVE_ST_WAIT_ENCRYPT = 5,      /* wait for the card operation */
    MSAVE_ST_WRITE = 6,             /* write the character file */
    MSAVE_ST_WAIT_WRITE = 7,        /* wait again, close the prompt window */
    MSAVE_ST_FINISH = 8,            /* spawn the follow-up task */
    MSAVE_ST_LAST = 9,              /* highest valid state (9 does nothing) */
};

/** 801A9954 PSO3_TAdMultiSaveGC_Update (161 instructions). Memory-card save dialog state machine (state at +0x1C,
 * jump table of 10 entries at 0x804681A8). r3 = dialog. */
void port_TAdMultiSaveGC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_MemCard_Probe, 0) == 0)             /* PSO3_MemCard_Probe(0): no card */
        g_w32(ctx, self + MSAVE_STATE, MSAVE_ST_WAIT_CARD);
    const u32 state = g_u32(ctx, self + MSAVE_STATE);
    if (state > MSAVE_ST_LAST) goto done;
    ctx->gpr[3] = G_SWITCHDATA_D_81A8;                            /* lis -0x7fb9; addi -0x7e58 (jump table base, left in r3) */
    switch (state) {
    case MSAVE_ST_WAIT_CARD: {                                             /* close all windows, wait for a card */
        static const u32 slots[4] = { MSAVE_WIN_SAVING, MSAVE_WIN_PROMPT, MSAVE_WIN_SAVING2, MSAVE_WIN_YESNO };
        for (int i = 0; i < 4; i++) {
            const u32 win = g_u32(ctx, self + slots[i]);
            ctx->gpr[3] = win;
            if (win) {
                guest_call(ctx, PSO3_Window_Close, win);
                g_w32(ctx, self + slots[i], 0);
            }
        }
        if (guest_call(ctx, PSO3_MemCard_Probe, 0) != 0) {
            g_w32(ctx, self + MSAVE_STATE, MSAVE_ST_MOUNT);
        } else if (g_u32(ctx, self + MSAVE_WIN_DONE) == 0) {
            g_w32(ctx, self + MSAVE_WIN_DONE, guest_call(ctx, PSO3_TAdMultiSaveGC_CreateDoneWindow, self));   /* CreateDoneWindow */
        }
        break;
    }
    case MSAVE_ST_MOUNT: {                                             /* card present: show "saving" window, mount */
        const u32 win = g_u32(ctx, self + MSAVE_WIN_DONE);
        ctx->gpr[3] = win;
        if (win) {
            guest_call(ctx, PSO3_Window_Close, win);
            g_w32(ctx, self + MSAVE_WIN_DONE, 0);
        }
        if (guest_call(ctx, PSO3_MemCard_MountAndCheck, 0) == 0) {       /* PSO3_MemCard_MountAndCheck(0) */
            g_w32(ctx, self + MSAVE_STATE, MSAVE_ST_READ_FILES);
        } else if (g_u32(ctx, self + MSAVE_WIN_SAVING) == 0) {
            g_w32(ctx, self + MSAVE_WIN_SAVING, guest_call(ctx, PSO3_TAdMultiSaveGC_CreateSavingWindow, self));   /* CreateSavingWindow */
        }
        break;
    }
    case MSAVE_ST_READ_FILES: {                                             /* read system file + prepare the character file */
        u32 ok = 1;
        if (guest_call(ctx, PSO3_MemCard_ReadSystemFileData) == 0) ok = 0;
        if (guest_call(ctx, PSO3_MemCard_PrepareCharacterFile) == 0) ok = 0;
        if (ok) {
            g_w32(ctx, self + MSAVE_STATE, MSAVE_ST_ENCRYPT);
        } else {
            g_w32(ctx, self + MSAVE_WIN_SAVING2, guest_call(ctx, PSO3_TAdMultiSaveGC_CreateSavingWindow2, self));   /* CreateSavingWindow2 */
            g_w32(ctx, self + MSAVE_WIN_YESNO, guest_call(ctx, PSO3_TAdMultiSaveGC_CreateYesNoMenu, self));   /* CreateYesNoMenu */
            g_w32(ctx, self + MSAVE_STATE, MSAVE_ST_ASK);
        }
        break;
    }
    case MSAVE_ST_ASK: {                                             /* yes/no menu answer */
        if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, g_u32(ctx, self + MSAVE_WIN_YESNO)) != 0) {
            const s32 entry = (s32)guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + MSAVE_WIN_YESNO));   /* GetCurrentEntry */
            if (entry == 1) g_w32(ctx, self + MSAVE_STATE, MSAVE_ST_FINISH);
            else if (entry == 0) g_w32(ctx, self + MSAVE_STATE, MSAVE_ST_WAIT_CARD);
        }
        break;
    }
    case MSAVE_ST_ENCRYPT:                                               /* encrypt, show the prompt window */
        guest_call(ctx, PSO3_Save_EncryptAndCreateEntry);
        g_w32(ctx, self + MSAVE_WIN_PROMPT, guest_call(ctx, PSO3_TAdMultiSaveGC_CreatePromptWindow, self));   /* CreatePromptWindow */
        g_w32(ctx, self + MSAVE_STATE, MSAVE_ST_WAIT_ENCRYPT);
        break;
    case MSAVE_ST_WAIT_ENCRYPT:                                               /* wait for the card operation to finish */
        if (guest_call(ctx, PSO3_MemCard_GetOpState) == 0) g_w32(ctx, self + MSAVE_STATE, MSAVE_ST_WRITE);
        break;
    case MSAVE_ST_WRITE:                                               /* write the character file */
        guest_call(ctx, PSO3_MemCard_WriteCharacterFile);
        g_w32(ctx, self + MSAVE_STATE, MSAVE_ST_WAIT_WRITE);
        break;
    case MSAVE_ST_WAIT_WRITE:                                               /* wait again, close the prompt window */
        if (guest_call(ctx, PSO3_MemCard_GetOpState) == 0) {
            const u32 win = g_u32(ctx, self + MSAVE_WIN_PROMPT);
            ctx->gpr[3] = win;
            if (win) {
                guest_call(ctx, PSO3_Window_Close, win);
                g_w32(ctx, self + MSAVE_WIN_PROMPT, 0);
            }
            g_w32(ctx, self + MSAVE_STATE, MSAVE_ST_FINISH);
        }
        break;
    case MSAVE_ST_FINISH: {                                             /* done: spawn the follow-up task */
        const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x28);
        if (obj) guest_call(ctx, PSO3_TTask80438f98_Ctor, obj, g_u32(ctx, G_GAME_OBJ_ROOT_E),
                            PSO3_TAdMultiSaveGC_FinishAndLeave /* lis -0x7fe5; addi -0x6924 */);
        break;
    }
    default: break;                                       /* 9: nothing */
    }
done:
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    ARRAY20_ITEMS = 0x1C,           /* offset of the u32 item array in the object */
    ARRAY20_COUNT = 0x20,           /* number of items */
};

/** 801DF2DC PSO3_Array20_AddUnique (22 instructions). Adds value r4 to the 32-entry u32 array at r3 + 0x1C unless it
 * is already in it, using the first zero slot. Returns r3 = the array, or the address of the slot that was filled
 * minus 0x1C (array + index * 4) when a slot was written. */
void port_Array20_AddUnique(CPUState* ctx) {
    const u32 array = ctx->gpr[3], value = ctx->gpr[4];
    for (u32 off = 0; off < ARRAY20_COUNT * 4; off += 4)                             /* already present: nothing to do */
        if (g_u32(ctx, array + ARRAY20_ITEMS + off) == value) { ctx->gpr[3] = array; return; }
    for (u32 off = 0; off < ARRAY20_COUNT * 4; off += 4) {                           /* first free (zero) slot */
        if (g_u32(ctx, array + ARRAY20_ITEMS + off) == 0) {
            ctx->gpr[3] = array + off;
            g_w32(ctx, array + off + ARRAY20_ITEMS, value);
            return;
        }
    }
    ctx->gpr[3] = array;                                                    /* array full */
}

/* Offsets in the card request object (TCardReq), in its action-list record and in the action pool entry. */
enum {
    CARDREQ_VTABLE = 0x08,
    CARDREQ_FIELD_14 = 0x14,        /* target (u32), filled from the targeting result when 0 */
    CARDREQ_ARG_18 = 0x18,          /* the pool lookup's second argument */
    CARDREQ_ARG_1C = 0x1C,          /* the pool lookup's first argument */
    CARDREQ_STATE = 0x28,           /* request state, 0..8 (jump table) */
    CARDREQ_CHOSEN = 0x2C,          /* the chosen target side (-1 when none) */
    CARDREQ_CARD_ID = 0x30,         /* s16 card id */
    CARDREQ_TARGET_ID = 0x32,       /* s16, -1 when no target has been set */
    CARDREQ_TARGETING = 0x34,       /* output buffer of the targeting setup */
    CARDREQ_POOL_CARD = 0x38,       /* s16 card id of the pool entry found */
    ACTREC_STATE = 0x00,            /* the active action record: state */
    ACTREC_ARG_04 = 0x04,
    ACTREC_ARG_08 = 0x08,
    ACTREC_CARD = 0x0C,             /* s16 card id */
    ACTREC_TARGET = 0x6C,
    ACTREC_FLAG_78 = 0x78,
    ACTPOOL_CARD_ID = 0x08,         /* s16 in an action pool entry */
    STK_REQ_BEST = 0x8,             /* out: best target found by the AI helper (default target) */
    STK_REQ_CHOSEN = 0xC,           /* out: chosen target side */
    STK_REQ_EXEC_CTX = 0x10,        /* the action execution context (PrepareExec) */
};

/* CardReq fields (named in readability round 3). */
enum {
    REQ_VF_GET_CONTROLLER = 0x58,   /* request vtable slot: returns the battle controller */
};

/** 801E45CC PSO3_CardReq_ExecAction_SetEventCode (156 instructions). Updates the active action-list record
 * according to the request's state (+0x28, jump table at 0x8046D428, 9 entries):
 *   8: record state 0xB, field +0x78 = 0, card id (s16 at +0x30) into the record (+0xC) and the +0x194 object;
 *   5: record state 1, +0x78 = 0;
 *   1: record state 9 / 1 by battle rule and target data, +0x78 = 1 (0 when s16 +0x32 != -1);
 *   3: looks up the card, picks target side through PSO3_ActionCtx_SetupTargeting / ChooseBestTargetSide, then
 *      fills the record (state 3, card, target, ...);
 * every other state does nothing. Finally calls PSO3_CardReq_Req8046dc68_SetEventCode(self) and returns its r3. */
void port_CardReq_ExecAction_SetEventCode(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x90);
    ctx->gpr[31] = self;
    const u32 state = g_u32(ctx, self + CARDREQ_STATE);
    if (state <= 8) {                                                       /* cmplwi 8; bgt */
        switch (state) {
        case 8: {                                                           /* record state 0xB, remember the card */
            h116_g5_rec_w32(ctx, self, ACTREC_STATE, 0xB);
            h116_g5_rec_w32(ctx, self, ACTREC_FLAG_78, 0);
            const u32 card = (u32)g_s16(ctx, self + CARDREQ_CARD_ID);
            h116_g5_rec_w16(ctx, self, ACTREC_CARD, card);
            const u32 card2 = (u32)g_s16(ctx, self + CARDREQ_CARD_ID);
            const u32 f194 = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self);
            g_w16(ctx, f194 + ACTREC_CARD, card2);
            break;
        }
        case 5:                                                             /* record state 1 */
            h116_g5_rec_w32(ctx, self, ACTREC_STATE, 1);
            h116_g5_rec_w32(ctx, self, ACTREC_FLAG_78, 0);
            break;
        case 1: {                                                           /* state 9 or 1 depending on the battle rule */
            u32 act = guest_call(ctx, PSO3_ActionList_FindActive, self);
            int bigRule = (s32)guest_call(ctx, PSO3_Battle_GetRuleByte5, act) > 1;
            if (!bigRule) {
                act = guest_call(ctx, PSO3_ActionList_FindActive, self);
                bigRule = (s32)guest_call(ctx, PSO3_Object_Get3cE_801E509C, act) > 1;
            }
            if (bigRule) {
                h116_g5_rec_w32(ctx, self, ACTREC_STATE, 9);
                h116_g5_rec_w32(ctx, self, ACTREC_FLAG_78, 1);
            } else {
                h116_g5_rec_w32(ctx, self, ACTREC_STATE, 1);
                h116_g5_rec_w32(ctx, self, ACTREC_FLAG_78, 1);
            }
            if (g_s16(ctx, self + CARDREQ_TARGET_ID) != -1)
                h116_g5_rec_w32(ctx, self, ACTREC_FLAG_78, 0);
            break;
        }
        case 3: {                                                           /* look up the card, pick a target side, fill the record */
            const u32 card = guest_call(ctx, PSO3_ActionPool_FindCard, self, g_u32(ctx, self + CARDREQ_ARG_1C), g_u32(ctx, self + CARDREQ_ARG_18));
                                                                            /* PSO3_ActionPool_FindCard */
            g_w32(ctx, sp + STK_REQ_BEST, 0);
            u32 chosen = 0xFFFFFFFFu, ownerObj = 0;
            const u32 act = guest_call(ctx, PSO3_ActionList_FindActive, self);
            const u32 obj = guest_call(ctx, PSO3_Obj_Get61A0_80158288, act);
            if (obj != 0) {
                const u32 owner = guest_call(ctx, PSO3_BattleCtx_GetSlotOwner140, obj, (u32)g_s16(ctx, card + ACTPOOL_CARD_ID));
                                                                            /* PSO3_BattleCtx_GetSlotOwner140 */
                if (owner != 0 && guest_call(ctx, PSO3_Object_Get194, owner) != 0)
                    ownerObj = guest_call(ctx, PSO3_Object_Get194, owner);
            }
            guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, sp + STK_REQ_EXEC_CTX);
            g_w16(ctx, self + CARDREQ_POOL_CARD, (u32)g_s16(ctx, card + ACTPOOL_CARD_ID));
            if (guest_call(ctx, PSO3_ActionCtx_SetupTargeting, sp + STK_REQ_EXEC_CTX, self + CARDREQ_TARGETING, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu) != 0) {
                                                                            /* PSO3_ActionCtx_SetupTargeting */
                const u32 method = g_u32(ctx, g_u32(ctx, self + CARDREQ_VTABLE) + REQ_VF_GET_CONTROLLER);    /* virtual call, vtable slot 0x58 */
                ctx->gpr[12] = method; ctx->ctr = method;
                const u32 vres = guest_call(ctx, method, self);
                guest_call(ctx, PSO3_AI_ChooseBestTargetSide, sp + STK_REQ_CHOSEN, sp + STK_REQ_BEST, sp + STK_REQ_EXEC_CTX, ownerObj, vres);
                                                                            /* PSO3_AI_ChooseBestTargetSide */
                chosen = g_u32(ctx, sp + STK_REQ_CHOSEN);
            }
            if (g_u32(ctx, self + CARDREQ_FIELD_14) == 0)
                g_w32(ctx, self + CARDREQ_FIELD_14, g_u32(ctx, sp + STK_REQ_BEST));
            g_w32(ctx, self + CARDREQ_CHOSEN, chosen);
            u32 v = g_u32(ctx, self + CARDREQ_FIELD_14);
            h116_g5_rec_w32(ctx, self, ACTREC_TARGET, v);
            h116_g5_rec_w32(ctx, self, ACTREC_STATE, 3);
            v = g_u32(ctx, self + CARDREQ_ARG_1C);
            h116_g5_rec_w32(ctx, self, ACTREC_ARG_08, v);
            v = g_u32(ctx, self + CARDREQ_ARG_18);
            h116_g5_rec_w32(ctx, self, ACTREC_ARG_04, v);
            v = (u32)g_s16(ctx, card + ACTPOOL_CARD_ID);
            h116_g5_rec_w16(ctx, self, ACTREC_CARD, v);
            const u32 f194 = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self);
            g_w32(ctx, f194 + ACTREC_TARGET, 0);
            break;
        }
        default:                                                            /* 0, 2, 4, 6, 7: nothing to do */
            break;
        }
    }
    ctx->gpr[3] = guest_call(ctx, PSO3_CardReq_Req8046dc68_SetEventCode, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x90);
}

/* Offsets in the card-battle ruler object (TCardRuler) and on the stack of its constructor. */
#define RULER_VTABLE_ADDR G_AENODE_VTABLE_A_VALUE   /* the ruler's vtable (the second vtable is at +0x5C in it) */
enum {
    RULER_VTABLE = 0x08,
    RULER_SUBOBJECT = 0x14,         /* embedded TObject */
    RULER_VTABLE2 = 0x2C,
    RULER_ARG7 = 0x30,              /* constructor argument r7 */
    RULER_PLAYER = 0x5C,            /* s16: the local player index */
    RULER_FLAGS = 0x60,             /* low nibble: seat of the local player */
    RULER_SEATS = 0x80,             /* the seat array pointer passed in (or 0) */
    RULER_SLOT_ENABLED = 0x10C,     /* 4 bytes, all set to 1 */
    RULER_TIMER_A = 0x114,          /* two phase timers */
    RULER_TIMER_B = 0x194,
    RULER_BUF_A = 0x5F90,           /* two buffers cleared by Mem_ZeroThunkO */
    RULER_BUF_B = 0x6098,
    RULER_SLOT_SIZE = 0x175C,       /* the four per-player card-slot blocks start at self, this size apart */
    RULER_SLOT_STATE = 0x220,       /* in a slot block: the CardSlotState object (index written at +0, seat at +4) */
    RULER_SLOT_SEAT = 0x224,
    STK_RULER_OTHERS = 0x8,         /* u32[4]: the players not on my team (list B) */
    STK_RULER_SAME_TEAM = 0x18,     /* u32[4]: the players on my team (list A) */
    STK_RULER_SEAT_VALUES = 0x28,   /* u32[4]: the seat value per player */
};

/* TCardClient fields (named in readability round 3). */
enum {
    CL_PREV_PHASE = 0x38,   /* s32 the phase +0x44 last seen / request selector */
    CL_READY = 0x58,   /* s32 1 = the players' phase turn and all ready */
    CL_REQ_STATE = 0x50,   /* s32 request state 0..2 (2 = request issued) */
    CL_OWNER_OBJ = 0x61A0,   /* -> object returned by Obj_Get61A0, asked via CallVf12 */
    CL_WAIT = 0x64,   /* s32 countdown before NotifyOwner */
    CL_PENDING_FN = 0x68,   /* nonzero = run a table function once */
    CL_PHASE_RUNS = 0x3C,   /* s32 how often the phase handler ran */
    CL_TIMER_CODE = 0x6C,   /* s32 timer code */
    CL_FLAGS = 0x78,   /* bit 0 = played by the AI, bit 1 = HUD seat + AI, ... */
    CL_FIELD_70 = 0x70,   /* cleared when the phase changes */
    CL_TICKS = 0x74,   /* u32 frames since creation */
    CL_OUT_FLAGS = 0x54,   /* bit 0 = defense available, bit 1 = assist read */
    CL_PREV_FLAGS = 0x34,   /* the phase flags +0x40 last seen */
    CL_FRAMES = 0x214,   /* s32 frames since the last phase change */
    CL_PHASE_FLAGS = 0x40,   /* bit 0 = phase active, bit 1 = phase restart */
    CL_PHASE = 0x44,   /* s32 the battle phase */
    CL_PAD400_COUNT = 0x7C,   /* s32 pad 0x400 presses */
    CL_RULER_FRAMES = 0x218,   /* s32 frames the seat's ruler was not busy */
    CL_AI_SWITCH = 0x21C,   /* s32 set to 1 when the seat becomes AI-played */
    CL_FIELD_108 = 0x108,   /* cleared at request 0 (IssueRequest) */
};

/** 801EF97C PSO3_TCardRuler_CtorForPlayer (253 instructions). Constructs the card-battle ruler object `self` for the
 *  local player `player`: base task and TObject constructors, resets the phase timers and buffers, sorts the four
 *  players into "same team as player" (A) and "others" (B) lists, assigns each player a seat value (3..6 for the
 *  normal order, 7..10 when the teams are 2 vs 2), resets the four card-slot states, and registers itself in the
 *  per-player ruler table. Args: r3 self, r4 player (s16), r5 seat array pointer (or 0), r6 flags, r7 stored at +0x30,
 *  r8 owner task, r9 TObject parent. Returns self. */
void port_TCardRuler_CtorForPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3], player = ctx->gpr[4], seatArg = ctx->gpr[5], flagsArg = ctx->gpr[6];
    const u32 arg7 = ctx->gpr[7], arg8 = ctx->gpr[8], arg9 = ctx->gpr[9];
    u32 saved_gpr[32];
    for (unsigned i = 17; i <= 31; i++) saved_gpr[i] = ctx->gpr[i];
    const u32 sp = port_frame_enter(ctx, 0x80);
    ctx->gpr[20] = self; ctx->gpr[21] = player; ctx->gpr[22] = seatArg; ctx->gpr[23] = flagsArg;
    ctx->gpr[18] = arg7; ctx->gpr[17] = arg9;

    /* base constructors, vtables, and the fields reset to their start values */
    guest_call(ctx, PSO3_OwnedTask_Ctor, self, arg8);                      /* OwnedTask_Ctor */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self + RULER_SUBOBJECT, arg9);               /* TObject_Ctor */
    g_w32(ctx, self + RULER_VTABLE, RULER_VTABLE_ADDR);                             /* vtable: lis -0x7fb9; addi -0x2444 */
    g_w32(ctx, self + RULER_VTABLE2, RULER_VTABLE_ADDR + 0x5C);
    g_w32(ctx, self + RULER_SUBOBJECT, g_u32(ctx, G_TCARD_RULER_SUBOBJECT_WORD));
    g_w32(ctx, self + 0x110, 0);
    g_w32(ctx, G_COUNT, 0);
    g_w32(ctx, self + RULER_ARG7, arg7);
    g_w32(ctx, self, 1);
    g_w32(ctx, self + CL_PREV_PHASE, 0);
    g_w32(ctx, self + CL_READY, 0);
    g_w32(ctx, self + CL_REQ_STATE, 0);
    guest_call(ctx, PSO3_TCardRuler_PhaseTimerReset, self + RULER_TIMER_A);                    /* TCardRuler_PhaseTimerReset */
    guest_call(ctx, PSO3_TCardRuler_PhaseTimerReset, self + RULER_TIMER_B);
    guest_call(ctx, PSO3_Mem_ZeroThunkO, self + RULER_BUF_A);                   /* Mem_ZeroThunkO */
    guest_call(ctx, PSO3_Mem_ZeroThunkO, self + RULER_BUF_B);
    /* find the local player's team and block, then split the active players into "my team" (A) and the others (B) */
    const s32 me = (s16)player;                                    /* r30 */
    g_w32(ctx, self + RULER_SEATS, seatArg);
    ctx->gpr[30] = (u32)me;
    s32 myTeam = -1;                                               /* r25 */
    u32 myBlock = 0;                                               /* r24 */
    ctx->gpr[25] = (u32)myTeam; ctx->gpr[24] = 0;
    if (guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, (u32)me)) {                   /* Battle_IsPlayerActive */
        /* 0x804D6C30: lis -0x7fb3; addi 0x6c30 = table of per-player objects */
        myTeam = (s32)guest_call(ctx, PSO3_TCardRuler_Get24, g_u32(ctx, G_PLAYER_TABLE + (u32)me * 4)); /* TCardRuler_Get24 */
        myBlock = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, player);            /* Battle_GetPlayerBlock38 */
        ctx->gpr[25] = (u32)myTeam; ctx->gpr[24] = myBlock;
    }
    u32 countA = 0, countB = 0, ownIndex = 0;                      /* r28, r26, r27 */
    for (s32 i = 0; i < 4; i++) {
        if (!guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, (u32)i)) continue;
        const u32 block = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)i);    /* r31 */
        ctx->gpr[31] = block;
        const s32 team = (s32)guest_call(ctx, PSO3_TCardRuler_Get24, g_u32(ctx, G_PLAYER_TABLE + (u32)i * 4));
        int sameTeam = 0;
        if (myTeam == team && !guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) && block && myBlock &&   /* Scene_IsCardBattle */
            (s8)g_u8(ctx, myBlock + 7) == (s8)g_u8(ctx, block + 7))
            sameTeam = 1;
        if (sameTeam || i == me) {
            if (i == me) ownIndex = countA;
            g_w32(ctx, sp + STK_RULER_SAME_TEAM + countA * 4, (u32)i);
            countA++;
        } else {
            g_w32(ctx, sp + STK_RULER_OTHERS + countB * 4, (u32)i);
            countB++;
        }
    }
    /* seat values: 3.. in team order (7.. when the teams are 2 vs 2), list A first, then list B */
    ctx->gpr[28] = countA; ctx->gpr[26] = countB; ctx->gpr[27] = ownIndex;
    for (unsigned k = 0; k < 4; k++) g_w32(ctx, sp + STK_RULER_SEAT_VALUES + k * 4, 0);   /* seat values per player */
    {
        const u32 baseValue = (countA == 2) ? 7 : 3;
        for (u32 k = 0; k < countA; k++)
            g_w32(ctx, sp + STK_RULER_SEAT_VALUES + g_u32(ctx, sp + STK_RULER_SAME_TEAM + k * 4) * 4, k + baseValue);
        for (u32 k = 0; k < countB; k++)
            g_w32(ctx, sp + STK_RULER_SEAT_VALUES + g_u32(ctx, sp + STK_RULER_OTHERS + k * 4) * 4, k + countA + baseValue);
    }
    /* without a seat array the local seat comes from the player record (or the player's own index in list A) */
    u32 flags = flagsArg;                                          /* r23 */
    u32 seats = seatArg;                                           /* r18 */
    ctx->gpr[18] = seats;
    if (seatArg == 0) {
        seats = sp + STK_RULER_SEAT_VALUES;
        ctx->gpr[18] = seats;
        flags &= 0xFFFFFFF0u;
        const s32 rec = (s32)guest_call(ctx, PSO3_TCCGetCardInput_GetRecordValueIfActive, player); /* TCCGetCardInput_GetRecordValueIfActive */
        if (rec >= 0) flags |= (u32)rec;
        else flags |= ownIndex;
        ctx->gpr[23] = flags;
    }
    /* reset the four card-slot states and give each its seat */
    for (u32 i = 0; i < 4; i++) {
        const u32 slot = self + i * RULER_SLOT_SIZE;
        guest_call(ctx, PSO3_CardSlotState_Reset, slot + RULER_SLOT_STATE);                /* CardSlotState_Reset */
        const u32 seat = g_u32(ctx, seats + i * 4);
        g_w32(ctx, slot + RULER_SLOT_SEAT, seat);
        g_w32(ctx, slot + RULER_SLOT_STATE, i);
    }
    /* remember player and flags, register this ruler in the per-player table, clear the phase fields */
    for (u32 k = 0; k < 4; k++) g_w8(ctx, self + RULER_SLOT_ENABLED + k, 1);
    g_w16(ctx, self + RULER_PLAYER, player);
    g_w32(ctx, self + RULER_FLAGS, flags);
    g_w32(ctx, self + CL_OWNER_OBJ, 0);
    {
        const u32 entry = G_CLIENT_FN_TABLES + (u32)me * 4;               /* lis -0x7fb9; addi -0x26b0 */
        if (g_u32(ctx, entry) == 0) g_w32(ctx, entry, self);
    }
    g_w32(ctx, self + CL_WAIT, 0);
    g_w32(ctx, self + CL_PENDING_FN, 0);
    g_w32(ctx, self + CL_PHASE_RUNS, 0);
    g_w32(ctx, self + CL_TIMER_CODE, 0);
    g_w32(ctx, self + CL_FLAGS, 0);
    g_w32(ctx, self + 0x104, 0);
    g_w32(ctx, self + CL_FIELD_70, 0);
    g_w32(ctx, self + CL_TICKS, 0);
    g_w32(ctx, self + CL_OUT_FLAGS, 0);
    g_w32(ctx, self + CL_PREV_FLAGS, 0);
    g_w32(ctx, self + CL_FRAMES, 0);
    g_w32(ctx, self + CL_PHASE_FLAGS, 0);
    g_w32(ctx, self + CL_PHASE, 0);
    g_w32(ctx, self + CL_PAD400_COUNT, 0);
    g_w32(ctx, self + CL_RULER_FRAMES, 0);
    g_w32(ctx, self + CL_AI_SWITCH, 1);
    g_w32(ctx, self + 0x61A4, 1);
    g_w32(ctx, self + CL_FIELD_108, 0);
    guest_call(ctx, PSO3_Battle_GetActiveCardInput, self);                            /* Battle_GetActiveCardInput */
    ctx->gpr[3] = self;
    for (unsigned i = 17; i <= 31; i++) ctx->gpr[i] = saved_gpr[i];
    port_frame_leave(ctx, 0x80);
}

/* Offsets in the player mirror object (the vtable at +0x18 is VTABLE_TCardClient) and in the member-pointer table. */
enum {
    MIRROR_VTABLE = 0x18,
    CLIENT_SEAT = 0x1C,             /* s16 seat / player index (TCardClient) */
    MIRROR_STUB_OBJ = 0x38,         /* sub-object with a no-op constructor */
    MIRROR_ARRAY_A = 0x8C,          /* 0x10 elements of 0x10 bytes */
    MIRROR_PART_1E4 = 0x1E4,
    MIRROR_PART_AE4 = 0xAE4,
    MIRROR_SQUARE = 0x18C,          /* board square, cleared at construction */
    MIRROR_ARRAY_B = 0xEF8,         /* 0x64 elements of 0x20 bytes */
    MIRROR_PUB_A = 0x74,            /* per-player entries (0x10 apart) of the published pointer table */
    MIRROR_PUB_B = 0x84,
    MIRROR_PUB_C = 0x94,
    MIRROR_PUB_D = 0xA4,
    MIRROR_PUB_E = 0xB4,
    STK_MIRROR_PACKET = 0x8,        /* the packet sent when a battle event record is given */
    STK_MIRROR_PKT_PLAYER = 0x18,   /* s16 player index in the packet */
    STK_MIRROR_PKT_RECORD = 0x1C,   /* the copied battle event record */
};

/** 8022DA94 PSO3_PlayerMirror_Ctor (96 instructions). Constructor of the player mirror object (r3) for player index
 * r4 (s16); r5 = optional battle event record. Builds the base object, two member arrays (0x10 x 0x10 bytes at
 * +0x8C, 0x64 x 0x20 bytes at +0xEF8), destroys a previous mirror registered in the table at 0x804D6C30 and
 * registers itself there, resets the card state and board square, sends the record (r5) in a packet when given,
 * and publishes five member pointers in the table at SD(-0x441C) before calling PSO3_Table_SetFiveFields.
 * Returns r3 = the object. Host effects: a network packet when r5 != 0 (PSO3_ByteSwap16At2And16Alt19_Send). */
void port_PlayerMirror_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], rec = ctx->gpr[5];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30],
              saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x90);
    ctx->gpr[29] = self; ctx->gpr[30] = arg4; ctx->gpr[27] = rec;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, G_BATTLE_CLIENT_ROOT));
    g_w32(ctx, self + MIRROR_VTABLE, VTABLE_TCardClient);   /* vtable */
    guest_call(ctx, PSO3_Stub_Nop_Y, self + MIRROR_STUB_OBJ);
    guest_call(ctx, SDK___construct_array, self + MIRROR_ARRAY_A, PSO3_Object_ClearByteF_8022F2D0 /* lis -0x7fdd; addi -0xd30 */, 0, 0x10, 0x10);
                                                                            /* __construct_array */
    guest_call(ctx, SDK___construct_array, self + MIRROR_ARRAY_B, PSO3_ActionCtx_PrepareExec_801E50A4 /* lis -0x7fe2; addi 0x50a4 */, 0, 0x64, 0x20);
    g_w32(ctx, self, g_u32(ctx, G_VTABLE_PTR_PLAYER_MIRROR));
    /* register in the player table (destroying a previous mirror of that player) */
    const u32 index4 = (u32)((s32)(s16)arg4) << 2;                          /* extsh; slwi 2 */
    const u32 slotAddr = G_PLAYER_TABLE /* lis -0x7fb3; addi 0x6c30 */ + index4;
    ctx->gpr[31] = index4; ctx->gpr[28] = G_PLAYER_TABLE;
    const u32 prev = g_u32(ctx, slotAddr);
    if (prev != 0) {                                                        /* delete the previous mirror (virtual dtor, flag 1) */
        const u32 method = g_u32(ctx, g_u32(ctx, prev + MIRROR_VTABLE) + 8);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, prev, 1);
        g_w32(ctx, slotAddr, 0);
    }
    g_w16(ctx, self + CLIENT_SEAT, arg4);
    g_w32(ctx, slotAddr, self);
    /* reset card state and board square; send the event record when one was given */
    guest_call(ctx, PSO3_CardState_ResetAndZeroAlt, self);
    guest_call(ctx, PSO3_BoardSquare_Clear, self + MIRROR_SQUARE);
    if (rec != 0) {
        guest_call(ctx, PSO3_Packet_Init_Thunk2, sp + STK_MIRROR_PACKET);
        g_w16(ctx, sp + STK_MIRROR_PKT_PLAYER, arg4);
        guest_call(ctx, PSO3_BattleEventRec_CopyB, sp + STK_MIRROR_PKT_RECORD, rec);
        guest_call(ctx, PSO3_ByteSwap16At2And16Alt19_Send, sp + STK_MIRROR_PACKET);
    }
    /* publish five member pointers in the per-player table, then hand them to PSO3_Table_SetFiveFields */
    g_w32(ctx, self + 0x2C, 0);
    g_w32(ctx, self + 0x20, 0xFFFFFFFFu);
    g_w32(ctx, self + 0x24, 0xFFFFFFFFu);
    const u32 p5 = self + MIRROR_STUB_OBJ, p6 = self + MIRROR_ARRAY_A, p7 = self + MIRROR_SQUARE, p8 = self + MIRROR_PART_1E4, p9 = self + MIRROR_PART_AE4;
    g_w32(ctx, g_u32(ctx, G_CARD_ASSIST_CLIENT) + index4 + MIRROR_PUB_A, p5);
    g_w32(ctx, g_u32(ctx, G_CARD_ASSIST_CLIENT) + index4 + MIRROR_PUB_B, p6);
    g_w32(ctx, g_u32(ctx, G_CARD_ASSIST_CLIENT) + index4 + MIRROR_PUB_C, p7);
    g_w32(ctx, g_u32(ctx, G_CARD_ASSIST_CLIENT) + index4 + MIRROR_PUB_D, p8);
    g_w32(ctx, g_u32(ctx, G_CARD_ASSIST_CLIENT) + index4 + MIRROR_PUB_E, p9);
    guest_call(ctx, PSO3_Table_SetFiveFields, g_u32(ctx, G_CARD_RULER_CLIENT), arg4, p5, p6, p7, p8, p9);
                                                                            /* PSO3_Table_SetFiveFields */
    ctx->gpr[3] = self;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x90);
}

/* Layouts of the packets the ByteSwap functions below swap to host order. Every packet has a 16-bit field at +2. */
enum {
    PKTA_FIELD_0A = 0x0A,           /* 16-bit */
    PKTA_WORDS = 0x0C,              /* eight 16-bit fields */
    PKTA_WORD_COUNT = 8,
};

/** 8022DDAC PSO3_ByteSwap16At2And16Alt10 (22 instructions). Byte-swaps the 16-bit fields of a packet (r3): the one
 * at +2 (PSO3_ByteSwap16AtPlus2), the one at +0xA and the eight at +0xC .. +0x1A. Returns the last callee's r3. */
void port_ByteSwap16At2And16Alt10(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    /* the 16-bit fields at +0xA and +0xC..+0x1A */
    ctx->gpr[3] = guest_call(ctx, PSO3_ByteSwap16InPlace, self + PKTA_FIELD_0A);
    u32 i = 0, off = 0;
    ctx->gpr[30] = 0; ctx->gpr[31] = 0;
    do {
        ctx->gpr[3] = guest_call(ctx, PSO3_ByteSwap16InPlace, self + off + PKTA_WORDS);
        i++; off += 2;
        ctx->gpr[30] = i; ctx->gpr[31] = off;
    } while ((s32)i < PKTA_WORD_COUNT);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum {
    PKTB_RECORDS = 0x08,            /* four 20-byte records, each handed to a no-op stub */
    PKTB_RECORD_SIZE = 0x14,
    PKTB_RECORD_COUNT = 4,
};

/** 8022E444 PSO3_ByteSwap16At2_Thunk34 (20 instructions). Byte-swaps the 16-bit at +2, then calls a no-op stub on four
 * 20-byte records at +8. r3 = struct. */
void port_ByteSwap16At2_Thunk34(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    for (u32 i = 0; i < PKTB_RECORD_COUNT; i++)
        guest_call(ctx, PSO3_Stub_Nop_AA, self + PKTB_RECORDS + PKTB_RECORD_SIZE * i);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { PKTC_TAIL = 0x10 };          /* sub-record handed to a no-op stub */

/** 8022E55C PSO3_ByteSwap16At2_Thunk35 (13 instructions). Byte-swaps the u16 at self+2, then calls a no-op stub for
 *  self+0x10. Returns self+0x10 (r3 of the stub call). */
void port_ByteSwap16At2_Thunk35(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);                            /* ByteSwap16AtPlus2 */
    guest_call(ctx, PSO3_Stub_Nop_AA, self + PKTC_TAIL);                     /* Stub_Nop_AA (blr) */
    ctx->gpr[3] = self + PKTC_TAIL;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    PKTD_FIELD_10 = 0x10,           /* 16-bit */
    PKTD_RECORD = 0x14,             /* record swapped by ByteSwap32And16Alt11 */
};

/** 8022E604 PSO3_ByteSwap16At2And16Alt19 (15 instructions). Byte-swap the 16-bit at +2, the 16-bit at +0x10 and the
 * record at +0x14. r3 = struct. */
void port_ByteSwap16At2And16Alt19(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + PKTD_FIELD_10);
    guest_call(ctx, PSO3_ByteSwap32And16Alt11, self + PKTD_RECORD);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    PKTE_RECORDS = 0x0C,            /* four 0x58-byte records */
    PKTE_RECORD_SIZE = 0x58,
    PKTE_RECORD_COUNT = 4,
};

/** 8022ED04 PSO3_ByteSwap16At2And32Alt37 (20 instructions). Byte-swaps the u16 at self+2, then four 0x58-byte records
 *  starting at self+0xC. */
void port_ByteSwap16At2And32Alt37(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);                            /* ByteSwap16AtPlus2 */
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_ByteSwap32And16Alt11, self + ctx->gpr[31] + PKTE_RECORDS);  /* ByteSwap32And16Alt11 */
        ctx->gpr[30]++;
        ctx->gpr[31] += PKTE_RECORD_SIZE;
    } while ((s32)ctx->gpr[30] < PKTE_RECORD_COUNT);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Header bytes of a battle packet (set after the base init PSO3_GetGlobalByte6CCC). */
enum {
    BATPKT_LEN = 0x1,               /* byte +1: the packet's length field */
    BATPKT_KIND = 0x4,              /* byte +4: the packet kind */
    BATPKT_KIND_4E = 0x4E,          /* kind 0x4E has length 0x27 */
    BATPKT_LEN_4E = 0x27,
};

/** 8023907C PSO3_GetGlobalByte6CCC_Thunk13 (16 instructions). Runs PSO3_GetGlobalByte6CCC on the object, then
 *  sets its byte 4 = 0x4E and byte 1 = 0x27. Argument r3 = object. Returns r3 = object. */
void port_GetGlobalByte6CCC_Thunk13(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    g_w8(ctx, self + BATPKT_KIND, BATPKT_KIND_4E);
    g_w8(ctx, self + BATPKT_LEN, BATPKT_LEN_4E);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}


enum {
    BATPKT_KIND_06 = 0x6,           /* kind 6 has length 5 */
    BATPKT_LEN_06 = 0x5,
};

/** 8023913C PSO3_BattlePkt_InitKind06 (16 instructions). Initialises a battle packet (r3): the base init
 * PSO3_GetGlobalByte6CCC(self), then byte +4 = 6 and byte +1 = 5. Returns the packet. */
void port_BattlePkt_InitKind06(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    g_w8(ctx, self + BATPKT_KIND, BATPKT_KIND_06);
    g_w8(ctx, self + BATPKT_LEN, BATPKT_LEN_06);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Offsets in the battle player (session) object, besides those in layout.h. */
enum {
    SESSION_CONTROLLED_CARD = 0x1C, /* the controlled Story Character card (or 0) */
    SESSION_BOARD_CARDS = 0x20,     /* u32[8]: the board cards */
    SESSION_BOARD_CARD_COUNT = 8,
    SESSION_TURN_TIMER = 0xC8,      /* s8: turns the controlled card stays; counts down at turn start */
    SESSION_TURN_TIMER_MAX = 0x5A,  /* values from this up are not counted down */
    SESSION_WORD_4C = 0x4C,         /* s16 words: reset at turn start (a dice roll follows) */
    SESSION_WORD_4E = 0x4E,
    SESSION_WORD_54 = 0x54,
    SESSION_WORD_56 = 0x56,
    SESSION_COUNTER_244 = 0x244,    /* u32, reset to 0 at turn start */
    SESSION_SKIP_TURNS = 0x24C,     /* s8: turns still to skip; the state is republished at 0 */
    SESSION_SERVER = 0x1ED4,        /* -> the battle server */
    SERVER_ASSISTS = 0x1B3C,        /* server -> the assist list */
    SESSION_STATE_FLAGS = 0x248,    /* u32 flag word of the player */
    SFLAG_NO_CARD_MOVE = 0x80,      /* bit in SESSION_STATE_FLAGS: the player may not move cards now */
    SFLAGS_KEPT_AT_TURN_START = 0x9804,
    ASSIST_FX_46 = 0x46,            /* effect code: calls PSO3_Card_CanBeAssisted on the server */
    ASSIST_FX_NO_CARD_MOVE = 0x47,  /* effect code: sets SFLAG_NO_CARD_MOVE */
    ASSIST_FX_0C = 0x0C,            /* effect code: adds 2 to the s16 at +0x4C, at most 9 */
    SESSION_WORD_4C_MAX = 9,
};

/* Player fields (named in readability round 3). */
enum {
    PLAYER_SEAT = 0x40,   /* s16: the player's seat / slot number */
};

/** 80239E00 PSO3_Player_TickSkipState (77 instructions). Counts down the skip-turn counter (byte +0x24C); at zero
 * republishes the player state and applies the assist-list effects, then calls a no-op stub on the object pointers.
 * r3 = player. */
void port_Player_TickSkipState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = self;
    /* count down the skip counter; at zero republish the state and apply the assist effects */
    if ((s8)g_u8(ctx, self + SESSION_SKIP_TURNS) > 0) {
        g_w8(ctx, self + SESSION_SKIP_TURNS, g_u8(ctx, self + SESSION_SKIP_TURNS) - 1);
        if ((s8)g_u8(ctx, self + SESSION_SKIP_TURNS) == 0) {
            guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
            const u32 count = guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_ASSISTS),
                                         (u32)g_s16(ctx, self + PLAYER_SEAT));      /* PSO3_AssistList_Rebuild */
            ctx->gpr[30] = count;
            for (s32 i = 0; i < (s32)count; i++) {
                ctx->gpr[29] = (u32)i;
                const s32 code = (s32)guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C,
                                                 g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_ASSISTS), (u32)i);
                if (code == ASSIST_FX_46) {
                    guest_call(ctx, PSO3_Card_CanBeAssisted, g_u32(ctx, self + SESSION_SERVER));
                } else if (code == ASSIST_FX_NO_CARD_MOVE) {
                    g_w32(ctx, self + SESSION_STATE_FLAGS, g_u32(ctx, self + SESSION_STATE_FLAGS) | SFLAG_NO_CARD_MOVE);
                    guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
                } else if (code == ASSIST_FX_0C) {
                    s32 v = g_s16(ctx, self + SESSION_WORD_4C) + 2;
                    if (v >= SESSION_WORD_4C_MAX) v = SESSION_WORD_4C_MAX;
                    g_w16(ctx, self + SESSION_WORD_4C, (u32)v);
                    guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
                }
            }
        }
    }
    /* finally call the no-op stub on the controlled card and the board cards */
    ctx->gpr[3] = g_u32(ctx, self + SESSION_CONTROLLED_CARD);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_Stub_Nop_V, ctx->gpr[3]);
    for (u32 i = 0; i < SESSION_BOARD_CARD_COUNT; i++) {
        ctx->gpr[3] = g_u32(ctx, self + SESSION_BOARD_CARDS + 4 * i);
        if (ctx->gpr[3]) guest_call(ctx, PSO3_Stub_Nop_V, ctx->gpr[3]);
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8023C9E8 PSO3_Player_OnTurnStart (68 instructions). Start of a player's turn: ticks the status effects of the
 *  controlled card and the 8 board cards, sums the board cost, resets the +0x244 counter, counts down the +0xC8
 *  timer (releasing the controlled card at 0), resets the dice/position words when it is this player's turn and
 *  rolls the dice (mode 2), masks the assist flags (+0x248 &= 0x9804), recomputes them, publishes the state and
 *  replicates the card set. Host effects: through the callees (packets). */
void port_Player_OnTurnStart(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* tick the status effects of the controlled card and the board cards */
    const u32 controlled = g_u32(ctx, self + SESSION_CONTROLLED_CARD);
    ctx->gpr[3] = controlled;
    if (controlled != 0) guest_call(ctx, PSO3_Card_TickStatusEffects, controlled);
    for (u32 i = 0; i < SESSION_BOARD_CARD_COUNT; i++) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = i * 4;
        const u32 card = g_u32(ctx, self + SESSION_BOARD_CARDS + i * 4);
        ctx->gpr[3] = card;
        if (card != 0) guest_call(ctx, PSO3_Card_TickStatusEffects, card);
    }
    ctx->gpr[30] = 8;
    ctx->gpr[31] = 0x20;
    guest_call(ctx, PSO3_Player_SumBoardCost, self);
    /* count down the control timer; release the controlled card when it runs out */
    g_w32(ctx, self + SESSION_COUNTER_244, 0);
    const u32 timer = g_u8(ctx, self + SESSION_TURN_TIMER);
    if ((s8)timer > 0 && (s8)timer < SESSION_TURN_TIMER_MAX && (s8)g_u8(ctx, self + SESSION_SKIP_TURNS) == 0) {
        g_w8(ctx, self + SESSION_TURN_TIMER, timer - 1);
        if (!((s8)g_u8(ctx, self + SESSION_TURN_TIMER) > 0)) guest_call(ctx, PSO3_Player_ReleaseControlledCard, self);
    }
    /* my turn: reset the dice words and roll */
    if (guest_call(ctx, PSO3_Player_IsMyTurn_8023BB88, self) != 0) {
        g_w16(ctx, self + SESSION_WORD_4E, 0);
        g_w16(ctx, self + SESSION_WORD_4C, 0);
        g_w16(ctx, self + SESSION_WORD_56, 0);
        g_w16(ctx, self + SESSION_WORD_54, 0);
        guest_call(ctx, PSO3_Dice_Roll, self, 2);
    }
    g_w32(ctx, self + SESSION_STATE_FLAGS, g_u32(ctx, self + SESSION_STATE_FLAGS) & SFLAGS_KEPT_AT_TURN_START);
    /* recompute the assist flags, publish the state and replicate the card set */
    guest_call(ctx, PSO3_Player_RecomputeAssistFlags, self);
    guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
    guest_call(ctx, PSO3_CardSet_ReplicateAll, self, 0);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { BOARDOWNER_BOARD = 0x6C };   /* -> the board object */

/** 80257990 PSO3_Board_IsValidSquare_Thunk (9 instructions). Calls PSO3_Board_IsValidSquare(*(self + 0x6C), r4, r5)
 * and returns its result. */
void port_Board_IsValidSquare_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[3] = guest_call(ctx, PSO3_Board_IsValidSquare, g_u32(ctx, self + BOARDOWNER_BOARD), arg4, arg5);
    port_frame_leave(ctx, 0x10);
}

enum { GRIDREGION_WORDS = 0x10 };   /* a region is 16 words (a 16x16 bit mask) */

/** 80259674 PSO3_GridRegion_Intersect (10 instructions). dst[i] = a[i] & b[i] for 16 words (leaf). r3 = dst, r4 = a,
 * r5 = b. */
void port_GridRegion_Intersect(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    for (u32 i = 0; i < GRIDREGION_WORDS; i++)
        g_w32(ctx, dst + 4 * i, g_u32(ctx, a + 4 * i) & g_u32(ctx, b + 4 * i));
}

/** 8025AC94 PSO3_GridRegion_Init_Thunk (9 instructions). Calls GridRegion_Init(self, 0). */
void port_GridRegion_Init_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    guest_call(ctx, PSO3_GridRegion_Init, self, 0);
    port_frame_leave(ctx, 0x10);
}

#define FADE_BASE_VTABLE G_FADE_BASE_VTABLE    /* vtable of the TObject base the fade state machine falls back to */
enum { FADE_VTABLE = 0x18 };

/** 80268B10 PSO3_TFadeStateMachine_Dtor (22 instructions). Destructor: if self != 0, installs the base vtable
 *  (0x8047DD20 at +0x18), runs PSO3_TObject_Dtor(self, 0) and frees self when the flags (r4, signed halfword) are > 0.
 *  Returns self. */
void port_TFadeStateMachine_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + FADE_VTABLE, FADE_BASE_VTABLE);                                /* lis r5,-0x7fb8; addi r0,r5,-0x22e0 */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define CAMERA_START_TEMPLATE G_CAMERA_START_TEMPLATE   /* 12 words copied to the stack and handed to the constructor */
enum {
    CAMERA_OBJECT_SIZE = 0x4DC,
    CAMERA_TEMPLATE_WORDS = 12,
    STK_CAMERA_TEMPLATE = 0x8,
};

/** 8026C05C PSO3_Heap_AllocThunk (32 instructions). Copies a 48-byte template (0x8041C62C) onto the stack, allocates
 * 0x4DC bytes and constructs a battle camera there. r3, r4 = the two constructor arguments. Returns the object or 0. */
void port_Heap_AllocThunk(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = arg4;
    ctx->gpr[30] = arg3;
    /* copy the start template to the stack, allocate the camera and construct it from it */
    const u32 tmpl = CAMERA_START_TEMPLATE;                         /* lis -0x7fbe; addi -0x39d4 */
    for (u32 i = 0; i < CAMERA_TEMPLATE_WORDS; i++) g_w32(ctx, sp + STK_CAMERA_TEMPLATE + 4 * i, g_u32(ctx, tmpl + 4 * i));
    const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, CAMERA_OBJECT_SIZE);
    if (obj) guest_call(ctx, PSO3_TBattleCamera_CreateWithPos, obj, arg3, arg4, sp + STK_CAMERA_TEMPLATE);
    else ctx->gpr[3] = 0;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/* Offsets in the TFlagB8Setter object (an NPC that nudges a value left or right at random intervals). */
enum {
    TFLAGB8_VALUE = 0x60,           /* s32 value, nudged each frame by the step while a direction is active */
    TFLAGB8_TIMER = 0x3B8,          /* s32 frames until the next direction change */
    TFLAGB8_DIRECTION = 0x3BC,      /* s32: TFLAGB8_DIR_* */
    TFLAGB8_DIR_IDLE = 0,           /* no nudging */
    TFLAGB8_DIR_NEG = 1,            /* subtract the step */
    TFLAGB8_DIR_POS = 2,            /* add the step */
    STK_FLAGB8_CVT_A = 0x8,         /* int-to-float scratch doubles */
    STK_FLAGB8_CVT_B = 0x10,
    STK_FLAGB8_CVT_C = 0x18,
};
#define TFLAGB8_F32_RAND_SCALE (GUEST_R2 - 0x3CB8u)   /* f32 2^-15: rand() 0..32767 to 0..1 */
#define TFLAGB8_F32_HALF (GUEST_R2 - 0x3CB4u)         /* f32 0.5 */
#define G_TFLAGB8_STEP SMALL_DATA(-0x6BB0)            /* u32 2000: the nudge per frame */
#define G_TFLAGB8_CHANCE SMALL_DATA(-0x6BAC)          /* f32 0.8: threshold the random value is compared with */
#define G_TFLAGB8_IDLE_FRAMES SMALL_DATA(-0x6BB4)     /* s32 90: base length of an idle period */
#define G_TFLAGB8_MOVE_FRAMES SMALL_DATA(-0x6BB8)     /* s32 30: base length of a moving period */

/** 80271DFC PSO3_TFlagB8Setter_Update (156 instructions). Per-frame update of the object: nudges +0x60 by the step
 *  at -0x6BB0(r13) according to the direction at +0x3BC, counts down +0x3B8 and, when it expires, picks a new
 *  direction (+0x3BC, random vs. thresholds) and a new random timer (+0x3B8), then runs PSO3_TObjNpcBase_Update.
 *  Host effects: rand() calls. */
void port_TFlagB8Setter_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    /* nudge the value one step in the current direction */
    const s32 direction = g_s32(ctx, self + TFLAGB8_DIRECTION);
    if (direction != TFLAGB8_DIR_IDLE) {
        const u32 step = g_u32(ctx, G_TFLAGB8_STEP);
        const u32 delta = (direction == TFLAGB8_DIR_POS) ? step : (u32)(-(s32)step);
        g_w32(ctx, self + TFLAGB8_VALUE, g_u32(ctx, self + TFLAGB8_VALUE) + delta);
    }
    /* count the timer down; when it runs out choose a new direction (random) and a new timer length */
    const s32 timer = g_s32(ctx, self + TFLAGB8_TIMER);
    g_w32(ctx, self + TFLAGB8_TIMER, (u32)(timer - 1));
    if (timer < 0) {
        const s32 mode = g_s32(ctx, self + TFLAGB8_DIRECTION);
        if (mode == TFLAGB8_DIR_IDLE) {
            const u32 r = guest_call(ctx, SDK_rand);
            const float f2 = h116_g4_i2f(ctx, sp, STK_FLAGB8_CVT_A, r, 1);
            const float f1 = g_f32(ctx, TFLAGB8_F32_RAND_SCALE) * f2;
            const float f0 = g_f32(ctx, TFLAGB8_F32_HALF);
            g_w32(ctx, self + TFLAGB8_DIRECTION, (f1 > f0) ? TFLAGB8_DIR_NEG : TFLAGB8_DIR_POS);
        } else if (mode == TFLAGB8_DIR_POS) {
            const u32 r = guest_call(ctx, SDK_rand);
            const float f2 = h116_g4_i2f(ctx, sp, STK_FLAGB8_CVT_A, r, 1);
            const float f1 = g_f32(ctx, TFLAGB8_F32_RAND_SCALE) * f2;
            const float f0 = g_f32(ctx, G_TFLAGB8_CHANCE);
            g_w32(ctx, self + TFLAGB8_DIRECTION, (f1 < f0) ? TFLAGB8_DIR_IDLE : TFLAGB8_DIR_NEG);
        } else if (mode == TFLAGB8_DIR_NEG) {
            const u32 r = guest_call(ctx, SDK_rand);
            const float f2 = h116_g4_i2f(ctx, sp, STK_FLAGB8_CVT_A, r, 1);
            const float f1 = g_f32(ctx, TFLAGB8_F32_RAND_SCALE) * f2;
            const float f0 = g_f32(ctx, G_TFLAGB8_CHANCE);
            g_w32(ctx, self + TFLAGB8_DIRECTION, (f1 < f0) ? TFLAGB8_DIR_IDLE : TFLAGB8_DIR_POS);
        }
        /* modes < 0 and >= 3: unchanged */
        /* new timer = base * 0.5 * (1 + random), the base depending on whether the object stands idle or moves */
        float f31, f1;
        if (g_s32(ctx, self + TFLAGB8_DIRECTION) == TFLAGB8_DIR_IDLE) {
            const u32 range = g_u32(ctx, G_TFLAGB8_IDLE_FRAMES);
            f31 = g_f32(ctx, TFLAGB8_F32_HALF) * h116_g4_i2f(ctx, sp, STK_FLAGB8_CVT_A, range, 0);
            const u32 r = guest_call(ctx, SDK_rand);
            f1 = h116_g4_i2f(ctx, sp, STK_FLAGB8_CVT_B, r, 1);
            const float f0 = g_f32(ctx, TFLAGB8_F32_RAND_SCALE) * f1;
            const float sum = h116_g4_fma(ctx, f31, f0, f31);
            g_w32(ctx, self + TFLAGB8_TIMER, h116_g4_fctiwz_store(ctx, sp, STK_FLAGB8_CVT_C, sum));
        } else {
            const u32 range = g_u32(ctx, G_TFLAGB8_MOVE_FRAMES);
            f31 = g_f32(ctx, TFLAGB8_F32_HALF) * h116_g4_i2f(ctx, sp, STK_FLAGB8_CVT_C, range, 0);
            const u32 r = guest_call(ctx, SDK_rand);
            f1 = h116_g4_i2f(ctx, sp, STK_FLAGB8_CVT_B, r, 1);
            const float f0 = g_f32(ctx, TFLAGB8_F32_RAND_SCALE) * f1;
            const float sum = h116_g4_fma(ctx, f31, f0, f31);
            g_w32(ctx, self + TFLAGB8_TIMER, h116_g4_fctiwz_store(ctx, sp, STK_FLAGB8_CVT_A, sum));
        }
        set_fpr(ctx, 1, f1);
    }
    ctx->gpr[3] = self;
    guest_call(ctx, PSO3_TObjNpcBase_Update, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

enum {
    RECBLK_TEXT = 0x18,             /* name / text bytes of the record, copied with __copy */
    RECBLK_TEXT_LEN = 0x19,
};

/** 8028A58C PSO3_Record_CopyBlockAlt (65 instructions). Copies a 0x80-byte record from r4 to r3 field by field:
 * bytes 0..0x17 (4 single bytes then 5 words), 0x19 bytes at +0x18 via __copy, bytes +0x31..+0x33, halfwords
 * +0x34/+0x36, words +0x38..+0x70 (7 pairs plus one), halfwords +0x74, +0x76, word +0x78, halfwords +0x7C, +0x7E.
 * Returns the destination. */
void port_Record_CopyBlockAlt(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = dst; ctx->gpr[31] = src;
    /* header bytes, then the words up to +0x17 */
    for (u32 i = 0; i < 4; i++) g_w8(ctx, dst + i, g_u8(ctx, src + i));
    for (u32 i = 0; i < 2; i++) {                                           /* words +4/+8, +0xC/+0x10 */
        const u32 a = g_u32(ctx, src + 4 + 8 * i), b = g_u32(ctx, src + 8 + 8 * i);
        g_w32(ctx, dst + 4 + 8 * i, a);
        g_w32(ctx, dst + 8 + 8 * i, b);
    }
    g_w32(ctx, dst + 0x14, g_u32(ctx, src + 0x14));
    guest_call(ctx, SDK___copy, dst + RECBLK_TEXT, src + RECBLK_TEXT, RECBLK_TEXT_LEN);
    /* bytes +0x31..+0x33, halfwords +0x34/+0x36, the word pairs +0x38..+0x6C and the tail up to +0x7E */
    g_w8(ctx, dst + 0x31, g_u8(ctx, src + 0x31));
    g_w8(ctx, dst + 0x32, g_u8(ctx, src + 0x32));
    g_w8(ctx, dst + 0x33, g_u8(ctx, src + 0x33));
    g_w16(ctx, dst + 0x34, (u32)g_s16(ctx, src + 0x34));
    g_w16(ctx, dst + 0x36, (u32)g_s16(ctx, src + 0x36));
    for (u32 i = 0; i < 7; i++) {                                           /* words +0x38 .. +0x6C */
        const u32 a = g_u32(ctx, src + 0x34 + 4 + 8 * i), b = g_u32(ctx, src + 0x34 + 8 + 8 * i);
        g_w32(ctx, dst + 0x34 + 4 + 8 * i, a);
        g_w32(ctx, dst + 0x34 + 8 + 8 * i, b);
    }
    g_w32(ctx, dst + 0x70, g_u32(ctx, src + 0x70));
    g_w16(ctx, dst + 0x74, g_u16(ctx, src + 0x74));
    g_w16(ctx, dst + 0x76, g_u16(ctx, src + 0x76));
    g_w32(ctx, dst + 0x78, g_u32(ctx, src + 0x78));
    g_w16(ctx, dst + 0x7C, g_u16(ctx, src + 0x7C));
    g_w16(ctx, dst + 0x7E, g_u16(ctx, src + 0x7E));
    ctx->gpr[3] = dst;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8028BAF8 PSO3_TCardEntryMenu_SendDeckSelection (265 instructions). Builds the deck-selection packet (header,
 *  player index, name, and per-mode card/stage record: mode 0 = none, 1 = stage record, 2 = copied block, 3 = battle
 *  stats/deck-edit card, 4 = empty) and sends it with PSO3_Net_SendPacketTraced_Thunk9, flags the child windows, sets
 *  the send cooldown and clears the pending counter. Arguments: r3 = menu, r4 = mode, r5 = player index (used outside
 *  card battles), r6 = card/stage id, r7 = force flag (non-zero skips the pending-counter wait in card battles).
 *  Host-side effect: network packet send. */
void port_TCardEntryMenu_SendDeckSelection(CPUState* ctx) {
    const u32 self = ctx->gpr[3], mode = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xC0);
    h116_g1_SendDeckBody(ctx, sp, self, mode, arg5, arg6, arg7);
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xC0);
}

/* Offsets in the event script runner (TEventScriptRunner) and in a script command. */
enum {
    EVRUN_SCRIPT = 0x24,            /* the script being run */
    EVRUN_BLOCKED = 0x28,           /* non-zero while the current command holds the script */
    EVRUN_BRANCH_MODE = 0x4C,       /* pending branch: EVBRANCH_* */
    EVRUN_BRANCH_OFFSET = 0x50,     /* pending branch: offset to advance to */
    EVBRANCH_NEXT = 0,              /* resume at the end of the current command */
    EVBRANCH_JUMP = 1,              /* resume at the branch offset */
    EVBRANCH_CALL = 2,              /* push the branch offset on the call list */
    EVBRANCH_RETURN = 3,            /* pop one level, resume at the end of the current command */
    EVCMD_LENGTH = 2,               /* command: u16 length of the payload */
    EVCMD_HEADER_SIZE = 4,          /* command: size of the header before the payload */
    EVCMD_FLAGS = 1,                /* command: flag byte */
    EVCMD_FLAG_HOLD = 1,            /* flag bit 0: the script may not advance after this command */
    EVOP_LAST = 0x13,               /* highest opcode with a handler */
};

/** 802925C0 PSO3_TEventScriptRunner_ResolveBranch (58 instructions). Resolves a pending branch of the event
 *  script runner according to its mode (+0x4C): 0 = resume at the current command's end, 1 = resume at the
 *  advanced offset (+0x50), 2 = push that offset onto the call list, 3 = pop one level and resume at the
 *  current command's end; then clears mode and offset. Argument r3 = runner. */
void port_TEventScriptRunner_ResolveBranch(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    switch ((s32)g_u32(ctx, self + EVRUN_BRANCH_MODE)) {
    case EVBRANCH_NEXT: {
        const u32 cmd = guest_call(ctx, PSO3_EventScript_CurCmd, self);
        guest_call(ctx, PSO3_TEventScriptRunner_SetResumePtr, self, cmd + g_u16(ctx, cmd + EVCMD_LENGTH) + EVCMD_HEADER_SIZE);
        break;
    }
    case EVBRANCH_JUMP: {
        guest_call(ctx, PSO3_EventScript_CurCmd, self);
        const u32 target = guest_call(ctx, PSO3_EventScript_AdvanceToOffset, g_u32(ctx, self + EVRUN_SCRIPT), g_u32(ctx, self + EVRUN_BRANCH_OFFSET));
        guest_call(ctx, PSO3_TEventScriptRunner_SetResumePtr, self, target);
        break;
    }
    case EVBRANCH_CALL: {
        guest_call(ctx, PSO3_EventScript_CurCmd, self);
        const u32 target = guest_call(ctx, PSO3_EventScript_AdvanceToOffset, g_u32(ctx, self + EVRUN_SCRIPT), g_u32(ctx, self + EVRUN_BRANCH_OFFSET));
        guest_call(ctx, PSO3_List_Append15, self, target);
        break;
    }
    case EVBRANCH_RETURN: {
        guest_call(ctx, PSO3_Object_DecCounter94, self);
        const u32 cmd = guest_call(ctx, PSO3_EventScript_CurCmd, self);
        guest_call(ctx, PSO3_TEventScriptRunner_SetResumePtr, self, cmd + g_u16(ctx, cmd + EVCMD_LENGTH) + EVCMD_HEADER_SIZE);
        break;
    }
    default:
        break;
    }
    g_w32(ctx, self + EVRUN_BRANCH_MODE, 0);
    g_w32(ctx, self + EVRUN_BRANCH_OFFSET, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80293468 PSO3_EventScript_Step (89 instructions). Runs the current event-script command: opcodes 1..19 dispatch to
 *  their handler (table at 0x8047F1B0, entry 0 and opcodes above 0x13 return 0 immediately). Returns 1 when the
 *  script may advance (self+0x28 is 0 and bit 0 of the command's byte 1 is clear), otherwise 0. */
void port_EventScript_Step(CPUState* ctx) {
    static const u32 handlers[20] = {
        0, PSO3_EventScript_GetCurCmd_Thunk, PSO3_EventScript_CurCmd_Thunk2, PSO3_EventScript_CurCmd_Thunk, PSO3_EvOp_SetupActor, PSO3_CardObj_SetXYFromEventScript, PSO3_EventScript_CurCmd_Thunk3, PSO3_EvOp_PlayBGM, PSO3_EventScript_BgmCrossfade,
        PSO3_EventScript_CurCmd_Thunk4, PSO3_EvOp_TutorialGate, PSO3_EventScript_CurCmd_Thunk5, PSO3_Object_SetStateFields, PSO3_EventScript_AssignGlobalFlag, PSO3_EventScript_TestGlobalFlagA, PSO3_EventScript_TestGlobalFlagB, PSO3_Object_Set28One,
        PSO3_EvOp_PlaySE, PSO3_EvOp_SetSlotSound, PSO3_EvOp_ClearSlotSound
    };
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[30] = self;
    const u32 cmd = guest_call(ctx, PSO3_EventScript_CurCmd, self);            /* EventScript_CurCmd */
    ctx->gpr[31] = cmd;
    /* opcode 1..0x13: run its handler, then report whether the script may advance */
    const u32 op = g_u8(ctx, cmd);
    if (op > EVOP_LAST || handlers[op] == 0) {
        ctx->gpr[3] = 0;
    } else {
        guest_call(ctx, handlers[op], self);
        ctx->gpr[3] = (g_u32(ctx, self + EVRUN_BLOCKED) == 0 && (g_u8(ctx, cmd + EVCMD_FLAGS) & EVCMD_FLAG_HOLD) == 0) ? 1 : 0;
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define G_UI_OBJECT G_YESNO_WINDOW   /* r13-0x4198: pointer to the UI object deleted by this thunk */

/** 802A9B90 PSO3_Object_DeleteWrap_Thunk (13 instructions). Deletes the UI object stored in the global at
 * SD(-0x4198) (PSO3_UIObject_DeleteWrap) and clears the global; does nothing when it is null. Returns r3 = the
 * object pointer that was read (0) or the callee's r3. */
void port_Object_DeleteWrap_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 obj = g_u32(ctx, G_UI_OBJECT);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_UIObject_DeleteWrap, obj);
        g_w32(ctx, G_UI_OBJECT, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/* Offsets in the character-select screens (TAdChrSelSingle and its siblings) and shared constants. */
#define SFX_CANCEL 0x51426u             /* sound effect id: the cancel sound */
#define CHRSEL_OK_MENU_DESC G_CHRSEL_OK_MENU_DESC /* menu description handed to PSO3_AuctionUi_CreateOkMenu */
enum {
    CHRSEL_FRAMES = 0x1C,           /* frame counter (panel closer) */
    CHRSEL_STATE = 0x20,            /* the screen's state */
    CHRSEL_FIELD_28 = 0x28,
    CHRSEL_FIELD_30 = 0x30,         /* reset to -1 when the screen is left */
    CHRSEL_PLATES = 0x5C,           /* the player plates (TAdChrSelPlyPlateGC) */
    CHRSEL_PREVIEW = 0x60,          /* the character preview */
    CHRSEL_PARENT = 0x68,           /* the parent screen */
    CHRSEL_STATE_OBJ = 0x6C,        /* object that answers state queries */
    CHRSEL_UIOBJ_74 = 0x74,         /* UI objects, deleted when the screen closes */
    CHRSEL_WINDOW_7C = 0x7C,        /* window, closed when the screen closes */
    CHRSEL_WINDOW = 0x80,           /* window (the OK menu), closed when the screen closes */
    CHRSEL_YESNO = 0x8C,            /* yes/no window reference */
    CHRSEL_UIOBJ_90 = 0x90,
    CHRSEL_UIOBJ_94 = 0x94,
    CHRSEL_UIOBJ_98 = 0x98,
    CHRSEL_UIOBJ_9C = 0x9C,
    CHRSEL_LAYOUT_OBJ = 0xA4,       /* layout object (refreshed / deleted with the screen) */
    CHRSEL_FLAG_A8 = 0xA8,
    PAD_BTN_CANCEL = 2,             /* pad button index tested with PSO3_Pad_IsPressed */
};

/** 802AD8D0 PSO3_TAdChrSelSingle_HandleInputK (66 instructions). Leaves the single-player character select: closes
 *  the window and the UI object, resets the plates and the preview, then either plays the cancel sound and goes to
 *  state 0x1A/0x1B when the pad button was pressed, or goes to state 0x1E when the parent is in state 0xE and the
 *  object value is 0x14. */
void port_TAdChrSelSingle_HandleInputK(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    u32 v = g_u32(ctx, self + CHRSEL_WINDOW);
    if (v) { guest_call(ctx, PSO3_Window_Close, v); g_w32(ctx, self + CHRSEL_WINDOW, 0); }      /* Window_Close */
    v = g_u32(ctx, self + CHRSEL_UIOBJ_98);
    if (v) { guest_call(ctx, PSO3_UIObject_DeleteWrap, v); g_w32(ctx, self + CHRSEL_UIOBJ_98, 0); }      /* UIObject_DeleteWrap */
    guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_ResetSelections, g_u32(ctx, self + CHRSEL_PLATES));         /* PlyPlateGC_ResetSelections */
    guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_ClearAndResetPlates);                                  /* ClearAndResetPlates */
    v = g_u32(ctx, self + CHRSEL_LAYOUT_OBJ);
    if (v) guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_RefreshLayout, v);                        /* RefreshLayout */
    guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CHRSEL_PREVIEW), 1);      /* Preview_SetMode */
    g_w32(ctx, self + CHRSEL_FIELD_30, 0xFFFFFFFFu);
    if (guest_call(ctx, PSO3_Object_CheckStateRange3, g_u32(ctx, self + CHRSEL_STATE_OBJ)) == 0 &&              /* Object_CheckStateRange3 */
        guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN, PAD_BTN_CANCEL) != 0) {      /* Pad_IsPressed; lis -0x7fb6; addi 0x2ac8; addi 0x20 */
        guest_call(ctx, PSO3_SE_Play_80130608, SFX_CANCEL, 0, 0, 0);           /* SE_Play */
        ctx->gpr[3] = 0x1B;
        g_w32(ctx, self + CHRSEL_FIELD_28, 0x1B);
        g_w32(ctx, self + CHRSEL_STATE, 0x1A);
    } else if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT)) == 0xE) {     /* Parent_GetState */
        if (guest_call(ctx, PSO3_Get1C_801a56a4, g_u32(ctx, self + CHRSEL_STATE_OBJ)) == 0x14)         /* Get1C */
            g_w32(ctx, self + CHRSEL_STATE, 0x1E);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802AE580 PSO3_TAdChrSel_HandleInputAlt (123 instructions). Character-select input: cancel / confirm handling
 * (state at +0x20). r3 = screen. */
void port_TAdChrSel_HandleInputAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_Get1C_801a56a4, g_u32(ctx, self + CHRSEL_STATE_OBJ)) <= 1) {
        guest_call(ctx, PSO3_SE_Play_80130608, SFX_CANCEL /* lis 5; addi 0x1426 */, 0, 0, 0);
        guest_call(ctx, PSO3_TAdEnter_SetFlag4FC, g_u32(ctx, self + CHRSEL_PLATES));
        if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT)) == 1) {
            guest_call(ctx, PSO3_ChrSelPlate_ResetSlots);
            guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_ReleaseAllSlots);                 /* ReleaseAllSlots */
            if (g_u32(ctx, self + CHRSEL_PARENT)) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + CHRSEL_PARENT));  /* MarkForDelete */
                g_w32(ctx, self + CHRSEL_PARENT, 0);
            }
            if (g_u32(ctx, self + CHRSEL_LAYOUT_OBJ)) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + CHRSEL_LAYOUT_OBJ));
                g_w32(ctx, self + CHRSEL_LAYOUT_OBJ, 0);
            }
            g_w32(ctx, self + CHRSEL_STATE, 0x0B);
        } else {
            g_w32(ctx, self + CHRSEL_STATE, 0x0C);
        }
    } else {
        const u32 zero = guest_call(ctx, PSO3_TObjCMName_ReturnZeroB);    /* PSO3_TObjCMName_ReturnZeroB (r3 passes through) */
        if (guest_call(ctx, PSO3_Pad_IsPortActive, zero) == 0) {
            guest_call(ctx, PSO3_TAdEnter_SetFlag4FC, g_u32(ctx, self + CHRSEL_PLATES));
            g_w32(ctx, self + CHRSEL_STATE, 0x0C);
        } else if (guest_call(ctx, PSO3_WindowRef_GetFlag4, g_u32(ctx, self + CHRSEL_YESNO)) != 0) {   /* WindowRef_GetFlag4 */
            guest_call(ctx, PSO3_SE_Play_80130608, SFX_CANCEL, 0, 0, 0);
            guest_call(ctx, PSO3_TAdEnter_SetFlag4FC, g_u32(ctx, self + CHRSEL_PLATES));
            g_w32(ctx, self + CHRSEL_STATE, 0x0C);
        } else if (guest_call(ctx, PSO3_WindowRef_GetFlag2, g_u32(ctx, self + CHRSEL_YESNO)) != 0) {   /* WindowRef_GetFlag2 */
            const s32 entry = (s32)guest_call(ctx, PSO3_WindowRef_GetCurrentEntry, g_u32(ctx, self + CHRSEL_YESNO));   /* GetCurrentEntry */
            if (entry == 1) {
                guest_call(ctx, PSO3_TAdEnter_SetFlag4FC, g_u32(ctx, self + CHRSEL_PLATES));
                g_w32(ctx, self + CHRSEL_STATE, 0x0C);
            } else if (entry == 0) {
                const u32 slot = guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, g_u32(ctx, self + CHRSEL_PLATES));   /* GetSlotEntry */
                ctx->gpr[30] = slot;
                const u32 obj = guest_call(ctx, PSO3_Object_Get4e8, g_u32(ctx, self + CHRSEL_PLATES), 1); /* Object_Get4e8 */
                ctx->gpr[29] = obj;
                if (guest_call(ctx, PSO3_SaveSystem_InitNewGameData_Thunk, obj + 4, slot) != 0) {   /* InitNewGameData_Thunk */
                    const u32 win = g_u32(ctx, self + CHRSEL_LAYOUT_OBJ);
                    ctx->gpr[3] = win;
                    if (win) guest_call(ctx, PSO3_CardObj_PlaceAeWithParticles, win, slot + 4, obj);   /* PlaceAeWithParticles */
                    g_w8(ctx, G_MPCS_ACTIVE_FLAG, 1);
                    g_w32(ctx, self + CHRSEL_WINDOW, guest_call(ctx, PSO3_AuctionUi_CreateOkMenu, self,
                                                       CHRSEL_OK_MENU_DESC /* lis -0x7fbe; addi -0xab8 */));   /* CreateOkMenu */
                    guest_call(ctx, PSO3_Object_Set1cB, g_u32(ctx, self + CHRSEL_STATE_OBJ), 0x15);   /* Object_Set1cB */
                    g_w32(ctx, self + CHRSEL_STATE, 0x11);
                } else {
                    guest_call(ctx, PSO3_TAdEnter_SetFlag4FC, g_u32(ctx, self + CHRSEL_PLATES));
                    g_w32(ctx, self + CHRSEL_STATE, 0x0C);
                }
            }
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802AFF88 PSO3_TPanelCloser_Close (113 instructions). Per-frame closer of the character-select panel: deletes
 *  or closes the child objects/windows (+0x94, +0x80, +0x90, +0x9C, +0x7C, +0x74) and clears the fields, resets the
 *  select plates and preview, bumps the frame counter (+0x1C), and decides from the pad's cancel button whether to
 *  play the cancel sound and set the state (+0x20) to 0x1B, or - when the parent state is 0xE - to 1 (and then
 *  release the slots if the player changed). Argument r3 = panel. Host-side effects: sound effect. */
void port_TPanelCloser_Close(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    u32 child = g_u32(ctx, self + CHRSEL_UIOBJ_94);
    if (child) { guest_call(ctx, PSO3_UIObject_DeleteWrap, child); g_w32(ctx, self + CHRSEL_UIOBJ_94, 0); }
    child = g_u32(ctx, self + CHRSEL_WINDOW);
    if (child) { guest_call(ctx, PSO3_Window_Close, child); g_w32(ctx, self + CHRSEL_WINDOW, 0); }
    child = g_u32(ctx, self + CHRSEL_UIOBJ_90);
    if (child) { guest_call(ctx, PSO3_UIObject_DeleteWrap, child); g_w32(ctx, self + CHRSEL_UIOBJ_90, 0); }
    child = g_u32(ctx, self + CHRSEL_UIOBJ_9C);
    if (child) { guest_call(ctx, PSO3_UIObject_DeleteWrap, child); g_w32(ctx, self + CHRSEL_UIOBJ_9C, 0); }
    child = g_u32(ctx, self + CHRSEL_WINDOW_7C);
    if (child) { guest_call(ctx, PSO3_Window_Close, child); g_w32(ctx, self + CHRSEL_WINDOW_7C, 0); }
    child = g_u32(ctx, self + CHRSEL_UIOBJ_74);
    if (child) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child); g_w32(ctx, self + CHRSEL_UIOBJ_74, 0); }
    guest_call(ctx, PSO3_TAdEnter_SetFlag4FC, g_u32(ctx, self + CHRSEL_PLATES));
    guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_ResetSelections, g_u32(ctx, self + CHRSEL_PLATES));
    guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CHRSEL_PREVIEW), 1);             /* Preview_SetMode(1) */
    g_w32(ctx, self + CHRSEL_FIELD_30, 0xFFFFFFFFu);
    const u32 frames = g_u32(ctx, self + CHRSEL_FRAMES);
    g_w32(ctx, self + CHRSEL_FRAMES, frames + 1);
    const u32 pad = G_PAD_MAIN;                                          /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */
    int cancelled = 0;
    if (guest_call(ctx, PSO3_Pad_IsPressed, pad, PAD_BTN_CANCEL, frames) != 0 && guest_call(ctx, PSO3_Global_Get4d08) == 0) {
        /* PSO3_Pad_IsPressed(pad, button 2), and no global-4D08 lock */
        const u32 state = guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT));   /* Parent_GetState */
        if (state != 0xE && (s32)g_u32(ctx, self + CHRSEL_FRAMES) > 0xA) {
            cancelled = 1;
        } else if ((s32)guest_call(ctx, PSO3_Pad_CountAssigned) < 1) {
            cancelled = 1;
        }
        if (cancelled) {
            guest_call(ctx, PSO3_SE_Play_80130608, SFX_CANCEL, 0, 0, 0);               /* PSO3_SE_Play: lis 5; addi 0x1426 */
            g_w32(ctx, self + CHRSEL_STATE, 0x1B);
        }
    }
    if (!cancelled) {
        if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT)) == 0xE) {
            g_w32(ctx, self + CHRSEL_STATE, 1);
            if (g_u32(ctx, self + CHRSEL_FLAG_A8) != 0) {
                g_w32(ctx, self + CHRSEL_FLAG_A8, 0);
                const u32 player = guest_call(ctx, PSO3_GetGlobal5404_Field118);
                if (g_u32(ctx, G_GLOBAL_5404_FIELD118) != player) {
                    guest_call(ctx, PSO3_ChrSelPlate_ResetSlots);
                    guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_ReleaseAllSlots);
                }
            }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    SLOTREC_STATE = 0x8,            /* word in a save-slot record: 1 = in use */
    SLOTREC_USED = 1,
    SAVE_CHAR_SLOT_COUNT = 7,       /* character slots 0..6 */
    SAVE_FILE_SLOT_LAST = 3,        /* file slots 0..3 */
};

/** 802B0F5C PSO3_SaveSlot_GetCharInfo_ThunkB (22 instructions). Returns 1 when save slot `slot` (0..6) has character
 *  info whose word at +8 equals 1, else 0. */
void port_SaveSlot_GetCharInfo_ThunkB(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    if ((s32)slot < 0 || (s32)slot >= SAVE_CHAR_SLOT_COUNT) { ctx->gpr[3] = 0; port_frame_leave(ctx, 0x10); return; }
    const u32 info = guest_call(ctx, PSO3_SaveSlot_GetCharInfo, slot);           /* SaveSlot_GetCharInfo */
    if (info == 0) ctx->gpr[3] = 0;
    else ctx->gpr[3] = g_u32(ctx, info + SLOTREC_STATE) == SLOTREC_USED ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/* Offsets in the file-select window (TCCAdAeMultiPlyFileSelect) and in a layout object. */
#define FSEL_PLACEHOLDER (GUEST_R2 - 0x38FCu)   /* string ":" used as the placeholder text */
enum {
    FSEL_MODE = 0x34,               /* 1 or 2: which layout the names are pushed into */
    FSEL_LAYOUT = 0x6C,             /* -> the layout object */
    FSEL_NAME_0 = 0x260,            /* three 0x10-byte name buffers */
    FSEL_NAME_1 = 0x270,
    FSEL_NAME_2 = 0x280,
    FSEL_NAME_SIZE = 0x10,
    FSEL_NAMES_SIZE = 0x30,         /* all three buffers */
    FSEL_SELECTED = 0x290,          /* byte, 0xFF = nothing selected */
    LAYOUT_ELEM_BASE = 0x1C,        /* the layout elements start at +0x1C of a layer / layout object */
};

/** 802B1970 PSO3_TCCAdAeMultiPlyFileSelect_ClearNames (88 instructions). Resets the three 0x10-byte name buffers
 *  (+0x260/+0x270/+0x280, 0x30 bytes cleared, then filled with the placeholder string from the float pool) and
 *  byte +0x290 = 0xFF, and pushes them into the layout (mode +0x34 == 1: elements 0x83/0x84/0x85, clear 0x8B;
 *  mode 2: elements 0xD3/0xD2/0xD1, clear 0xE0). Argument r3 = file-select window. */
void port_TCCAdAeMultiPlyFileSelect_ClearNames(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* clear the names to the placeholder text, nothing selected */
    g_w8(ctx, self + FSEL_SELECTED, 0xFF);
    guest_call(ctx, SDK_memset, self + FSEL_NAME_0, 0, FSEL_NAMES_SIZE);
    const u32 placeholder = FSEL_PLACEHOLDER;                           /* addi r4,r2,-0x38fc */
    guest_call(ctx, SDK_strncpy, self + FSEL_NAME_0, placeholder, FSEL_NAME_SIZE);
    guest_call(ctx, SDK_strncpy, self + FSEL_NAME_1, placeholder, FSEL_NAME_SIZE);
    guest_call(ctx, SDK_strncpy, self + FSEL_NAME_2, placeholder, FSEL_NAME_SIZE);
    /* push the three names (and a clear) into the layout elements of the current mode */
    const u32 mode = g_u32(ctx, self + FSEL_MODE);
    if (mode == 1 || mode == 2) {
        const u32 ids[3] = { mode == 1 ? 0x83u : 0xD3u, mode == 1 ? 0x84u : 0xD2u, mode == 1 ? 0x85u : 0xD1u };
        const u32 clearId = mode == 1 ? 0x8Bu : 0xE0u;
        for (int i = 0; i < 3; i++) {
            u32 layout = g_u32(ctx, self + FSEL_LAYOUT);
            if (layout) layout += LAYOUT_ELEM_BASE;
            guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, layout, ids[i], self + FSEL_NAME_0 + FSEL_NAME_SIZE * i);
        }
        u32 layout = g_u32(ctx, self + FSEL_LAYOUT);
        if (layout) {
            layout += LAYOUT_ELEM_BASE;
            guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, layout, clearId);
        } else {
            ctx->gpr[3] = layout;
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Offsets in the TCCTitleSelPlayerSide object and the tables used by its layout build. */
#define TSEL_TABLE_SIDE_LAYERS G_TSEL_TABLE_SIDE_LAYERS  /* u32[2]: layer id per side */
#define TSEL_TABLE_SIDE_KINDS G_TSEL_TABLE_SIDE_KINDS   /* u32[2]: attach kind per side */
#define TSEL_TABLE_REP G_TSEL_TABLE_REP          /* per side (8 bytes): the pair given to TAeStartRepLayer */
#define TSEL_TABLE_TEXT G_TSEL_TABLE_TEXT         /* per variant (0x18 bytes): the four texts of the text boxes */
enum {
    TSEL_AE_PARENT = 0x60,          /* the TAe object the layers are created from */
    TSEL_LAYER_TEXT = 0x64,         /* layer holding the four text boxes (id 0x87, or 0x95 for variant 1) */
    TSEL_LAYER_REP = 0x68,          /* layer id 0x85, handed to the TAeStartRepLayer */
    TSEL_LAYER_FRAME = 0x6C,        /* layer id 0x76: the side layers are attached to it */
    TSEL_SIDE_LAYERS = 0x70,        /* u32[2]: one layer per side */
    TSEL_REP_OBJECT = 0x78,         /* TAeStartRepLayer of the selected side */
    TSEL_BOX_0 = 0x7C,              /* text box members (0x10 apart, the last two further out) */
    TSEL_BOX_1 = 0x8C,
    TSEL_BOX_2 = 0xBC,
    TSEL_BOX_3 = 0xCC,
    TSEL_SELECTED_SIDE = 0xE0,      /* s32: the side that gets the TAeStartRepLayer */
    TSEL_TEXT_ROW = 0x18,
    TSEL_SIDE_COUNT = 2,
};

/** 802C7990 PSO3_TCCTitleSelPlayerSide_State1_BuildLayout (130 instructions). When the layer is ready: creates the
 * layout layers (+0x6C, +0x68, +0x64 = variant ? 0x95 : 0x87), then for the two sides i = 0, 1 creates a layer from
 * the table at 0x804219B8 (stored at +0x70 + i*4), sets flag 0x80 on it, attaches it to the +0x6C layer
 * (SetKind4 with the table at 0x804219C0), and either builds a TAeStartRepLayer object at +0x78 (when i equals the
 * word at +0xE0, using the pair at 0x80421918 + i*8) or sets bit 6 on the layer. Then sets the four text boxes of
 * the +0x64 layer from the variant's row in the table at 0x804218E8 (stride 0x18) into +0x7C, +0x8C, +0xBC, +0xCC
 * and moves the sequence to state 2. Returns the last callee's r3 (0 when the layer was not ready). */
void port_TCCTitleSelPlayerSide_State1_BuildLayout(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 save[8];
    for (u32 k = 0; k < 8; k++) save[k] = ctx->gpr[24 + k];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    ctx->gpr[29] = self;
    const u32 ready = guest_call(ctx, PSO3_TCCTitleSelPlayerSide_IsLayerReady, self);
    ctx->gpr[3] = ready;
    if (ready != 0) {
        const u32 variant = guest_call(ctx, PSO3_TCCTitleSelPlayerSide_GetLayoutVariant, self);             /* ..._GetLayoutVariant */
        ctx->gpr[31] = variant;
        /* the three base layers */
        g_w32(ctx, self + TSEL_LAYER_FRAME, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + TSEL_AE_PARENT), 0x76, 1));
                                                                            /* PSO3_TAeLayer_Create */
        g_w32(ctx, self + TSEL_LAYER_REP, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + TSEL_AE_PARENT), 0x85, 1));
        g_w32(ctx, self + TSEL_LAYER_TEXT, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + TSEL_AE_PARENT), variant == 0 ? 0x87 : 0x95, 1));
        /* per side: create its layer, mark it, attach it to the frame layer; the selected side gets the start-rep
         * object, the other side its bit 6 set */
        const u32 tblLayer = TSEL_TABLE_SIDE_LAYERS /* lis -0x7fbe; addi 0x19b8 */, tblKind = TSEL_TABLE_SIDE_KINDS /* lis -0x7fbe; addi 0x19c0 */;
        const u32 tblRep = TSEL_TABLE_REP /* lis -0x7fbe; addi 0x1918 */, tblText = TSEL_TABLE_TEXT /* lis -0x7fbe; addi 0x18e8 */;
        ctx->gpr[25] = tblLayer; ctx->gpr[26] = tblKind;
        s32 i = 0; u32 off4 = 0, off8 = 0;
        ctx->gpr[30] = 0; ctx->gpr[28] = 0; ctx->gpr[27] = 0;
        do {
            const u32 field = off4 + TSEL_SIDE_LAYERS;
            ctx->gpr[24] = field;
            g_w32(ctx, self + field, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + TSEL_AE_PARENT), g_u32(ctx, tblLayer + off4), 1));
            guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, self + field) + LAYOUT_ELEM_BASE);
            u32 layer = g_u32(ctx, self + field);
            if (layer != 0) layer += LAYOUT_ELEM_BASE;
            guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + TSEL_LAYER_FRAME) + LAYOUT_ELEM_BASE, g_u32(ctx, tblKind + off4), layer, 0);
                                                                            /* PSO3_LayoutElem_SetKind4 */
            if (i == g_s32(ctx, self + TSEL_SELECTED_SIDE)) {
                u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x30);
                if (obj != 0)
                    obj = guest_call(ctx, PSO3_TAeStartRepLayer_Ctor, obj, self, g_u32(ctx, self + TSEL_AE_PARENT), g_u32(ctx, self + TSEL_LAYER_REP), 0x85,
                                     g_u32(ctx, tblRep + off8), g_u32(ctx, tblRep + off8 + 4));
                                                                            /* PSO3_TAeStartRepLayer_Ctor */
                g_w32(ctx, self + TSEL_REP_OBJECT, obj);
            } else {
                guest_call(ctx, PSO3_Object_Set4Bit6_8024F198, g_u32(ctx, self + field) + LAYOUT_ELEM_BASE);
            }
            i++; off4 += 4; off8 += 8;
            ctx->gpr[30] = (u32)i; ctx->gpr[27] = off4; ctx->gpr[28] = off8;
        } while (i < TSEL_SIDE_COUNT);
        /* the four text boxes of the text layer, from the variant's row of the text table */
        const u32 row = variant * TSEL_TEXT_ROW;
        ctx->gpr[24] = row;
        static const u32 textOff[4] = { 0x00, 0x04, 0x10, 0x14 };       /* entries of the variant row */
        static const u32 boxOff[4] = { TSEL_BOX_0, TSEL_BOX_1, TSEL_BOX_2, TSEL_BOX_3 };        /* text box members of the object */
        for (int k = 0; k < 4; k++) {
            u32 layer = g_u32(ctx, self + TSEL_LAYER_TEXT);
            if (layer != 0) layer += LAYOUT_ELEM_BASE;
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, layer, g_u32(ctx, tblText + row + textOff[k]), self + boxOff[k]);
                                                                            /* PSO3_LayoutElem_SetTextBoxed */
        }
        ctx->gpr[3] = guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 2);
    }
    for (u32 k = 0; k < 8; k++) ctx->gpr[24 + k] = save[k];
    port_frame_leave(ctx, 0x30);
}

/* Offsets in the player texture-control task (VTABLE_TCCPlayerTexCtrl). */
#define PLAYERTEXCTRL_KIND_TABLE G_TEXCTRL_CLASS_TABLE    /* s32[0x18]: per kind, 0x40 marks kinds that start in state 0xC */
enum {
    PLAYERTEXCTRL_VTABLE = 0x18,
    PLAYERTEXCTRL_STATE = 0x1C,
    PLAYERTEXCTRL_KIND = 0x20,      /* copied from a global; selects the table entry */
    PLAYERTEXCTRL_OWNER = 0x34,
    PLAYERTEXCTRL_KIND_COUNT = 0x18,
    PLAYERTEXCTRL_KIND_NO_TEX = 0x40,
};

/** 802CA2AC PSO3_Object_CtorThunk27 (44 instructions). Constructs a task object: TObject_Ctor, vtable 0x80481108,
 *  copies two globals into +0 and +0x20, clears the state fields, stores `owner` at +0x34 and sets +0x1C to 0xC when
 *  the +0x20 value is outside 0..0x17 or its table entry (0x80421DB8) is 0x40. Returns self. */
void port_Object_CtorThunk27(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = owner;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, owner);                     /* TObject_Ctor */
    g_w32(ctx, self + PLAYERTEXCTRL_VTABLE, VTABLE_TCCPlayerTexCtrl);                          /* lis -0x7fb8; addi 0x1108 */
    g_w32(ctx, self, g_u32(ctx, G_TCCPLAYERTEXCTRL_CLASS_PTR));
    g_w32(ctx, self + PLAYERTEXCTRL_STATE, 0);
    g_w32(ctx, self + PLAYERTEXCTRL_KIND, g_u32(ctx, SMALL_DATA(-0x6978)));
    g_w32(ctx, self + 0x24, 0);
    g_w32(ctx, self + 0x28, 0);
    g_w32(ctx, self + 0x2C, 0);
    g_w32(ctx, self + 0x30, 0);
    g_w32(ctx, self + PLAYERTEXCTRL_OWNER, owner);
    g_w32(ctx, self + 0x38, 0);
    g_w32(ctx, self + 0x3C, 0);
    g_w32(ctx, self + 0x40, 0);
    g_w32(ctx, self + 0x44, 0);
    /* kinds outside the table, or marked 0x40 in it, start in state 0xC */
    const s32 kind = g_s32(ctx, self + PLAYERTEXCTRL_KIND);
    if (kind < 0 || kind >= PLAYERTEXCTRL_KIND_COUNT || g_s32(ctx, PLAYERTEXCTRL_KIND_TABLE + (u32)kind * 4) == PLAYERTEXCTRL_KIND_NO_TEX)   /* lis -0x7fbe; addi 0x1db8 */
        g_w32(ctx, self + PLAYERTEXCTRL_STATE, 0xC);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define OBJ22_VTABLE_ADDR G_OBJ22_VTABLE_ADDR           /* vtable installed at +0x18 */
#define OBJ22_F32_0_0 (GUEST_R2 - 0x3558u)      /* f32 0.0: initial value of +0x24 and +0x2C */
#define OBJ22_F32_1000_0 (GUEST_R2 - 0x34C0u)   /* f32 1000.0: initial value of +0x28 */
enum { OBJ22_VTABLE = 0x18, OBJ22_SEAT = 0x1E, OBJ22_HOST = 0x20, OBJ22_SIZE = 0x3C };   /* SEAT: s16 player seat 0..3; HOST: the child host that creates the four objects */

/** 802D0ED8 PSO3_Object_CtorThunk22 (28 instructions). Constructs the TObject base, installs vtable 0x80481428,
 *  sets floats +0x24 = +0x2C = pool(-0x3558), +0x28 = pool(-0x34C0), +0x20 = arg5, halfword +0x1E = arg6,
 *  +0x34 = 1000, +0x38 = 0. Arguments: r3 = object, r4 = parent, r5 = word, r6 = halfword. Returns r3 = object. */
void port_Object_CtorThunk22(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self; ctx->gpr[30] = arg5; ctx->gpr[31] = arg6;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, parent);
    const float f1 = g_f32(ctx, OBJ22_F32_0_0);
    const float f0 = g_f32(ctx, OBJ22_F32_1000_0);
    set_fpr(ctx, 1, f1);
    set_fpr(ctx, 0, f0);
    g_w32(ctx, self + OBJ22_VTABLE, OBJ22_VTABLE_ADDR);                                 /* lis -0x7fb8; addi 0x1428 */
    write_f32(ctx, self + 0x24, f1);
    write_f32(ctx, self + 0x2C, f1);
    write_f32(ctx, self + 0x28, f0);
    g_w32(ctx, self + OBJ22_HOST, arg5);
    g_w16(ctx, self + OBJ22_SEAT, arg6);
    g_w32(ctx, self + 0x34, 0x3E8);
    g_w32(ctx, self + 0x38, 0);
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802D0F48 PSO3_Heap_AllocThunk24 (20 instructions). Allocates 0x3C bytes and, when that worked, constructs an object
 *  in it with PSO3_Object_CtorThunk22(obj, r3, r4, r5). Returns the constructor's result, or 0. */
void port_Heap_AllocThunk24(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = a;
    ctx->gpr[30] = b;
    ctx->gpr[31] = c;
    const u32 memory = guest_call(ctx, PSO3_Heap_Alloc_80134514, OBJ22_SIZE);
    if (memory != 0) guest_call(ctx, PSO3_Object_CtorThunk22, memory, a, b, c);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802DD508 PSO3_SaveSlot_IsUsed_Thunk2 (22 instructions). Returns 1 if save slot r3 (0..3) exists and its record's
 *  word +8 equals 1, else 0. Argument r3 = slot index. */
void port_SaveSlot_IsUsed_Thunk2(CPUState* ctx) {
    const s32 slot = (s32)ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (slot < 0 || slot > SAVE_FILE_SLOT_LAST) {
        ctx->gpr[3] = 0;
    } else {
        const u32 record = guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk, (u32)slot);
        ctx->gpr[3] = record == 0 ? 0 : (g_u32(ctx, record + SLOTREC_STATE) == SLOTREC_USED);
    }
    port_frame_leave(ctx, 0x10);
}

enum { MOVEFILE_PLATE_COUNT = 7 };  /* plates 0..6 (plate i is at (i / 4, i % 4)) */

/** 802DD810 PSO3_TCCAdAeMultiPlyMoveFile_ClearAndResetPlates (22 instructions). Marks the 7 plate objects (index i ->
 * (i / 4, i % 4)) for deletion, then resets the held plates. */
void port_TCCAdAeMultiPlyMoveFile_ClearAndResetPlates(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    for (u32 i = 0; i < MOVEFILE_PLATE_COUNT; i++) {
        ctx->gpr[31] = i;
        guest_call(ctx, PSO3_UIObject_MarkForDeleteThunk, i >> 2, i & 3);
    }
    guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_ResetHeldPlates);                         /* ResetHeldPlates */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define MOVEFILE_HELD_WORDS G_MOVEFILE_HELD_WORDS     /* u32[4]: held plate per slot */
#define MOVEFILE_HELD_PAIRS G_MOVEFILE_HELD_PAIRS     /* (s32, s32)[4]: held position per slot, (-1, 0) when empty */
enum { MOVEFILE_HELD_COUNT = 4 };

/** 802DF034 PSO3_TCCAdAeMultiPlyMoveFile_ResetHeldPlates (22 instructions). Clears the four held-plate words at
 *  0x804F5F78 and sets the four (-1, 0) pairs at 0x804F5F58. Leaf; leaves r3 = 0x20. */
void port_TCCAdAeMultiPlyMoveFile_ResetHeldPlates(CPUState* ctx) {
    const u32 words = MOVEFILE_HELD_WORDS;                                           /* lis r4,-0x7fb1; addi r4,r4,0x5f78 */
    const u32 pairs = MOVEFILE_HELD_PAIRS;                                           /* lis r3,-0x7fb1; addi r5,r3,0x5f58 */
    for (u32 i = 0; i < MOVEFILE_HELD_COUNT; i++) g_w32(ctx, words + i * 4, 0);
    for (u32 i = 0; i < MOVEFILE_HELD_COUNT; i++) {
        g_w32(ctx, pairs + i * 8, 0xFFFFFFFFu);
        g_w32(ctx, pairs + i * 8 + 4, 0);
    }
    ctx->gpr[3] = 0x20;
}

#define TACSIT_ROW_TABLE G_TACSIT_ROW_TABLE    /* HUD rows: team 0 uses rows 0.., team 1 rows 2.. */
enum {
    TACSIT_ROW_SIZE = 0x34,
    TACSIT_TEAM1_FIRST_ROW = 2,
    TACSIT_PLAYERS = 4,
};

/** 802F4C24 PSO3_TWindowTacticalSituation_UpdatePlayerRows (62 instructions). For each of the 4 players with an object
 * on team 0 or 1, picks the next row (0x34 bytes each at 0x8042C16C; team 0 rows 0.., team 1 rows 2..) and rebuilds
 * the HUD elements. r3 = window. */
void port_TWindowTacticalSituation_UpdatePlayerRows(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29],
              saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    u32 row0 = 0, row1 = TACSIT_TEAM1_FIRST_ROW;
    ctx->gpr[26] = self;
    for (u32 pl = 0; pl < TACSIT_PLAYERS; pl++) {
        ctx->gpr[30] = pl;
        const u32 obj = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, pl);
        ctx->gpr[29] = obj;
        if (!obj) continue;
        const s32 team = (s32)guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, obj, pl);
        u32 row;
        if (team == 0) row = row0++;
        else if (team == 1) row = row1++;
        else continue;
        ctx->gpr[28] = row0; ctx->gpr[27] = row1;
        const u32 entry = TACSIT_ROW_TABLE /* lis -0x7fbd; addi -0x3e94 */ + row * TACSIT_ROW_SIZE;
        ctx->gpr[31] = entry;
        guest_call(ctx, PSO3_PlayerBattleCtx_GetPlayerAndName, self, pl, entry);                 /* GetPlayerAndName */
        guest_call(ctx, PSO3_BattleHud_BuildCardSlotElement, self, obj, entry, pl);            /* BuildCardSlotElement */
        guest_call(ctx, PSO3_Battle_SetPlayerTeamCallback, self, obj, entry, pl);            /* SetPlayerTeamCallback */
        guest_call(ctx, PSO3_BattleHud_BuildCardSlotElementAlt2, self, obj, entry, pl);            /* BuildCardSlotElementAlt2 */
        guest_call(ctx, PSO3_BattleHud_BuildCardSlotElementAlt, self, obj, entry, pl);            /* BuildCardSlotElementAlt */
    }
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8030EF7C PSO3_Object_InitDefault (8 instructions). Returns PSO3_Object_GetAt8C(r3) (r3 + 8). */
void port_Object_InitDefault(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Object_GetAt8C, self);
    port_frame_leave(ctx, 0x10);
}
