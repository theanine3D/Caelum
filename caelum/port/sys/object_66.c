/* Batch66 readable ports: thunks, language switch, font help objects, window constructors, small init / term functions (temp/audit_1108/b66) (pso_ep3_ports_batch66.md). */
#include "port.h"
#include "canonical_data.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Field offsets (names for the offsets used below). */
enum {
    /* TObjPlayer */
    PLAYER_STATS = 0x2B0,   /* ptr: level record this player's stats derive from */
    PLAYER_TABLE_318 = 0x318,      /* ptr: first stats table (GetSignedHalf* helpers read it) */
    PLAYER_TABLE_31C = 0x31C,      /* ptr: second stats table */
    PLAYER_POS = 0x84C,            /* Vec3: world position */
    PLAYER_ID_DB0 = 0xDB0,         /* u32: id checked by attached help fonts */
    PLAYER_HP = 0x32C,             /* s16 current HP (copy of PLAYER_STAT_HP) */
    PLAYER_TP = 0x32E,             /* s16 current TP (copy of PLAYER_STAT_TP) */
    PLAYER_STAT_HP = 0x2B8,        /* s16: first derived stat (level record word + bonus A + record s16 +6) */
    PLAYER_STAT_TP = 0x2BA,        /* s16: second derived stat */
    PLAYER_BONUS_A = 0x2BC,        /* s16 */
    PLAYER_BONUS_B = 0x2BE,        /* s16 */
    PLAYER_STAT_BASE_A = 0x2C0, PLAYER_STAT_BASE_B = 0x2C2, PLAYER_STAT_BASE_C = 0x2C4, PLAYER_STAT_BASE_D = 0x2C6,  /* s16 stats: base value (AddStat*) */
    PLAYER_STAT_CUR_A = 0x2C8, PLAYER_STAT_CUR_B = 0x2CA, PLAYER_STAT_CUR_C = 0x2CC, PLAYER_STAT_CUR_D = 0x2CE,      /* s16 stats: current copies of the base values */
    PLAYER_STAT_SCALED_E = 0x2D0,  /* s16: record s16 +0xA * 0.1 */
    PLAYER_STAT_REC_0C = 0x2D2,    /* s16: copy of record s16 +0xC */
    PLAYER_TABLE_COPY_2F2 = 0x2F2, PLAYER_TABLE_COPY_2F4 = 0x2F4, PLAYER_TABLE_COPY_2F6 = 0x2F6, PLAYER_TABLE_COPY_2F8 = 0x2F8, PLAYER_TABLE_COPY_2FA = 0x2FA, /* s16 copies of stats table 2 entries */
    /* level record (PLAYER_STATS) and the stats tables */
    STATREC_S16_02 = 0x02, STATREC_S16_04 = 0x04, STATREC_S16_06 = 0x06, STATREC_S16_08 = 0x08, STATREC_S16_0A = 0x0A, STATREC_S16_0C = 0x0C,
    STATREC_BASE_WORD = 0x18,      /* word added to the derived stats */
    STATTAB_S16_02 = 0x02, STATTAB_S16_04 = 0x04, STATTAB_S16_06 = 0x06, STATTAB_S16_08 = 0x08, STATTAB_S16_0A = 0x0A, STATTAB_WORD_1C = 0x1C,
    OBJ_VTABLE = 0x18,             /* TObject: vtable pointer */
    OBJ_FIELD_14 = 0x14,
    /* TFontSmallHelp */
    FONTHELP_VTABLE = 0x18,
    FONTHELP_POS = 0x1C,           /* Vec3: copy of the player position */
    FONTHELP_PLAYER_ID = 0x28,     /* copy of PLAYER_ID_DB0 */
    FONTHELP_AGE = 0x54,           /* frames shown so far */
    FONTHELP_LIFETIME = 0x58,      /* frames to show (<= 0: forever) */
    FONTHELP_SLOT = 0x5C,          /* player slot it follows */
    FONTHELP_FIELD_60 = 0x60,
    /* TWindowOptionCtrl */
    OPTCTRL_MAIN_MENU = 0x28,
    OPTCTRL_CHILD_34 = 0x34,
    /* misc */
    TLOC_RESULT_BLOCK = 0x3C,      /* sub-object that stores the result code */
    GAMEMODE_SELECT_LIST = 0x24,
    GLOB45BCF4_FLAGS = 0x10,
    OBJ_SUB98 = 0x98,
    /* stack scratch slots of RecalcStatsFromLevel (int<->float conversions) */
    STK_SCR_08 = 0x08, STK_SCR_0C = 0x0C, STK_SCR_10 = 0x10, STK_SCR_18 = 0x18,
    STK_SCR_20 = 0x20, STK_SCR_24 = 0x24, STK_SCR_28 = 0x28, STK_SCR_30 = 0x30,
    STK_SCR_34 = 0x34, STK_SCR_38 = 0x38, STK_SCR_40 = 0x40, STK_SCR_44 = 0x44
};
#define GLOB45BCF4_FLAG_20 0x20u        /* set while a message window is being built */
#define INT2FLOAT_MAGIC_ADDR G_CONST_F64_CVT_MAGIC /* f64 4503601774854144.0 (2^52 + 2^31): int->float bias */
#define OPNEW_SIZE_5000 0x5000u
#define GLOBALFLAG_ID_1B5E 0x1B5E

/* helper from draft 1 */
/* int -> float via the 0x43300000 bias trick (stw hi/lo to scratch, lfd, fsubs bias). */
static double q66_g1_i2f(CPUState* ctx, u32 scratch, s32 value, double magic) {
    u32 low = (u32)value ^ 0x80000000u;
    g_w32(ctx, scratch, 0x43300000u);
    g_w32(ctx, scratch + 4, low);
    union { u64 u; double d; } x = { ((u64)0x43300000u << 32) | low };
    return (double)(float)(x.d - magic);
}

