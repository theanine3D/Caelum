/* Batch97 readable ports: 2026-11-10 recordings audit (characters and NPCs) (pso_ep3_ports_batch97.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
static s32 a97_g1_find_rule_slot(CPUState* ctx, u32 table) {
    for (u32 i = 0; i < 4; i++) {
        const u32 obj = g_u32(ctx, table + i * 4);
        if (obj == 0) continue;
        const u32 cnt = guest_call(ctx, PSO3_Object_CheckCount3, obj);
        if (cnt == 0) continue;
        const u32 block = guest_call(ctx, PSO3_Battle_GetStateBlockIfPhase4, cnt);
        if (block == 0) continue;
        if ((s32)guest_call(ctx, PSO3_Battle_GetRuleByte5, block) < 1) continue;
        return (s32)i;
    }
    return -1;
}

/* helper from draft 2 */
/* Group 2 helpers */
static float a97_g2_k(CPUState* ctx, int off) { return g_f32(ctx, GUEST_R2 + (u32)(s32)off); }
/* fctiwz of value, stored with stfd at addr, returns the low word (lwz addr+4) */
static u32 a97_g2_fctiwz_store(CPUState* ctx, u32 addr, double value) {
    u64 converted;
    union {u64 u; double d;} bits = {0};
    bits.d = value;
    if (ppc_fctiw(ctx, value, true, &converted)) bits.u = converted;
    g_w32(ctx, addr, (u32)(bits.u >> 32)); g_w32(ctx, addr + 4, (u32)bits.u);
    return g_u32(ctx, addr + 4);
}

/* helper from draft 3 */
/** Batch97 group 3 draft. */

/* fctiwz of v, the double stored at `at` (stfd), returns the low word (the later lwz at at + 4) */
static u32 a97_g3_fctiwz(CPUState* ctx, double v, u32 at) {
    u64 r = 0;
    ppc_fctiw(ctx, v, true, &r);
    g_w32(ctx, at, (u32)(r >> 32));
    g_w32(ctx, at + 4, (u32)r);
    return (u32)r;
}

/* Field offsets of the objects handled in this file. */
enum {
    HAIRSIM_OWNER        = 0x1C,   /* TObjWaitEntryHairMoveSim: the owner (player) object */
    PLAYER_VISUAL_CFC    = 0xCFC,  /* TObjPlayer: zero = no visual applied yet */
    BONEROT_FIELD_84     = 0x84,   /* TObjEZBoneRotPlayer: frame counter */
    BONEROT_FIELD_94     = 0x94,   /* TObjEZBoneRotPlayer: f32 speed */
    RECORD_COST          = 0x45,   /* card definition record: s8 cost */
    P97_OBJ_VTABLE       = 0x18,   /* all objects: the vtable pointer */
    /* TObjNpcBase */
    P97_NPC_POS          = 0x38,   /* vec3 position */
    P97_NPC_YAW          = 0x60,   /* s16 yaw angle */
    P97_NPC_TARGET_POS   = 0x29C,  /* vec3 position the NPC turns toward */
    P97_NPC_VELOCITY_X   = 0x308,
    P97_NPC_VELOCITY_Z   = 0x310,
    P97_NPC_EDITOR_X     = 0x358,  /* f32 editor value, converted to int at P97_NPC_EDITOR_X_INT */
    P97_NPC_EDITOR_Y     = 0x35C,  /* f32 editor value, converted to int at P97_NPC_EDITOR_Y_INT */
    P97_NPC_EDITOR_TALK  = 0x360,  /* f32 editor talk id */
    P97_NPC_EDITOR_LABEL = 0x364,  /* f32 editor quest script label */
    P97_NPC_CLAMPED      = 0x368,  /* s32 clamped into [lo, hi] */
    P97_NPC_YAW_COPY     = 0x384,  /* copy of the yaw (+0x60) */
    P97_NPC_OVER_LIMIT   = 0x38C,  /* set to 1 when an editor value is >= the limit */
    P97_NPC_RADIUS       = 0x398,  /* f32 chosen from P97_NPC_MODE */
    P97_NPC_EDITOR_X_INT = 0x3A0,
    P97_NPC_EDITOR_Y_INT = 0x3A4,
    P97_NPC_MODE         = 0x3AC,  /* s32, > 0 selects the larger radius */
    /* TObjPlayer */
    PLAYER_CONTROLLER   = 0x40C,  /* the controller object (its vtable at +8) */
    P97_PLR_QUEUED_ACTION = 0x5F0, /* queued action record (s16 id at +2) */
    P97_PLR_INVENTORY    = 0xDB4,
    /* Player (card game) */
    SESSION_FLAGS  = 0x248,  /* u32, bits 0x770 recomputed from the assist list */
    SESSION_SERVER  = 0x1ED4, /* object holding the assist list at +0x1B3C */
    SESSION_PLAYER_ID    = 0x40,   /* s16 */
    SESSION_TEAM         = 0x48,   /* u32 team / owner index */
    BATTLE_ASSIST_LIST   = 0x1B3C, /* server -> the assist list */
    P97_PL_BOARD_SLOTS   = 0x20,   /* 8 card ids */
    P97_PL_BOARD_COST    = 0x5C,   /* u8 sum of the board cards' cost */
    /* TCCAdObjChrPlayer */
    P97_CHR_POSE_X       = 0x38,
    P97_CHR_POSE_Y       = 0x3C,
    P97_CHR_POSE_Z       = 0x40,
    P97_CHR_FLAGS        = 0x5C,
    P97_CHR_ANGLE        = 0x60,
    P97_CHR_FLAGS2       = 0x64,
    P97_CHR_MODE         = 0x104,
    P97_CHR_PARAM        = 0x108,
    P97_CHR_POSE_SET     = 0x134,
};
/* Names used by the player / sub-header / identity functions further down. */
enum {
    P97_CHRSEL_LOADER     = 0x30,   /* TAdChrSelASlotGC: the TAdPlayerLoadGC created for the slot */
    /* 0x2C-byte network record built on the stack by GetU16_1C_Thunk (record starts at sp + P97_STK_REC) */
    P97_STK_REC           = 0x08,
    P97_STK_REC_U16_1C    = 0x0A,   /* u16 from TObjFieldBase_GetU16_1C */
    P97_STK_REC_ARG5      = 0x0C,   /* u16 copy of the 3rd argument */
    P97_STK_REC_ARG6      = 0x0E,   /* u16 copy of the 4th argument */
    P97_STK_REC_POS_X     = 0x10,   /* f32 x of the position argument */
    P97_STK_REC_POS_Z     = 0x14,   /* f32 z of the position argument */
    P97_STK_REC_SPEED_SQ  = 0x18,   /* f32 f1 squared */
    /* identity (current player identity record) */
    P97_IDENT_VALUE_364   = 0x364,  /* word passed along with the appearance block */
    P97_IDENT_APPEARANCE  = 0x370,  /* 0x50-byte appearance block (compared and copied from the battle stats) */
    P97_IDENT_APPEAR_F1   = 0x3B8,  /* f32 inside the appearance block */
    P97_IDENT_APPEAR_F2   = 0x3BC,  /* f32 inside the appearance block */
    /* battle stats record */
    P97_STATS_APPEARANCE  = 0x2120, /* appearance block (first byte != 0 means it is valid) */
    P97_STATS_APPEAR_F1   = 0x2168, /* f32, matches P97_IDENT_APPEAR_F1 */
    P97_STATS_APPEAR_F2   = 0x216C, /* f32, matches P97_IDENT_APPEAR_F2 */
    /* PlayerRec4 table offsets (three 4-entry tables at P97_PLAYER_RECS) */
    P97_RECS_TABLE_B      = 0x10,
    P97_RECS_TABLE_C      = 0x20,
};
#define P97_CP_HALF 0x69A4            /* GUEST_R2 - this = f32 0.5: speed scale */
#define P97_CP_ZERO 0x69B8            /* GUEST_R2 - this = f32 0.0 */
#define P97_PLAYER_RECS G_PLAYER_REC4_TABLE   /* three 4-entry pointer tables, zero-initialised */
#define P97_SLOT_TABLE  G_SEAT_TO_SLOT_TABLE   /* 9 s32 entries (slot -> player entry, -1 = none) */
#define P97_SLOT_COUNT  9
#define P97_APPEARANCE_SIZE 0x50      /* bytes copied identity <- stats */
#define P97_APPEARANCE_CMP  0x10      /* bytes compared first */
#define P97_PAD_COMBO       0x30600u  /* pad bits that must be held together */
#define P97_PAD_BLOCK       0xEu      /* pad bits that must NOT be held */
#define P97_ANGLE_TO_S16 G_ENEMY_FAR_ROTATE_DATA   /* f64 10430.38 = 32768 / pi: radians to s16 angle units */
#define P97_CHR_ANGLE_DEFAULT 0xF3D5u