/* fctiwz + stfd to scratch; returns the low word (lwz scratch+4). */
static u32 q66_g1_trunc(CPUState* ctx, double value, u32 scratch) {
    union { double d; u64 u; } x; x.d = value;
    u64 bits = x.u, converted;
    if (ppc_fctiw(ctx, value, true, &converted)) bits = converted;
    g_w32(ctx, scratch, (u32)(bits >> 32));
    g_w32(ctx, scratch + 4, (u32)bits);
    return (u32)bits;
}

/* helper from draft 2 */
/* Batch66 group 2 */

/** 80013948 PSO3_Object_ProcessSub318C (9 instructions). Tail-style thunk: calls GetSignedHalf0G on the object at self+0x318. */
void port_Object_ProcessSub318C(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, ctx->gpr[3] + PLAYER_TABLE_318);
    ctx->gpr[3] = obj;
    guest_call(ctx, PSO3_Object_GetSignedHalf0G, obj);
    port_frame_leave(ctx, 0x10);
}

/** 80017204 PSO3_TObjPlayer_RecalcStatsFromLevel (286 instructions). r3 = player, r4 = level record (or 0 to reuse
 * the stored one at +PLAYER_STATS), r5/r6 = tables stored at +0x318/+0x31C, f1/f2 = scale factors. Recomputes the
 * level-derived stats; returns 1 on success, 0 if a required record is missing. */