/** 80016BD8 PSO3_TObjNpcBase_SetVelocityFromAngle (31 instructions). Rotates a (0, 0, speed) vector by the angle around Y and stores X and Z into the object's velocity. */
void port_TObjNpcBase_SetVelocityFromAngle(CPUState* ctx) {
    const u32 self = ctx->gpr[3], angle = ctx->gpr[4];
    const double speed = ctx->fpr[1];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self;
    ctx->gpr[31] = angle;
    /* f32 0.0: the X and Z components of the (0, 0, speed) vector */
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x7FD4));
    write_f32(ctx, sp + 0x10, speed);
    write_f32(ctx, sp + 0x0C, ctx->fpr[0]);
    write_f32(ctx, sp + 8, ctx->fpr[0]);
    /* rotate the vector around Y by the angle, using the matrix stack */
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX /* lis -0x7fac; addi -0x2cc0 */);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, angle);
    guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, sp + 8, sp + 8);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    /* store the rotated X and Z as the velocity */
    set_fpr(ctx, 0, g_f32(ctx, sp + 8));
    write_f32(ctx, self + P97_NPC_VELOCITY_X, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, sp + 0x10));
    write_f32(ctx, self + P97_NPC_VELOCITY_Z, ctx->fpr[0]);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80016ED4 PSO3_TObjNpcBase_TurnTowardTarget (34 instructions). Turns the NPC's s16 yaw (+0x60) toward the target and returns the remaining angle difference. */
void port_TObjNpcBase_TurnTowardTarget(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    /* delta = target - position; angle = atan2(dx, dz) */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + 8, self + P97_NPC_TARGET_POS);
    guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, sp + 8, self + P97_NPC_POS);
    set_fpr(ctx, 1, g_f32(ctx, sp + 8));
    set_fpr(ctx, 2, g_f32(ctx, sp + 0x10));
    guest_call(ctx, PSO3_atan2f_8001594C);
    /* convert the angle to s16 units (fctiwz) */
    ctx->gpr[4] = 0x803E0000u;                                   /* lis -0x7fc2 */
    ctx->gpr[5] = arg4;
    ctx->fpr[0] = read_f64(ctx, P97_ANGLE_TO_S16) * ctx->fpr[1];          /* lis -0x7fc2; lfd 0x6578 */
    u64 converted;
    if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
        union { u64 u; double d; } value = { converted };
        ctx->fpr[0] = value.d;
    }
    union { double d; u64 u; } bits = { ctx->fpr[0] };
    g_w32(ctx, sp + 0x18, (u32)(bits.u >> 32));
    g_w32(ctx, sp + 0x1C, (u32)bits.u);
    const u32 target = g_u32(ctx, sp + 0x1C);
    ctx->gpr[31] = target;
    /* step the yaw toward the target angle by at most arg4, return the remaining difference */
    const u32 stepped = guest_call(ctx, PSO3_S16_StepToward, g_u32(ctx, self + P97_NPC_YAW), target, arg4);
    g_w32(ctx, self + P97_NPC_YAW, stepped);
    guest_call(ctx, PSO3_S16_AbsDiff, g_u32(ctx, self + P97_NPC_YAW), target);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 8002933C PSO3_Net_SendToPlayerOrLoopback_Thunk5 (15 instructions). Calls the U16/U32 byte-swap-copy helper, then sends to player or loopback. */
void port_Net_SendToPlayerOrLoopback_Thunk5_a97(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    guest_call(ctx, PSO3_ByteSwapU16At2U32At4AndCopy);
    guest_call(ctx, PSO3_Net_SendToPlayerOrLoopback, self, arg4);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80059C2C PSO3_TObjWaitEntryHairMoveSim_Update (17 instructions). When the owner's +0xCFC is zero, applies the hair table and marks self for deletion. */
void port_TObjWaitEntryHairMoveSim_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 owner = g_u32(ctx, self + HAIRSIM_OWNER);
    ctx->gpr[4] = owner;
    if (g_u32(ctx, owner + PLAYER_VISUAL_CFC) == 0) {
        guest_call(ctx, PSO3_TObjWaitEntryHairMoveSim_ApplyHairTable, self, owner);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80059C70 PSO3_TObjWaitEntryHairMoveSim_Ctor (19 instructions). Base ctor, then sets the vtable-like pointer at +0x18, the SD word at +0 and arg at +0x1C. */
void port_TObjWaitEntryHairMoveSim_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    /* base ctor, then the vtable, the SD word and the owner */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60);
    ctx->gpr[4] = 0x80440000u; /* lis -0x7fbc */
    ctx->gpr[3] = self;
    ctx->gpr[0] = VTABLE_TObjWaitEntryHairMoveSim; /* lis -0x7fbc; addi -0x2c0c */
    g_w32(ctx, self + P97_OBJ_VTABLE, VTABLE_TObjWaitEntryHairMoveSim);
    ctx->gpr[0] = g_u32(ctx, G_VTBL_PTR_TOBJWAITENTRYHAIRMOVESIM);
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TOBJWAITENTRYHAIRMOVESIM));
    g_w32(ctx, self + HAIRSIM_OWNER, arg4);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80059EF8 PSO3_TObjWaitEntryHairMoveSim_Dtor (22 instructions). Sets the vtable, runs the base dtor and frees the object when the delete flag is positive. */
void port_TObjWaitEntryHairMoveSim_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        g_w32(ctx, self + P97_OBJ_VTABLE, VTABLE_TObjWaitEntryHairMoveSim);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s32)(s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TObjEZBoneRotPlayer fields (named in readability round 3). */
enum {
    BONEROT_STEP_SOURCE = 0x20,   /* ptr to a record whose +4 is the per-frame step */
};

/** 8005A154 PSO3_TObjEZBoneRotPlayer_AdvanceFrame (21 instructions). Updates the sine motion, then advances the frame counter by the owner's step when the speed at +0x94 is above the constant. */
void port_TObjEZBoneRotPlayer_AdvanceFrame(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Obj_UpdateSineMotionAlt3_Thunk, self, g_u32(ctx, self + BONEROT_FIELD_84));
    set_fpr(ctx, 1, g_f32(ctx, self + BONEROT_FIELD_94));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x74EC));
    if (ctx->fpr[1] > ctx->fpr[0]) {
        ctx->gpr[3] = g_u32(ctx, self + BONEROT_STEP_SOURCE);
        ctx->gpr[4] = g_u32(ctx, self + BONEROT_FIELD_84);
        ctx->gpr[0] = g_u32(ctx, ctx->gpr[3] + 4);
        ctx->gpr[0] = ctx->gpr[4] + ctx->gpr[0];
        g_w32(ctx, self + BONEROT_FIELD_84, ctx->gpr[0]);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A5AA4 PSO3_TObjNpcBase_ApplyEditorParams (76 instructions). Clamps +0x368 into [arg4, arg5], converts the editor floats to ints (+0x3A0, +0x3A4, quest label, talk id), copies +0x60 to +0x384 and picks the float at +0x398 from +0x3AC. */
void port_TObjNpcBase_ApplyEditorParams(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 lo = (s32)ctx->gpr[4], hi = (s32)ctx->gpr[5];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* clamp the value into [lo, hi] */
    const s32 cur = g_s32(ctx, self + P97_NPC_CLAMPED);
    ctx->gpr[0] = (u32)cur;
    if (!(cur > lo)) g_w32(ctx, self + P97_NPC_CLAMPED, (u32)lo);
    else if (!(hi > cur)) g_w32(ctx, self + P97_NPC_CLAMPED, (u32)hi);

    /* f32 1000.0: limit; a value at or above it is reduced by it and flagged */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x6DC0));
    set_fpr(ctx, 0, g_f32(ctx, self + P97_NPC_EDITOR_X));
    if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) {
        g_w32(ctx, self + P97_NPC_OVER_LIMIT, 1);
        set_fpr(ctx, 0, g_f32(ctx, self + P97_NPC_EDITOR_X));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
        g_w32(ctx, self + P97_NPC_EDITOR_X_INT, a97_g3_fctiwz(ctx, ctx->fpr[0], sp + 8));
    } else {
        g_w32(ctx, self + P97_NPC_EDITOR_X_INT, a97_g3_fctiwz(ctx, ctx->fpr[0], sp + 8));
    }

    /* same for the second editor value */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x6DC0));
    set_fpr(ctx, 0, g_f32(ctx, self + P97_NPC_EDITOR_Y));
    if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) {
        g_w32(ctx, self + P97_NPC_OVER_LIMIT, 1);
        set_fpr(ctx, 0, g_f32(ctx, self + P97_NPC_EDITOR_Y));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
        g_w32(ctx, self + P97_NPC_EDITOR_Y_INT, a97_g3_fctiwz(ctx, ctx->fpr[0], sp + 8));
    } else {
        g_w32(ctx, self + P97_NPC_EDITOR_Y_INT, a97_g3_fctiwz(ctx, ctx->fpr[0], sp + 8));
    }

    /* quest script label and talk id */
    set_fpr(ctx, 0, g_f32(ctx, self + P97_NPC_EDITOR_LABEL));
    ctx->gpr[4] = a97_g3_fctiwz(ctx, ctx->fpr[0], sp + 8);
    guest_call(ctx, PSO3_TObjNpcBase_SetQuestScriptLabel, self, ctx->gpr[4]);
    set_fpr(ctx, 0, g_f32(ctx, self + P97_NPC_EDITOR_TALK));
    ctx->gpr[4] = a97_g3_fctiwz(ctx, ctx->fpr[0], sp + 0x10);
    guest_call(ctx, PSO3_TObjNpcBase_SetTalkId, self, ctx->gpr[4]);
    g_w32(ctx, self + P97_NPC_YAW_COPY, g_u32(ctx, self + P97_NPC_YAW));
    /* radius: f32 400.0 when the mode is positive, else f32 250.0 */
    if (g_s32(ctx, self + P97_NPC_MODE) > 0) {
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x6DBC));
        write_f32(ctx, self + P97_NPC_RADIUS, ctx->fpr[0]);
    } else {
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x6DB8));
        write_f32(ctx, self + P97_NPC_RADIUS, ctx->fpr[0]);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800A6EC4 PSO3_TNpcGroupA_Ctor (24 instructions). Base NPC ctor, sets the vtable, motion set and motion flag 0x80. */
void port_TNpcGroupA_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjNpcBase_Ctor, self);
    g_w32(ctx, self + P97_OBJ_VTABLE, G_VTABLE_TNPCGROUPA /* lis -0x7fbc; addi 0x7858 */);
    const u32 motion = g_u32(ctx, g_u32(ctx, G_SD_NPC_TOWN_MOTION));
    guest_call(ctx, PSO3_TObjEnemyBase_SetMotionSet, self, G_NPC_GROUP_A_MOTIONSET /* lis -0x7fc1; addi -0x4868 */, motion, 0);
    guest_call(ctx, PSO3_TObjMotion_SetMotionFlag80_800A0A54, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A75AC PSO3_TObjNpcFemaleFat_Dtor (22 instructions). Sets the vtable, runs the TNpcGroupA destructor, frees when the delete flag is positive; returns self. */
void port_TObjNpcFemaleFat_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + P97_OBJ_VTABLE, VTABLE_TObjNpcFemaleFat);                    /* lis -0x7fbc; addi 0x7e38 */
        guest_call(ctx, PSO3_TNpcGroupA_Dtor, self, 0, 0x80440000u);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A8168 PSO3_TNpcGroupB_Ctor (24 instructions). Base ctor, sets the vtable and motion set, sets the motion flag 0x80; returns self. */