void port_TObjPlayer_RecalcStatsFromLevel(CPUState* ctx) {
    const u32 self = ctx->gpr[3], level = ctx->gpr[4], tab318 = ctx->gpr[5], tab31C = ctx->gpr[6];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31], saved_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->fpr[31] = ctx->fpr[2];
    ctx->gpr[29] = self; ctx->gpr[30] = tab318; ctx->gpr[31] = tab31C;
    const double magic = read_f64(ctx, INT2FLOAT_MAGIC_ADDR); /* lis -0x7fc2; +0x6540 */
    u32 rec;
    u32 low;

    if (level != 0) {
        g_w32(ctx, self + PLAYER_STATS, level);
        rec = g_u32(ctx, self + PLAYER_STATS);
        s32 lvl = (s32)g_s16(ctx, self + PLAYER_BONUS_A);
        s32 sum = (s32)((u32)(s32)g_s16(ctx, rec + STATREC_S16_06) + g_u32(ctx, rec + STATREC_BASE_WORD));
        set_fpr(ctx, 2, q66_g1_i2f(ctx, sp + STK_SCR_08, sum, magic));
        set_fpr(ctx, 3, magic);
        set_fpr(ctx, 0, q66_g1_i2f(ctx, sp + STK_SCR_10, lvl, magic));
        fmadds_to_fpr(ctx, 0, 1, 2, 0);
        low = q66_g1_trunc(ctx, ctx->fpr[0], sp + STK_SCR_18);
        g_w16(ctx, self + PLAYER_STAT_HP, (u16)low);
        g_w16(ctx, self + PLAYER_HP, (u16)g_s16(ctx, self + PLAYER_STAT_HP));
        ctx->gpr[4] = 4;
        guest_call(ctx, PSO3_TNpcGroupA_TestFlags2E4, self, 4);
        if ((s32)ctx->gpr[3] != 0) {
            g_w16(ctx, self + PLAYER_STAT_TP, 0);
            g_w16(ctx, self + PLAYER_TP, 0);
        } else {
            rec = g_u32(ctx, self + PLAYER_STATS);
            s32 lvl2 = (s32)g_s16(ctx, self + PLAYER_BONUS_B);
            s32 sum2 = (s32)((u32)(s32)g_s16(ctx, rec + STATREC_S16_02) + g_u32(ctx, rec + STATREC_BASE_WORD));
            set_fpr(ctx, 2, magic);
            set_fpr(ctx, 1, q66_g1_i2f(ctx, sp + STK_SCR_18, sum2, magic));
            set_fpr(ctx, 0, q66_g1_i2f(ctx, sp + STK_SCR_10, lvl2, magic));
            fmadds_to_fpr(ctx, 0, 31, 1, 0);
            low = q66_g1_trunc(ctx, ctx->fpr[0], sp + STK_SCR_08);
            g_w16(ctx, self + PLAYER_STAT_TP, (u16)low);
            g_w16(ctx, self + PLAYER_TP, (u16)g_s16(ctx, self + PLAYER_STAT_TP));
        }
    } else {
        rec = g_u32(ctx, self + PLAYER_STATS);
        if (rec == 0) {
            ctx->gpr[3] = 0;
            goto epilogue;
        }
        s32 sum = (s32)((u32)(s32)g_s16(ctx, rec + STATREC_S16_06) + g_u32(ctx, rec + STATREC_BASE_WORD));
        s32 lvl = (s32)g_s16(ctx, self + PLAYER_BONUS_A);
        set_fpr(ctx, 3, magic);
        set_fpr(ctx, 2, q66_g1_i2f(ctx, sp + STK_SCR_18, sum, magic));
        set_fpr(ctx, 0, q66_g1_i2f(ctx, sp + STK_SCR_10, lvl, magic));
        fmadds_to_fpr(ctx, 0, 1, 2, 0);
        low = q66_g1_trunc(ctx, ctx->fpr[0], sp + STK_SCR_08);
        g_w16(ctx, self + PLAYER_STAT_HP, (u16)low);
        ctx->gpr[4] = 4;
        guest_call(ctx, PSO3_TNpcGroupA_TestFlags2E4, self, 4);
        if ((s32)ctx->gpr[3] != 0) {
            g_w16(ctx, self + PLAYER_STAT_TP, 0);
            g_w16(ctx, self + PLAYER_TP, 0);
        } else {
            rec = g_u32(ctx, self + PLAYER_STATS);
            s32 lvl2 = (s32)g_s16(ctx, self + PLAYER_BONUS_B);
            s32 sum2 = (s32)((u32)(s32)g_s16(ctx, rec + STATREC_S16_02) + g_u32(ctx, rec + STATREC_BASE_WORD));
            set_fpr(ctx, 2, magic);
            set_fpr(ctx, 1, q66_g1_i2f(ctx, sp + STK_SCR_18, sum2, magic));
            set_fpr(ctx, 0, q66_g1_i2f(ctx, sp + STK_SCR_10, lvl2, magic));
            fmadds_to_fpr(ctx, 0, 31, 1, 0);
            low = q66_g1_trunc(ctx, ctx->fpr[0], sp + STK_SCR_08);
            g_w16(ctx, self + PLAYER_STAT_TP, (u16)low);
        }
    }

    /* store the two stats tables (keep the old ones when none given; fail if none at all) */
    if (tab318 != 0) {
        g_w32(ctx, self + PLAYER_TABLE_318, tab318);
    } else if (g_u32(ctx, self + PLAYER_TABLE_318) == 0) {
        ctx->gpr[3] = 0;
        goto epilogue;
    }
    if (tab31C != 0) {
        g_w32(ctx, self + PLAYER_TABLE_31C, tab31C);
    } else if (g_u32(ctx, self + PLAYER_TABLE_31C) == 0) {
        ctx->gpr[3] = 0;
        goto epilogue;
    }

    {
        rec = g_u32(ctx, self + PLAYER_STATS);
        u16 v0 = (u16)g_s16(ctx, rec);
        g_w16(ctx, self + PLAYER_STAT_CUR_A, v0);
        g_w16(ctx, self + PLAYER_STAT_BASE_A, v0);
        u32 r30 = guest_call(ctx, PSO3_Object_ProcessSub318, self);
        ctx->gpr[30] = r30;
        u32 r3v = guest_call(ctx, PSO3_Object_ProcessSub318C, self);
        u16 diff = (u16)(r30 - r3v);
        g_w16(ctx, self + PLAYER_STAT_CUR_B, diff);
        g_w16(ctx, self + PLAYER_STAT_BASE_B, diff);
        ctx->gpr[3] = self;
        u32 a = g_u32(ctx, self + PLAYER_STATS), b = g_u32(ctx, self + PLAYER_TABLE_31C);
        u16 s1 = (u16)((u32)(s32)g_s16(ctx, a + STATREC_S16_04) + (u32)(s32)g_s16(ctx, b));
        g_w16(ctx, self + PLAYER_STAT_CUR_C, s1);
        g_w16(ctx, self + PLAYER_STAT_BASE_C, s1);
        a = g_u32(ctx, self + PLAYER_STATS); b = g_u32(ctx, self + PLAYER_TABLE_31C);
        u16 s2 = (u16)((u32)(s32)g_s16(ctx, a + STATREC_S16_08) + g_u32(ctx, b + STATTAB_WORD_1C));
        g_w16(ctx, self + PLAYER_STAT_CUR_D, s2);
        g_w16(ctx, self + PLAYER_STAT_BASE_D, s2);
        u32 res = guest_call(ctx, PSO3_Object_ProcessSub318B, self);
        s32 ext = (s32)(s16)res;
        a = g_u32(ctx, self + PLAYER_STATS);
        s32 sum3 = (s32)((u32)(s32)g_s16(ctx, a + STATREC_S16_0A) + (u32)ext);
        g_w32(ctx, sp + STK_SCR_18, 0x43300000u);
        set_fpr(ctx, 2, magic);
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x7F64u)); /* f32 0.1 */
        double f1v = q66_g1_i2f(ctx, sp + STK_SCR_18, sum3, magic);
        set_fpr(ctx, 1, f1v);
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * f1v));
        low = q66_g1_trunc(ctx, ctx->fpr[0], sp + STK_SCR_10);
        g_w16(ctx, self + PLAYER_STAT_SCALED_E, (u16)low);
        ctx->gpr[3] = self; ctx->gpr[4] = 2;
        a = g_u32(ctx, self + PLAYER_STATS);
        g_w16(ctx, self + PLAYER_STAT_REC_0C, (u16)g_s16(ctx, a + STATREC_S16_0C));
        b = g_u32(ctx, self + PLAYER_TABLE_31C);
        g_w16(ctx, self + PLAYER_TABLE_COPY_2F2, (u16)g_s16(ctx, b + STATTAB_S16_02));
        b = g_u32(ctx, self + PLAYER_TABLE_31C);
        g_w16(ctx, self + PLAYER_TABLE_COPY_2F4, (u16)g_s16(ctx, b + STATTAB_S16_06));
        b = g_u32(ctx, self + PLAYER_TABLE_31C);
        g_w16(ctx, self + PLAYER_TABLE_COPY_2F6, (u16)g_s16(ctx, b + STATTAB_S16_04));
        b = g_u32(ctx, self + PLAYER_TABLE_31C);
        g_w16(ctx, self + PLAYER_TABLE_COPY_2FA, (u16)g_s16(ctx, b + STATTAB_S16_08));
        b = g_u32(ctx, self + PLAYER_TABLE_31C);
        g_w16(ctx, self + PLAYER_TABLE_COPY_2F8, (u16)g_s16(ctx, b + STATTAB_S16_0A));

        /* stat 2C0: base stat * buff multiplier, added via AddStat2C8 */
        guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 2);
        ctx->fpr[31] = ctx->fpr[1];
        u32 base = guest_call(ctx, PSO3_TObjPlayer_GetBaseStat2C0, self);
        s32 bext = (s32)(s16)base;
        g_w32(ctx, sp + STK_SCR_0C, (u32)bext ^ 0x80000000u);
        ctx->fpr[1] = magic;
        g_w32(ctx, sp + STK_SCR_08, 0x43300000u);
        set_fpr(ctx, 0, q66_g1_i2f(ctx, sp + STK_SCR_08, bext, magic));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[31]));
        low = q66_g1_trunc(ctx, ctx->fpr[0], sp + STK_SCR_20);
        guest_call(ctx, PSO3_TObjPlayer_AddStat2C8, self, g_u32(ctx, sp + STK_SCR_24));

        /* stat 2C2: base stat * buff multiplier, added via AddStat2CA */
        guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 2);
        ctx->fpr[31] = ctx->fpr[1];
        base = guest_call(ctx, PSO3_TObjPlayer_GetBaseStat2C2, self);
        bext = (s32)(s16)base;
        ctx->fpr[1] = magic;
        set_fpr(ctx, 0, q66_g1_i2f(ctx, sp + STK_SCR_28, bext, magic));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[31]));
        low = q66_g1_trunc(ctx, ctx->fpr[0], sp + STK_SCR_30);
        guest_call(ctx, PSO3_TObjPlayer_AddStat2CA, self, g_u32(ctx, sp + STK_SCR_34));

        /* stat 2C6: base stat * buff multiplier, added via AddStat2CE */
        guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 3);
        ctx->fpr[31] = ctx->fpr[1];
        base = guest_call(ctx, PSO3_TObjPlayer_GetBaseStat2C6, self);
        bext = (s32)(s16)base;
        ctx->fpr[1] = magic;
        set_fpr(ctx, 0, q66_g1_i2f(ctx, sp + STK_SCR_38, bext, magic));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[31]));
        low = q66_g1_trunc(ctx, ctx->fpr[0], sp + STK_SCR_40);
        guest_call(ctx, PSO3_TObjPlayer_AddStat2CE, self, g_u32(ctx, sp + STK_SCR_44));
        ctx->gpr[3] = 1;
    }