void port_TNpcGroupB_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjNpcBase_Ctor, self);
    g_w32(ctx, self + P97_OBJ_VTABLE, G_VTABLE_TNPCGROUPB);                        /* lis -0x7fbb; addi -0x77e0 */
    const u32 table = g_u32(ctx, G_SD_NPC_TOWN_MOTION);
    const u32 motion = g_u32(ctx, table);
    guest_call(ctx, PSO3_TObjEnemyBase_SetMotionSet, self, G_NPC_GROUP_B_MOTIONSET /* lis -0x7fc1; addi -0x4620 */, motion, 0);
    guest_call(ctx, PSO3_TObjMotion_SetMotionFlag80_800A0A54, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800C65F0 PSO3_TObjPlayer_CreateFromIdentity (15 instructions). Gets the current identity and, if there is one, creates the player object from it. */
void port_TObjPlayer_CreateFromIdentity(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, g_u32(ctx, G_GAME_HUD_SEAT));
    if (ident != 0) {
        const u32 arg = g_u32(ctx, G_TOBJPLAYER_CREATE_ARG);
        guest_call(ctx, PSO3_TObjPlayer_Create, 0, arg, ident);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800CD8F0 PSO3_TObjPlayer_Controller_Vf6C (13 instructions). Calls vtable slot 0x6C of the controller at +0x40C and returns it sign-extended from 16 bits. */
void port_TObjPlayer_Controller_Vf6C(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 controller = g_u32(ctx, self + PLAYER_CONTROLLER);
    const u32 method = g_u32(ctx, g_u32(ctx, controller + 8) + 0x6C);
    ctx->gpr[12] = method; ctx->ctr = method;
    const u32 result = guest_call(ctx, method, controller);
    ctx->gpr[3] = (u32)(s32)(s16)result;
    port_frame_leave(ctx, 0x10);
}

/** 800CD968 PSO3_TObjPlayer_Controller_Vf68 (13 instructions). Calls virtual method 0x68 of the controller object at +0x40C and returns its result sign-extended from 16 bits. */
void port_TObjPlayer_Controller_Vf68(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 object = g_u32(ctx, self + PLAYER_CONTROLLER);
    ctx->gpr[3] = object;
    const u32 vtable = g_u32(ctx, object + 8);
    const u32 method = g_u32(ctx, vtable + 0x68);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    const u32 result = guest_call(ctx, method, object);
    ctx->gpr[3] = (u32)(s32)(s16)result;
    port_frame_leave(ctx, 0x10);
}

/** 800CDA8C PSO3_TObjPlayer_Controller_Vf40 (13 instructions). Calls vtable slot 0x40 of the controller object at +0x40C and sign-extends the 16-bit result. */
void port_TObjPlayer_Controller_Vf40(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 ctl = g_u32(ctx, self + PLAYER_CONTROLLER);
    const u32 vt = g_u32(ctx, ctl + 8);
    const u32 method = g_u32(ctx, vt + 0x40);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    const u32 r = guest_call(ctx, method, ctl);
    ctx->gpr[3] = (u32)(s32)(s16)r;
    port_frame_leave(ctx, 0x10);
}

/** 800CDB40 PSO3_TObjPlayer_Controller_Vf44 (13 instructions). Calls vtable method 0x44 of the controller object at +0x40C and returns its result sign-extended from 16 bits. */
void port_TObjPlayer_Controller_Vf44(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, self + PLAYER_CONTROLLER);
    const u32 method = g_u32(ctx, g_u32(ctx, obj + 8) + 0x44);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    ctx->gpr[3] = (u32)(s32)(s16)guest_call(ctx, method, obj);
    port_frame_leave(ctx, 0x10);
}

/** 800CE3C4 PSO3_TObjPlayer_ClearFlag334_4000_Thunk (8 instructions). Tail thunk to PSO3_TObjPlayer_ClearFlag334_4000 with the incoming registers. */
void port_TObjPlayer_ClearFlag334_4000_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TObjPlayer_ClearFlag334_4000, self, arg4, arg5);
    port_frame_leave(ctx, 0x10);
}

/** 800CE42C PSO3_TObjPlayer_ByteSwapSub24 (19 instructions). Byte-swaps the 16-bit field at +2 and the four words at +4..+0x10. */
void port_TObjPlayer_ByteSwapSub24(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0xC);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x10);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CE478 PSO3_TObjPlayer_Sub24_Copy (21 instructions). Copies the sub header, then the words at +4..+0x10 from the source; returns self. */
void port_TObjPlayer_Sub24_Copy(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = src;
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet, self, src);
    g_w32(ctx, self + 4, g_u32(ctx, src + 4));
    const u32 w8 = g_u32(ctx, src + 8), wc = g_u32(ctx, src + 0xC);
    g_w32(ctx, self + 8, w8);
    g_w32(ctx, self + 0xC, wc);
    g_w32(ctx, self + 0x10, g_u32(ctx, src + 0x10));
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CE568 PSO3_TObjPlayer_SendSub24_Inner (13 instructions). Byte-swaps the 0x24 sub-header, then sends the packet through the dispatcher. */
void port_TObjPlayer_SendSub24_Inner(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSub24, self);
    guest_call(ctx, PSO3_Net_SendViaDispatch, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CF61C PSO3_TObjPlayer_ApplyMoveSpeedModifier (24 instructions). Scales the speed by a constant when the player is stored outside and flagged, then sets the object's float at D0. */
void port_TObjPlayer_ApplyMoveSpeedModifier(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const double speed_arg = ctx->fpr[1];
    const u32 saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31], saved_f31_ps1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    ctx->fpr[31] = speed_arg;
    /* stored outside and flagged: speed * 0.5 (f32 0.5), else unchanged */
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredOutsideAndFlagged, self) != 0) {
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - P97_CP_HALF));
        set_fpr(ctx, 1, (float)(ctx->fpr[0] * ctx->fpr[31]));
    } else {
        ctx->fpr[1] = ctx->fpr[31];
    }
    /* store the resulting speed (f1) in the float at +0xD0 */
    guest_call(ctx, PSO3_Object_SetFloatD0, self);
    ctx->fpr[31] = saved_f31;
    ctx->ps1[31] = saved_f31_ps1;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800CFC10 PSO3_TObjPlayer_OrFlags334ViaThunk (15 instructions). ORs 0x400 into the flags at +0x334, then resets the state at +0x340 with 1. */
void port_TObjPlayer_OrFlags334ViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_OrFlags334, self, 0x400);
    guest_call(ctx, PSO3_Object_ResetAt340, self, 1);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800D1FE4 PSO3_TObjPlayer_ByteSwapSubHeaderAndSendI (13 instructions). Byte-swaps the sub-header, then sends the packet through the dispatcher. */
void port_TObjPlayer_ByteSwapSubHeaderAndSendI(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSubHeader, self);
    guest_call(ctx, PSO3_Net_SendViaDispatch, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D2110 PSO3_ByteSwapVec2AndHeader (19 instructions). Byte-swaps the u16 fields at +2, +4, +6, the u32 at +0x10 and the vec2 at +8. */
void port_ByteSwapVec2AndHeader(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 6);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x10);
    guest_call(ctx, PSO3_TItem_ByteSwapVec2, self + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D215C PSO3_TObjPlayer_CopySubHeaderRet_Thunk (23 instructions). Copies the base sub header, then the halfwords at +4/+6, two words at +8/+0xC and a float at +0x10 from arg4 to self; returns self. */
void port_TObjPlayer_CopySubHeaderRet_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = src;
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet, self, src);
    g_w16(ctx, self + 4, (u16)g_s16(ctx, src + 4));
    ctx->gpr[3] = self;
    g_w16(ctx, self + 6, (u16)g_s16(ctx, src + 6));
    ctx->gpr[4] = g_u32(ctx, src + 8);
    ctx->gpr[0] = g_u32(ctx, src + 0x0C);
    g_w32(ctx, self + 8, ctx->gpr[4]);
    g_w32(ctx, self + 0x0C, ctx->gpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, src + 0x10));
    write_f32(ctx, self + 0x10, ctx->fpr[0]);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D21E4 PSO3_TObjPlayer_GetU16_1C_Thunk (33 instructions). Builds a 0x2C-byte record on the stack (defaults, U16_1C, two shorts, two floats, squared f1) and sends it. */