epilogue:
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_ps31;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

/** 8001767C PSO3_Object_ProcessSub318B (9 instructions). Loads the pointer at self+0x318 and passes it to PSO3_Object_GetSignedHalf4D. */
void port_Object_ProcessSub318B(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, self + PLAYER_TABLE_318);
    guest_call(ctx, PSO3_Object_GetSignedHalf4D, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/** 800176A8 PSO3_Object_ProcessSub318 (9 instructions). Calls GetSignedHalf2F on the object at self+0x318. */
void port_Object_ProcessSub318(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Object_GetSignedHalf2F, g_u32(ctx, self + PLAYER_TABLE_318));
    port_frame_leave(ctx, 0x10);
}

/** 80028974 PSO3_OperatorNewViaThunk3 (10 instructions). Allocates OPNEW_SIZE_5000 bytes and stores the pointer in r13-0x5D54. */
void port_OperatorNewViaThunk3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = OPNEW_SIZE_5000;
    guest_call(ctx, PSO3_OperatorNew_800A5494, OPNEW_SIZE_5000);
    g_w32(ctx, G_COLL_RAY_TRI_LIST, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/** 80033144 PSO3_Float_Floor (9 instructions). Calls the float helper at 0x8034C090 and rounds f1 to single. */
void port_Float_Floor(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, 0x8034C090u);
    set_fpr(ctx, 1, (float)ctx->fpr[1]);
    port_frame_leave(ctx, 0x10);
}