void port_TObjPlayer_GetU16_1C_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], point = ctx->gpr[4], param5 = ctx->gpr[5], param6 = ctx->gpr[6];
    const double speed_in = ctx->fpr[1];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31], saved_f31_ps1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->fpr[31] = speed_in;
    ctx->gpr[28] = self; ctx->gpr[29] = point; ctx->gpr[30] = param5; ctx->gpr[31] = param6;
    /* fill the 0x2C-byte record on the stack with defaults, then add the fields */
    guest_call(ctx, PSO3_Record_SetDefaults2c, sp + P97_STK_REC);
    const u32 u16_1c = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
    g_w16(ctx, sp + P97_STK_REC_U16_1C, u16_1c & 0xFFFF);
    /* f0 = speed squared, stored last in the record */
    set_fpr(ctx, 0, (float)(ctx->fpr[31] * ctx->fpr[31]));
    g_w16(ctx, sp + P97_STK_REC_ARG6, param6 & 0xFFFF);
    g_w16(ctx, sp + P97_STK_REC_ARG5, param5 & 0xFFFF);
    set_fpr(ctx, 1, g_f32(ctx, point));
    write_f32(ctx, sp + P97_STK_REC_POS_X, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, point + 8));
    write_f32(ctx, sp + P97_STK_REC_POS_Z, ctx->fpr[1]);
    write_f32(ctx, sp + P97_STK_REC_SPEED_SQ, ctx->fpr[0]);
    /* send the finished record through the network dispatcher */
    guest_call(ctx, PSO3_Net_SendViaDispatch_Thunk9, sp + P97_STK_REC);
    ctx->fpr[31] = saved_f31;
    ctx->ps1[31] = saved_f31_ps1;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 800D229C PSO3_TObjPlayer_GetPosAndU16 (18 instructions). Fetches the position pointer and forwards to GetU16_1C_Thunk with f1 = constant and r6 = 0. */
void port_TObjPlayer_GetPosAndU16(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    const u32 pos = guest_call(ctx, PSO3_TObjFieldBase_GetPosPtr, self);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - P97_CP_ZERO));
    guest_call(ctx, PSO3_TObjPlayer_GetU16_1C_Thunk, self, pos, arg4, 0);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DA66C PSO3_TObjPlayer_InitInventoryEmpty (22 instructions). Creates the inventory, syncs controller value 0, and stores the SD table + U16_1C * 0x600 at +0xDB4. */
void port_TObjPlayer_InitInventoryEmpty(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_CreateInventory, self);
    const u32 z = guest_call(ctx, PSO3_TObjPlayer_ReturnZero_b);
    guest_call(ctx, PSO3_TObjPlayer_Controller_SetValueAndSync, self, (u32)(s32)(s16)z);
    const u32 v = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self) & 0xFFFF;
    const u32 prod = v * 0x600u;
    const u32 base = g_u32(ctx, G_PLAYER_SAVE_TABLE);
    ctx->gpr[3] = prod;
    ctx->gpr[0] = base + prod;
    g_w32(ctx, self + P97_PLR_INVENTORY, base + prod);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DE2C4 PSO3_TObjPlayer_CopySubHeaderRet_Thunk15 (15 instructions). Copies the sub header and the word at +4; returns self. */
void port_TObjPlayer_CopySubHeaderRet_Thunk15(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = src;
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet, self, src);
    g_w32(ctx, self + 4, g_u32(ctx, src + 4));
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DEC74 PSO3_PlayerAct_PhotonChair_Interrupt (8 instructions). Pops the queued player action. */
void port_PlayerAct_PhotonChair_Interrupt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TObjPlayer_PopQueuedAction, self, arg4, arg5);
    port_frame_leave(ctx, 0x10);
}

/** 800E0E24 PSO3_TObjPlayer_PopQueuedAction (38 instructions). If a look action is requested, performs the queued action (id at +0x5F0+2) and clears it; returns 1 if handled, else 0. */
void port_TObjPlayer_PopQueuedAction(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TObjPlayer_IsLookRequested, self) != 0) {
        const u32 act = guest_call(ctx, PSO3_TObjPlayer_GetS16At2, self + P97_PLR_QUEUED_ACTION);
        if ((s32)(s16)act == 0x10) {
            guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 0x10, 5);
        } else {
            guest_call(ctx, PSO3_TObjMotion_ClearFlags30, self, 0x10000);
            const u32 a2 = guest_call(ctx, PSO3_TObjPlayer_GetS16At2, self + P97_PLR_QUEUED_ACTION);
            guest_call(ctx, PSO3_TObjPlayer_DoAction, self, a2, 5);
            guest_call(ctx, PSO3_TObjPlayer_SetU16At2_b, self + P97_PLR_QUEUED_ACTION, 0);
        }
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800EC0D8 PSO3_TObjPlayer_ByteSwapSubHeaderAndSendC (13 instructions). Byte-swaps the sub-header, then sends the packet through the dispatcher. */
void port_TObjPlayer_ByteSwapSubHeaderAndSendC(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSubHeader, self);
    guest_call(ctx, PSO3_Net_SendViaDispatch, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* the slot of the first player (0..3) whose ruler object is in the state-block-phase-4 with rule byte >= 1, or -1 */

/** 801266F0 PSO3_SysInit_PlayerRec4_Init (57 instructions). Zeroes three 4-entry tables at 0x804A8190 (+0, +0x10, +0x20), then allocates 0x70-byte arrays of 4 x 0x18 objects (4 in split-screen, else 1). */
void port_SysInit_PlayerRec4_Init(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 base = P97_PLAYER_RECS; /* lis -0x7fb5; addi -0x7e70 */
    ctx->gpr[31] = base;
    for (u32 i = 0; i < 4; i++) {
        g_w32(ctx, base + P97_RECS_TABLE_C + i * 4, 0);
        g_w32(ctx, base + P97_RECS_TABLE_B + i * 4, 0);
        g_w32(ctx, base + i * 4, 0);
    }
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) == 1) {
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[30] = i;
            const u32 mem = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x70);
            const u32 arr = guest_call(ctx, SDK___construct_new_array, mem, PSO3_InitDeckRefSlot_Thunk /* lis -0x7fee; addi 0x685c */, 0, 0x18, 4);
            g_w32(ctx, base + i * 4, arr);
        }
    } else {
        const u32 mem = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x70);
        const u32 arr = guest_call(ctx, SDK___construct_new_array, mem, PSO3_InitDeckRefSlot_Thunk /* lis -0x7fee; addi 0x685c */, 0, 0x18, 4);
        g_w32(ctx, base, arr);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AE550 PSO3_TAdChrSelASlotGC_CreatePlayerLoader (48 instructions). Allocates a 0x24 byte TAdPlayerLoadGC for mode 0 (flag 0), 1 or 2 (flag 1) and stores it at +0x30; other modes do nothing. */