/** 8003444C PSO3_UIObject_MarkForDeleteIfNotNull (10 instructions). Calls PSO3_UIObject_MarkForDelete when the object is non-null. */
void port_UIObject_MarkForDeleteIfNotNull(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (self != 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    port_frame_leave(ctx, 0x10);
}

/** 8003D128 PSO3_SysInit_Table975b8_Init (10 instructions). Zeroes 128 words at 0x804975B8. */
void port_SysInit_Table975b8_Init(CPUState* ctx) {
    const u32 base = 0x804975B8u; /* lis -0x7fb7; addi 0x75b8 */
    u32 off = 0;
    for (int i = 0; i < 0x80; i++) {
        g_w32(ctx, base + off, 0);
        off += 4;
    }
    ctx->gpr[3] = off;   /* 0x200 */
    ctx->gpr[4] = base;
    ctx->gpr[5] = 0;
    ctx->gpr[0] = 0x80;
    ctx->ctr = 0;
}

/** 80052B08 PSO3_TFontSmallHelp_Update (40 instructions). Deletes self when the player is gone/changed, else copies position and ages out. */
void port_TFontSmallHelp_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, self + FONTHELP_SLOT));
    ctx->gpr[4] = player;
    if (player == 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else if (g_u32(ctx, self + FONTHELP_PLAYER_ID) != g_u32(ctx, player + PLAYER_ID_DB0)) {
        ctx->gpr[3] = g_u32(ctx, self + FONTHELP_PLAYER_ID);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + FONTHELP_POS, player + PLAYER_POS);
        ctx->gpr[3] = g_u32(ctx, self + FONTHELP_AGE);
        g_w32(ctx, self + FONTHELP_AGE, ctx->gpr[3] + 1);
        const u32 limit = g_u32(ctx, self + FONTHELP_LIFETIME);
        ctx->gpr[3] = limit;
        if ((s32)limit > 0 && !((s32)g_u32(ctx, self + FONTHELP_AGE) < (s32)limit)) {
            guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80052BA8 PSO3_TFontSmallHelp_Dtor (22 instructions). Sets vtable, runs TObject dtor, frees when arg4 > 0; returns self. */
void port_TFontSmallHelp_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + FONTHELP_VTABLE, VTABLE_TFontSmallHelp); /* lis -0x7fbc; addi -0x3f78 */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80052C00 PSO3_TFontSmallHelp_Ctor (49 instructions). Builds the small help font object for a player slot; marks it for delete when the slot has no player. */
void port_TFontSmallHelp_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4], color = ctx->gpr[5], arg6 = ctx->gpr[6], text = ctx->gpr[7];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[26] = self; ctx->gpr[27] = slot; ctx->gpr[28] = color; ctx->gpr[29] = arg6; ctx->gpr[30] = text;
    const u32 global = guest_call(ctx, PSO3_Global_Get4fb8);
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, global);
    ctx->gpr[4] = 0x80440000u;                                   /* lis -0x7fbc */
    ctx->gpr[0] = VTABLE_TFontSmallHelp;                                   /* lis -0x7fbc; addi -0x3f78 : 0x80440000 - 0x3F78 */
    g_w32(ctx, self + FONTHELP_VTABLE, VTABLE_TFontSmallHelp);
    ctx->gpr[0] = g_u32(ctx, G_VTBL_PTR_TFONTSMALLHELP);
    g_w32(ctx, self + 0, ctx->gpr[0]);
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
    ctx->gpr[31] = player;
    if (player == 0) {
        guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        ctx->gpr[3] = self;
    } else {
        g_w32(ctx, self + FONTHELP_SLOT, slot);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + FONTHELP_POS, player + PLAYER_POS);
        ctx->gpr[0] = g_u32(ctx, player + PLAYER_ID_DB0);
        g_w32(ctx, self + FONTHELP_PLAYER_ID, ctx->gpr[0]);
        guest_call(ctx, PSO3_TFontSmallHelp_SetColorRGB, self, color);
        ctx->gpr[0] = 0;
        g_w32(ctx, self + FONTHELP_AGE, 0);
        g_w32(ctx, self + FONTHELP_LIFETIME, arg6);
        guest_call(ctx, PSO3_TFontSmallHelp_SetText, self, text);
        ctx->gpr[3] = self;
    }
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80052EA8 PSO3_TFontSmallHelp_Create (18 instructions). Allocs 0x64 bytes and constructs in place; returns object or 0. */
void port_TFontSmallHelp_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x64);
    u32 res = 0;
    if (obj) res = guest_call(ctx, PSO3_TFontSmallHelp_CreateThunk, obj, arg);
    ctx->gpr[0] = res;
    ctx->gpr[3] = res;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80053114 PSO3_TFontSmallHelp_CreateThunk (20 instructions). Runs the ctor with (-1,-1,0), then installs a vtable pointer at +0x18 and 5 at +0x60; returns self. */
void port_TFontSmallHelp_CreateThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TFontSmallHelp_Ctor, self, arg4, 0xFFFFFFFFu, 0xFFFFFFFFu, 0);
    const u32 vt = G_VOICE_NAMETAG_VTABLE; /* lis -0x7fbc; addi -0x3f3c */
    ctx->gpr[0] = 5;
    ctx->gpr[4] = vt;
    g_w32(ctx, self + FONTHELP_VTABLE, vt);
    g_w32(ctx, self + FONTHELP_FIELD_60, 5);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8005E770 PSO3_Heap58B0_Free (10 instructions). Frees block r3 into the heap pointed to by -0x58B0(r13). */
void port_Heap58B0_Free(CPUState* ctx) {
    const u32 block = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = block;
    guest_call(ctx, PSO3_Heap_FreeTo, g_u32(ctx, G_HEAP_DEFAULT), block);
    port_frame_leave(ctx, 0x10);
}

/** 8008DA90 PSO3_Lang_Switch (28 instructions). Switches the language byte: reloads text archive and font textures; returns 1 if changed, else 0. */
void port_Lang_Switch(CPUState* ctx) {
    const u32 lang = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = lang;
    const s32 lang8 = (s32)(s8)lang;
    const u32 cur = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
    ctx->gpr[3] = cur;
    if ((s32)cur == lang8) {
        ctx->gpr[3] = 0;
    } else {
        guest_call(ctx, PSO3_Texture_ReleaseAndFree2);
        guest_call(ctx, PSO3_FileCache_ReleaseByOwner_Thunk2);
        const u32 st = guest_call(ctx, PSO3_SysState_Get5404);
        if (st != 0) g_w8(ctx, st + 7, (u8)lang);
        ctx->gpr[3] = (u32)lang8;
        g_w32(ctx, G_GAME_FONT_SINGLE_BYTE_OK, (u32)lang8);
        guest_call(ctx, PSO3_Lang_LoadTextArchive);
        ctx->gpr[3] = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
        guest_call(ctx, PSO3_Lang_LoadFontTextures, ctx->gpr[3]);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800920B0 PSO3_Net_Cmd_MiscTrigger_2 (8 instructions). Thunk to Net_HandleModeRecord with unchanged arguments. */
void port_Net_Cmd_MiscTrigger_2_q66(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Net_HandleModeRecord, a3, a4, a5, a6);
    port_frame_leave(ctx, 0x10);
}

/** 80099884 PSO3_TLOC_ListClear_SetResultCode (9 instructions). Calls ListClear_StoreResultCode on self+0x3C. */
void port_TLOC_ListClear_SetResultCode(CPUState* ctx) {
    const u32 a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] += TLOC_RESULT_BLOCK;
    guest_call(ctx, PSO3_TLOC_ListClear_StoreResultCode, ctx->gpr[3], a4, a5);
    port_frame_leave(ctx, 0x10);
}