void port_TAdChrSelASlotGC_CreatePlayerLoader(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 slot_mode = (s32)ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* modes 0..2 only: mode 0 loads with flag 0, modes 1 and 2 with flag 1 */
    if (slot_mode >= 0 && slot_mode < 3) {
        const u32 flag = (slot_mode == 0) ? 0 : 1;
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x24);
        ctx->gpr[0] = obj;
        if (obj != 0) {
            obj = guest_call(ctx, PSO3_TAdPlayerLoadGC_Ctor, obj, self, flag);
            ctx->gpr[0] = obj;
        }
        g_w32(ctx, self + P97_CHRSEL_LOADER, ctx->gpr[0]);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801CCFA4 PSO3_TObjPlayer_IsState2AndGet (18 instructions). Looks up the player by slot (low 16 bits); if it exists and PSO3_TObjPlayer_IsState324Eq2 is 0 returns PSO3_TObj_GetU16_1C_Thunk3 of it, else the IsState result (or 0 without a player). */
void port_TObjPlayer_IsState2AndGet(CPUState* ctx) {
    const u32 slot = ctx->gpr[3] & 0xFFFFu;
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 p = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
    ctx->gpr[31] = p;
    if (p != 0) {
        const u32 st = guest_call(ctx, PSO3_TObjPlayer_IsState324Eq2, p);
        if (st == 0) guest_call(ctx, PSO3_TObj_GetU16_1C_Thunk3, p);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80239328 PSO3_TObjPlayer_CopySubHeader_Thunk3 (12 instructions). Calls CopySubHeader and returns self. */
void port_TObjPlayer_CopySubHeader_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeader, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80239358 PSO3_TObjPlayer_CopySubHeader (21 instructions). Copies the base sub header, then the bytes +4..+7 from arg4 to self; returns self. */
void port_TObjPlayer_CopySubHeader(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = src;
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_Copy, self, src);
    ctx->gpr[0] = g_u8(ctx, src + 4);
    ctx->gpr[3] = self;
    g_w8(ctx, self + 4, ctx->gpr[0]);
    ctx->gpr[0] = g_u8(ctx, src + 5);
    g_w8(ctx, self + 5, ctx->gpr[0]);
    ctx->gpr[0] = g_u8(ctx, src + 6);
    g_w8(ctx, self + 6, ctx->gpr[0]);
    ctx->gpr[0] = g_u8(ctx, src + 7);
    g_w8(ctx, self + 7, ctx->gpr[0]);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802395D8 PSO3_Player_RecomputeAssistFlags (60 instructions). Clears assist flag bits 0x770 at +0x248, then sets bits per the assist-list effect codes 0x2E..0x35 (jump table at 0x8047AE50). */
void port_Player_RecomputeAssistFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* clear the assist bits, then set one per active effect code */
    ctx->gpr[29] = self;
    g_w32(ctx, self + SESSION_FLAGS, g_u32(ctx, self + SESSION_FLAGS) & 0xFFFFF88Fu);
    const u32 list = g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + BATTLE_ASSIST_LIST);
    const s32 n = (s32)guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, list, (u32)(s32)(s16)g_u16(ctx, self + SESSION_PLAYER_ID));
    ctx->gpr[31] = (u32)n;
    for (s32 i = 0; i < n; i++) {
        ctx->gpr[30] = (u32)i;
        const u32 code = guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + BATTLE_ASSIST_LIST), (u32)i);
        const u32 idx = code - 0x2E;
        if (idx > 7) continue;
        ctx->gpr[3] = G_SWITCHDATA_D_AE50; /* lis -0x7fb8; addi -0x51b0 */
        u32 bit = 0;
        switch (idx) {
        case 0: bit = 0x10; break;
        case 3: bit = 0x200; break;
        case 4: bit = 0x400; break;
        case 5: bit = 0x20; break;
        case 6: bit = 0x100; break;
        case 7: bit = 0x40; break;
        default: break; /* codes 0x2F, 0x30: table entry points at the loop increment */
        }
        if (bit) g_w32(ctx, self + SESSION_FLAGS, g_u32(ctx, self + SESSION_FLAGS) | bit);
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8023A27C PSO3_Player_SumBoardCost (28 instructions). Sums byte +0x45 of the card definition records of the 8 board slots (+0x20..) into byte +0x5C. */
void port_Player_SumBoardCost(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    g_w8(ctx, self + P97_PL_BOARD_COST, 0);
    u32 r3 = self;
    for (u32 i = 0; i < 8; i++) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = i * 4;
        r3 = g_u32(ctx, self + i * 4 + P97_PL_BOARD_SLOTS);
        if (r3 != 0) {
            r3 = guest_call(ctx, PSO3_Card_GetDefRecord_80238D90, r3);
            if (r3 != 0) {
                g_w8(ctx, self + P97_PL_BOARD_COST, (u8)(g_u8(ctx, self + P97_PL_BOARD_COST) + g_u8(ctx, r3 + RECORD_COST)));
            }
        }
    }
    ctx->gpr[3] = r3;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8023BB88 PSO3_Player_IsMyTurn (20 instructions). Returns 1 when the object at +0x1ED4 reports an id equal to self+0x48, else 0. */
void port_Player_IsMyTurn(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 object = g_u32(ctx, self + SESSION_SERVER);
    if (object == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 id = guest_call(ctx, PSO3_Object_Get34D, object);
        ctx->gpr[3] = (id == g_u32(ctx, self + SESSION_TEAM)) ? 1u : 0u;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8023D400 PSO3_BattleEvent_InitPlayerState (18 instructions). Calls two init helpers, sets byte +4 = 2 and byte +1 = 0x18; returns self. */
void port_BattleEvent_InitPlayerState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* init helpers, then mark the event state (byte +4 = 2, byte +1 = 0x18) */
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8);
    guest_call(ctx, PSO3_Stub_Nop_Y, self + 0xC);
    g_w8(ctx, self + 4, 2);
    g_w8(ctx, self + 1, 0x18);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8028A1C0 PSO3_Table110_GetForLocalPlayer (57 instructions). Resolves a table for slot r3 (0..8) and decides what the player index r4 may see. */
void port_Table110_GetForLocalPlayer(CPUState* ctx) {
    const u32 slot = ctx->gpr[3], player_idx = ctx->gpr[4];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[27] = player_idx;
    /* slot out of range: no table (0) */
    if ((s32)slot < 0 || (s32)slot >= P97_SLOT_COUNT) {
        ctx->gpr[3] = 0;
    } else {
        ctx->gpr[3] = P97_SLOT_TABLE;                             /* lis -0x7fbe; addi -0x1ec0 */
        const u32 entry = g_u32(ctx, P97_SLOT_TABLE + slot * 4);
        ctx->gpr[31] = entry;
        if ((s32)entry == -1) {
            ctx->gpr[3] = 0;
        } else if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) == 0) {
            ctx->gpr[3] = 1;
        } else {
    /* card battle: look up the entry's table and decide what player_idx may see */
            const u32 table = guest_call(ctx, PSO3_Table110_Get, entry);
            const s32 byte3 = (s8)g_u8(ctx, table + 3);
            const s32 byte0 = (s8)g_u8(ctx, table + 0);
            const s32 byte1 = (s8)g_u8(ctx, table + 1);
            const u32 same = ((u32)(player_idx - (u32)byte3) == 0) ? 1u : 0u;
            ctx->gpr[30] = (u32)byte0;
            ctx->gpr[29] = (u32)byte1;
            ctx->gpr[28] = same;
            const u32 local = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
            if ((s32)player_idx == (s32)(s16)local) {
                guest_call(ctx, PSO3_Table_GetEntry10c, entry);
            } else if (byte0 == 0) {
                ctx->gpr[3] = 1;
            } else if (byte1 == 2) {
                ctx->gpr[3] = 1;
            } else {
                ctx->gpr[3] = (same != 0) ? 1u : 0u;
            }
        }
    }
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8028A328 PSO3_TPlayerUpdater_UpdateAllPlayers (15 instructions). Calls PSO3_TWindow_Entry_IsSelectableEither for players 0..3. */
void port_TPlayerUpdater_UpdateAllPlayers(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 i = 0;
    do {
        ctx->gpr[31] = i;
        guest_call(ctx, PSO3_TWindow_Entry_IsSelectableEither, i);
        i++;
        ctx->gpr[31] = i;
    } while ((s32)i < 4);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8028AF94 PSO3_TPlayerUpdater_Update (13 instructions). Updates all players, then the string layout window. */
void port_TPlayerUpdater_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TPlayerUpdater_UpdateAllPlayers, self);
    guest_call(ctx, PSO3_TWindowMenuStringLayout_Update, self);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802A0A8C PSO3_SyncAppearanceToPlayer (69 instructions). Copies 0x50 bytes of battle-stat appearance (+0x2120) into the identity (+0x370) when they differ or the pad combo is held. */