/** 80099B38 PSO3_TLOC_End_SetResultCode (9 instructions). Tail-calls PSO3_TLOC_End_StoreResultCode with self+0x3C. */
void port_TLOC_End_SetResultCode(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = self + TLOC_RESULT_BLOCK;
    guest_call(ctx, PSO3_TLOC_End_StoreResultCode, self + TLOC_RESULT_BLOCK);
    port_frame_leave(ctx, 0x10);
}

/** 80099DC4 PSO3_TLOC_Start_SetResultCode (9 instructions). Forwards self+0x3C and the remaining args to StoreResultCode. */
void port_TLOC_Start_SetResultCode(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TLOC_Start_StoreResultCode, self + TLOC_RESULT_BLOCK, a4, a5, a6);
    port_frame_leave(ctx, 0x10);
}

/** 8009AE48 PSO3_Record_SetByte1_Thunk (8 instructions). Forwards its arguments unchanged to PSO3_Record_SetByte1. */
void port_Record_SetByte1_Thunk(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Record_SetByte1, a3, a4, a5);
    port_frame_leave(ctx, 0x10);
}

/** 8009AE94 PSO3_Record_SetByte0_Thunk (8 instructions). Tail-style thunk to Record_SetByte0 with unchanged args. */
void port_Record_SetByte0_Thunk(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Record_SetByte0, a3, a4, a5, a6);
    port_frame_leave(ctx, 0x10);
}

/** 8009CC44 PSO3_Object_ProcessSub98 (9 instructions). Calls Get0WordH on the sub-object at +0x98. */
void port_Object_ProcessSub98(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = self + OBJ_SUB98;
    guest_call(ctx, PSO3_Object_Get0WordH, self + OBJ_SUB98);
    port_frame_leave(ctx, 0x10);
}

/** 800DB544 PSO3_Object_SetFloat8 (9 instructions). Stores f1 at self+8 then calls Struct_Set3FloatsC with the same arguments. */
void port_Object_SetFloat8(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    write_f32(ctx, self + 8, ctx->fpr[1]);
    guest_call(ctx, PSO3_Struct_Set3FloatsC, self, a4, a5);
    port_frame_leave(ctx, 0x10);
}

/** 800DB698 PSO3_Bits32_Clear_Thunk3 (8 instructions). Forwards its arguments to Bits32_Clear. */
void port_Bits32_Clear_Thunk3(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, a3, a4, a5);
    port_frame_leave(ctx, 0x10);
}

/** 800EE350 PSO3_TPlyPKEditor_ActionEntry_ByteSwap (9 instructions). Byte-swaps the 16-bit field at entry+2. */
void port_TPlyPKEditor_ActionEntry_ByteSwap(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = self + 2;
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 2);
    port_frame_leave(ctx, 0x10);
}

/** 800F0414 PSO3_ByteSwap32InPlace_ThunkT (8 instructions). Thunk to ByteSwap32InPlace with unchanged arguments. */
void port_ByteSwap32InPlace_ThunkT(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ByteSwap32InPlace, a3, a4, a5);
    port_frame_leave(ctx, 0x10);
}

/** 800FC76C PSO3_Math_ByteSwapInPlace (3 instructions). Byte-reverses the u32 at *r3 in place. */
void port_Math_ByteSwapInPlace(CPUState* ctx) {
    const u32 addr = ctx->gpr[3];
    const u32 v = g_u32(ctx, addr);
    ctx->gpr[4] = v;
    g_w32(ctx, addr, ((v & 0xFFu) << 24) | ((v & 0xFF00u) << 8) | ((v >> 8) & 0xFF00u) | (v >> 24));
}

/** 8010C1D0 PSO3_GlobalFlag_Set (8 instructions). Forwards its arguments unchanged to PSO3_AddCard. */
void port_GlobalFlag_Set(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_AddCard, a3, a4, a5);
    port_frame_leave(ctx, 0x10);
}

/** 80140510 PSO3_SysInit_TecLuker_Term (8 instructions). Zeroes 4 bytes at r13-0x7848. */
void port_SysInit_TecLuker_Term(CPUState* ctx) {
    const u32 base = G_REC_CLEAR4B;
    for (u32 i = 0; i < 4; i++) g_w8(ctx, base + i, 0);
    ctx->gpr[3] = base + 4;
    ctx->gpr[4] = 0;
    ctx->gpr[0] = 4;
    ctx->ctr = 0;
}

/** 80140550 PSO3_SysInit_TecLuker_Init (8 instructions). Zeroes the 4 bytes at -0x7848(r13). */
void port_SysInit_TecLuker_Init(CPUState* ctx) {
    u32 p = G_REC_CLEAR4B;
    ctx->gpr[0] = 4;
    ctx->gpr[4] = 0;
    for (int i = 0; i < 4; i++) { g_w8(ctx, p, 0); p++; }
    ctx->gpr[3] = p;
    ctx->ctr = 0;
}

/** 801704F8 PSO3_TWindowMessageInfomation_Create (32 instructions). With the global flag 0x20 set, sets params and allocates/constructs a 0x94-byte message window; returns it or 0. */
void port_TWindowMessageInfomation_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self; ctx->gpr[29] = arg4; ctx->gpr[30] = arg5;
    const u32 glob = guest_call(ctx, PSO3_Global_GetAddr45bcf4);
    ctx->gpr[31] = glob;
    g_w32(ctx, glob + GLOB45BCF4_FLAGS, g_u32(ctx, glob + GLOB45BCF4_FLAGS) | GLOB45BCF4_FLAG_20);
    guest_call(ctx, PSO3_Params8045bcf4_Set, arg4, 0x10);
    u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x94);
    u32 result = mem;
    if (mem != 0) {
        result = guest_call(ctx, PSO3_TWindowMessageInfomation_Ctor, mem, self, arg5);
    }
    ctx->gpr[4] = result;
    g_w32(ctx, glob + GLOB45BCF4_FLAGS, g_u32(ctx, glob + GLOB45BCF4_FLAGS) & ~GLOB45BCF4_FLAG_20);
    ctx->gpr[3] = result;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801705B8 PSO3_TWindowMessageInfomation_Dtor (22 instructions). Sets vtable 0x8045BD20, runs base dtor, frees when flags > 0; returns self. */
void port_TWindowMessageInfomation_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        const u32 vt = VTABLE_TWindowMessageInfomation; /* lis -0x7fba; addi -0x42e0 */
        ctx->gpr[5] = G_SYSFREE_ARG_BLOCK;
        ctx->gpr[0] = vt;
        g_w32(ctx, self + OBJ_VTABLE, vt);
        ctx->gpr[4] = 0;
        guest_call(ctx, PSO3_TWindowMessage_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80170610 PSO3_TWindowMessageInfomation_Ctor (19 instructions). Runs TWindowMessage ctor with size 0x10, then sets the vtable and the class id. */
void port_TWindowMessageInfomation_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TWindowMessage_Ctor, self, arg4, 0x10, arg5);
    ctx->gpr[4] = G_SYSFREE_ARG_BLOCK;                                   /* lis -0x7fba */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowMessageInfomation);                        /* lis -0x7fba; addi -0x42e0 : 0x80460000 - 0x42E0 */
    ctx->gpr[0] = g_u32(ctx, G_TWINDOWMESSAGEINFOMATION_CLASS_NAME_PTR);
    g_w32(ctx, self + 0, ctx->gpr[0]);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80171734 PSO3_TWindowOptionCtrl_ApplyLanguage (39 instructions). Switches language; on success reruns init tables, deletes the two child objects, recreates the main menu; returns 1/0. */
void port_TWindowOptionCtrl_ApplyLanguage(CPUState* ctx) {
    const u32 self = ctx->gpr[3], lang = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = lang; ctx->gpr[30] = self;
    pso_canonical_note_options_language_switch();     /* the hook knows the Options caller by its LR otherwise */
    u32 r = guest_call(ctx, PSO3_Lang_Switch, (u32)(s32)(s8)lang);
    if (r == 0) {
        ctx->gpr[3] = 0;
    } else {
        r = guest_call(ctx, PSO3_InitTable_RunReverseViaThunk, r);
        r = guest_call(ctx, PSO3_InitTable_RunForwardViaThunk, r);
        guest_call(ctx, PSO3_CardObjFlags_Set20AndClearAe, lang);
        u32 obj = g_u32(ctx, self + OPTCTRL_CHILD_34);
        ctx->gpr[3] = obj;
        if (obj != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
            ctx->gpr[0] = 0;
            g_w32(ctx, self + OPTCTRL_CHILD_34, 0);
        }
        obj = g_u32(ctx, self + OPTCTRL_MAIN_MENU);
        ctx->gpr[3] = obj;
        if (obj != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
            ctx->gpr[0] = 0;
            g_w32(ctx, self + OPTCTRL_MAIN_MENU, 0);
        }
        u32 menu = guest_call(ctx, PSO3_TWindowOptionCtrl_CreateMainMenu, self);
        g_w32(ctx, self + OPTCTRL_MAIN_MENU, menu);
        ctx->gpr[3] = g_u32(ctx, self + OPTCTRL_MAIN_MENU);
        guest_call(ctx, PSO3_Object_ClampField60, ctx->gpr[3]);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80171DC4 PSO3_TWindowOptionCtrl_CreateLanguageWindow (56 instructions). Builds the 5-entry language window and selects the saved entry. */
void port_TWindowOptionCtrl_CreateLanguageWindow(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TWindowOptionCtrl_GetLayoutPos, 0xDE);
    u32 win = guest_call(ctx, PSO3_Heap_AllocThunk22, ctx->gpr[3], G_LANGUAGE_WINDOW_PARAMS /* lis -0x7fc1; addi 0x344c */);
    ctx->gpr[31] = win;
    for (u32 i = 0; i < 5; i++) {
        u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 7, 8 + i);
        if (pso_canonical_language_entry_hidden((int)i)) continue;   /* languages the source disc lacks (canonical_data.c) */
        guest_call(ctx, PSO3_Window_Create16d8b0_Flag1, win, text, i);
    }
    u32 sel = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
    ctx->gpr[0] = sel;
    guest_call(ctx, PSO3_TWindow_SetSelection, win, (u32)(s32)(s16)sel);
    ctx->gpr[3] = win;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801845E0 PSO3_Float_Round2 (9 instructions). Calls 0x8034CA98 on f1 and rounds the result to single. */
void port_Float_Round2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, 0x8034CA98u);
    set_fpr(ctx, 1, (double)(float)ctx->fpr[1]);
    port_frame_leave(ctx, 0x10);
}

/** 80194B44 PSO3_ReadBE32_ThunkB (9 instructions). ReadBE32(r3, r3 + 4). */
void port_ReadBE32_ThunkB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = self + 4;
    guest_call(ctx, PSO3_ReadBE32, self, self + 4);
    port_frame_leave(ctx, 0x10);
}