void port_SyncAppearanceToPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[27] = self;
    /* the identity record and the battle stats of this player */
    const u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, self);
    ctx->gpr[29] = ident;
    const u32 stats = guest_call(ctx, PSO3_GetBattleStats, self);
    ctx->gpr[30] = stats;
    if (ident != 0 && stats != 0 && (s8)g_u8(ctx, stats + P97_STATS_APPEARANCE) != 0) {
        u32 differ = guest_call(ctx, SDK_memcmp, ident + P97_IDENT_APPEARANCE, stats + P97_STATS_APPEARANCE, P97_APPEARANCE_CMP);
        const double a1 = g_f32(ctx, ident + P97_IDENT_APPEAR_F1), b1 = g_f32(ctx, stats + P97_STATS_APPEAR_F1);
        differ |= (a1 == b1) ? 0u : 1u;                          /* fcmpu + cr0.eq, xori 1 */
        const double a2 = g_f32(ctx, ident + P97_IDENT_APPEAR_F2), b2 = g_f32(ctx, stats + P97_STATS_APPEAR_F2);
        set_fpr(ctx, 1, a2);
        set_fpr(ctx, 0, b2);
        differ |= (a2 == b2) ? 0u : 1u;
        ctx->gpr[27] = differ;
    /* outside the special battle scene, a held pad combo also forces the copy */
        if (guest_call(ctx, PSO3_Battle_IsScene0EAnd440CIs1) == 0) {
            const u32 pad = G_PAD_STATE;                         /* lis -0x7fb6; addi 0x2918; addi 0x20 */
            u32 held = 0;
            ctx->gpr[28] = pad;
            if (guest_call(ctx, PSO3_Pad_IsHeld, pad, P97_PAD_COMBO) != 0) {   /* lis 3; addi 0x600 */
                if (guest_call(ctx, PSO3_Pad_IsHeld, pad, P97_PAD_BLOCK) == 0) held = 1;
            }
            differ |= held;
            ctx->gpr[27] = differ;
        }
    /* copy the stats' appearance block into the identity when anything differs */
        if (differ != 0) guest_call(ctx, SDK_memmove, ident + P97_IDENT_APPEARANCE, stats + P97_STATS_APPEARANCE, P97_APPEARANCE_SIZE);
    }
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802A6340 PSO3_TCCAdObjChrPlayer_SetPoseByMode (182 instructions). Sets the pose vector (+0x38..+0x40), flags (+0x5C..+0x64) and +0x134 from the mode at +0x104 and parameter at +0x108. */
void port_TCCAdObjChrPlayer_SetPoseByMode(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x70);
    const u32 bias_addr = G_BIAS_8041EEA8; /* lis -0x7fbe; addi/lfd -0x1158 */
    g_w32(ctx, self + P97_CHR_POSE_SET, 0);
    const s32 mode = g_s32(ctx, self + P97_CHR_MODE);
    switch (mode) {
    case 0:
        write_f32(ctx, self + P97_CHR_POSE_X, a97_g2_k(ctx, -0x39B0));
        set_fpr(ctx, 1, a97_g2_k(ctx, -0x39AC));
        write_f32(ctx, self + P97_CHR_POSE_Y, ctx->fpr[1]);
        write_f32(ctx, self + P97_CHR_POSE_Z, a97_g2_k(ctx, -0x39A8));
        g_w32(ctx, self + P97_CHR_FLAGS, 0);
        g_w32(ctx, self + P97_CHR_ANGLE, P97_CHR_ANGLE_DEFAULT /* lis 1; addi -0xc2b */);
        g_w32(ctx, self + P97_CHR_FLAGS2, 0);
        g_w32(ctx, self + P97_CHR_POSE_SET, 1);
        break;
    case 1:
    case 2:
        write_f32(ctx, self + P97_CHR_POSE_X, a97_g2_k(ctx, -0x39E8));
        set_fpr(ctx, 1, a97_g2_k(ctx, -0x39AC));
        write_f32(ctx, self + P97_CHR_POSE_Y, ctx->fpr[1]);
        write_f32(ctx, self + P97_CHR_POSE_Z, a97_g2_k(ctx, -0x39A8));
        g_w32(ctx, self + P97_CHR_FLAGS, 0);
        g_w32(ctx, self + P97_CHR_ANGLE, P97_CHR_ANGLE_DEFAULT /* lis 1; addi -0xc2b */);
        g_w32(ctx, self + P97_CHR_FLAGS2, 0);
        g_w32(ctx, self + P97_CHR_POSE_SET, 1);
        break;
    case 3:
        write_f32(ctx, self + P97_CHR_POSE_X, a97_g2_k(ctx, -0x39E8));
        set_fpr(ctx, 1, a97_g2_k(ctx, -0x39A4));
        write_f32(ctx, self + P97_CHR_POSE_Y, ctx->fpr[1]);
        write_f32(ctx, self + P97_CHR_POSE_Z, a97_g2_k(ctx, -0x39A0));
        g_w32(ctx, self + P97_CHR_FLAGS, 0);
        g_w32(ctx, self + P97_CHR_ANGLE, 0);
        g_w32(ctx, self + P97_CHR_FLAGS2, 0);
        break;
    case 4: {
        g_w32(ctx, sp + 0x38, 0x43300000u);
        g_w32(ctx, sp + 0x3C, g_u32(ctx, self + P97_CHR_PARAM) ^ 0x80000000u);
        const double bias = read_f64(ctx, bias_addr);
        const float f3 = a97_g2_k(ctx, -0x3998), f0 = a97_g2_k(ctx, -0x399C);
        const float f2 = (float)(read_f64(ctx, sp + 0x38) - bias);
        set_fpr(ctx, 6, bias);
        ctx->fpr[2] = f2;
        double f5 = ctx->fpr[5];
        { double v; if (ppc_fma(ctx, f3, f2, f0, true, false, false, &v)) f5 = v; }
        set_fpr(ctx, 5, f5);
        g_w32(ctx, sp + 0x40, 0x43300000u);
        write_f32(ctx, self + P97_CHR_POSE_X, f5);
        write_f32(ctx, self + P97_CHR_POSE_Y, a97_g2_k(ctx, -0x39A4));
        write_f32(ctx, self + P97_CHR_POSE_Z, a97_g2_k(ctx, -0x39A0));
        g_w32(ctx, self + P97_CHR_FLAGS, 0);
        g_w32(ctx, sp + 0x44, g_u32(ctx, self + P97_CHR_PARAM) ^ 0x80000000u);
        const double f1 = (float)(read_f64(ctx, sp + 0x40) - bias);
        set_fpr(ctx, 1, f1);
        const float k2 = a97_g2_k(ctx, -0x39C0), k0 = a97_g2_k(ctx, -0x39C4), k3 = a97_g2_k(ctx, -0x39C8);
        double f0v = ctx->fpr[0];
        { double v; if (ppc_fma(ctx, k2, f1, k0, true, true, true, &v)) f0v = v; }   /* fnmsubs */
        f0v = (float)(k3 * f0v);
        set_fpr(ctx, 0, f0v);
        const u32 low = a97_g2_fctiwz_store(ctx, sp + 0x48, f0v);
        g_w32(ctx, self + P97_CHR_ANGLE, low);
        g_w32(ctx, self + P97_CHR_FLAGS2, 0);
        break;
    }
    case 5: {
        g_w32(ctx, sp + 0x48, 0x43300000u);
        g_w32(ctx, sp + 0x4C, g_u32(ctx, self + P97_CHR_PARAM) ^ 0x80000000u);
        const double bias = read_f64(ctx, bias_addr);
        set_fpr(ctx, 5, bias);
        const float k4 = a97_g2_k(ctx, -0x3990), k1 = a97_g2_k(ctx, -0x3994);
        const float f2 = (float)(read_f64(ctx, sp + 0x48) - bias);
        double f4 = ctx->fpr[4];
        { double v; if (ppc_fma(ctx, k4, f2, k1, true, false, false, &v)) f4 = v; }
        set_fpr(ctx, 4, f4);
        g_w32(ctx, sp + 0x40, 0x43300000u);
        write_f32(ctx, self + P97_CHR_POSE_X, f4);
        write_f32(ctx, self + P97_CHR_POSE_Y, a97_g2_k(ctx, -0x39A4));
        write_f32(ctx, self + P97_CHR_POSE_Z, a97_g2_k(ctx, -0x39A0));
        g_w32(ctx, self + P97_CHR_FLAGS, 0);
        g_w32(ctx, sp + 0x44, g_u32(ctx, self + P97_CHR_PARAM) ^ 0x80000000u);
        const float f1 = a97_g2_k(ctx, -0x39BC), k2 = a97_g2_k(ctx, -0x39C8);
        set_fpr(ctx, 1, f1);
        double f0v = (float)(read_f64(ctx, sp + 0x40) - bias);
        { double v; if (ppc_fma(ctx, f1, f0v, f1, true, true, true, &v)) f0v = v; }   /* fnmsubs */
        f0v = (float)(k2 * f0v);
        set_fpr(ctx, 0, f0v);
        set_fpr(ctx, 2, k2);
        const u32 low = a97_g2_fctiwz_store(ctx, sp + 0x38, f0v);
        g_w32(ctx, self + P97_CHR_ANGLE, low);
        g_w32(ctx, self + P97_CHR_FLAGS2, 0);
        break;
    }
    case 6: {
        const u32 t1 = 0x8041EE74u /* lis -0x7fbe; addi -0x118c */;
        const u32 t2 = 0x8041EE84u /* lis -0x7fbe; addi -0x117c */;
        const u32 t3 = 0x8041EE94u /* lis -0x7fbe; addi -0x116c */;
        const u32 w1[4] = { g_u32(ctx, t1), g_u32(ctx, t1 + 4), g_u32(ctx, t1 + 8), g_u32(ctx, t1 + 0xC) };
        const u32 w2[4] = { g_u32(ctx, t2), g_u32(ctx, t2 + 4), g_u32(ctx, t2 + 8), g_u32(ctx, t2 + 0xC) };
        const u32 w3[4] = { g_u32(ctx, t3), g_u32(ctx, t3 + 4), g_u32(ctx, t3 + 8), g_u32(ctx, t3 + 0xC) };
        u32 idx = g_u32(ctx, self + P97_CHR_PARAM) << 2;
        g_w32(ctx, sp + 0x28, w1[0]); g_w32(ctx, sp + 0x2C, w1[1]);
        g_w32(ctx, sp + 0x30, w1[2]); g_w32(ctx, sp + 0x34, w1[3]);
        set_fpr(ctx, 0, a97_g2_k(ctx, -0x39A4));
        set_fpr(ctx, 1, a97_g2_k(ctx, -0x39C8));
        set_fpr(ctx, 2, g_f32(ctx, sp + 0x28 + idx));
        g_w32(ctx, sp + 0x18, w2[0]);
        write_f32(ctx, self + P97_CHR_POSE_X, ctx->fpr[2]);
        write_f32(ctx, self + P97_CHR_POSE_Y, ctx->fpr[0]);
        idx = g_u32(ctx, self + P97_CHR_PARAM) << 2;
        g_w32(ctx, sp + 0x1C, w2[1]); g_w32(ctx, sp + 0x20, w2[2]); g_w32(ctx, sp + 0x24, w2[3]);
        set_fpr(ctx, 0, g_f32(ctx, sp + 0x18 + idx));
        g_w32(ctx, sp + 8, w3[0]);
        write_f32(ctx, self + P97_CHR_POSE_Z, ctx->fpr[0]);
        g_w32(ctx, self + P97_CHR_FLAGS, 0);
        idx = g_u32(ctx, self + P97_CHR_PARAM) << 2;
        g_w32(ctx, sp + 0xC, w3[1]); g_w32(ctx, sp + 0x10, w3[2]); g_w32(ctx, sp + 0x14, w3[3]);
        set_fpr(ctx, 0, g_f32(ctx, sp + 8 + idx));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] * ctx->fpr[0]));
        const u32 low = a97_g2_fctiwz_store(ctx, sp + 0x48, ctx->fpr[0]);
        g_w32(ctx, self + P97_CHR_ANGLE, low);
        g_w32(ctx, self + P97_CHR_FLAGS2, 0);
        break;
    }
    default:
        break;
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x70);
}