/** 80194B68 PSO3_ReadBE32_ThunkA (9 instructions). Calls ReadBE32 with r4 = r3. */
void port_ReadBE32_ThunkA(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = a3;
    guest_call(ctx, PSO3_ReadBE32, a3, a3, a5);
    port_frame_leave(ctx, 0x10);
}

/** 80194BCC PSO3_ReadBE32_b_Thunk (9 instructions). Calls PSO3_ReadBE32_b with (self, self+0x14). */
void port_ReadBE32_b_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = self + OBJ_FIELD_14;
    guest_call(ctx, PSO3_ReadBE32_b, self, self + OBJ_FIELD_14);
    port_frame_leave(ctx, 0x10);
}

/** 8019CE0C PSO3_Object_SetTwoByteFields_Thunk (8 instructions). Thunk to Object_SetTwoByteFields with unchanged arguments. */
void port_Object_SetTwoByteFields_Thunk(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Object_SetTwoByteFields, a3, a4, a5, a6);
    port_frame_leave(ctx, 0x10);
}

/** 801A1BCC PSO3_SysInit_1a1abc_Term (8 instructions). Forwards to PSO3_ItemTrade_ResetAndMarkD. */
void port_SysInit_1a1abc_Term(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ItemTrade_ResetAndMarkD, a3);
    port_frame_leave(ctx, 0x10);
}

/** 801A1BEC PSO3_SysInit_1a1abc_Init (8 instructions). Calls ItemTrade_ResetAndMarkD. */
void port_SysInit_1a1abc_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ItemTrade_ResetAndMarkD);
    port_frame_leave(ctx, 0x10);
}

/** 801A62AC PSO3_SysState_ApplyLanguageAndAudio (28 instructions). Applies language, BGM volume offset, scroll position and sound/init tables from the system state, or sets state 1 when none. */
void port_SysState_ApplyLanguageAndAudio(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    const u32 st = guest_call(ctx, PSO3_SysState_Get5404);
    ctx->gpr[31] = st;
    if (st == 0) {
        guest_call(ctx, PSO3_TAdTimeSetGC_SetState, self, 1);
    } else {
        guest_call(ctx, PSO3_Lang_Switch, g_u8(ctx, st + 7));
        guest_call(ctx, PSO3_Sound_SetBgmVolumeOffset, (u32)(s32)g_s16(ctx, st + 4));
        guest_call(ctx, PSO3_ScrollList_SetPosition, (u32)(s32)g_s8(ctx, st + 6));
        guest_call(ctx, PSO3_Sound_ResolveOutputMode);
        guest_call(ctx, PSO3_InitTable_RunReverseViaThunk);
        guest_call(ctx, PSO3_InitTable_RunForwardViaThunk);
        guest_call(ctx, PSO3_Copy77E0To77DC_D);
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801A693C PSO3_TAdEnter_CloseSubWindows_Thunk3 (8 instructions). Forwards to TAdEnter_CloseSubWindows. */
void port_TAdEnter_CloseSubWindows_Thunk3(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TAdEnter_CloseSubWindows, a3);
    port_frame_leave(ctx, 0x10);
}

/** 801A7A2C PSO3_TAdEnter_CloseSubWindows_Thunk4 (8 instructions). Thunk to TAdEnter_CloseSubWindows with unchanged arguments. */
void port_TAdEnter_CloseSubWindows_Thunk4(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TAdEnter_CloseSubWindows, a3, a4, a5, a6);
    port_frame_leave(ctx, 0x10);
}

/** 801BAD3C PSO3_TGameModeSelect_GetSelection (9 instructions). Returns Object_GetField20(self->0x24). */
void port_TGameModeSelect_GetSelection(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Object_GetField20, g_u32(ctx, self + GAMEMODE_SELECT_LIST));
    port_frame_leave(ctx, 0x10);
}

/** 80251414 PSO3_Float_CompareR5Offset4 (7 instructions). Returns 1 if float at r5+4 >= constant at r2-0x3FB0 (0 if unordered). */
void port_Float_CompareR5Offset4(CPUState* ctx) {
    const u32 p = ctx->gpr[5];
    const double a = g_f32(ctx, p + 4);
    const double b = g_f32(ctx, GUEST_R2 - 0x3FB0);
    set_fpr(ctx, 1, a);
    set_fpr(ctx, 0, b);
    ctx->gpr[3] = (a > b || a == b) ? 1 : 0;
}

/** 80251470 PSO3_Float_CompareR5Offset0 (7 instructions). Returns 1 if *(float*)r5 >= constant at -0x3FB0(r2) (ordered), else 0. */
void port_Float_CompareR5Offset0(CPUState* ctx) {
    const u32 p = ctx->gpr[5];
    const double a = g_f32(ctx, p);
    const double b = g_f32(ctx, GUEST_R2 - 0x3FB0u);
    set_fpr(ctx, 1, a);
    set_fpr(ctx, 0, b);
    ctx->gpr[3] = (a > b || a == b) ? 1 : 0;                     /* fcmpo; cror eq=gt|eq; NaN -> 0 */
}

/** 802998CC PSO3_StaticInit_Set4x2B_Thunk (8 instructions). Forwards to PSO3_StaticInit_Set4x2B. */
void port_StaticInit_Set4x2B_Thunk(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_StaticInit_Set4x2B, a3);
    port_frame_leave(ctx, 0x10);
}

/** 802CB2E0 PSO3_GlobalFlag_TestBoolViaThunk (9 instructions). Returns GlobalFlag_TestBool(GLOBALFLAG_ID_1B5E). */
void port_GlobalFlag_TestBoolViaThunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GlobalFlag_TestBool, GLOBALFLAG_ID_1B5E);
    port_frame_leave(ctx, 0x10);
}