/** 802A9FBC PSO3_TObjPlayer_CopySubHeader_Thunk4 (12 instructions). Calls CopySubHeader and returns self. */
void port_TObjPlayer_CopySubHeader_Thunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeader, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802EA42C PSO3_PlayerBattleCtx_CreateAll (35 instructions). For each player index below the global count creates a battle context and sets it from the current identity (+0x370 data, +0x364 value). */
void port_PlayerBattleCtx_CreateAll(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 i = 0;
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0xFFFFFFFFu;
    for (;;) {
        const u32 count = guest_call(ctx, PSO3_GetGlobal7A98);
        if (!((s32)i < (s32)count)) break;
    /* create the battle context of player i and fill it from the current identity */
        const u32 bctx = guest_call(ctx, PSO3_PlayerBattleCtx_Create, i);
        ctx->gpr[28] = bctx;
        const u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, i);
        ctx->gpr[30] = ident;
        guest_call(ctx, PSO3_GetCurrentGameData, i);
        g_w32(ctx, sp + 8, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_PlayerBattleCtx_Set, bctx, ident + P97_IDENT_APPEARANCE, g_u32(ctx, ident + P97_IDENT_VALUE_364), 0, 0, 0, 0, 0xFFFFFFFFu);
        i++;
        ctx->gpr[29] = i;
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}
