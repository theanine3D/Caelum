/* Batch59 readable ports: item objects, equipment, mags, collision helpers, card screens, render thunks (temp/audit_1108/b59) (pso_ep3_ports_batch59.md). */
#include "port.h"

/* Field offsets used by the helpers at the top of the file (names as in the other port files). */
enum {
    OBJ_VTABLE      = 0x18,   /* vtable pointer (virtual calls go through it) */
    PLAYER_INVENTORY = 0xD00, /* TObjPlayer: -> the TPlyItem inventory object */
    PLITEMS_ITEM_LIST = 0x1C4, /* TPlyItem: -> TItemList */
    EQUIP_EFFECT_OBJ = 0x17C, /* TItemEquipBase: the effect object timer events attach to */
};

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
static void q59_g1_mag_stat(CPUState* ctx, u32 tmp, s32 value, u32 scale, u32 dst) {
    g_w32(ctx, tmp, 0x43300000u);
    g_w32(ctx, tmp + 4, (u32)value ^ 0x80000000u);
    ctx->fpr[2] = read_f64(ctx, G_F64_INT_BIAS_ADDR);                /* lis -0x7fc1; lfd -0x5c38 */
    ctx->fpr[1] = read_f64(ctx, tmp);
    set_fpr(ctx, 0, g_f32(ctx, scale));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
    u64 converted = 0;
    if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
        union { u64 u; double d; } v = { converted };
        ctx->fpr[0] = v.d;
    }
    union { double d; u64 u; } bits = { ctx->fpr[0] };
    g_w32(ctx, tmp + 8, (u32)(bits.u >> 32));
    g_w32(ctx, tmp + 12, (u32)bits.u);
    const u32 delta = g_u32(ctx, tmp + 12);
    g_w16(ctx, dst, (u16)((u32)g_s16(ctx, dst) + delta));
    ctx->gpr[3] = delta;
}

/* helper from draft 2 */
/* group 2 helpers */
static void q59_g2_lfs(CPUState* c, unsigned r, u32 a) { set_fpr(c, r, (double)g_f32(c, a)); }   /* lfs */
static u32 q59_g2_vcall(CPUState* c, u32 obj, u32 off) {                                      /* lwz r12,0x18(obj); lwz r12,off(r12); mtctr; bctrl */
    const u32 method = g_u32(c, g_u32(c, obj + OBJ_VTABLE) + off);
    c->gpr[12] = method; c->ctr = method;
    return guest_call(c, method, obj);
}

/* helper from draft 3 */
/* Batch59 group 3 draft: item / equipment updates, card AE frame animation and thunks. */

static void q59_g3_restore_fpr(CPUState* c, unsigned r, double ps0, double ps1) {
    union { float f; u32 u; } s; s.f = (float)ps1;
    if (!(s.u & 0x7F800000u) && (s.u & 0x007FFFFFu)) s.u = 0;
    c->fpr[r] = ps0; c->ps1[r] = (double)s.f;
}
/* lwz r12,0x18(obj); lwz r12,off(r12); mtctr r12 -- returns the method address */
static u32 q59_g3_method(CPUState* c, u32 obj, u32 off) {
    const u32 m = g_u32(c, g_u32(c, obj + OBJ_VTABLE) + off);
    c->gpr[12] = m; c->ctr = m;
    return m;
}

/* helper from draft 4 */
static void q59_g4_shield_scan(CPUState* ctx, unsigned flagR, unsigned cntR, u32 t1, u32 t2) {
    ctx->gpr[flagR] = 0;
    ctx->gpr[cntR] = 0;
    for (;;) {
        if ((s32)ctx->gpr[cntR] == 0xC) break;
        if ((s32)ctx->gpr[flagR] == 1) break;
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, ctx->gpr[cntR]);
        if (player != 0) {
            const u32 mag = guest_call(ctx, PSO3_TObjPlayer_GetMag, player);
            if (mag != 0) {
                const u32 kind = guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, mag) & 0xFF;
                if (kind == t1 || kind == t2) {
                    set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - 0x73BC));
                    ctx->gpr[flagR] = 1;
                }
            }
        }
        ctx->gpr[cntR]++;
    }
}

/* shield/armor pair check: slot-kind6 item has ED byte == edKind and EE == 5, slot-kind3 item has EE == eeB */
static void q59_g4_shield_pair(CPUState* ctx, u32 arg4, u32 edKind, u32 eeA, u32 eeB) {
    const u32 k6 = guest_call(ctx, PSO3_Item_GetSlotKind6, arg4);
    ctx->gpr[30] = k6;
    const u32 k3 = guest_call(ctx, PSO3_Item_GetSlotKind3, arg4);
    ctx->gpr[31] = k3;
    if (k6 == 0) return;
    if (k3 == 0) return;
    if ((guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, k6) & 0xFF) != edKind) return;
    if ((guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, k6) & 0xFF) != eeA) return;
    if ((guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, k3) & 0xFF) != eeB) return;
    set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - 0x73C0));
}

/* helper from draft 4 */
static void q59_g4_armor_timer(CPUState* ctx, u32 self, u32 ctor, u32 imm) {
    const u32 obj = guest_call(ctx, PSO3_Heap_AllocGame58B0, 0x2C);
    ctx->gpr[30] = obj;
    if (obj == 0) return;
    const u32 slot = guest_call(ctx, PSO3_TItem_GetOwnerSlot, self);
    guest_call(ctx, ctor, obj, g_u32(ctx, self + EQUIP_EFFECT_OBJ), slot, imm);
}

/* helper from draft 4 */
static u32 q59_g4_new_list(CPUState* ctx, u32 player) {
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
    u32 result = mem;
    if (mem != 0) {
        const u32 r4 = g_u32(ctx, g_u32(ctx, player + PLAYER_INVENTORY) + PLITEMS_ITEM_LIST);
        result = guest_call(ctx, PSO3_TItemList_Ctor, mem, r4);
    }
    return result;
}

/* Field offsets of TObjFieldBase / TObjEnemyBase / TObjPlayer objects used below. */
enum {
    OBJ_ID          = 0x1C,   /* u16 object id; registry slots with id >= 0x1000 are not players */
    OBJ_FLAGS       = 0x30,   /* u32 object flags (TObjFieldBase_OrFlags30 sets bits here) */
    OBJ_POS         = 0x2FC,  /* Vec3 world position of an enemy / player object */
};
/* Stack slots of the Vec3 scratch used by the line-of-sight helpers (sp + 8 = x, +0xC = y, +0x10 = z). */
enum {
    STK_VEC_X       = 8,
    STK_VEC_Y       = 0xC,
    STK_VEC_Z       = 0x10,
    STK_VEC_X_INT   = 0x18,   /* fctiw result slot (high word), low word at +0x1C */
    STK_VEC_X_INT_LO = 0x1C,
};
#define ENEMY_VIEW_FLAGS_SKIP 0x02000800u  /* player objects with either of these OBJ_FLAGS bits are ignored */
#define ENEMY_VIEW_SOURCE_VEC G_ENEMY_VIEW_SOURCE_VEC  /* 12-byte Vec3 template copied to the scratch vector first */
#define ENEMY_FAR_ROTATE_DATA G_ENEMY_FAR_ROTATE_DATA  /* f64: scale turning the atan2 angle into 16-bit angle units */

/** 800106CC PSO3_TObjEnemyBase_FindNearestPlayerInView (80 instructions). Finds the nearest in-view player object within radius f1 (squared into f31); returns its u16 id at +0x1C (0xFFFF if none), copies its offset vector to *out. */
void port_TObjEnemyBase_FindNearestPlayerInView(CPUState* ctx) {
    const u32 self = ctx->gpr[3], out = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f30 = ctx->fpr[30], saved_p30 = ctx->ps1[30], saved_f31 = ctx->fpr[31], saved_p31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const double radius = ctx->fpr[1];
    set_fpr(ctx, 31, (float)(radius * radius));
    const u32 src = ENEMY_VIEW_SOURCE_VEC; /* lis -0x7fc2; addi 0x6534 */
    const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8);
    ctx->gpr[30] = self;
    ctx->gpr[31] = out;
    g_w32(ctx, sp + STK_VEC_X, w0);
    ctx->gpr[28] = 0xFFFF;
    ctx->gpr[26] = 0;
    g_w32(ctx, sp + STK_VEC_Y, w1);
    g_w32(ctx, sp + STK_VEC_Z, w2);
    u32 best = 0xFFFF;
    for (u32 i = 0; (s32)i < g_s32(ctx, G_FIELD_OBJ_COUNT); i++) {
        ctx->gpr[26] = i;
        /* registry slot i: skip empty slots, non-players, flagged objects and players in another scene */
        const u32 obj = guest_call(ctx, PSO3_FieldObjRegistry_At, i);
        ctx->gpr[27] = obj;
        if (obj == 0) continue;
        if (g_u16(ctx, obj + OBJ_ID) >= 0x1000) continue;
        if (g_u32(ctx, obj + OBJ_FLAGS) & ENEMY_VIEW_FLAGS_SKIP) continue;
        const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj, obj);
        ctx->gpr[29] = scene;
        if ((s32)guest_call(ctx, PSO3_TObjPlayer_Get3E0, obj) != (s32)scene) continue;
        /* squared horizontal (x, z) distance from the enemy to the player */
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_VEC_X, obj + OBJ_POS);
        guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, sp + STK_VEC_X, self + OBJ_POS);
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_VEC_X));
        set_fpr(ctx, 0, g_f32(ctx, sp + STK_VEC_Z));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[1]));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[0]));
        set_fpr(ctx, 30, (float)(ctx->fpr[1] + ctx->fpr[0]));
        /* keep only players closer than the best so far and not behind a wall */
        if (!(ctx->fpr[30] < ctx->fpr[31])) continue; /* fcmpo f30,f31; bge */
        if (guest_call(ctx, PSO3_TObjEnemyBase_IsLineBlocked, self, obj + OBJ_POS) != 0) continue;
        ctx->fpr[31] = ctx->fpr[30]; /* fmr: ps0 only */
        best = g_u16(ctx, obj + OBJ_ID);
        ctx->gpr[28] = best;
        if (out != 0) guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, out, sp + STK_VEC_X);
    }
    /* return the best id, then restore the callee-saved registers */
    ctx->gpr[3] = best;
    ctx->fpr[30] = saved_f30; ctx->ps1[30] = (double)(float)saved_p30;
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = (double)(float)saved_p31;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/** 80016DDC PSO3_TObjEnemyBase_IsLineBlocked (62 instructions). Vector from the enemy position to the target (rotated when far), then csnLookAt; returns 1 if it reports a hit. */
void port_TObjEnemyBase_IsLineBlocked(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    /* delta = target - enemy position */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_VEC_X, arg4);
    guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, sp + STK_VEC_X, self + OBJ_POS);
    const float x = g_f32(ctx, sp + STK_VEC_X), z = g_f32(ctx, sp + STK_VEC_Z);
    set_fpr(ctx, 1, x);
    set_fpr(ctx, 2, z);
    const float f3 = x * x;
    set_fpr(ctx, 3, f3);
    const float f4 = g_f32(ctx, GUEST_R2 - 0x7F44);   /* f32 90000.0: squared distance limit (300 units) */
    set_fpr(ctx, 4, f4);
    const float zz = z * z;
    set_fpr(ctx, 0, zz);
    const float lenSq = f3 + zz;
    set_fpr(ctx, 0, lenSq);
    if (f4 < lenSq) {                                   /* fcmpo f4,f0; bge skips this block */
        guest_call(ctx, PSO3_atan2f_8001594C);                   /* PSO3_atan2f(f1, f2) */
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x7FD4));   /* f32 0.0: new y */
        ctx->fpr[3] = read_f64(ctx, ENEMY_FAR_ROTATE_DATA);           /* lis -0x7fc2; lfd 0x6578 */
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x7F40));   /* f32 300.0: the clamped length */
        ctx->fpr[1] = ctx->fpr[3] * ctx->fpr[1];        /* fmul (double) */
        write_f32(ctx, sp + STK_VEC_X, ctx->fpr[2]);
        write_f32(ctx, sp + STK_VEC_Z, ctx->fpr[0]);
        u64 converted;
        if (ppc_fctiw(ctx, ctx->fpr[1], true, &converted)) {
            union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
        }
        write_f32(ctx, sp + STK_VEC_Y, ctx->fpr[2]);
        union {double d; u64 u;} bits = {ctx->fpr[0]};
        g_w32(ctx, sp + STK_VEC_X_INT, (u32)(bits.u >> 32)); g_w32(ctx, sp + STK_VEC_X_INT_LO, (u32)bits.u);
        ctx->gpr[31] = g_u32(ctx, sp + STK_VEC_X_INT_LO);
        guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);      /* lis -0x7fac; addi -0x2cc0 */
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, ctx->gpr[31]);
        guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, sp + STK_VEC_X, sp + STK_VEC_X);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, sp + STK_VEC_X, self + OBJ_POS);
    } else {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_VEC_X, arg4);
    }
    /* line test from the enemy to the (possibly shortened) target; result 1 = blocked */
    ctx->gpr[3] = guest_call(ctx, PSO3_csnLookAt, self + OBJ_POS, sp + STK_VEC_X) ? 1 : 0;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* ---- Names used by the functions below (pass 2 of the readability cleanup) ---- */

/* Float constants of the game's constant pool (r2) and data tables. */
#define F32_0_0_7440        CONST_POOL_BELOW(0x7440)   /* f32 0.0 */
#define F32_1_0_744C        CONST_POOL_BELOW(0x744C)   /* f32 1.0 */
#define F32_RAMP_LENGTH     CONST_POOL_BELOW(0x743C)   /* f32 14.5: divisor turning the ramp range into a per-step increment */
#define F32_0_2             CONST_POOL_BELOW(0x7438)   /* f32 0.2: parameter of the follow effect */
#define F32_ARMOR_DIST_DIV  CONST_POOL_BELOW(0x7430)   /* f32 20.0: the point distance is divided by this */
#define F32_ARMOR_SCALE_MUL CONST_POOL_BELOW(0x7434)   /* f32 1.2: effect scale = 1.2 * distance / 20 */
#define SHIELD_MULT_DEFAULT CONST_POOL_BELOW(0x73C8)   /* f32 1.0: the shield multiplier when no party condition holds */
#define SHIELD_MULT_BOOST   CONST_POOL_BELOW(0x73C0)   /* f32 1.5: the multiplier when the condition holds */
#define F32_0_0_7394        CONST_POOL_BELOW(0x7394)   /* f32 0.0 */
#define MAG_TIMER_START     CONST_POOL_BELOW(0x7388)   /* f32 6300.0: starting value of the mag timer */
#define F32_2_0_7380        CONST_POOL_BELOW(0x7380)   /* f32 2.0 */
#define F32_1_0_729C        CONST_POOL_BELOW(0x729C)   /* f32 1.0: glow step added per frame */
#define F32_UNWRAPPED_BYTE  CONST_POOL_BELOW(0x7294)   /* u8 0x80 (first byte of -0.0f): flag or-ed in for an item that is not wrapped */
#define F32_19_0            CONST_POOL_BELOW(0x7288)   /* f32 19.0 */
#define F32_0_0_72A0        CONST_POOL_BELOW(0x72A0)   /* f32 0.0 */
#define ENEMY_COLLIDE_RADIUS_SQ CONST_POOL_BELOW(0x6CC8) /* f32 10000.0: squared XZ distance limit (100 units) for a collision test */
#define F32_1_0_6950        CONST_POOL_BELOW(0x6950)   /* f32 1.0: the armor fade is complete */
#define F32_0_0_6944        CONST_POOL_BELOW(0x6944)   /* f32 0.0: the armor fade starts here */
#define F32_ARMOR_FADE_STEP CONST_POOL_BELOW(0x6940)   /* f32 0.1: fade increase per frame */
#define MENU_T_FIRST        CONST_POOL_BELOW(0x56D8)   /* f32 0.33: the progress at which the first pass starts (and its length) */
#define MENU_T_SECOND       CONST_POOL_BELOW(0x56D0)   /* f32 0.66: the progress at which the third pass starts */
#define F32_1_0_56D4        CONST_POOL_BELOW(0x56D4)   /* f32 1.0 */
#define F32_80_0            CONST_POOL_BELOW(0x55C0)   /* f32 80.0 */
#define F32_115_0           CONST_POOL_BELOW(0x56C8)   /* f32 115.0 */
#define F32_48_0            CONST_POOL_BELOW(0x56BC)   /* f32 48.0 */
#define F32_44_0            CONST_POOL_BELOW(0x563C)   /* f32 44.0: row step */
#define F32_9_0             CONST_POOL_BELOW(0x56C0)   /* f32 9.0: blink amplitude */
#define F32_NEG_2_125       CONST_POOL_BELOW(0x55BC)   /* f32 -2.125 */
#define F32_0_0_56B4        CONST_POOL_BELOW(0x56B4)   /* f32 0.0: the second pass starts above this progress */
#define F32_95_0            CONST_POOL_BELOW(0x55B8)   /* f32 95.0 */
#define F32_NEG_1_8125      CONST_POOL_BELOW(0x55B4)   /* f32 -1.8125 */
#define F32_0_34            CONST_POOL_BELOW(0x5634)   /* f32 0.34: length of the third pass */
#define F32_144_0           CONST_POOL_BELOW(0x55B0)   /* f32 144.0 */
#define F32_93_0            CONST_POOL_BELOW(0x55AC)   /* f32 93.0 */
#define F32_0_6             CONST_POOL_BELOW(0x562C)   /* f32 0.6 */
#define F32_0_25            CONST_POOL_BELOW(0x5648)   /* f32 0.25: blink gain */
#define F32_0_4             CONST_POOL_BELOW(0x55F4)   /* f32 0.4: scale for a disabled entry */
#define CARDLOAD_ASPECT     CONST_POOL_BELOW(0x4E98)   /* f32 1.1333: projection aspect of the card load screen */
#define CARDLOAD_NEAR       CONST_POOL_BELOW(0x4E94)   /* f32 1.0: projection near plane */
#define CARDLOAD_FAR        CONST_POOL_BELOW(0x4E90)   /* f32 21000.0: projection far plane */
#define CARDLOAD_SET_PROJECTION 0x80384BB4u            /* Nj_SetProjection(angle, f1 aspect, f2 near, f3 far) */
#define CARDLOAD_FOV        0x3555                     /* projection angle (16-bit angle units) */
#define I2D_BIAS_DOUBLE     G_F64_INT_BIAS_ADDR                /* f64 0x4330000080000000: int-to-double conversion bias */
#define F64_2_52            G_F64_2_52                /* f64 2^52 (0x4330000000000000): unsigned int-to-double bias */
#define MENU_I2D_BIAS       G_AUTOMK_I2D_MAGIC                /* f64 0x4330000080000000: int-to-double conversion bias */
#define MENU_LIMIT_TABLE    G_MENU_LIMIT_TABLE                /* s32[15]: ascending limits (167, 180, 193, ...) scanned for the first one >= a value */
#define EFFARMOR_COLOUR_DATA G_EFFARMOR_COLOUR_DATA               /* RGBA f32 {1.0, 0.5, 1.0, 1.0}: colour of the follow effect */
#define EFFARMOR_OFFSET_DATA G_EFFARMOR_OFFSET_DATA               /* Vec3 {0, 1.0, 0}: offset of the follow effect */
#define SHIELD_BONUS_TABLE  G_SHIELD_BONUS_TABLE                /* s16[8]: bonus per nearby shield for (id - 0x53) % 8 (0, 50, 25, 25, 50, 100, 10, 50) */
#define SHIELD_BONUS_JUMP_TABLE G_SHIELD_BONUS_JUMP_TABLE            /* jump table base left in r3 by the original switch */
#define SHIELD_PARTY_JUMP_TABLE G_SHIELD_PARTY_JUMP_TABLE            /* jump table base left in r3 by the original switch */
#define PROARMOR_EFFECT_JUMP_TABLE G_PROARMOR_EFFECT_JUMP_TABLE         /* jump table base left in r3 by the original switch */
#define MAG_STAT_SCALES     G_MAG_STAT_SCALES                /* f32[4]: scale of Pow, Dex, Def, Mind levels (2.0, 0.5, 1.0, 2.0) */
#define EQUIPSUB_VTABLE     G_VTABLE_TITEM_EQUIP_SUB                /* vtable of TItemEquipSub */
#define CARDMOUNT_JUMP_TABLE G_CARDMOUNT_JUMP_TABLE               /* jump table base left in r3 by the original switch */
/* Memory card status codes: the game adds 0x10000 to the (negative) last status and compares with these. */
#define MEMCARD_STATUS_NOCARD_B 0xFF83u  /* status -125 (same name as sys_init_135.c) */
#define MEMCARD_STATUS_FF21 0xFF21u      /* status -223: tested after Mount in the mount states */
#define MEMCARD_STATUS_FF41 0xFF41u      /* status -191: tested after OpenByName in the mount states */
#define MEMCARD_STATUS_FF05 0xFF05u      /* status -251: tested after CloseSystemFile in the mount states */
#define CARDDB_REL_FILE     G_CARDDB_REL_FILE                /* "PsoCardDataTbl_Base.prs": the relocated card table file */
#define CARDDB_PRS_BLOB     G_MEM_ZERO_BLOCK                /* 0x9000 bytes: compressed card data (all zero = none) */
#define CARDDB_LOG_A        G_CARDDB_LOG_A                /* destination of the first Str_CopyN6 */
#define CARDDB_LOG_B        G_CARDDB_LOG_B                /* destination of the second Str_CopyN6 */
#define CARDDB_WORK_SIZE    0x00036EC0u                /* bytes of the decompression / relocation work buffer */
#define CARDSAVE_BASE       G_CARDSAVE_BASE                /* saved deck table: +0 u32 entry count, entries of 0x70 bytes from +4, s16 counts from +0xAF4 */

/* Globals in the small-data area. */
#define FIELDOBJ_PLAYER_COUNT G_FIELD_OBJ_COUNT      /* s32: registry slots [0, n) are players; enemies follow */
#define FIELDOBJ_ENEMY_COUNT  SMALL_DATA(-0x56D8)      /* s32: number of enemy slots after the players */
#define FIELDOBJ_TOTAL_COUNT  G_FIELDOBJ_TOTAL_COUNT      /* s32: all registry slots (static objects follow the enemies) */
#define GSCT_STREAM_PTR     SMALL_DATA(-0x5C28)        /* u32: the stream gsSctLoadFile is working on */
#define CARDLOAD_OBJ_A      G_CARDLOAD_OBJ_A        /* u32: first card load screen object (0 = none) */
#define CARDLOAD_OBJ_B      G_CARDLOAD_OBJ_B        /* u32: second card load screen object (0 = none) */
#define PLAYER_MOTION_GLOBAL_BITS SMALL_DATA(-0x4BC4)  /* u32 bit set shared by the TPlayerMotionCtrlA bit functions */
#define CARDDB_REL_SIZE     SMALL_DATA(-0x4288)        /* u32: size of the card table file */
#define CARDDB_PRS_SIZE     SMALL_DATA(-0x4284)        /* u32: decompressed size of the card data */

/* Sound effect ids. */
#define SE_ITEM_EQUIP       0x40009E0Au
#define SE_PICKUP_MESETA    0x51402u

/* Item kinds / limits. */
#define ITEM_KIND_ARMOR     1
#define ITEM_KIND_TOOL      3
#define ITEM_KIND_MESETA    4
#define ITEMSUB_SHIELD      2   /* armor sub kind 2 = barrier / shield */
#define SHIELD_ID_FIRST     0x53
#define SHIELD_ID_LAST      0x82
#define PROARMOR_MAX_SLOTS  4
#define CARD_ID_COUNT       0x3E7
#define CARDSAVE_BITMAP     0x1942Cu   /* byte offset in the save image of the 1 bit per card id "owned" bitmap */

/* Common field object offsets (TObjFieldBase and subclasses). */
enum {
    OBJ_POSITION        = 0x38,   /* Vec3 position */
};
/* A record of an item (4+ bytes: kind, sub kind, id ...). */
enum {
    ITEMREC_KIND        = 0,
    ITEMREC_SUBKIND     = 1,
    ITEMREC_ID          = 2,
};
/* TItemEffArmor object. */
enum {
    EFFARMOR_PARTICLE   = 0x1C,   /* handle of the particle created for the owner */
    EFFARMOR_FIELD_24   = 0x24,   /* f32, starts 0.0 */
    EFFARMOR_ARG_F1     = 0x28,   /* f32: first float argument of the constructor */
    EFFARMOR_COLOUR     = 0x38,   /* RGBA of the effect */
    EFFARMOR_ARG_F2     = 0x58,   /* f32: second float argument of the constructor */
    EFFARMOR_RAMP_START = 0x5C,   /* f32 */
    EFFARMOR_RAMP_END   = 0x60,   /* f32 */
    EFFARMOR_RAMP_STEP  = 0x64,   /* f32: (1.0 - start) / 14.5 */
    EFFARMOR_STATE      = 0x68,
    EFFARMOR_OWNER      = 0x6C,   /* the player the effect follows */
    EFFARMOR_MODEL      = 0x70,   /* out values of BinModel_GetEntryWithMotion (+0x74, +0x78) */
    EFFARMOR_MODEL_B    = 0x74,
    EFFARMOR_MODEL_C    = 0x78,
};
enum {
    STK_FOLLOW_OFFSET   = 8,      /* Vec3 copied from EFFARMOR_OFFSET_DATA */
    STK_POINT_A         = 0x14,   /* Vec3 body point 0x28 of the player */
    STK_POINT_B         = 8,      /* Vec3 body point 0x1B of the player */
};
/* Player object. */
enum {
    PLAYER_ARMOR_FADE   = 0x624,  /* f32 0..1: fade of the armor effect */
    PLAYER_EQUIP_SLOTS  = 0xD04,  /* the equipped item slots */
    VT_GET_POS          = 0x104,  /* player vtable slot: fill a body point position (obj, point id, out) */
    PLAYER_TRAIL        = 0x10,   /* in the TItemEquip owner: -> trail object (flags at +0x19C) */
};
/* Inventory object (player + 0xD00). */
enum {
    INV_ITEM_COUNT      = 0x1C,   /* s16 */
    PLITEMS_OBJECT      = 0x1C8,  /* parent object handed to a picked-up item */
};
/* Record the effect armor update works on: u16 player slot at +0, then these. */
enum {
    EFFREC_COUNTDOWN    = 2,      /* s16 frames until the effect fires */
    EFFREC_STATE        = 4,      /* 0 counting down, 1 fading in, 2 done */
};
/* TItemEquipBase (an equipped item). TITEM_* above name the base fields. */
enum {
    EQUIP_STAT_DELTA    = 0x100,  /* s16[7] ATP MST EVP HP DFP ATA LCK deltas */
    EQUIP_STAT_REC      = 0x124,  /* stat additions applied to the owner's stat object */
    EQUIP_BONUS_REC     = 0x154,  /* s16[6] added to the owner's totals (+0x156 ... +0x15E) */
    EQUIP_BONUS_EXTRA   = 0x170,  /* u32 added to the owner's totals at +0x1C */
    EQUIP_VITAL_A       = 0x174,  /* s16 clamped into the owner (AddClamp2bc) */
    EQUIP_VITAL_B       = 0x176,  /* s16 clamped into the owner (AddClamp2be) */
    EQUIP_STATE_BITS    = 0x180,  /* Bits32 set: bit 1 = equipped, 0x20 = sub flag */
};
enum {
    STK_ITEM_RECORD     = 8,      /* item record built by TItem_BuildItemRecord */
    STK_BONUS_TABLE     = 8,      /* the 8 s16 shield bonuses copied from SHIELD_BONUS_TABLE */
    STK_MAG_STATS       = 8,      /* unpacked mag stat record */
    STK_TMP_POW         = 0x18,   /* int-to-float scratch of the Pow stat */
    STK_TMP_DEX         = 0x28,
    STK_TMP_DEF         = 0x38,
    STK_TMP_MIND        = 0x48,
    STK_BIAS_A          = 0x18,   /* int-to-double scratch (+4 = low word) */
    STK_BIAS_B          = 8,
    STK_INT_A           = 0x20,   /* fctiw result (+4 = low word) */
    STK_INT_B           = 0x10,
    STK_I2D             = 0x28,   /* int-to-double scratch (+4 = low word) */
};
/* TItemMag. */
enum {
    MAG_STATE           = 0x194,  /* low 4 bits = photon blast state, 0x20 = disabled */
    MAG_FIELD_198           = 0x198,  /* f32 */
    MAG_FIELD_19C       = 0x19C,  /* f32 */
    MAG_STATS           = 0x1A0,  /* unpacked stat record (0x28 bytes) */
    MAG_STATS_FLAGS     = 0x1AC,  /* byte of the stat record */
    MAG_PARTS         = 0x1B0,  /* two u32 zeroed at construction */
    MAG_PART_TABLES         = 0x1B8,
    MAG_TIMER       = 0x1D0,  /* f32 */
    MAG_TIMER_AUX    = 0x1D4,  /* u32 frames the mag has been ticked */
};
#define MAG_STATE_MASK      0xF
#define MAG_STATE_DISABLED  0x20
#define MAG_STATS_FLAG_40   0x40u
/* TItemProArmor. */
enum {
    PROARMOR_PMT_ENTRY  = 0x194,  /* -> the item's PMT entry */
    PROARMOR_FIELD_198  = 0x198,  /* u16 */
    PROARMOR_SLOTS      = 0x19A,  /* u8 slot count (max 4) */
    PROARMOR_BONUS_1    = 0x19B,  /* u8 from the item data (byte swapped) */
    PROARMOR_BONUS_2    = 0x19C,
    PROARMOR_BASE_1     = 0x19D,  /* u8 from PMTARM_BASE_1 */
    PROARMOR_BASE_2     = 0x19E,  /* u8 from PMTARM_BASE_2 */
};
/* PMT entry of an armor / shield. */
enum {
    PMTARM_STAT_MIN     = 0xA,    /* u16 */
    PMTARM_STAT_MAX     = 0xC,    /* u16 */
    PMTARM_FIELD_14     = 0x14,   /* u16 added to the output record */
    PMTARM_BASE_1       = 0x16,
    PMTARM_BASE_2       = 0x17,
    PMTARM_FIELD_19     = 0x19,   /* u8 (scaled by 10) */
};
/* PMT table (G_GAME_ITEM_PMT) used by GetWeaponRange. */
enum {
    PMT_RANGE_TABLE     = 0x1C,   /* weapon range records of 0x14 bytes */
    PMT_RULE_INFO       = 0x58,   /* -> { u32 count?, rules } */
    RANGE_STRIDE        = 0x14,
    RANGE_SPECIAL_BASE  = 0xD48,  /* special range entries follow the regular ones */
    RULEINFO_RULES      = 4,      /* -> 4-byte rules */
    RULE_SUBTYPE        = 0,
    RULE_KIND           = 1,      /* 0xFF = any */
    RULE_INDEX          = 2,      /* special entry index */
    RULE_FLAG           = 3,
};
/* TItemDualTrail. */
enum {
    DUAL_TIMER_OBJ      = 0x184,
    DUAL_CHILDREN       = 0x194,  /* u32[4] child effects */
    DUAL_GLOW           = 0x1E0,  /* f32 glow timer */
    DUAL_STAT_MOD       = 0x1E8,
    STK_I2D_BIAS        = 8,      /* int-to-double scratch (+4 = low word) */
};
/* TItemEquipSub. */
enum {
    SUB_FIELD_1C4       = 0x1C4,  /* u32 cleared by the ctor (not read in this file) */
    SUB_FIELD_1C8       = 0x1C8,  /* u32 cleared by the ctor */
    SUB_FIELD_1CC       = 0x1CC,  /* u32 cleared by the ctor */
    SUB_STAT_BYTE       = 0x1D9,  /* u8 copied from item record byte 3 (the field DUALTRAIL_STAT_BYTE names in TItemDualTrail) */
    SUB_SLOTS_COPY      = 0x1AC,  /* 6 bytes copied from item data + 6 */
    SUB_SLOTS_ZERO      = 0x194,  /* 0x10 bytes cleared */
    SUB_PMT_ENTRY       = 0x1E4,
    SUB_TECH_BOOST      = 0x1E8,
    SUB_SHOOT_FN        = 0x1F8,  /* function address: shoot gun creator */
    SUB_ATTACK_ANIM     = 0x1DB,
    EQUIP_FLAGS         = 0x1C0,  /* flag word (OrFlags1C0 / Clear1c0 / TestFlags1C0) */
    ITEM_PHOTON_MIX     = 0x1D0,  /* f32 blend factor between two photon colours */
    ITEM_NODE_S16       = 0x1D4,  /* s16 copied to GAME_ITEM_S16 while drawn */
    ITEMEQUIP_ATTACH_NODE = 0x1D6, /* s16 model node index used as attach point */
    WEAPON_SPECIAL_BYTE = 0x1DA,  /* u8: low 6 bits = special id */
    ITEM_HOLD_MODE      = 0x1DC,
    ITEM_MOTION_FRAME   = 0x1E0,  /* f32 motion frame */
    ITEM_PARAM_1EC      = 0x1EC,  /* f32 */
    ITEM_PHOTON_ID      = 0x1F0,  /* s16 photon colour index, -1 = default */
    ITEM_CB_1F4         = 0x1F4,
    ITEM_CB_1FC         = 0x1FC,  /* function pointers */
};
enum {
    PMTSUB_TECH         = 0x26,
    PMTSUB_FLAGS        = 0x27,   /* bit 1 = sub flag 0x20, bit 2 = 0x40000, bit 4 = 0x80000 */
};
/* Collision part records (enemy + 0xA4 -> record; record + 0x18 = flags). */
enum {
    ENEMY_HALF_28       = 0x28,   /* s16: equal values mean the same team (collision test) */
    ENEMY_YAW           = 0x60,   /* yaw (16-bit angle units) */
    ENEMY_PART_REC      = 0xA4,
    ENEMY_PART_NEXT     = 0xA8,
    PART_FLAGS          = 0x18,
};
#define PART_STATIC_FLAGS   0x01200000u   /* set after a push-out against a static object */
#define PART_HIT_ENEMY      0x00100000u   /* set when a collision with another object was found */
#define PART_PUSHED_ENEMY   0x00800000u   /* set after a push-out against another object */
/* Collision body copies in CollideWith: {part list, next, Vec3 position, f32} of 0x18 bytes. */
enum {
    STK_SAVED_F31       = 0x78,
    STK_BODY_SELF       = 0x50,
    STK_BODY_OTHER      = 0x38,
    STK_PROBE_OTHER     = 8,
    STK_PROBE_SELF      = 0x20,
    BODY_NEXT           = 4,
    BODY_POSITION       = 8,
    BODY_FIELD_14       = 0x14,
};
/* Stored item record handed to RestoreEquippedItem: +4 flags, +8 item reference. */
enum {
    STORED_FLAGS        = 4,
    STORED_REF          = 8,
};
#define STORED_EQUIPPED     8
/* Stack slots of port_TObjCMMainMenu_DrawMenuItems (per pass). */
enum {
    MENU_STK_SCALE = 0x18, MENU_STK_ONE = 0x1C, MENU_STK_POS = 0x20, MENU_STK_ROW_Y = 0x24,
    MENU_STK_P2_X = 0x10, MENU_STK_P2_Y = 0x14,
    MENU_STK_P3_X = 8, MENU_STK_P3_Y = 0xC,
};
#define MENU_ENTRY_ID_BASE 0x8Fu  /* entry id + this = the table index the stride-20 table / menu-adjust call take */
/* CM main menu object (TObjCMMainMenu, same names as obj_cmmain_menu.c). */
enum {
    CMM_RECORD           = 0x1C,
    CMM_ENTRIES          = 0x24,   /* -> s32[count] entry ids */
    CMM_ENTRY_COUNT          = 0x28,
    CMM_SELECTED       = 0x2C,
    CMM_FRAME          = 0x34,
    CMMENU_REVEAL       = 0x38,   /* f32 */
    CMMENU_REVEAL_MAX   = 0x3C,   /* f32 */
    CMMKDATA_SCALE      = 0x38,   /* f32 in TObjCMAutoMkData */
};
/* TCardAeFrameAnim. */
enum {
    AE_PLAYER           = 0x1C,   /* offset of the AE player inside an anim object */
    AEANIM_CLIP_A       = 0x20,   /* anim objects */
    AEANIM_CLIP_B       = 0x24,
    AEANIM_CLIP_C       = 0x28,
    AEANIM_CLIP_D       = 0x2C,
    AEANIM_CLIP_E       = 0x30,
    AEANIM_CLIP_F       = 0x34,
    AEANIM_STATE        = 0x40,   /* 0 waiting for the press, 1 playing */
    AEANIM_COUNTDOWN    = 0x44,
    AEANIM_FRAME        = 0x48,
    AEANIM_SKIP         = 0x4C,   /* set once the animation was skipped / confirmed */
    AEANIM_TAIL_DONE    = 0x50,
    AEANIM_FADE         = 0x54,   /* UiFade object */
    AEANIM_SOUND        = 0x58,   /* sound object */
};
/* CardMount state machine object. */
enum {
    CARDMOUNT_STATE     = 0x1C,   /* 0-12 slot A, 13-25 slot B */
    CARDMOUNT_MODE      = 0x20,
};
/* TCheckMemoryCard. */
enum {
    MEMCHK_MODE         = 0x1C,   /* non-zero: open by name, zero: open the save file */
    MEMCHK_RETRY        = 0x24,   /* retry counter of the close step */
    MEMCHK_RESULT       = 0x28,   /* result flags of the last check */
    MEMCHK_CHECKED      = 0x2C,   /* 1 once the system file was read */
    MEMCHK_KEEP_WINDOWS = 0x30,
    MEMCHK_CARD_PRESENT = 0x40,
    MEMCHK_RES_NO_CARD  = 1,
    MEMCHK_RES_BUSY     = 2,
    MEMCHK_RES_MOUNT    = 4,
    MEMCHK_RES_CHECK    = 8,
    MEMCHK_RES_OPEN     = 0x10,
};
/* TCardModTex: draw queue and its entries. */
enum {
    CMT_FLAG            = 0x11C,
    CMT_QUEUE           = 0x124,  /* -> entry pointers */
    CMT_COUNT           = 0x128,
    ENTRY_DATA          = 0,      /* text / object */
    ENTRY_SCISSOR       = 4,
    ENTRY_X             = 8,
    ENTRY_Y             = 0xC,
    ENTRY_KEY           = 0x10,   /* f32 sort key (also the draw parameter) */
    ENTRY_ARG           = 0x14,
    ENTRY_OTHER         = 0x18,
    ENTRY_ARG2          = 0x1C,
    ENTRY_KIND          = 0x20,   /* < 0: text */
    ENTRY_SCALE_X       = 0x24,
    ENTRY_SCALE_Y       = 0x28,
    SCISSOR_TOP         = 4,      /* scissor rectangle: u32 left (+0), top, width, height */
    SCISSOR_WIDTH       = 8,
    SCISSOR_HEIGHT      = 0xC,
    STK_SPRITE_ARG_9    = 8,      /* stack arguments 9..11 of TCardModTex_DrawCardSprite */
    STK_SPRITE_ARG_10   = 0xC,
    STK_SPRITE_ARG_11   = 0x10,
    STK_SCISSOR_X       = 0x24,
    STK_SCISSOR_Y       = 0x20,
    STK_SCISSOR_W       = 0x1C,
    STK_SCISSOR_H       = 0x18,
};
/* Card database load. */
enum {
    CARDREC_CLASS       = 0x93,   /* s8 class of a card record */
    STK_FILE_ENTRY      = 8,      /* TFileEntry object on the stack */
    FILEENT_BUFFER      = 0x1C,
    FILEENT_SIZE        = 0x20,
};
/* Card count block written by CardCount_AddAndDateTime. */
enum {
    CARDSAVE_COUNTS     = 0xAF4,  /* s16[128] per-card counts, relative to the deck table entry */
    DECK_ENTRY_STRIDE   = 0x70,
    DECK_ENTRY_NAME     = 4,      /* u32 text index of the deck name (entry + 4) */
    DECK_NAME_TO_PAYLOAD = 0xC,   /* payload bytes follow at DECK_ENTRY_NAME + 0xC */
    OUT_ENTRIES         = 0x12E0, /* first deck entry copy in the block */
    OUT_ENTRY_STRIDE    = 0x84,
    OUT_NAME_LEN        = 0x14,
    OUT_PAYLOAD         = 0x14,
    OUT_PAYLOAD_LEN     = 0x64,
    OUT_INDEX           = 0x78,
    OUT_DATETIME        = 0x7C,
    DECK_MAX_ENTRIES    = 0x19,
};
#define PLAYER_MOTION_BIT_1 1
#define PLAYER_MOTION_BIT_2 2

/** 80032750 PSO3_SysInit_FrameCopyTex_Term (10 instructions). Clears the screen capture flags (so no capture stays pending), then releases the frame-copy texture. */
void port_SysInit_FrameCopyTex_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* no capture pending any more */
    g_w8(ctx, G_GAME_SCREEN_CAPTURE_FLAGS, 0);
    /* give the frame-copy texture back */
    guest_call(ctx, PSO3_Nj_ReleaseTexture_Thunk7);
    port_frame_leave(ctx, 0x10);
}

/** 8004D490 PSO3_TGStream_gsSctLoadFile_Thunk (9 instructions). Stores the stream pointer in the small-data global, then runs gsSctLoadFile on it (the original is a thunk, so the global is set first). */
void port_TGStream_gsSctLoadFile_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* remember the stream, then load its file */
    g_w32(ctx, GSCT_STREAM_PTR, self);
    guest_call(ctx, PSO3_TGStream_gsSctLoadFile, self);
    port_frame_leave(ctx, 0x10);
}

/* One mag stat: value = signed level (int-to-float via the 0x43300000 bias double at 0x803EA3C8), scaled by the float at
 * `scale`, truncated, added to the s16 at `dst`. `tmp` is the stack slot of the bias double, tmp + 8 the fctiwz slot. */

/* Field offsets of TItem (a floor / equipped item object). */
enum {
    TITEM_POS           = 0x38,   /* Vec3 position (copied from the owning player while equipped) */
    ITEM_ID             = 0xD8,   /* item id (starts as the record word at rec + 0xC, assigned by TItem_AssignItemId) */
    ITEM_FLAGS          = 0xDC,   /* flag word */
    ITEM_NODE_HOOK_FN   = 0xE0,   /* per-node hook for the node-tree draw (0 = none) */
    TITEM_FLOOR_ID      = 0xE4,   /* u16 floor id (0xFFFF = none) */
    ITEM_TEXT_VALUE     = 0xE8,   /* s16 combined text value */
    FLOORITEM_BOX_COLOR = 0xEA,   /* s8 index into the constant-material table of the wrapped box */
    TITEM_REC_BYTE0     = 0xEC,   /* record bytes rec + 0 .. rec + 2 */
    TITEM_REC_BYTE1     = 0xED,
    TITEM_REC_BYTE2     = 0xEE,
    ITEM_OWNER          = 0xF0,   /* u32 TObjPlayer that carries the item (0 = none) */
    ITEM_VT_DESTROY     = 0x74,   /* vtable slot: called when the item is used up / picked up */
    ITEM_VT_GET_COUNT   = 0x90,   /* vtable slot: stack count */
    /* TItemEquipBase vtable slots (named after the implementations in TItemEquipSub / TItemProArmor / TItemWeaponBase) */
    ITEM_VT_SET_EQUIP_SLOT = 0x4C, /* (self, kind): set the equip slot kind (ctors pass 1 / 2 / 6) */
    ITEM_VT_APPLY_STATS = 0x58,   /* (self, 1): apply the item's stats (TItemEquipBase_ApplyStats) */
    ITEM_VT_GET_RECORD_INDEX = 0xAC, /* returns the record index byte for subtypes >= 0xAA; called when equipping a sub item */
    ITEM_VT_ON_EQUIP    = 0xB0,   /* equip handler (TItemEquipSub_OnEquip / TItemProArmor_OnEquipSpawnEffects) */
    ITEM_VT_LOAD_EFFECT = 0xB8,   /* load the effect and model (TItemEquipSub_LoadEffectAndModel) */
    ITEM_VT_APPLY_BONUS = 0xC0,   /* apply the owner bonus (TItemWeaponBase_ApplyOwnerWeaponStats / ProArmor ApplyTechBonus) */
    /* TItemDualTrail vtable slots (nops in TItemWeaponBase) */
    DUAL_VT_UPDATE      = 0xD4,   /* per-frame update (normal) */
    DUAL_VT_UPDATE_HELD = 0xD8,   /* per-frame update of a held weapon outside a battle stage */
    DUAL_VT_UPDATE_EXTRA = 0xE0,  /* extra virtual update before the glow fade */
    DUAL_VT_ON_TRAIL_FLAG = 0xF0, /* called when the owner's trail object has flag 0x10 */
    /* TItem object (floor item) */
    TITEM_FIELD_98      = 0x98,   /* u32 set to 4 by the ctor */
    TITEM_VOLUME        = 0xAC,   /* embedded 0x2C-byte collision volume, registered with UseSharedVolume */
    TITEM_FIELD_E6      = 0xE6,   /* u16 cleared by the ctor */
    ITEM_NODE_TREE      = 0xF4,   /* Ninja object (node tree) */
    ITEM_BONE_CAPTURE   = 0xF8,   /* bone-capture argument 1 (pointer) */
    ITEM_BONE_CAPTURE_ID = 0xFC,  /* bone-capture argument 2 (s16) */
};
#define TITEM_FLOOR_MODEL_TABLE G_TITEM_FLOOR_MODEL_TABLE   /* u8[5]: floor model kind by clamped item kind 0..4 */

/** 8005E444 PSO3_TItem_Update (71 instructions). Dispatches on the equip state: floor tick, held by a player, or following the owner. */
void port_TItem_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const s32 state = (s8)guest_call(ctx, PSO3_TItem_GetEquipState_8005BC60, self);
    /* state 0 = lying on the floor, 1 = held by a player, 2 = following its owner */
    if (state == 0) {
        guest_call(ctx, PSO3_TItem_FloorTick, self);
    } else if (state == 1) {
        const u32 slot = guest_call(ctx, PSO3_TItem_GetOwnerSlot, self);
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot & 0xFFFF);
        g_w32(ctx, self + ITEM_OWNER, player);
        if (g_u32(ctx, self + ITEM_OWNER) != 0) {
            guest_call(ctx, PSO3_TItem_UpdatePendingFlag, self);
            guest_call(ctx, q59_g3_method(ctx, self, 0x38), self);
            guest_call(ctx, q59_g3_method(ctx, self, 0x3C), self);
        }
    } else if (state == 2) {
        const u32 slot = guest_call(ctx, PSO3_TItem_GetOwnerSlot, self);
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot & 0xFFFF);
        g_w32(ctx, self + ITEM_OWNER, player);
        const u32 owner = g_u32(ctx, self + ITEM_OWNER);
        ctx->gpr[4] = owner;
        if (owner != 0) {
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + TITEM_POS, owner + TITEM_POS);
            guest_call(ctx, PSO3_TItem_UpdatePendingFlag, self);
            guest_call(ctx, q59_g3_method(ctx, self, 0x38), self);
            guest_call(ctx, q59_g3_method(ctx, self, 0x40), self);
            const u32 d8 = guest_call(ctx, PSO3_TItem_Get_D8_8003BD0C, self);
            guest_call(ctx, PSO3_Array_PushSelf, d8);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8005E5D4 PSO3_TItem_Ctor (100 instructions). Builds a floor item object: base ctor, vtable, record fields, model kind, equip state, id list insert. */
void port_TItem_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], rec = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    ctx->gpr[30] = rec;
    guest_call(ctx, PSO3_TObjFieldBase_Ctor, self, arg4, rec);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItem);
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TITEM));
    g_w32(ctx, self + ITEM_BONE_CAPTURE, 0);
    g_w32(ctx, self + ITEM_BONE_CAPTURE_ID, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_TObjFieldBase_OrFlags30, self, 0x80000000u);
    guest_call(ctx, PSO3_Struct2c_CopyMixed, self + TITEM_VOLUME, G_TITEM_VOLUME_DEFAULT /* lis -0x7fc1; addi -0x6018 */);
    guest_call(ctx, PSO3_TItem_SetU32To4, self + TITEM_FIELD_98);
    guest_call(ctx, PSO3_TObjFieldBase_UseSharedVolume, self, self + TITEM_VOLUME);
    g_w16(ctx, self + TITEM_FLOOR_ID, 0xFFFF);
    g_w32(ctx, self + ITEM_ID, g_u32(ctx, rec + 0xC));
    g_w32(ctx, self + ITEM_FLAGS, 0);
    g_w16(ctx, self + TITEM_FIELD_E6, 0);
    g_w32(ctx, self + ITEM_NODE_HOOK_FN, 0);
    g_w8(ctx, self + TITEM_REC_BYTE0, g_u8(ctx, rec));
    g_w8(ctx, self + TITEM_REC_BYTE1, g_u8(ctx, rec + 1));
    g_w8(ctx, self + TITEM_REC_BYTE2, g_u8(ctx, rec + 2));
    g_w32(ctx, self + ITEM_OWNER, 0);
    g_w32(ctx, self + ITEM_NODE_TREE, 0);
    g_w16(ctx, self + ITEM_TEXT_VALUE, 0);
    guest_call(ctx, PSO3_TItem_InitFlagsFromRecord, self, rec);
    g_w8(ctx, self + FLOORITEM_BOX_COLOR, guest_call(ctx, PSO3_Record_GetNibbleFlag, rec));
    if (guest_call(ctx, PSO3_Item_IsKindAtLeast9, rec) != 0) {
        guest_call(ctx, PSO3_TItem_SetFloorModelKind, self, 4);
    } else {
        const u32 kind = guest_call(ctx, PSO3_TItem_GetKind, self) & 0xFF;
        const u32 clamped = guest_call(ctx, PSO3_ClampInt, kind, 0, 4);
        const u32 model = g_u8(ctx, TITEM_FLOOR_MODEL_TABLE /* lis -0x7fc1; addi -0x5fec */ + clamped);
        guest_call(ctx, PSO3_TItem_SetFloorModelKind, self, model);
    }
    const u32 flag = g_u32(ctx, SMALL_DATA(-0x5B10));
    if (flag != 0) {
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + 0x1C);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, flag);
        guest_call(ctx, PSO3_TItem_SetFloorId, self, 0xFFFF);
        guest_call(ctx, PSO3_TItem_SetEquipState, self, 0);
    } else {
        guest_call(ctx, PSO3_TItem_SetEquipState, self, 3);
    }
    guest_call(ctx, PSO3_TItem_AssignItemId, self);
    guest_call(ctx, PSO3_TItem_InsertIntoIdList, self);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* LogoAreaLight fields (named in readability round 3). */
enum {
    LOGOLIGHT_RAMP_START = 0x20,   /* f32 read as the armor effect ramp start */
    LOGOLIGHT_RAMP_END = 0x1C,   /* f32 read as the armor effect ramp end */
};

/** 80063498 PSO3_TItemEffArmor_Ctor (81 instructions). Builds the armor effect object (position/scale floats, particle flag) and spawns a follow effect.
 * f1 / f2 (floats) and the owner player are the arguments; the ramp fields hold (1.0 - start) / 14.5 as the per-step increment. */
void port_TItemEffArmor_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4];
    const f64 saved_f30 = ctx->fpr[30], saved_p30 = ctx->ps1[30];
    const f64 saved_f31 = ctx->fpr[31], saved_p31 = ctx->ps1[31];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* keep the float arguments (f1, f2) and the owner in callee-saved registers */
    ctx->fpr[30] = ctx->fpr[1];
    ctx->gpr[31] = owner;
    ctx->fpr[31] = ctx->fpr[2];
    ctx->gpr[30] = self;
    /* base object, vtable and the starting floats */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, G_GAME_OBJ_ROOT_C));
    set_fpr(ctx, 0, g_f32(ctx, F32_0_0_7440));
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemEffArmor);
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TITEMEFFARMOR));
    write_f32(ctx, self + EFFARMOR_FIELD_24, ctx->fpr[0]);
    /* look up the model entry and its motion */
    guest_call(ctx, PSO3_BinModel_GetEntryWithMotion, self + EFFARMOR_MODEL, self + EFFARMOR_MODEL_C, self + EFFARMOR_MODEL_B);
    write_f32(ctx, self + EFFARMOR_ARG_F1, ctx->fpr[30]);
    set_fpr(ctx, 2, g_f32(ctx, F32_1_0_744C));
    write_f32(ctx, self + EFFARMOR_ARG_F2, ctx->fpr[31]);
    set_fpr(ctx, 0, g_f32(ctx, F32_RAMP_LENGTH));
    g_w32(ctx, self + EFFARMOR_OWNER, owner);
    g_w32(ctx, self + EFFARMOR_STATE, 0);
    /* ramp range from the logo area light table; the step is (1.0 - start) / 14.5 */
    const u32 light_table = G_LOGO_AREA_LIGHT; /* lis -0x7fbc; addi 0x68e8 */
    set_fpr(ctx, 1, g_f32(ctx, light_table + LOGOLIGHT_RAMP_START));
    write_f32(ctx, self + EFFARMOR_RAMP_START, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, light_table + LOGOLIGHT_RAMP_END));
    write_f32(ctx, self + EFFARMOR_RAMP_END, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + EFFARMOR_RAMP_START));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[1]));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] / ctx->fpr[0]));
    write_f32(ctx, self + EFFARMOR_RAMP_STEP, ctx->fpr[0]);
    /* particle attached to the owner, its id is kept in the object */
    const u32 owner_obj = g_u32(ctx, self + EFFARMOR_OWNER);
    ctx->gpr[3] = guest_call(ctx, PSO3_Particle_CreateFlag0, owner_obj + OBJ_POSITION, 0x1BA);
    g_w32(ctx, self + EFFARMOR_PARTICLE, ctx->gpr[3]);
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, self + EFFARMOR_COLOUR, EFFARMOR_COLOUR_DATA /* lis -0x7fc1; addi -0x5e40 */);
    /* copy the follow offset vector to the stack */
    const u32 offset_src = EFFARMOR_OFFSET_DATA; /* lis -0x7fc1; addi -0x5e20 */
    const u32 w0 = g_u32(ctx, offset_src), w1 = g_u32(ctx, offset_src + 4), w2 = g_u32(ctx, offset_src + 8);
    g_w32(ctx, sp + STK_FOLLOW_OFFSET, w0);
    g_w32(ctx, sp + STK_FOLLOW_OFFSET + 4, w1);
    g_w32(ctx, sp + STK_FOLLOW_OFFSET + 8, w2);
    const u32 follow_effect = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x64);
    /* spawn the follow effect on the owner (size 0x64) */
    if (follow_effect != 0) {
        set_fpr(ctx, 1, g_f32(ctx, F32_0_2));
        guest_call(ctx, PSO3_TTecFollowEffect_Ctor, follow_effect, EFFARMOR_COLOUR_DATA, sp + STK_FOLLOW_OFFSET, 0x3A, owner, g_u32(ctx, G_GAME_OBJ_ROOT_C));
    }
    /* the constructor returns the object; restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->fpr[30] = saved_f30; ctx->ps1[30] = saved_p30;
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_p31;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 800635DC PSO3_ItemEffArmor_Spawn (60 instructions). For a player slot: measures the distance between two player points and spawns the armor effect (scale = 1.2 * distance / 20, size taken from the equip object), then plays a sound. */
void port_ItemEffArmor_Spawn(CPUState* ctx) {
    const u32 slot_arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31], saved_p31 = ctx->ps1[31];
    const double saved_f30 = ctx->fpr[30], saved_p30 = ctx->ps1[30];
    const u32 sp = port_frame_enter(ctx, 0x50);
    /* the player of the slot; nothing happens without one */
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot_arg & 0xFFFF);
    ctx->gpr[31] = player;
    if (player != 0) {
        /* player equip object: its float at +0x10 is the second effect argument */
        const u32 player_equip = guest_call(ctx, PSO3_ItemEquip_Get2B0, player);
        if (player_equip != 0) {
            /* distance between two body points (0x28 and 0x1B) of the player */
            set_fpr(ctx, 31, g_f32(ctx, player_equip + 0x10));
            guest_call(ctx, q59_g3_method(ctx, player, VT_GET_POS), player, 0x28, sp + STK_POINT_A);
            guest_call(ctx, q59_g3_method(ctx, player, VT_GET_POS), player, 0x1B, sp + STK_POINT_B);
            guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, sp + STK_POINT_A, sp + STK_POINT_B);
            /* f30 = 1.2 * distance / 20: the effect scale */
            set_fpr(ctx, 2, g_f32(ctx, F32_ARMOR_DIST_DIV));
            set_fpr(ctx, 0, g_f32(ctx, F32_ARMOR_SCALE_MUL));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] / ctx->fpr[2]));
            set_fpr(ctx, 30, (float)(ctx->fpr[0] * ctx->fpr[1]));
            /* allocate and construct the armor effect object */
            const u32 effect_mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x7C);
            if (effect_mem != 0) {
                set_fpr(ctx, 1, ctx->fpr[30]);
                set_fpr(ctx, 2, ctx->fpr[31]);
                guest_call(ctx, PSO3_TItemEffArmor_Ctor, effect_mem, player);
            }
            /* equip sound at the player position */
            guest_call(ctx, PSO3_SE_Play_80130608, SE_ITEM_EQUIP /* lis 0x4001; addi -0x61f6 */, player + OBJ_POSITION, 0, 0);
        } else ctx->gpr[3] = 0;
    }
    q59_g3_restore_fpr(ctx, 31, saved_f31, saved_p31);
    q59_g3_restore_fpr(ctx, 30, saved_f30, saved_p30);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/* TItemEquipBase fields (named in readability round 3). */
enum {
    OWNERTOT_EXTRA = 0x1C,   /* u32 in owner's +0x31C totals record; gets item EQUIP_BONUS_EXTRA */
    OWNERTOT_BONUS_5 = 0xA,   /* s16 6th short of owner's totals record; gets item bonus rec +0xA */
};

/** 8006674C PSO3_TItemEquipBase_ApplyStats (146 instructions). Applies equip effects of the item to its owner: stat adds, growth subtractions, clamps, then two virtual calls.
 * refresh_owner (arg 4) selects whether the owner is clamped and notified at the end. */
void port_TItemEquipBase_ApplyStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3], refresh_owner = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    ctx->gpr[30] = refresh_owner;
    if (g_u32(ctx, self + ITEM_OWNER) == 0) goto done;
    /* nothing to do without an owner; otherwise build the item record and let it add its effects by class */
    guest_call(ctx, PSO3_TItem_BuildItemRecord, self, sp + STK_ITEM_RECORD);
    guest_call(ctx, PSO3_Item_ApplyEquipEffectsByClass, sp + STK_ITEM_RECORD, g_u32(ctx, self + ITEM_OWNER), self + EQUIP_STAT_REC, self + EQUIP_BONUS_REC, self + EQUIP_STAT_DELTA, self + EQUIP_VITAL_A);
    {
        /* add the item's stat deltas (three halves) to the owner's stat object */
        const u32 base_stats = guest_call(ctx, PSO3_TItemEquipBase_GetField318, g_u32(ctx, self + ITEM_OWNER));
        ctx->gpr[29] = base_stats;
        if (base_stats != 0) {
            u32 delta = guest_call(ctx, PSO3_Object_GetSignedHalf0G, self + EQUIP_STAT_REC);
            guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt0, base_stats, delta);
            delta = guest_call(ctx, PSO3_Object_GetSignedHalf2F, self + EQUIP_STAT_REC);
            guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt2, base_stats, delta);
            delta = guest_call(ctx, PSO3_Object_GetSignedHalf4D, self + EQUIP_STAT_REC);
            guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt4, base_stats, delta);
        }
    }
    {
        /* add the bonus record to the owner's totals */
        const u32 totals = guest_call(ctx, PSO3_TItemEquipBase_GetField31C, g_u32(ctx, self + ITEM_OWNER));
        if (totals != 0) {
            g_w16(ctx, totals, (u16)(g_s16(ctx, totals) + g_s16(ctx, self + EQUIP_BONUS_REC)));
            g_w32(ctx, totals + OWNERTOT_EXTRA, g_u32(ctx, totals + OWNERTOT_EXTRA) + g_u32(ctx, self + EQUIP_BONUS_EXTRA));
            g_w16(ctx, totals + 2, (u16)(g_s16(ctx, totals + 2) + g_s16(ctx, self + EQUIP_BONUS_REC + 2)));
            g_w16(ctx, totals + 4, (u16)(g_s16(ctx, totals + 4) + g_s16(ctx, self + EQUIP_BONUS_REC + 4)));
            g_w16(ctx, totals + 6, (u16)(g_s16(ctx, totals + 6) + g_s16(ctx, self + EQUIP_BONUS_REC + 6)));
            g_w16(ctx, totals + 8, (u16)(g_s16(ctx, totals + 8) + g_s16(ctx, self + EQUIP_BONUS_REC + 8)));
            g_w16(ctx, totals + OWNERTOT_BONUS_5, (u16)(g_s16(ctx, totals + OWNERTOT_BONUS_5) + g_s16(ctx, self + EQUIP_BONUS_REC + 0xA)));
        }
    }
    /* subtract the growth the owner already has from each of the 7 stat deltas */
    if (guest_call(ctx, PSO3_ItemEquip_Get2B0, g_u32(ctx, self + ITEM_OWNER)) != 0) {
        static const u32 grow[7] = { PSO3_Player_GrowATP, PSO3_Player_GrowMST, PSO3_Player_GrowEVP, PSO3_Player_GrowHP, PSO3_Player_GrowDFP, PSO3_Player_GrowATA, PSO3_Player_GrowLCK };
        for (u32 i = 0; i < 7; i++) {  /* ATP MST EVP HP DFP ATA LCK at +0x100.. step 2 */
            const u32 field = self + EQUIP_STAT_DELTA + i * 2;
            const u32 grown_amount = guest_call(ctx, grow[i], g_u32(ctx, self + ITEM_OWNER), (u32)(s32)g_s16(ctx, field));
            guest_call(ctx, PSO3_TItemEquipBase_SubtractIfPositive, self, field, grown_amount);
        }
    }
    /* clamp the owner's two vital values, then notify the item and the owner */
    if ((s32)refresh_owner != 0) {
        guest_call(ctx, PSO3_Object_AddClamp2bc, g_u32(ctx, self + ITEM_OWNER), (u32)(s32)g_s16(ctx, self + EQUIP_VITAL_A));
        guest_call(ctx, PSO3_Object_AddClamp2be, g_u32(ctx, self + ITEM_OWNER), (u32)(s32)g_s16(ctx, self + EQUIP_VITAL_B));
        {
            const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_APPLY_BONUS);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, self);
        }
        {
            const u32 owner = g_u32(ctx, self + ITEM_OWNER);
            const u32 method = g_u32(ctx, g_u32(ctx, owner + OBJ_VTABLE) + 0x124);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, owner);
        }
    }
done:
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 800669C4 PSO3_TItemEquipBase_Equip (52 instructions). If the item has an owner: update pending flag, set equip state 2, flag 8, vcall, party/sub-scene bit handling, apply pending effects, vcall. */
void port_TItemEquipBase_Equip(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* only an item with an owner can be equipped */
    if (g_u32(ctx, self + ITEM_OWNER) != 0) {
        guest_call(ctx, PSO3_TItem_UpdatePendingFlag, self);
        /* equip state 2 = following its owner; flag 8; first virtual call */
        guest_call(ctx, PSO3_TItem_SetEquipState, self, 2);
        guest_call(ctx, PSO3_TItem_OrFlagsDC, self, 8);
        u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_APPLY_STATS);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, 1);
        /* outside sub scenes 0 and 0xF, set the equipped bit once and call the virtual +0xB8 */
        if ((s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) != 0xF) {
            if ((s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) != 0) {
                if ((s32)guest_call(ctx, PSO3_Bits32_Test_8001968C, self + EQUIP_STATE_BITS, 1) == 0) {
                    guest_call(ctx, PSO3_Bits32_Set, self + EQUIP_STATE_BITS, 1);
                    method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_LOAD_EFFECT);
                    ctx->gpr[12] = method; ctx->ctr = method;
                    guest_call(ctx, method, self);
                }
            }
        }
        /* apply the pending effects, then the last virtual call (+0xB0) */
        guest_call(ctx, PSO3_TItemEquipBase_ApplyPendingEffects, self);
        method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_ON_EQUIP);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80066D60 PSO3_TItemProShield_ApplyNearbyBonus (101 instructions). For shield items kind 1/2 with id 0x53..0x82: bonus = nearby count * table[(id-0x53)%8], applied by a jump table to different stat fields. */
void port_TItemProShield_ApplyNearbyBonus(CPUState* ctx) {
    const u32 self = ctx->gpr[3], player = ctx->gpr[4], stat_block = ctx->gpr[5], bonus_block = ctx->gpr[6], extra_rec = ctx->gpr[7];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[28] = self; ctx->gpr[29] = stat_block; ctx->gpr[30] = bonus_block; ctx->gpr[31] = extra_rec;
    const u32 item_id = g_u8(ctx, self + ITEMREC_ID);
    /* only shields (armor kind 1, sub kind 2) with id 0x53..0x82 get a bonus */
    if (g_u8(ctx, self + ITEMREC_KIND) == ITEM_KIND_ARMOR && g_u8(ctx, self + ITEMREC_SUBKIND) == ITEMSUB_SHIELD && item_id >= SHIELD_ID_FIRST && item_id <= SHIELD_ID_LAST) {
        const u32 player_id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, player);
        /* how many equal shields are nearby */
        const u32 count = guest_call(ctx, PSO3_TItemProShield_CountNearbySameEquip, player_id, self);
        const u32 bonus_table = SHIELD_BONUS_TABLE; /* lis -0x7fc1; addi -0x5c4c */
        const u32 w0 = g_u32(ctx, bonus_table), w1 = g_u32(ctx, bonus_table + 4), w2 = g_u32(ctx, bonus_table + 8), w3 = g_u32(ctx, bonus_table + 0xC);
        const u32 index = item_id - SHIELD_ID_FIRST;
        g_w32(ctx, sp + STK_BONUS_TABLE, w0);
        g_w32(ctx, sp + STK_BONUS_TABLE + 4, w1);
        g_w32(ctx, sp + STK_BONUS_TABLE + 8, w2);
        g_w32(ctx, sp + STK_BONUS_TABLE + 0xC, w3);
        /* bonus = count * table[(id - 0x53) % 8]; the kind selects which stat gets it */
        const u32 bonus_kind = index & 7;                       /* signed index % 8, index is never negative here */
        const s32 per_unit = g_s16(ctx, sp + STK_BONUS_TABLE + ((bonus_kind << 1) & 0x1FE));
        const s32 bonus = (s16)(count * (u32)per_unit);
        ctx->gpr[28] = (u32)bonus;
        ctx->gpr[3] = SHIELD_BONUS_JUMP_TABLE;                     /* lis -0x7fbc; addi -0x1668 (jump table base) */
        /* kind 0: nothing; 1..7: add the bonus to the stat(s) of that kind */
        switch (bonus_kind & 0xFF) {
        case 1: guest_call(ctx, PSO3_Object_Add1c, bonus_block, (u32)bonus); break;
        case 2: guest_call(ctx, PSO3_Object_AddHalf0, bonus_block, (u32)bonus); break;
        case 3: g_w16(ctx, extra_rec + 0xC, (u16)(g_s16(ctx, extra_rec + 0xC) + bonus)); break;
        case 4: guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt4, stat_block, (u32)bonus); break;
        case 5:
            guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt0, stat_block, (u32)bonus);
            guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt2, stat_block, (u32)bonus);
            break;
        case 6: g_w16(ctx, extra_rec + 2, (u16)(g_s16(ctx, extra_rec + 2) + bonus)); break;
        case 7:
            guest_call(ctx, PSO3_Object_AddHalf2B, bonus_block, (u32)bonus);
            guest_call(ctx, PSO3_Object_AddHalf4, bonus_block, (u32)bonus);
            guest_call(ctx, PSO3_Object_AddHalf6, bonus_block, (u32)bonus);
            guest_call(ctx, PSO3_Object_AddHalfA, bonus_block, (u32)bonus);
            guest_call(ctx, PSO3_Object_AddHalf8, bonus_block, (u32)bonus);
            break;
        default: break;                                /* case 0: nothing */
        }
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 80067214 PSO3_ItemMag_GetStatLevels (104 instructions). Unpacks a mag's stats into a local record and, when an output
 * s16 array is given, adds the scaled Pow/Dex/Def/Mind levels to out[0], out[5], out[4], out[1]. */
void port_ItemMag_GetStatLevels(CPUState* ctx) {
    const u32 self = ctx->gpr[3], out = ctx->gpr[7];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    ctx->gpr[30] = self;
    ctx->gpr[31] = out;
    /* unpack the mag's stats into a local record */
    guest_call(ctx, PSO3_Record_InitDefaults28, sp + STK_MAG_STATS);
    guest_call(ctx, PSO3_ItemMag_UnpackStats, self, sp + STK_MAG_STATS);
    /* add each scaled level to its slot of the output: Pow -> out[0], Dex (x10) -> out[5], Def -> out[4], Mind -> out[1] */
    if (out) {
        s32 level = (s16)guest_call(ctx, PSO3_MagStats_GetPowLevel, sp + STK_MAG_STATS);
        q59_g1_mag_stat(ctx, sp + STK_TMP_POW, level, MAG_STAT_SCALES /* lis -0x7fc1; -0x5c5c */, out);
        level = (s16)guest_call(ctx, PSO3_MagStats_GetDexLevel, sp + STK_MAG_STATS);
        q59_g1_mag_stat(ctx, sp + STK_TMP_DEX, level * 10, MAG_STAT_SCALES + 4, out + 0xA);
        level = (s16)guest_call(ctx, PSO3_MagStats_GetDefLevel, sp + STK_MAG_STATS);
        q59_g1_mag_stat(ctx, sp + STK_TMP_DEF, level, MAG_STAT_SCALES + 8, out + 8);
        level = (s16)guest_call(ctx, PSO3_MagStats_GetMindLevel, sp + STK_MAG_STATS);
        q59_g1_mag_stat(ctx, sp + STK_TMP_MIND, level, MAG_STAT_SCALES + 0xC, out + 2);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/** 80067860 PSO3_TItemEquipBase_ApplyStatBoostFromPMT (94 instructions). Scales PMT stat ranges by the mag/equip factor, adds them to the stat object, adds per-slot bonuses and the PMT +0x14 value to the optional output. */
void port_TItemEquipBase_ApplyStatBoostFromPMT(CPUState* ctx) {
    const u32 item = ctx->gpr[3], arg4 = ctx->gpr[4], stat_block = ctx->gpr[5], arg6 = ctx->gpr[6], bonus_out = ctx->gpr[7];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f30 = ctx->fpr[30], saved_f31 = ctx->fpr[31];
    const double saved_p30 = (float)ctx->ps1[30], saved_p31 = (float)ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    ctx->gpr[28] = item; ctx->gpr[26] = arg4; ctx->gpr[29] = stat_block; ctx->gpr[30] = bonus_out;
    guest_call(ctx, PSO3_Item_ReadMagAndEquipFields, item, arg4, stat_block, arg6, bonus_out);
    /* f30 / f31 = the two scale factors returned by the mag / equip readers */
    ctx->fpr[30] = ctx->fpr[1];
    guest_call(ctx, PSO3_Clock_GetDayIndex_Thunk, item, arg4);
    ctx->fpr[31] = ctx->fpr[1];
    /* the PMT entry of the item */
    const u32 entry = guest_call(ctx, PSO3_ItemPMT_GetEntry, item);
    ctx->gpr[31] = entry;
    if (entry != 0) {
        if (stat_block != 0) {
            /* stat range of the entry, widened by the item level: min and max as ints, then scaled by f30 and f31 (fmadds) */
            const s32 level_x2 = (s16)((g_u8(ctx, item + 3) << 1) & 0x1FE);
            const u32 stat_min = g_u16(ctx, entry + PMTARM_STAT_MIN) + (u32)level_x2;
            const u32 stat_max = g_u16(ctx, entry + PMTARM_STAT_MAX) + (u32)level_x2;
            ctx->fpr[2] = read_f64(ctx, I2D_BIAS_DOUBLE);        /* lis -0x7fc1; lfd -0x5c38 */
            g_w32(ctx, sp + STK_BIAS_A, 0x43300000u);
            g_w32(ctx, sp + STK_BIAS_A + 4, stat_min ^ 0x80000000u);
            g_w32(ctx, sp + STK_BIAS_B, 0x43300000u);
            g_w32(ctx, sp + STK_BIAS_B + 4, stat_max ^ 0x80000000u);
            ctx->fpr[0] = read_f64(ctx, sp + STK_BIAS_A);
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[2]));
            ctx->fpr[1] = read_f64(ctx, sp + STK_BIAS_B);
            set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
            fmadds_to_fpr(ctx, 0, 30, 0, 31);
            fmadds_to_fpr(ctx, 1, 30, 1, 31);
            u64 converted;
            if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
                union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
            }
            if (ppc_fctiw(ctx, ctx->fpr[1], true, &converted)) {
                union {u64 u; double d;} value = {converted}; ctx->fpr[1] = value.d;
            }
            union {double d; u64 u;} b0 = {ctx->fpr[0]};
            g_w32(ctx, sp + STK_INT_A, (u32)(b0.u >> 32)); g_w32(ctx, sp + STK_INT_A + 4, (u32)b0.u);
            union {double d; u64 u;} b1 = {ctx->fpr[1]};
            g_w32(ctx, sp + STK_INT_B, (u32)(b1.u >> 32)); g_w32(ctx, sp + STK_INT_B + 4, (u32)b1.u);
            const u32 min_scaled = g_u32(ctx, sp + STK_INT_A + 4);
            ctx->gpr[27] = g_u32(ctx, sp + STK_INT_B + 4);
            /* add the scaled min / max and the per-slot bonuses to the stat block */
            guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt0, stat_block, (u32)(s32)(s16)min_scaled);
            guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt2, stat_block, (u32)(s32)(s16)ctx->gpr[27]);
            guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt4, stat_block, (u32)(s32)(s16)(g_u8(ctx, entry + PMTARM_FIELD_19) * 10));
            ctx->gpr[26] = 0;
            ctx->gpr[27] = 0;
            do {
                const u32 p = item + ctx->gpr[27];
                ctx->gpr[3] = p;
                if (g_u8(ctx, p + 6) == 5) {
                    const s32 bonus = (s32)(s8)g_u8(ctx, p + 7) * 10;
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt4, stat_block, (u32)(s32)(s16)bonus);
                }
                ctx->gpr[26]++;
                ctx->gpr[27] += 2;
            } while ((s32)ctx->gpr[26] != 3);
        }
        /* the PMT value at +0x14 goes into the optional output record */
        if (bonus_out != 0) {
            const s32 lha = g_s16(ctx, bonus_out + 2);
            ctx->gpr[3] = (u32)lha;
            g_w16(ctx, bonus_out + 2, (u32)lha + g_u16(ctx, entry + PMTARM_FIELD_14));
        }
    }
    ctx->fpr[30] = saved_f30; ctx->ps1[30] = saved_p30;
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_p31;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/* scan the 12 player slots for a mag whose EE byte is t1 or t2; r[flagR] = found flag, r[cntR] = slot counter */

/** 80068D4C PSO3_ItemProShield_UpdatePartyEffects (188 instructions). Returns in f1 a multiplier (default 1.0) that a type-specific check (party mag scan, slot pair, ally nearby) may replace by 1.2 or 1.5.
 * The shield type is the item id - 0x18; only 0x18..0x2D are handled. */
void port_ItemProShield_UpdatePartyEffects(CPUState* ctx) {
    const u32 item = ctx->gpr[3], player = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31];
    const double saved_p31 = (float)ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[3] = g_u8(ctx, item + ITEMREC_ID);
    ctx->gpr[30] = player;
    /* default: multiplier 1.0 */
    set_fpr(ctx, 31, g_f32(ctx, SHIELD_MULT_DEFAULT));
    const u32 shield_type = ctx->gpr[3] - 0x18;
    if (shield_type <= 0x15) {
        ctx->gpr[3] = SHIELD_PARTY_JUMP_TABLE;                      /* lis -0x7fbc; addi -0x156c */
        /* types 0..2: scan the 12 player slots for certain mags; 14..16: item slot pairs; 21: an ally nearby */
        switch (shield_type) {
        case 0:  q59_g4_shield_scan(ctx, 31, 30, 0x19, 0x1A); break;   /* table 80068D94 */
        case 1:  q59_g4_shield_scan(ctx, 30, 31, 0x1A, 0x18); break;   /* table 80068DF4 */
        case 2:  q59_g4_shield_scan(ctx, 30, 31, 0x19, 0x18); break;   /* table 80068E54 */
        case 14: q59_g4_shield_pair(ctx, player, 2, 5, 0x24); goto pair_done_a;   /* 80068F24 */
        case 15: q59_g4_shield_pair(ctx, player, 6, 6, 0x25); goto pair_done_a;   /* 80068F94 */
        case 16: q59_g4_shield_pair(ctx, player, 1, 5, 0x26); goto pair_done_a;   /* 80068EB4 */
        case 21: {                                                           /* 80069004 */
            ctx->gpr[3] = player;
            const u32 u16v = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, player);
            if ((s32)guest_call(ctx, PSO3_TItemProShield_HasAllyNearby, u16v) != 0) set_fpr(ctx, 31, g_f32(ctx, SHIELD_MULT_BOOST));
            break;
        }
        default: break;                                 /* 8006901C */
        }
    }
    pair_done_a:
    /* return the multiplier in f1 */
    ctx->fpr[1] = ctx->fpr[31];
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_p31;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* allocate 0x2C, then run a timer-event ctor (self owner slot, [self+0x17C], imm) */

/** 8006E76C PSO3_TItemMag_TickEquipped (70 instructions). Per-frame mag update: timers, trigger events, then the photon-blast state handler by state (flags & 15). */
void port_TItemMag_TickEquipped(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    /* timers first, then the defense value from the item id */
    guest_call(ctx, PSO3_TItemMag_TickTimer198, self);
    guest_call(ctx, PSO3_Item_ApplyDefFromId, self);
    if ((g_u32(ctx, self + MAG_STATE) & MAG_STATE_DISABLED) == 0) {
        /* a disabled mag does nothing; otherwise poll the owner's trigger events */
        const u32 events = guest_call(ctx, PSO3_TItemMag_PollOwnerTriggerEvents, self);
        ctx->gpr[31] = events;
        if (guest_call(ctx, PSO3_TItemMag_IsState10, self) != 0) {
            if (guest_call(ctx, PSO3_Scene_IsBattleOrSubOutsideList) == 0) goto done;
            guest_call(ctx, PSO3_TItemMag_ProcessTriggers, self, events);
            guest_call(ctx, PSO3_TItemMag_Nop, self);
        }
        {
            /* run the handler of the current photon blast state */
            const u32 state = g_u32(ctx, self + MAG_STATE) & MAG_STATE_MASK;
            u32 handler = 0;  /* jump table 0x8043ECB4: 0->none, 1..8 below, >8 -> none */
            switch (state) {
                case 1: handler = PSO3_TItemMag_TickCooldownAndVisibility; break;
                case 2: handler = PSO3_TItemMag_PbState_WaitAfter45; break;
                case 3: handler = PSO3_TItemMag_PbState_WaitThenActivate; break;
                case 4: handler = PSO3_TItemMag_PbState_CastPbDAndAAt90; break;
                case 5: handler = PSO3_TItemMag_PbState_WaitAfter90; break;
                case 6: handler = PSO3_TItemMag_PbState_CastAt90; break;
                case 7: handler = PSO3_TItemMag_PbState_CastPb11At90; break;
                case 8: handler = PSO3_TItemMag_PbState_Charge; break;
                default: break;
            }
            if (handler) guest_call(ctx, handler, self);
        }
        {
            /* count the frame */
            const u32 counter = g_u32(ctx, self + MAG_TIMER_AUX);
            ctx->gpr[3] = counter;
            g_w32(ctx, self + MAG_TIMER_AUX, counter + 1);
        }
    }
done:
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006EEE8 PSO3_TItemMag_Ctor (56 instructions). Constructs a mag item: base ctor, vtable, stats record, level, zeroed slots, PMT params. */
void port_TItemMag_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], item_rec = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = item_rec;
    /* base constructor, then the TItemMag vtable */
    guest_call(ctx, PSO3_TItemEquipBase_Ctor, self, parent, item_rec);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemMag); /* lis -0x7fbc; addi -0x1438 */
    guest_call(ctx, PSO3_Record_InitDefaults28, self + MAG_STATS);
    /* starting floats: timer 6300.0, field 2.0, other 0.0 */
    set_fpr(ctx, 0, g_f32(ctx, F32_0_0_7394));
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TITEMMAG));
    set_fpr(ctx, 1, g_f32(ctx, MAG_TIMER_START));
    write_f32(ctx, self + MAG_TIMER, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, F32_2_0_7380));
    write_f32(ctx, self + MAG_FIELD_198, ctx->fpr[1]);
    write_f32(ctx, self + MAG_FIELD_19C, ctx->fpr[0]);
    /* unpack the mag's stats; the level goes into the equip byte */
    guest_call(ctx, PSO3_ItemMag_UnpackStats, item_rec, self + MAG_STATS);
    g_w8(ctx, self + MAG_STATS_FLAGS, g_u8(ctx, self + MAG_STATS_FLAGS) & ~MAG_STATS_FLAG_40); /* rlwinm 0,26,24 */
    const u32 level = guest_call(ctx, PSO3_TItemMag_Stats_GetLevel, self + MAG_STATS);
    guest_call(ctx, PSO3_TItemMag_SetLevelByteEE, self, level & 0xFF);
    {
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_SET_EQUIP_SLOT);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, 1);
    }
    /* state 0, clear the two slot pairs, load the PMT parameters */
    g_w32(ctx, self + MAG_STATE, 0);
    for (u32 slot_off = 0; slot_off < 8; slot_off += 4) {
        g_w32(ctx, self + MAG_PARTS + slot_off, 0);
        g_w32(ctx, self + MAG_PART_TABLES + slot_off, 0);
    }
    guest_call(ctx, PSO3_TItemMag_LoadPmtParams, self);
    ctx->gpr[3] = self;   /* mr r3, r30: the constructor returns the object */
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80072B44 PSO3_TItemProArmor_OnEquipSpawnEffects (118 instructions). By the armor EE byte (0x1B..0x31) spawns a timer-event effect object bound to [self+0x17C]. */
void port_TItemProArmor_OnEquipSpawnEffects(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* only when an effect object exists; the armor id (EE byte) 0x1B..0x31 picks the timer event to create */
    if (g_u32(ctx, self + EQUIP_EFFECT_OBJ) != 0) {
        const u32 kind = guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, self) & 0xFF;
        ctx->gpr[3] = kind;
        const u32 idx = kind - 0x1B;
        if (idx <= 0x16) {
            ctx->gpr[3] = PROARMOR_EFFECT_JUMP_TABLE;                  /* lis -0x7fbc; addi -0x7c4 */
            switch (idx) {
            case 0:  q59_g4_armor_timer(ctx, self, PSO3_TItemProArmor_TimerEventCtor_fd60, 0x96); break;    /* 0x1B */
            case 1:  q59_g4_armor_timer(ctx, self, PSO3_TItemProArmor_TimerEventCtor_fd40, 0x12C); break;   /* 0x1C */
            case 5:  q59_g4_armor_timer(ctx, self, PSO3_TItemProArmor_TimerEventCtor_fda0, 0x12C); break;   /* 0x20 */
            case 6:  q59_g4_armor_timer(ctx, self, PSO3_TItemProArmor_TimerEventCtor_fda0, 0xF0); break;    /* 0x21 */
            case 7:  q59_g4_armor_timer(ctx, self, PSO3_TItemProArmor_TimerEventCtor_fda0, 0xD2); break;    /* 0x22 */
            case 16: q59_g4_armor_timer(ctx, self, PSO3_TItemProArmor_TimerEventCtor_fda0, 0x96); break;    /* 0x2B */
            case 22: q59_g4_armor_timer(ctx, self, PSO3_TItemProArmor_TimerEventCtor_fd80, 0x96); break;    /* 0x31 */
            case 18: {                                                           /* 0x2D */
                const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x24);
                ctx->gpr[30] = obj;
                if (obj != 0) {
                    const u32 slot = guest_call(ctx, PSO3_TItem_GetOwnerSlot, self);
                    guest_call(ctx, PSO3_Object_CtorThunk7, obj, g_u32(ctx, self + EQUIP_EFFECT_OBJ), slot);
                }
                break;
            }
            default: break;
            }
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* new item list: Heap_Alloc(0x20), then TItemList_Ctor(obj, [[player+0xD00]+0x1C4]); returns obj or 0 */

/** 80072E78 PSO3_TItemProArmor_Ctor (50 instructions). Constructs a armor/shield item from item data: base ctor, vtable, bytes from data, PMT entry, equip flags. */
void port_TItemProArmor_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], item_rec = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = item_rec;
    /* base constructor, vtable, equip kind 2 */
    guest_call(ctx, PSO3_TItemEquipBase_Ctor, self, parent, item_rec);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemProArmor); /* lis -0x7fbc; addi -0x890 */
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TITEMPROARMOR));
    {
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_SET_EQUIP_SLOT);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, 2);
    }
    /* copy slots and bonus bytes from the item data, then the PMT entry and its base values */
    g_w16(ctx, self + PROARMOR_FIELD_198, 0);
    g_w8(ctx, self + PROARMOR_SLOTS, g_u8(ctx, item_rec + 5));
    g_w8(ctx, self + PROARMOR_BONUS_1, guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk12, item_rec));
    g_w8(ctx, self + PROARMOR_BONUS_2, guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk13, item_rec));
    g_w32(ctx, self + PROARMOR_PMT_ENTRY, guest_call(ctx, PSO3_ItemPMT_GetEntry, item_rec));
    g_w8(ctx, self + PROARMOR_BASE_1, g_u8(ctx, g_u32(ctx, self + PROARMOR_PMT_ENTRY) + PMTARM_BASE_1));
    g_w8(ctx, self + PROARMOR_BASE_2, g_u8(ctx, g_u32(ctx, self + PROARMOR_PMT_ENTRY) + PMTARM_BASE_2));
    /* an armor has at most 4 slots */
    if (g_u8(ctx, self + PROARMOR_SLOTS) > PROARMOR_MAX_SLOTS) g_w8(ctx, self + PROARMOR_SLOTS, PROARMOR_MAX_SLOTS);
    guest_call(ctx, PSO3_TItemProArmor_ApplyEquipFlags, self);
    ctx->gpr[3] = self;   /* mr r3, r30: the constructor returns the object */
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80077B5C PSO3_ItemPMT_GetWeaponRange (80 instructions). Returns the pointer to a weapon's range record in the PMT table:
 * a special entry (0xD48 + idx * 0x14) when a matching 4-byte rule exists, else table + subtype * 0x14. */
void port_ItemPMT_GetWeaponRange(CPUState* ctx) {
    const u32 self = ctx->gpr[3], mode_arg = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = mode_arg;
    ctx->gpr[29] = self;
    /* no weapon: the first range record */
    if (!self) {
        ctx->gpr[3] = g_u32(ctx, g_u32(ctx, G_GAME_ITEM_PMT) + PMT_RANGE_TABLE);
    } else {
        /* ids >= 0xAA ask the object itself (virtual +0xAC) for the record index */
        const u32 subtype = guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, self);
        ctx->gpr[30] = subtype;
        if ((subtype & 0xFF) >= 0xAA) {
            const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_GET_RECORD_INDEX);
            ctx->gpr[12] = method; ctx->ctr = method;
            const u32 index = guest_call(ctx, method, self);
            const u32 table = g_u32(ctx, G_GAME_ITEM_PMT);
            ctx->gpr[3] = g_u32(ctx, table + PMT_RANGE_TABLE) + (index & 0xFF) * RANGE_STRIDE;
        } else {
            /* regular weapon: look for a 4-byte rule (subtype, kind or 0xFF, index, flag) that selects a special entry */
            const u32 kind = guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, self);
            ctx->gpr[31] = kind;
            const u32 info = g_u32(ctx, g_u32(ctx, G_GAME_ITEM_PMT) + PMT_RULE_INFO);
            u32 rule = g_u32(ctx, info + RULEINFO_RULES);
            ctx->gpr[29] = rule;
            const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + 0x8C);
            ctx->gpr[12] = method; ctx->ctr = method;
            const u32 value = guest_call(ctx, method, self, info);
            const u32 table = g_u32(ctx, G_GAME_ITEM_PMT);
            u32 count = g_u32(ctx, g_u32(ctx, table + PMT_RULE_INFO));
            const u32 want = subtype & 0xFF, kindByte = kind & 0xFF;
            const s32 mode = (s16)mode_arg;
            u32 result = 0;
            int found = 0;
            ctx->ctr = count;
            if (count != 0) {
                do {
                    const u32 r6 = g_u8(ctx, rule);
                    int hit = 0;
                    if (r6 == want) {
                        const u32 k = g_u8(ctx, rule + RULE_KIND);
                        if (k == 0xFF || k == kindByte) {
                            const u32 flag = g_u8(ctx, rule + RULE_FLAG);
                            if (flag == 1) hit = 1;
                            else if (flag == 0 && mode == 2 && (s32)value == 1) hit = 1;
                        }
                    }
                    if (hit) {
                        result = g_u32(ctx, table + PMT_RANGE_TABLE) + g_u8(ctx, rule + RULE_INDEX) * RANGE_STRIDE + RANGE_SPECIAL_BASE;
                        found = 1;
                        break;
                    }
                    rule += 4;
                    ctx->gpr[29] = rule;
                } while (--count != 0);
            }
            /* no rule matched: the regular record of the subtype */
            if (!found) result = g_u32(ctx, table + PMT_RANGE_TABLE) + want * RANGE_STRIDE;
            ctx->gpr[3] = result;
        }
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8007AB94 PSO3_TItemDualTrail_TickEquipped (147 instructions). Per-frame update of an equipped dual-trail weapon: flag housekeeping, vtable updates, timer wrap, glow fade and child-effect stubs. */
void port_TItemDualTrail_TickEquipped(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0_80063BCC, self, 0x100) == 0) {
        if (guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0_80063BCC, self, 0x4000) != 0) guest_call(ctx, PSO3_TItem_Thunk1960f0_1F, self);
        guest_call(ctx, PSO3_Item_ApplyDefFromId, self);
        /* hold mode of the weapon (negative = not held) */
        const s32 hold = (s32)guest_call(ctx, PSO3_TItemEquip_GetHoldMode, self);
        ctx->gpr[30] = (u32)hold;
        /* sync the trail flags of the owner with the item's own flags */
        const u32 owner = g_u32(ctx, self + ITEM_OWNER);
        if (owner != 0) {
            const u32 trail = g_u32(ctx, owner + PLAYER_TRAIL);
            if (trail != 0) {
                ctx->gpr[29] = trail;
                if (guest_call(ctx, PSO3_TItemDualTrail_Get_19C, trail) & 0x10) {
                    if (guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0_80063BCC, self, 0x10) == 0) {
                        guest_call(ctx, q59_g3_method(ctx, self, DUAL_VT_ON_TRAIL_FLAG), self);
                        guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 0x10);
                    }
                }
                if (guest_call(ctx, PSO3_TItemDualTrail_Get_19C, trail) & 1) {
                    if (guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0_80063BCC, self, 0x10) != 0) guest_call(ctx, PSO3_Object_Clear1c0, self, 0x10);
                    guest_call(ctx, PSO3_Object_Clear1c0, self, 0x01000000u);
                }
            }
        }
        /* pick the update method: +0xD4, or +0xD8 for a held weapon outside a battle stage */
        int useD4 = 1;
        if (hold < 0) {
            if (guest_call(ctx, PSO3_TItemDualTrail_TestFlag100000, g_u32(ctx, self + ITEM_OWNER)) == 0) {
                useD4 = guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0;
            }
        }
        guest_call(ctx, q59_g3_method(ctx, self, useD4 ? DUAL_VT_UPDATE : DUAL_VT_UPDATE_HELD), self);
        /* advance the glow timer by 1.0 and wrap it at the timer object's limit */
        const u32 timerObj = g_u32(ctx, self + DUAL_TIMER_OBJ);
        if (timerObj != 0) {
            const u32 magicHi = 0x43300000u;
            set_fpr(ctx, 1, g_f32(ctx, self + DUAL_GLOW));
            set_fpr(ctx, 0, g_f32(ctx, F32_1_0_729C));
            set_fpr(ctx, 2, read_f64(ctx, F64_2_52));      /* lis -0x7fc1; lfd -0x5738 : 2^52 */
            set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
            ctx->gpr[0] = magicHi;
            g_w32(ctx, sp + STK_I2D_BIAS, magicHi);
            write_f32(ctx, self + DUAL_GLOW, ctx->fpr[0]);
            const u32 limitRaw = g_u32(ctx, g_u32(ctx, self + DUAL_TIMER_OBJ) + 4);
            ctx->gpr[3] = limitRaw;
            set_fpr(ctx, 1, g_f32(ctx, self + DUAL_GLOW));
            g_w32(ctx, sp + STK_I2D_BIAS + 4, limitRaw);
            set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_I2D_BIAS) - ctx->fpr[2]));
            if (ctx->fpr[0] <= ctx->fpr[1]) {           /* fcmpo f0,f1; cror eq,lt,eq; bne skip */
                g_w32(ctx, sp + STK_I2D_BIAS + 4, limitRaw);
                g_w32(ctx, sp + STK_I2D_BIAS, magicHi);
                set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_I2D_BIAS) - ctx->fpr[2]));
                set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
                write_f32(ctx, self + DUAL_GLOW, ctx->fpr[0]);
            }
        }
        /* stat modifier, a virtual update, then fade the glow */
        guest_call(ctx, PSO3_TItemEquipBase_StatMod_GetOwnerSlot, self, g_u32(ctx, self + DUAL_STAT_MOD));
        guest_call(ctx, q59_g3_method(ctx, self, DUAL_VT_UPDATE_EXTRA), self);
        guest_call(ctx, PSO3_TItemDualTrail_StepGlowFade, self);
        /* run the stub for each of the 4 child effects (the stub depends on flag 0x40) */
        const u32 flag40 = guest_call(ctx, PSO3_TItem_TestFlag40_8005C534, self);
        const u32 stubFn = flag40 != 0 ? PSO3_Stub_Nop_AR : PSO3_Stub_Nop_AQ;
        for (u32 i = 0; i != 4; i++) {
            ctx->gpr[29] = i; ctx->gpr[30] = i * 4;
            const u32 child = g_u32(ctx, self + DUAL_CHILDREN + i * 4);
            ctx->gpr[3] = child;
            if (child != 0) guest_call(ctx, stubFn, child);
        }
        ctx->gpr[29] = 4; ctx->gpr[30] = 16;
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TItem item vtable fields (named in readability round 3). */
enum {
    ITEM_VT_AFTER_EQUIP = 0xE4,   /* after-equip hook (self); base is a nop (Ghidra NopSlot57) */
};

/** 8007B3C0 PSO3_TItemEquipSub_OnEquip (99 instructions). Equip handler: syncs controller value, sets flags, spawns equip effects and sound, then calls vtable +0xE4. */
void port_TItemEquipSub_OnEquip(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* equipped bit set: sync the controller value, clear flag 0x100 and spawn the equip effects */
    if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + EQUIP_STATE_BITS, 1) != 0) {
        u32 result = guest_call(ctx, PSO3_TItemObject_GetField_DC, self);
        if ((result & 0x20) == 0) {
            result = guest_call(ctx, PSO3_Scene_IsBattleOrSubOutsideList, result);
            if (result != 0) {
                const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_GET_RECORD_INDEX);
                ctx->gpr[12] = method; ctx->ctr = method;
                result = guest_call(ctx, method, self);
                guest_call(ctx, PSO3_TObjPlayer_Controller_SetValueAndSync, g_u32(ctx, self + ITEM_OWNER), result & 0xFF);
            }
        }
        guest_call(ctx, PSO3_Object_Clear1c0, self, 0x100);
        if (guest_call(ctx, PSO3_TItem_TestFlag40_8005C534, self) != 0 || guest_call(ctx, PSO3_TItemMag_Is324Eq7, g_u32(ctx, self + ITEM_OWNER)) != 0) {
            guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 8);
        } else {
            guest_call(ctx, PSO3_TItemTimer_New, self, PSO3_TItem_GetEquipState_Thunk /* lis -0x7ff8; addi -0x6d54 */, 0x14);
            u32 owner_id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, g_u32(ctx, self + ITEM_OWNER));
            guest_call(ctx, PSO3_TItemEffEquip_Create, g_u32(ctx, G_WEIGHT_OWNER_PTR), owner_id, 0x30, 0x9D, 0x9E);
            if (guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0_80063BCC, self, 0x200) != 0) {
                owner_id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, g_u32(ctx, self + ITEM_OWNER));
                guest_call(ctx, PSO3_TItemEffEquip_Create, g_u32(ctx, G_WEIGHT_OWNER_PTR), owner_id, 0x23, 0x9D, 0x9E);
            }
            const u32 se = guest_call(ctx, PSO3_SE_Play_80130608, SE_ITEM_EQUIP /* lis 0x4001; addi -0x61f6 */, g_u32(ctx, self + ITEM_OWNER) + OBJ_POSITION, 0, 0);
            guest_call(ctx, PSO3_SE_SetParam, se, 0x300, 0);
        }
    } else {
        /* not equipped: reset the controller value and set flags 0x100 and 8 */
        guest_call(ctx, PSO3_TObjPlayer_Controller_SetValueAndSync, g_u32(ctx, self + ITEM_OWNER), 0);
        guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 0x100);
        guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 8);
    }
    {
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_AFTER_EQUIP);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self);
    }
    /* clear the two transient flags */
    guest_call(ctx, PSO3_Object_Clear1c0, self, 0x03000000u);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* PMTSUB fields (named in readability round 3). */
enum {
    PMTSUB_PHOTON_ID = 0x17,   /* s8 photon colour index copied to ITEM_PHOTON_ID */
    PMTSUB_SPECIAL_BYTE = 0x18,   /* u8 special byte; 0 = use item record byte 4 instead */
    PMTSUB_ATTACH_NODE = 0x1B,   /* u8 model node index used as attach point */
    PMTSUB_SLOT0_A = 0x1C,   /* u8 first byte of slot-byte pair 0 */
    PMTSUB_SLOT0_B = 0x1D,   /* u8 second byte of slot-byte pair 0 */
    PMTSUB_SLOT1_A = 0x1E,   /* u8 first byte of slot-byte pair 1 */
    PMTSUB_SLOT1_B = 0x1F,   /* u8 second byte of slot-byte pair 1 */
    PMTSUB_NODE_S16 = 0x20,   /* u8 value stored to ITEM_NODE_S16 when photon id != -1 */
};

/** 8007BB04 PSO3_TItemEquipSub_Ctor (157 instructions). Constructs a sub-equip item (tech disk style) from item data: PMT entry, slot bytes, flags, attack anim. */
void port_TItemEquipSub_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], item_rec = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[30] = item_rec;
    /* base constructor, vtable, equip kind 6 */
    guest_call(ctx, PSO3_TItemEquipBase_Ctor, self, parent, item_rec);
    g_w32(ctx, self + OBJ_VTABLE, EQUIPSUB_VTABLE); /* lis -0x7fbc; addi -0x220 */
    {
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_SET_EQUIP_SLOT);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, 6);
    }
    /* PMT entry, tech boost and the copied item bytes */
    g_w32(ctx, self + SUB_PMT_ENTRY, guest_call(ctx, PSO3_ItemPMT_GetEntry, item_rec));
    g_w32(ctx, self + SUB_TECH_BOOST, guest_call(ctx, PSO3_ItemPMT_GetTechBoost, g_u8(ctx, g_u32(ctx, self + SUB_PMT_ENTRY) + PMTSUB_TECH)));
    g_w16(ctx, self + ITEM_PHOTON_ID, (u16)(s16)(s8)g_u8(ctx, g_u32(ctx, self + SUB_PMT_ENTRY) + PMTSUB_PHOTON_ID));
    g_w8(ctx, self + SUB_STAT_BYTE, g_u8(ctx, item_rec + 3));
    const u32 is_wrapped = guest_call(ctx, PSO3_ItemRec_IsWrapped_Thunk, item_rec);
    {
        const u32 pmt = g_u32(ctx, self + SUB_PMT_ENTRY);
        const u32 pmt_flags_byte = g_u8(ctx, pmt + PMTSUB_SPECIAL_BYTE);
        if (pmt_flags_byte == 0) g_w8(ctx, self + WEAPON_SPECIAL_BYTE, g_u8(ctx, item_rec + 4) & ~0x40u); /* rlwinm 0,26,24 */
        else g_w8(ctx, self + WEAPON_SPECIAL_BYTE, pmt_flags_byte);
    }
    if (is_wrapped == 0) g_w8(ctx, self + WEAPON_SPECIAL_BYTE, g_u8(ctx, self + WEAPON_SPECIAL_BYTE) | g_u8(ctx, F32_UNWRAPPED_BYTE));
    guest_call(ctx, SDK_memmove, self + SUB_SLOTS_COPY, item_rec + 6, 6);
    g_w32(ctx, self + ITEM_CB_1F4, 0);
    g_w32(ctx, self + ITEM_CB_1FC, 0);
    g_w32(ctx, self + SUB_SHOOT_FN, PSO3_TItemShootGun_CreateWithParticleB); /* lis -0x7ff9; addi 0x6814 */
    g_w16(ctx, self + ITEMEQUIP_ATTACH_NODE, g_u8(ctx, g_u32(ctx, self + SUB_PMT_ENTRY) + PMTSUB_ATTACH_NODE));
    {
        const u32 pmt = g_u32(ctx, self + SUB_PMT_ENTRY);
        /* four slot byte pairs: two from the PMT entry, two empty */
        guest_call(ctx, PSO3_TItemEquip_SetSlotBytes, self, 0, g_u8(ctx, pmt + PMTSUB_SLOT0_A), g_u8(ctx, pmt + PMTSUB_SLOT0_B));
    }
    {
        const u32 pmt = g_u32(ctx, self + SUB_PMT_ENTRY);
        guest_call(ctx, PSO3_TItemEquip_SetSlotBytes, self, 1, g_u8(ctx, pmt + PMTSUB_SLOT1_A), g_u8(ctx, pmt + PMTSUB_SLOT1_B));
    }
    guest_call(ctx, PSO3_TItemEquip_SetSlotBytes, self, 2, 0xFFFFFFFFu, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_TItemEquip_SetSlotBytes, self, 3, 0xFFFFFFFFu, 0xFFFFFFFFu);
    guest_call(ctx, SDK_memset, self + SUB_SLOTS_ZERO, 0, 0x10);
    set_fpr(ctx, 0, g_f32(ctx, F32_19_0));
    g_w32(ctx, self + EQUIP_FLAGS, 0);
    write_f32(ctx, self + ITEM_PARAM_1EC, ctx->fpr[0]);
    g_w32(ctx, self + SUB_FIELD_1C4, 0);
    g_w32(ctx, self + SUB_FIELD_1C8, 0);
    g_w32(ctx, self + SUB_FIELD_1CC, 0);
    {
        const u32 item_subtype = guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, self) & 0xFF;
        ctx->gpr[3] = item_subtype;
        if (item_subtype >= 0xAA) {
            g_w8(ctx, self + SUB_ATTACK_ANIM, 1);
            g_w16(ctx, self + ITEM_NODE_S16, 0xFFFF);
        } else {
            g_w8(ctx, self + SUB_ATTACK_ANIM, guest_call(ctx, PSO3_ItemPMT_GetAttackAnim, item_subtype));
            if (g_s16(ctx, self + ITEM_PHOTON_ID) != -1) g_w16(ctx, self + ITEM_NODE_S16, g_u8(ctx, g_u32(ctx, self + SUB_PMT_ENTRY) + PMTSUB_NODE_S16));
            else g_w16(ctx, self + ITEM_NODE_S16, 0xFFFF);
        }
    }
    /* attack animation (none for special ids >= 0xAA) */
    g_w32(ctx, self + ITEM_HOLD_MODE, 0xFFFFFFFFu);
    set_fpr(ctx, 0, g_f32(ctx, F32_0_0_72A0));
    write_f32(ctx, self + ITEM_MOTION_FRAME, ctx->fpr[0]);
    if ((guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, self) & 0xFF) == 0) {
        g_w16(ctx, self + ITEM_PHOTON_ID, 0xFFFF);
    } else {
        guest_call(ctx, PSO3_Bits32_Clear_80019AAC, G_GAME_ITEM_BITS);
        set_fpr(ctx, 0, g_f32(ctx, F32_0_0_72A0));
        write_f32(ctx, self + ITEM_PHOTON_MIX, ctx->fpr[0]);
    }
    /* PMT flag bits turn into item flags */
    guest_call(ctx, PSO3_TItem_OrFlags1C0_Thunk, self);
    if (g_u8(ctx, g_u32(ctx, self + SUB_PMT_ENTRY) + PMTSUB_FLAGS) & 1) guest_call(ctx, PSO3_Bits32_Set, self + EQUIP_STATE_BITS, 0x20);
    if (g_u8(ctx, g_u32(ctx, self + SUB_PMT_ENTRY) + PMTSUB_FLAGS) & 2) guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 0x40000);
    if (g_u8(ctx, g_u32(ctx, self + SUB_PMT_ENTRY) + PMTSUB_FLAGS) & 4) guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 0x80000);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800993B0 PSO3_Text_GetGroup6 (10 instructions). Returns PSO3_Text_GetString(6, id). */
void port_Text_GetGroup6(CPUState* ctx) {
    const u32 id = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* text group 6, string id */
    guest_call(ctx, PSO3_Text_GetString_8008DBDC, 6, id);
    port_frame_leave(ctx, 0x10);
}

/** 800B2034 PSO3_TObjEnemyBase_CollideWith (84 instructions). If `other` is within the radius f1 (XZ distance squared) and
 * both objects have part lists, tests the two part lists for intersection; on a hit registers `other` in a slot and
 * returns the hit, else 0.
 * A part list is {parts, next, position, f32}: both objects are copied into two such bodies on the stack for the test. */
void port_TObjEnemyBase_CollideWith(CPUState* ctx) {
    const u32 self = ctx->gpr[3], other = ctx->gpr[4];
    const double radius = ctx->fpr[1];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31];
    const u32 sp = port_frame_enter(ctx, 0x80);
    {
        union { double d; u64 u; } saved_bits = { saved_f31 };
        g_w32(ctx, sp + STK_SAVED_F31, (u32)(saved_bits.u >> 32));
        g_w32(ctx, sp + STK_SAVED_F31 + 4, (u32)saved_bits.u);
    }
    /* f31 = the radius argument; keep r30 / r31 as the two objects */
    ctx->fpr[31] = radius;
    ctx->gpr[30] = self;
    ctx->gpr[31] = other;
    /* no collision with itself, with nothing, with a flagged self, or with an object with a skip flag */
    if (other == self || other == 0) goto zero;
    if (g_u32(ctx, self + OBJ_FLAGS) & 0x800u) goto zero;
    if (g_u32(ctx, other + OBJ_FLAGS) & 0x80000800u /* lis -0x8000; addi 0x800 */) goto zero;
    /* too far apart: no hit */
    guest_call(ctx, PSO3_Vec3_DistXZSq_8009F360, self + OBJ_POSITION, other + OBJ_POSITION);   /* f1 = XZ distance squared */
    if (ctx->fpr[31] < ctx->fpr[1]) { ctx->gpr[3] = 0; goto done; }   /* fcmpo; bge */
    {
        /* both objects need a part list; copy each into a stack body (parts, next, position, f32) */
        const u32 selfParts = g_u32(ctx, self + ENEMY_PART_REC);
        ctx->gpr[3] = selfParts;
        if (!selfParts) goto zero;
        if (!g_u32(ctx, other + ENEMY_PART_REC)) goto zero;
        g_w32(ctx, sp + STK_BODY_SELF, selfParts);
        g_w32(ctx, sp + STK_BODY_SELF + BODY_NEXT, g_u32(ctx, self + ENEMY_PART_NEXT));
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_BODY_SELF + BODY_POSITION, self + OBJ_POSITION);
        g_w32(ctx, sp + STK_BODY_SELF + BODY_FIELD_14, g_u32(ctx, self + ENEMY_YAW));
        g_w32(ctx, sp + STK_BODY_OTHER, g_u32(ctx, other + ENEMY_PART_REC));
        g_w32(ctx, sp + STK_BODY_OTHER + BODY_NEXT, g_u32(ctx, other + ENEMY_PART_NEXT));
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_BODY_OTHER + BODY_POSITION, other + OBJ_POSITION);
        g_w32(ctx, sp + STK_BODY_OTHER + BODY_FIELD_14, g_u32(ctx, other + ENEMY_YAW));
        for (u32 i = 0; i < 6; i++) g_w32(ctx, sp + STK_PROBE_OTHER + i * 4, g_u32(ctx, sp + STK_BODY_OTHER + i * 4));
        for (u32 i = 0; i < 6; i++) g_w32(ctx, sp + STK_PROBE_SELF + i * 4, g_u32(ctx, sp + STK_BODY_SELF + i * 4));
        /* intersect the two part lists; a hit registers `other` in a slot and returns the hit part */
        const u32 hit_part = guest_call(ctx, PSO3_Collision_PartListsIntersect, sp + STK_PROBE_SELF, sp + STK_PROBE_OTHER);
        ctx->gpr[30] = hit_part;
        if (!hit_part) goto zero;
        guest_call(ctx, PSO3_Object_SlotFindOrAlloc, other);
        ctx->gpr[3] = hit_part;
        goto done;
    }
zero:
    ctx->gpr[3] = 0;
done:
    ctx->fpr[31] = saved_f31;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x80);
}

/** 800B23A4 PSO3_TObjEnemyBase_CollideWithStaticObjs (52 instructions). Clears the 0x01200000 flags of the part record,
 * then for every field object in [base, base + count) that collides, and whose parts are not compatible, resolves the
 * push-out and sets the flags again. */
void port_TObjEnemyBase_CollideWithStaticObjs(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    /* an enemy without a part record cannot collide */
    const u32 part_rec = g_u32(ctx, self + ENEMY_PART_REC);
    if (part_rec) {
        g_w32(ctx, part_rec + PART_FLAGS, g_u32(ctx, part_rec + PART_FLAGS) & ~PART_STATIC_FLAGS);
        ctx->gpr[3] = g_u32(ctx, FIELDOBJ_PLAYER_COUNT);
        s32 obj_index = (s32)(ctx->gpr[3] + g_u32(ctx, FIELDOBJ_ENEMY_COUNT));
        ctx->gpr[30] = (u32)obj_index;
        /* the static objects follow the players and the enemies in the registry */
        while (obj_index < g_s32(ctx, FIELDOBJ_TOTAL_COUNT)) {
            const u32 obj = guest_call(ctx, PSO3_FieldObjRegistry_At, (u32)obj_index);
            ctx->gpr[31] = obj;
            if (obj) {
                /* test each object within 100 units; a hit whose parts are not compatible is pushed out of */
                set_fpr(ctx, 1, g_f32(ctx, ENEMY_COLLIDE_RADIUS_SQ));
                const u32 hit_part = guest_call(ctx, PSO3_TObjEnemyBase_CollideWith, self, obj);
                ctx->gpr[29] = hit_part;
                if (hit_part) {
                    const u32 selfPart = g_u32(ctx, g_u32(ctx, self + ENEMY_PART_REC) + PART_FLAGS);
                    const u32 hitPart = g_u32(ctx, hit_part + PART_FLAGS);
                    if (guest_call(ctx, PSO3_TObjEnemyBase_ArePartsCompatible, selfPart, hitPart) == 0) {
                        if (guest_call(ctx, PSO3_TObjEnemyBase_ResolvePushOut, self, obj, hit_part) != 0) {
                            const u32 part_rec2 = g_u32(ctx, self + ENEMY_PART_REC);
                            ctx->gpr[3] = part_rec2;
                            g_w32(ctx, part_rec2 + PART_FLAGS, g_u32(ctx, part_rec2 + PART_FLAGS) | PART_STATIC_FLAGS);
                        }
                    }
                }
            }
            obj_index++;
            ctx->gpr[30] = (u32)obj_index;
        }
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800B2474 PSO3_TObjEnemyBase_CollideWithEnemies (63 instructions). Collides this enemy with every other registered object, flagging collision bits in its part record. */
void port_TObjEnemyBase_CollideWithEnemies(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* clear the enemy collision flags, then test every enemy slot (those after the players) */
    const u32 part_rec = g_u32(ctx, self + ENEMY_PART_REC);
    if (part_rec != 0) {
        g_w32(ctx, part_rec + PART_FLAGS, g_u32(ctx, part_rec + PART_FLAGS) & ~(PART_HIT_ENEMY | PART_PUSHED_ENEMY)); /* lis -0x90; addi -1 */
        s32 obj_index = g_s32(ctx, FIELDOBJ_PLAYER_COUNT);
        ctx->gpr[29] = (u32)obj_index;
        for (;;) {
            ctx->gpr[3] = g_u32(ctx, FIELDOBJ_PLAYER_COUNT);
            if (!(obj_index < (s32)(ctx->gpr[3] + g_u32(ctx, FIELDOBJ_ENEMY_COUNT)))) break;
            const u32 other_obj = guest_call(ctx, PSO3_FieldObjRegistry_At, (u32)obj_index);
            ctx->gpr[30] = other_obj;
            /* same team (s16 at +0x28), or this object is a player: collide; mark the hit, push out if the parts are not compatible */
            if (other_obj != 0 &&
                (g_s16(ctx, self + ENEMY_HALF_28) == g_s16(ctx, other_obj + ENEMY_HALF_28) || g_u16(ctx, self + OBJ_ID) < 0x1000)) {
                set_fpr(ctx, 1, g_f32(ctx, ENEMY_COLLIDE_RADIUS_SQ));
                const u32 hit_part = guest_call(ctx, PSO3_TObjEnemyBase_CollideWith, self, other_obj);
                ctx->gpr[28] = hit_part;
                if (hit_part != 0) {
                    u32 cur_rec = g_u32(ctx, self + ENEMY_PART_REC);
                    g_w32(ctx, cur_rec + PART_FLAGS, g_u32(ctx, cur_rec + PART_FLAGS) | PART_HIT_ENEMY);
                    cur_rec = g_u32(ctx, self + ENEMY_PART_REC);
                    const u32 hit_part_flags = g_u32(ctx, hit_part + PART_FLAGS);
                    if (guest_call(ctx, PSO3_TObjEnemyBase_ArePartsCompatible, g_u32(ctx, cur_rec + PART_FLAGS), hit_part_flags) == 0) {
                        if (guest_call(ctx, PSO3_TObjEnemyBase_ResolvePushOut, self, other_obj, hit_part) != 0) {
                            cur_rec = g_u32(ctx, self + ENEMY_PART_REC);
                            g_w32(ctx, cur_rec + PART_FLAGS, g_u32(ctx, cur_rec + PART_FLAGS) | PART_PUSHED_ENEMY);
                        }
                    }
                }
            }
            obj_index++;
            ctx->gpr[29] = (u32)obj_index;
        }
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800B7400 PSO3_TObjMotion_ClearFlags30_Thunk2 (9 instructions). Clears flag 0x20000 (ClearFlags30(self, 0x20000)). */
void port_TObjMotion_ClearFlags30_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* clear bit 0x20000 of the object flags (OBJ_FLAGS) */
    guest_call(ctx, PSO3_TObjMotion_ClearFlags30, self, 0x00020000u);
    port_frame_leave(ctx, 0x10);
}

/** 800D542C PSO3_TObjPlayer_RestoreEquippedItem (51 instructions). Re-picks a stored item record and, if it is flagged and its slot is free, equips it into the slot table. */
void port_TObjPlayer_RestoreEquippedItem(CPUState* ctx) {
    const u32 player = ctx->gpr[3], stored = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = stored; ctx->gpr[29] = player;
    /* find the stored item again; pick it up and, if it was equipped and its slot is free, re-equip it */
    const u32 item = guest_call(ctx, PSO3_ItemRec_GetValidOrSceneSub_Thunk, stored + STORED_REF);
    ctx->gpr[31] = item;
    if (item != 0 && guest_call(ctx, PSO3_TObjPlayer_PickUpItem, player, item) != 0 && (g_u32(ctx, stored + STORED_FLAGS) & STORED_EQUIPPED) != 0) {
        u32 slot = guest_call(ctx, q59_g3_method(ctx, item, 0x84), item);
        if (guest_call(ctx, PSO3_ItemSlots_Get, player + PLAYER_EQUIP_SLOTS, (u32)(s32)(s8)slot) == 0) {
            slot = guest_call(ctx, q59_g3_method(ctx, item, 0x84), item);
            /* put it into its slot, then run its equip handler with flag 0x20000 set on the player */
            guest_call(ctx, PSO3_TObjPlayer_SetEquipSlot, player + PLAYER_EQUIP_SLOTS, (u32)(s32)(s8)slot, item);
            guest_call(ctx, PSO3_TObjPlayer_SetFlag334_20000, player);
            guest_call(ctx, q59_g3_method(ctx, item, 0x50), item);
            guest_call(ctx, PSO3_TObjPlayer_ClearFlag334_20000, player);
        }
    } else if (item == 0) ctx->gpr[3] = 0;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TItem fields (named in readability round 3). */
enum {
    ITEM_VT_ADD_COUNT = 0x98,   /* vtable slot: add to the stack count */
};

/** 800D64D4 PSO3_TObjPlayer_PickUpItem (150 instructions). Picks up an item (kind 4 = meseta: add and score), else builds/joins an item list entry and attaches the item to the player; returns the list object or 0. */
void port_TObjPlayer_PickUpItem(CPUState* ctx) {
    const u32 player = ctx->gpr[3], item = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = item;
    ctx->gpr[30] = player;
    /* nothing to pick up */
    if (item == 0) { ctx->gpr[3] = 0; goto out; }
    {
        u32 kind = guest_call(ctx, PSO3_TItem_GetKind, item) & 0xFF;
        /* meseta: add it to the player and the score, remove the item, play the pickup sound */
        if (kind == ITEM_KIND_MESETA) {
            u32 rec = guest_call(ctx, PSO3_TItem_BuildItemRecordAndStarsThunk, item);
            guest_call(ctx, PSO3_TObjPlayer_AddMeseta, player, rec);
            rec = guest_call(ctx, PSO3_TItem_BuildItemRecordAndStarsThunk, item);
            guest_call(ctx, PSO3_TObjPlayer_SetScoreMultiplier, player, rec);
            u32 method = g_u32(ctx, g_u32(ctx, item + OBJ_VTABLE) + ITEM_VT_DESTROY);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, item);
            guest_call(ctx, PSO3_TObjPlayer_PlaySeIfInScene, player, SE_PICKUP_MESETA);   /* lis 5; addi 0x1402 */
            ctx->gpr[3] = 0;
            goto out;
        }
        /* the player must be able to carry it */
        if ((s32)guest_call(ctx, PSO3_TObjPlayer_CanPickUpItem, player, item) == 0) { ctx->gpr[3] = 0; goto out; }
        guest_call(ctx, PSO3_TObjPlayer_Nop_d6770, item);
        ctx->gpr[29] = 0;
        kind = guest_call(ctx, PSO3_TItem_GetKind, item) & 0xFF;
        /* tools stack: join an existing entry, or start a new list entry */
        if (kind == ITEM_KIND_TOOL) {
            if ((s32)guest_call(ctx, PSO3_TObjPlayer_GetItemStackLimit, item) == 0) {
                ctx->gpr[29] = q59_g4_new_list(ctx, player);
            } else {
                guest_call(ctx, PSO3_TItem_BuildItemRecord, item, sp + 8);
                const u32 stack_entry = guest_call(ctx, PSO3_TObjPlayer_SetGlobal5580AndUpdate1C4, g_u32(ctx, player + PLAYER_INVENTORY), sp + 8);
                ctx->gpr[29] = stack_entry;
                if (stack_entry == 0) {
                    ctx->gpr[29] = q59_g4_new_list(ctx, player);
                } else {
                    u32 method = g_u32(ctx, g_u32(ctx, item + OBJ_VTABLE) + ITEM_VT_GET_COUNT);
                    ctx->gpr[12] = method; ctx->ctr = method;
                    ctx->gpr[30] = guest_call(ctx, method, item);
                    if (ctx->gpr[30] == 0) ctx->gpr[30] = 1;
                    const u32 stack_obj = guest_call(ctx, PSO3_ObjRef1C_GetIfAlive, stack_entry);
                    if (stack_obj != 0) {
                        method = g_u32(ctx, g_u32(ctx, stack_obj + OBJ_VTABLE) + ITEM_VT_ADD_COUNT);
                        ctx->gpr[12] = method; ctx->ctr = method;
                        guest_call(ctx, method, stack_obj, ctx->gpr[30]);
                    }
                    method = g_u32(ctx, g_u32(ctx, item + OBJ_VTABLE) + ITEM_VT_DESTROY);
                    ctx->gpr[12] = method; ctx->ctr = method;
                    guest_call(ctx, method, item);
                    ctx->gpr[3] = 0;
                    goto out;
                }
            }
        } else if (kind < 3) {                          /* kinds 0..2 */
            ctx->gpr[29] = q59_g4_new_list(ctx, player);
        }                                               /* kinds >= 5: r29 stays 0 */
        /* attach the item to its list entry in the inventory and mark it as held by the player */
        const u32 list = ctx->gpr[29];
        if (list == 0) { ctx->gpr[3] = 0; goto out; }
        guest_call(ctx, PSO3_Object_Set1cC, list, item);
        const u32 inventory = g_u32(ctx, player + PLAYER_INVENTORY);
        const s32 item_count = g_s16(ctx, inventory + INV_ITEM_COUNT);
        g_w16(ctx, inventory + INV_ITEM_COUNT, (u32)item_count + 1);
        guest_call(ctx, PSO3_TObjPlayer_Nop_d6770, item);
        guest_call(ctx, PSO3_TItem_SetEquipState, item, 1);
        guest_call(ctx, PSO3_TObject_SetParent, item, g_u32(ctx, g_u32(ctx, player + PLAYER_INVENTORY) + PLITEMS_OBJECT));
        const u32 player_id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, player);
        guest_call(ctx, PSO3_TObjPlayer_GetBySlot_Thunk9, item, player_id);
        ctx->gpr[3] = list;
    }
    out:
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 800DC9C0 PSO3_ItemEffArmor_UpdateForPlayers (84 instructions). Armor effect state machine: state 0 counts down and fires the effect, state 1 ramps a float on the player until it ends. */
void port_ItemEffArmor_UpdateForPlayers(CPUState* ctx) {
    const u32 effect_rec = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31], saved_p31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = effect_rec;
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, effect_rec));
    ctx->gpr[31] = player;
    if (player != 0) {
        /* state 0: count down while the player can show the effect; 1: fade in; otherwise done */
        const s32 state = (s32)g_u32(ctx, effect_rec + EFFREC_STATE);
        if (state == 0) {
            if (guest_call(ctx, PSO3_TObjPlayer_IsCFCNull_80032164) != 0
                && guest_call(ctx, PSO3_TObjPlayer_TestFlag334_40000, player) == 0
                && guest_call(ctx, PSO3_TObj_TestFlags334_Thunk2, player) != 0
                && guest_call(ctx, PSO3_TObjPlayer_IsInCurrentSceneObj, player) != 0) {
                /* countdown over: either jump to done, or start the effect and the fade */
                const s32 frames_left = g_s16(ctx, effect_rec + EFFREC_COUNTDOWN) - 1;
                ctx->gpr[3] = (u32)frames_left;
                g_w16(ctx, effect_rec + EFFREC_COUNTDOWN, (u16)frames_left);
                if ((s16)frames_left < 0) {
                    const u32 fade_ready = guest_call(ctx, PSO3_Global_Get5d88);
                    if (fade_ready != 0) {
                        set_fpr(ctx, 0, g_f32(ctx, F32_1_0_6950));
                        write_f32(ctx, player + PLAYER_ARMOR_FADE, ctx->fpr[0]);
                        g_w32(ctx, effect_rec + EFFREC_STATE, 2);
                    } else {
                        g_w32(ctx, effect_rec + EFFREC_STATE, 1);
                        guest_call(ctx, PSO3_TObj_ClearMotionAndSetVolume, player);
                        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, player, 0x800) == 0)
                            guest_call(ctx, PSO3_ItemEffArmor_Spawn, g_u16(ctx, effect_rec));
                        set_fpr(ctx, 0, g_f32(ctx, F32_0_0_6944));
                        write_f32(ctx, player + PLAYER_ARMOR_FADE, ctx->fpr[0]);
                        guest_call(ctx, PSO3_TObjPlayer_CallHeldItemVfA8, player);
                    }
                }
            }
        } else if (state == 1) {
            /* state 1: raise the fade by 0.1 per frame until it reaches 1.0 */
            double f31 = g_f32(ctx, player + PLAYER_ARMOR_FADE);
            set_fpr(ctx, 1, g_f32(ctx, F32_ARMOR_FADE_STEP));
            set_fpr(ctx, 0, g_f32(ctx, F32_1_0_6950));
            f31 = (float)(f31 + ctx->fpr[1]);
            ctx->fpr[31] = f31;
            if (f31 > ctx->fpr[0] || f31 == ctx->fpr[0]) {   /* fcmpo; cror eq,gt,eq; bne skip */
                ctx->fpr[31] = ctx->fpr[0];
                g_w32(ctx, effect_rec + EFFREC_STATE, 2);
                guest_call(ctx, PSO3_TObjPlayer_OrFlags334_Thunk3, player);
                guest_call(ctx, PSO3_TObj_ClearMotionAndSetVolume, player);
            }
            write_f32(ctx, player + PLAYER_ARMOR_FADE, ctx->fpr[31]);
        }
    }
    q59_g3_restore_fpr(ctx, 31, saved_f31, saved_p31);
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8018B938 PSO3_TObjCMAutoMkData_Render (9 instructions). Draws the lines and triangle strip with f1 = self->scale (+0x38). */
void port_TObjCMAutoMkData_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* f1 = scale */
    set_fpr(ctx, 1, g_f32(ctx, self + CMMKDATA_SCALE));
    guest_call(ctx, PSO3_Gfx_DrawLinesAndTriStrip, self);
    port_frame_leave(ctx, 0x10);
}

/** 8018DBD4 PSO3_TObjCMMainMenu_DrawMenuItems (248 instructions). Draws the main menu item overlays in three passes driven by a fade/progress float (+0x38 clamped by +0x3C).
 * Pass 1 (progress above 0.33) draws each entry's overlay pair at a position taken from a limit table, pass 2 (above 0) applies a menu
 * adjust per entry, pass 3 (above 0.66) scales each entry by the squared third-pass progress, and the selected entry blinks (sin of CMM_FRAME).
 * Entry id 9 is dimmed (x0.4) while the character name is invalid. */
void port_TObjCMMainMenu_DrawMenuItems(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved_gprs[6];
    f64 saved_fprs[8], saved_ps1s[8];
    for (u32 i = 0; i < 6; i++) saved_gprs[i] = ctx->gpr[26 + i];
    for (u32 i = 0; i < 8; i++) { saved_fprs[i] = ctx->fpr[24 + i]; saved_ps1s[i] = ctx->ps1[24 + i]; }
    const u32 sp = port_frame_enter(ctx, 0xD0);
    ctx->gpr[31] = self;
    /* f29 = progress, clamped to its maximum */
    q59_g2_lfs(ctx, 29, self + CMMENU_REVEAL);
    q59_g2_lfs(ctx, 0, self + CMMENU_REVEAL_MAX);
    if (!(ctx->fpr[29] < ctx->fpr[0])) ctx->fpr[29] = ctx->fpr[0];
    /* pass 1: progress above 0.33 */
    q59_g2_lfs(ctx, 1, MENU_T_FIRST);
    if (!(ctx->fpr[29] < ctx->fpr[1] || ctx->fpr[29] == ctx->fpr[1])) {
        q59_g2_lfs(ctx, 0, MENU_T_SECOND);
        if (ctx->fpr[29] > ctx->fpr[0] || ctx->fpr[29] == ctx->fpr[0]) {
            q59_g2_lfs(ctx, 28, F32_1_0_56D4);
        } else {
            set_fpr(ctx, 0, (float)(ctx->fpr[29] - ctx->fpr[1]));
            set_fpr(ctx, 28, (float)(ctx->fpr[0] / ctx->fpr[1]));
        }
        q59_g2_lfs(ctx, 30, F32_1_0_56D4);
        ctx->gpr[3] = G_INITIAL_STACK; /* lis -0x7fc0 */
        q59_g2_lfs(ctx, 0, F32_80_0);
        ctx->gpr[4] = G_INITIAL_STACK;
        write_f32(ctx, sp + MENU_STK_ONE, ctx->fpr[30]);
        ctx->gpr[28] = MENU_LIMIT_TABLE; /* lis -0x7fc0; addi 0x7ca0 */
        ctx->fpr[31] = read_f64(ctx, MENU_I2D_BIAS); /* lfd 0x7e10(r3) */
        ctx->gpr[27] = 0;
        write_f32(ctx, sp + MENU_STK_ROW_Y, ctx->fpr[0]);
        ctx->gpr[30] = 0;
        q59_g2_lfs(ctx, 25, F32_115_0);
        ctx->gpr[29] = 0x43300000u;
        q59_g2_lfs(ctx, 26, F32_48_0);
        q59_g2_lfs(ctx, 27, F32_44_0);
        while ((s32)ctx->gpr[27] < g_s32(ctx, self + CMM_ENTRY_COUNT)) {
            ctx->gpr[3] = g_u32(ctx, self + CMM_ENTRIES);
            ctx->gpr[26] = 0;
            ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + ctx->gpr[30]);
            ctx->gpr[3] = guest_call(ctx, PSO3_TableStride20_FindShort, ctx->gpr[3] + MENU_ENTRY_ID_BASE);
            ctx->gpr[4] = ctx->gpr[3] + 0x90;
            ctx->gpr[3] = 0;
            for (u32 n = 0; n < 15; n++) {
                ctx->gpr[0] = g_u32(ctx, ctx->gpr[28] + ctx->gpr[3]);
                if ((s32)ctx->gpr[4] < (s32)ctx->gpr[0]) break;
                ctx->gpr[3] += 4;
            }
            ctx->gpr[0] ^= 0x80000000u;
            g_w32(ctx, sp + STK_I2D, ctx->gpr[29]);
            g_w32(ctx, sp + STK_I2D + 4, ctx->gpr[0]);
            ctx->fpr[0] = read_f64(ctx, sp + STK_I2D);
            write_f32(ctx, sp + MENU_STK_POS, ctx->fpr[25]);
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[31]));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[25]));
            fmadds_to_fpr(ctx, 24, 28, 0, 25);
            ctx->gpr[3] = guest_call(ctx, PSO3_Global_Check4ed0Is1);
            if (ctx->gpr[3] != 0 && (s32)ctx->gpr[27] == g_s32(ctx, self + CMM_SELECTED)) {
                ctx->gpr[0] = g_u32(ctx, self + CMM_FRAME);
                ctx->gpr[26] = 2;
                guest_call(ctx, PSO3_Nj_Sin_80384780, ctx->gpr[0] << 10);
                q59_g2_lfs(ctx, 2, F32_9_0);
                q59_g2_lfs(ctx, 0, sp + MENU_STK_POS);
                fmadds_to_fpr(ctx, 0, 2, 1, 0);
                write_f32(ctx, sp + MENU_STK_POS, ctx->fpr[0]);
            }
            q59_g2_lfs(ctx, 0, sp + MENU_STK_POS);
            ctx->gpr[3] = ctx->gpr[26] + 6;
            q59_g2_lfs(ctx, 1, F32_NEG_2_125);
            set_fpr(ctx, 0, (float)(ctx->fpr[24] - ctx->fpr[0]));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] / ctx->fpr[26]));
            write_f32(ctx, sp + MENU_STK_SCALE, ctx->fpr[0]);
            guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlayWithMaterialViaThunk2, ctx->gpr[3], sp + MENU_STK_POS, sp + MENU_STK_SCALE);
            write_f32(ctx, sp + MENU_STK_POS, ctx->fpr[24]);
            ctx->gpr[3] = ctx->gpr[26] + 7;
            q59_g2_lfs(ctx, 1, F32_NEG_2_125);
            write_f32(ctx, sp + MENU_STK_SCALE, ctx->fpr[30]);
            guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlayWithMaterialViaThunk2, ctx->gpr[3], sp + MENU_STK_POS, sp + MENU_STK_SCALE);
            q59_g2_lfs(ctx, 0, sp + MENU_STK_ROW_Y);
            ctx->gpr[27] += 1;
            ctx->gpr[30] += 4;
            set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[27]));
            write_f32(ctx, sp + MENU_STK_ROW_Y, ctx->fpr[0]);
        }
    }
    /* pass 2: progress above 0 */
    q59_g2_lfs(ctx, 0, F32_0_0_56B4);
    if (!(ctx->fpr[29] < ctx->fpr[0] || ctx->fpr[29] == ctx->fpr[0])) {
        q59_g2_lfs(ctx, 0, MENU_T_FIRST);
        if (ctx->fpr[29] > ctx->fpr[0] || ctx->fpr[29] == ctx->fpr[0]) {
            q59_g2_lfs(ctx, 24, F32_1_0_56D4);
        } else {
            set_fpr(ctx, 24, (float)(ctx->fpr[29] / ctx->fpr[0]));
        }
        q59_g2_lfs(ctx, 1, F32_95_0);
        ctx->gpr[26] = 0;
        q59_g2_lfs(ctx, 0, F32_80_0);
        write_f32(ctx, sp + MENU_STK_P2_X, ctx->fpr[1]);
        q59_g2_lfs(ctx, 28, F32_44_0);
        write_f32(ctx, sp + MENU_STK_P2_Y, ctx->fpr[0]);
        while ((s32)ctx->gpr[26] < g_s32(ctx, self + CMM_ENTRY_COUNT)) {
            ctx->gpr[27] = 0;
            ctx->gpr[3] = guest_call(ctx, PSO3_Global_Check4ed0Is1);
            if (ctx->gpr[3] != 0 && (s32)ctx->gpr[26] == g_s32(ctx, self + CMM_SELECTED)) ctx->gpr[27] = 0xFFFFFFFFu;
            ctx->fpr[2] = ctx->fpr[24];
            q59_g2_lfs(ctx, 1, F32_NEG_1_8125);
            ctx->gpr[3] = ctx->gpr[27] + 1;
            guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, ctx->gpr[3], sp + MENU_STK_P2_X);
            q59_g2_lfs(ctx, 0, sp + MENU_STK_P2_Y);
            ctx->gpr[26] += 1;
            set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[28]));
            write_f32(ctx, sp + MENU_STK_P2_Y, ctx->fpr[0]);
        }
    }
    q59_g2_lfs(ctx, 0, MENU_T_SECOND);
    if (!(ctx->fpr[29] < ctx->fpr[0] || ctx->fpr[29] == ctx->fpr[0])) {
        /* pass 3: progress above 0.66 */
        set_fpr(ctx, 3, (float)(ctx->fpr[29] - ctx->fpr[0]));
        q59_g2_lfs(ctx, 0, F32_0_34);
        q59_g2_lfs(ctx, 2, F32_144_0);
        ctx->gpr[26] = 0;
        q59_g2_lfs(ctx, 1, F32_93_0);
        ctx->gpr[30] = 0;
        set_fpr(ctx, 3, (float)(ctx->fpr[3] / ctx->fpr[0]));
        q59_g2_lfs(ctx, 0, F32_0_6);
        write_f32(ctx, sp + MENU_STK_P3_X, ctx->fpr[2]);
        q59_g2_lfs(ctx, 28, F32_44_0);
        write_f32(ctx, sp + MENU_STK_P3_Y, ctx->fpr[1]);
        set_fpr(ctx, 24, (float)(ctx->fpr[3] * ctx->fpr[3]));
        set_fpr(ctx, 25, (float)(ctx->fpr[0] * ctx->fpr[24]));
        while ((s32)ctx->gpr[26] < g_s32(ctx, self + CMM_ENTRY_COUNT)) {
            ctx->gpr[3] = g_u32(ctx, self + CMM_ENTRIES);
            ctx->gpr[29] = 0;
            ctx->gpr[0] = g_u32(ctx, ctx->gpr[3] + ctx->gpr[30]);
            if ((s32)ctx->gpr[0] == 9) {
                ctx->gpr[3] = guest_call(ctx, PSO3_CharName_Validate, g_u32(ctx, self + CMM_RECORD));
                if (ctx->gpr[3] == 0) ctx->gpr[29] = 1;
            }
            ctx->gpr[27] = ctx->gpr[29] & 0xFF;
            ctx->gpr[3] = guest_call(ctx, PSO3_Global_Check4ed0Is1);
            if (ctx->gpr[3] != 0 && (s32)ctx->gpr[26] == g_s32(ctx, self + CMM_SELECTED)) {
                ctx->gpr[0] = g_u32(ctx, self + CMM_FRAME);
                guest_call(ctx, PSO3_Nj_Sin_80384780, ctx->gpr[0] << 10);
                q59_g2_lfs(ctx, 2, F32_0_25);
                q59_g2_lfs(ctx, 0, F32_1_0_56D4);
                fmadds_to_fpr(ctx, 1, 2, 1, 0);
                if (ctx->fpr[1] > ctx->fpr[0]) ctx->fpr[1] = ctx->fpr[0];
                set_fpr(ctx, 2, (float)(ctx->fpr[1] * ctx->fpr[24]));
                if (ctx->gpr[27] != 0) {
                    q59_g2_lfs(ctx, 0, F32_0_4);
                    set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[0]));
                }
                ctx->gpr[3] = g_u32(ctx, self + CMM_ENTRIES);
                q59_g2_lfs(ctx, 1, F32_NEG_1_8125);
                ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + ctx->gpr[30]);
                guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, ctx->gpr[3] + MENU_ENTRY_ID_BASE, sp + MENU_STK_P3_X);
            } else {
                ctx->fpr[2] = ctx->fpr[25];
                if (ctx->gpr[27] != 0) {
                    q59_g2_lfs(ctx, 0, F32_0_4);
                    set_fpr(ctx, 2, (float)(ctx->fpr[25] * ctx->fpr[0]));
                }
                ctx->gpr[3] = g_u32(ctx, self + CMM_ENTRIES);
                q59_g2_lfs(ctx, 1, F32_NEG_1_8125);
                ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + ctx->gpr[30]);
                guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, ctx->gpr[3] + MENU_ENTRY_ID_BASE, sp + MENU_STK_P3_X);
            }
            q59_g2_lfs(ctx, 0, sp + MENU_STK_P3_Y);
            ctx->gpr[26] += 1;
            ctx->gpr[30] += 4;
            set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[28]));
            write_f32(ctx, sp + MENU_STK_P3_Y, ctx->fpr[0]);
        }
    }
    for (u32 i = 0; i < 6; i++) ctx->gpr[26 + i] = saved_gprs[i];
    for (u32 i = 0; i < 8; i++) { ctx->fpr[24 + i] = saved_fprs[i]; ctx->ps1[24 + i] = saved_ps1s[i]; }
    port_frame_leave(ctx, 0xD0);
}

/** 80190160 PSO3_TChCrEffTag_Render (10 instructions). Reset Z state, apply screen shift, apply alpha/Z state. */
void port_TChCrEffTag_Render(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* reset the Z state, apply the screen shift, then the alpha / Z state */
    guest_call(ctx, PSO3_Gfx_ResetZState_8009EFB0);
    guest_call(ctx, PSO3_Gx_ApplyScreenShift_8001E674);
    guest_call(ctx, PSO3_Gx_ApplyAlphaZState_8009F09C);
    port_frame_leave(ctx, 0x10);
}

/** 801A1C4C PSO3_TAdSinglePlyChrSelectGC_Render (9 instructions). Calls TAdDrawLineCtrl_GetInstance and returns its result. */
void port_TAdSinglePlyChrSelectGC_Render(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* only fetches the draw-line controller instance (the result stays in r3) */
    guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance);
    port_frame_leave(ctx, 0x10);
}

/** 801A46F0 PSO3_CardMount_StateMachine (355 instructions). Per-frame memory-card mount/verify state machine for slot A (states
 * 0-12) and slot B (states 13-25), state in self+0x1C; resets to state 0 when the card-0 probe fails or the ad-player global is set. */
void port_CardMount_StateMachine(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* publish the state; losing card 0 resets the machine to state 0 */
    guest_call(ctx, PSO3_TAdPlayerLoadGC_SetGlobal4ce0, g_u32(ctx, self + CARDMOUNT_STATE));
    if (guest_call(ctx, PSO3_MemCard_Probe, 0) == 0) g_w32(ctx, self + CARDMOUNT_STATE, 0);
    const u32 state = g_u32(ctx, self + CARDMOUNT_STATE);
    if (state <= 0x19) {
        ctx->gpr[3] = CARDMOUNT_JUMP_TABLE;   /* lis -0x7fba; addi 0x79a0: the jump table base is left in r3 */
        switch (state) {
        /* slot A: probe, mount, open the file records, check and read the card (states 0-12) */
        case 0:
            if (g_s32(ctx, self + CARDMOUNT_MODE) == 2) {
                if (guest_call(ctx, PSO3_MemCard_FinishAndClose, 1) != 0) break;
                if (guest_call(ctx, PSO3_MemCard_Probe, 0) == 0) break;
                g_w32(ctx, self + CARDMOUNT_STATE, 1);
            } else {
                if (guest_call(ctx, PSO3_MemCard_Probe, 0) == 0) break;
                g_w32(ctx, self + CARDMOUNT_STATE, 1);
            }
            break;
        case 1:
            if (guest_call(ctx, PSO3_MemCard_Mount, 0) == 0) {
                if (guest_call(ctx, PSO3_MemCard_GetLastStatus, 0) + 0x10000u == MEMCARD_STATUS_NOCARD_B) break;
            }
            g_w32(ctx, self + CARDMOUNT_STATE, 2);
            break;
        case 2:
            if (guest_call(ctx, PSO3_MemCard_Mount, 0) != 0 || guest_call(ctx, PSO3_MemCard_GetLastStatus, 0) + 0x10000u != MEMCARD_STATUS_FF21)
                g_w32(ctx, self + CARDMOUNT_STATE, 3);
            /* fall through to the state 3 body */
        case 3:
            if (guest_call(ctx, PSO3_MemCard_Mount, 0) == 0) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 4);
            break;
        case 4:
            if (guest_call(ctx, PSO3_MemCard_MountAndCheck, 0) != 0) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 5);
            break;
        case 5:
            if (guest_call(ctx, PSO3_MemCard_OpenByName, 0, G_CF_FILE_REC /* lis -0x7fbb; addi 0x5290 */, 1) + 0x10000u == MEMCARD_STATUS_FF41) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 6);
            break;
        case 6:
            if (guest_call(ctx, PSO3_MemCard_OpenByName, 0, G_CF_FILE_REC, 1) != 0) break;
            if (guest_call(ctx, PSO3_MemCard_GetOpState, ctx->gpr[3]) != 0) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 7);
            break;
        case 7:
            if (guest_call(ctx, PSO3_MemCard_OpenByName, 0, G_STR_CARD_SYSTEM /* lis -0x7fbb; addi 0x52e4 */, 1) + 0x10000u == MEMCARD_STATUS_FF41) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 8);
            break;
        case 8:
            if (guest_call(ctx, PSO3_MemCard_CloseSystemFile_Thunk, ctx->gpr[3]) + 0x10000u == MEMCARD_STATUS_FF05) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 9);
            break;
        case 9:
            if (guest_call(ctx, PSO3_MemCard_GetOpState, ctx->gpr[3]) != 0) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0xA);
            break;
        case 10:
            if (guest_call(ctx, PSO3_Card0_VerifyAndRead, ctx->gpr[3]) == 1) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0xB);
            break;
        case 11:
            if (guest_call(ctx, PSO3_Card0_VerifyAndRead, ctx->gpr[3]) == 5) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0xC);
            break;
        case 12:
            if (g_s32(ctx, self + CARDMOUNT_MODE) != 1) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0xD);
            break;
        /* slot B (states 13-25): the same steps; any lost probe goes back to state 13 */
        case 13:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) g_w32(ctx, self + CARDMOUNT_STATE, 0xD);
            else g_w32(ctx, self + CARDMOUNT_STATE, 0xE);
            break;
        case 14:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) { g_w32(ctx, self + CARDMOUNT_STATE, 0xD); break; }
            if (guest_call(ctx, PSO3_MemCard_Mount, 1) == 0) {
                if (guest_call(ctx, PSO3_MemCard_GetLastStatus, 1) + 0x10000u == MEMCARD_STATUS_NOCARD_B) break;
            }
            g_w32(ctx, self + CARDMOUNT_STATE, 0xF);
            break;
        case 15:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) {
                g_w32(ctx, self + CARDMOUNT_STATE, 0xD);
            } else if (guest_call(ctx, PSO3_MemCard_Mount, 1) != 0 || guest_call(ctx, PSO3_MemCard_GetLastStatus, 1) + 0x10000u != MEMCARD_STATUS_FF21) {
                g_w32(ctx, self + CARDMOUNT_STATE, 0x10);
            }
            /* fall through to the state 16 body */
        case 16:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) { g_w32(ctx, self + CARDMOUNT_STATE, 0xD); break; }
            if (guest_call(ctx, PSO3_MemCard_Mount, 1) == 0) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0x11);
            break;
        case 17:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) { g_w32(ctx, self + CARDMOUNT_STATE, 0xD); break; }
            if (guest_call(ctx, PSO3_MemCard_MountAndCheck, 1) != 0) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0x12);
            break;
        case 18:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) { g_w32(ctx, self + CARDMOUNT_STATE, 0xD); break; }
            if (guest_call(ctx, PSO3_MemCard_OpenByName, 1, G_CF_FILE_REC, 1) + 0x10000u == MEMCARD_STATUS_FF41) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0x13);
            break;
        case 19:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) { g_w32(ctx, self + CARDMOUNT_STATE, 0xD); break; }
            if (guest_call(ctx, PSO3_MemCard_OpenByName, 1, G_CF_FILE_REC, 1) != 0) break;
            if (guest_call(ctx, PSO3_MemCard_GetOpState, ctx->gpr[3]) != 0) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0x14);
            break;
        case 20:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) { g_w32(ctx, self + CARDMOUNT_STATE, 0xD); break; }
            if (guest_call(ctx, PSO3_MemCard_OpenByName, 1, G_STR_CARD_SYSTEM, 1) + 0x10000u == MEMCARD_STATUS_FF41) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0x15);
            break;
        case 21:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) { g_w32(ctx, self + CARDMOUNT_STATE, 0xD); break; }
            if (guest_call(ctx, PSO3_MemCard_OpenByName, 1, G_CF_FILE_REC, 1) != 0) break;
            if (guest_call(ctx, PSO3_MemCard_CloseSystemFileAlt_Thunk, ctx->gpr[3]) + 0x10000u == MEMCARD_STATUS_FF05) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0x16);
            break;
        case 22:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) { g_w32(ctx, self + CARDMOUNT_STATE, 0xD); break; }
            if (guest_call(ctx, PSO3_MemCard_GetOpState, ctx->gpr[3]) != 0) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0x17);
            break;
        case 23:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) { g_w32(ctx, self + CARDMOUNT_STATE, 0xD); break; }
            if (guest_call(ctx, PSO3_Card1_VerifyAndRead, ctx->gpr[3]) == 1) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0x18);
            break;
        case 24:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) { g_w32(ctx, self + CARDMOUNT_STATE, 0xD); break; }
            if (guest_call(ctx, PSO3_Card1_VerifyAndRead, ctx->gpr[3]) == 5) break;
            g_w32(ctx, self + CARDMOUNT_STATE, 0x19);
            break;
        case 25:
            if (guest_call(ctx, PSO3_MemCard_Probe, 1) == 0) g_w32(ctx, self + CARDMOUNT_STATE, 0xD);
            break;
        }
    }
    /* a request from the ad player resets the machine */
    if (guest_call(ctx, PSO3_TAdPlayerLoadGC_GetGlobal4fe8, ctx->gpr[3]) != 0) {
        guest_call(ctx, PSO3_Global_Set4fe8, 0);
        g_w32(ctx, self + CARDMOUNT_STATE, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801ACA6C PSO3_TAdChrSelASlotGC_Render (9 instructions). Returns the TAdDrawLineCtrl instance. */
void port_TAdChrSelASlotGC_Render(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance);
    port_frame_leave(ctx, 0x10);
}

/** 801B5250 PSO3_TPlayerMotionCtrlA_SetGlobalBit2 (10 instructions). Sets bit 2 of the 32-bit flag word at r13 - 0x4BC4. */
void port_TPlayerMotionCtrlA_SetGlobalBit2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Bits32_Set, PLAYER_MOTION_GLOBAL_BITS, PLAYER_MOTION_BIT_2);
    port_frame_leave(ctx, 0x10);
}

/** 801B5278 PSO3_TPlayerMotionCtrlA_TestGlobalBit2 (10 instructions). Tests bit 2 of the global bit set at r13-0x4BC4. */
void port_TPlayerMotionCtrlA_TestGlobalBit2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Bits32_Test_8001968C, PLAYER_MOTION_GLOBAL_BITS, PLAYER_MOTION_BIT_2);
    port_frame_leave(ctx, 0x10);
}

/** 801B52A0 PSO3_TPlayerMotionCtrlA_SetGlobalBit1 (10 instructions). Sets bit 1 in the global bit set at r13-0x4BC4. */
void port_TPlayerMotionCtrlA_SetGlobalBit1(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Bits32_Set, PLAYER_MOTION_GLOBAL_BITS, PLAYER_MOTION_BIT_1);
    port_frame_leave(ctx, 0x10);
}

/** 801B52C8 PSO3_TPlayerMotionCtrlA_TestGlobalBit1 (10 instructions). Bits32_Test(&small-data -0x4BC4, 1). */
void port_TPlayerMotionCtrlA_TestGlobalBit1(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Bits32_Test_8001968C, PLAYER_MOTION_GLOBAL_BITS, PLAYER_MOTION_BIT_1);
    port_frame_leave(ctx, 0x10);
}

/** 801BAC54 PSO3_TTitleRoot_Render (8 instructions). Resets the full-screen view. */
void port_TTitleRoot_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the title root only resets the full-screen view */
    guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8, self);
    port_frame_leave(ctx, 0x10);
}

/** 801BB268 PSO3_TGameModeSelect_Render (8 instructions). Resets the full-screen view. */
void port_TGameModeSelect_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the mode select only resets the full-screen view */
    guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8, self);
    port_frame_leave(ctx, 0x10);
}

/** 801BB920 PSO3_TCardAeFrameAnim_Update (238 instructions). Card animation controller: state 0 waits for the pad press or flag and starts the clips and fade, state 1 plays the loop and handles the repeat press, then the shared tail steps the child clips and the frame counter. */
void port_TCardAeFrameAnim_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    u32 was_confirmed = 0;
    ctx->gpr[31] = 0;
    const u32 intro_unit = guest_call(ctx, PSO3_Global_Get6ca8);
    const u32 intro_frames = intro_unit * 0x1D;
    ctx->gpr[30] = intro_frames;
    /* state 0: wait for the confirm press (or a skip request), then start the clips and the fade; 1: play the loop and watch for a repeat press */
    const s32 state = (s32)g_u32(ctx, self + AEANIM_STATE);
    if (state == 0) {
        const u32 confirm_pressed = guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_STATE /* lis -0x7fb6; addi 0x2918; addi 0x20 */, 8);
        ctx->gpr[27] = confirm_pressed;
        u32 r28 = 0;
        ctx->gpr[28] = 0;
        const u32 clip_done_a = guest_call(ctx, PSO3_CardObjFlags_Test80, g_u32(ctx, self + AEANIM_CLIP_A) + AE_PLAYER);
        if (clip_done_a == 0 && confirm_pressed != 0) { r28 = 1; ctx->gpr[28] = 1; }
        u32 r27 = r28 & 0xFF;
        ctx->gpr[27] = r27;
        const u32 clip_done_b = guest_call(ctx, PSO3_CardObjFlags_Test80, g_u32(ctx, self + AEANIM_CLIP_A) + AE_PLAYER);
        const u32 pending = g_u32(ctx, G_SKIP_INTRO_REQUEST);
        r28 = clip_done_b;
        ctx->gpr[28] = r28;
        g_w32(ctx, G_SKIP_INTRO_REQUEST, 0);
        if (!((s32)r27 == 0 && (s32)r28 == 0 && pending == 0)) {
            guest_call(ctx, PSO3_AeAnimPlayer_SetClip_Thunk, g_u32(ctx, self + AEANIM_CLIP_A) + AE_PLAYER, 0x1A9, 1);
            guest_call(ctx, PSO3_AeFlags4_Clear161, g_u32(ctx, self + AEANIM_CLIP_B) + AE_PLAYER);
            guest_call(ctx, PSO3_Object_SetPacked4, g_u32(ctx, self + AEANIM_CLIP_B) + AE_PLAYER, 0x10);
            if ((s32)r27 != 0) {
                r27 = 5;
                ctx->gpr[27] = r27;
                if ((s32)g_u32(ctx, self + AEANIM_FRAME) >= (s32)intro_frames) {
                    r27 = 0;
                    ctx->gpr[27] = 0;
                    g_w32(ctx, self + AEANIM_SKIP, 1);
                    guest_call(ctx, PSO3_SE_Play_Thunk2, g_u32(ctx, self + AEANIM_SOUND));
                }
                guest_call(ctx, PSO3_SE_Play_80130608, 0x00051421u /* lis 5; addi 0x1421 */, 0, 0, 0);
                guest_call(ctx, PSO3_UiFade_Start, g_u32(ctx, self + AEANIM_FADE), 1, r27);
                was_confirmed = 1;
                ctx->gpr[31] = 1;
            }
            g_w32(ctx, self + AEANIM_COUNTDOWN, (s32)r28 == 0 ? 0xF : 0);
            g_w32(ctx, self + AEANIM_STATE, 1);
        }
    } else if (state == 1) {
        if (guest_call(ctx, PSO3_TCAeFrm_Get8_8024ED20, g_u32(ctx, self + AEANIM_CLIP_B) + AE_PLAYER) == 0x1CE) {
            if (guest_call(ctx, PSO3_CardObjFlags_Test80, g_u32(ctx, self + AEANIM_CLIP_B) + AE_PLAYER) != 0)
                guest_call(ctx, PSO3_AeAnimPlayer_SetClip_Thunk, g_u32(ctx, self + AEANIM_CLIP_B) + AE_PLAYER, 0x1CB, 1);
        }
        const u32 r28 = guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */, 8);
        ctx->gpr[28] = r28;
        const u32 countdown = g_u32(ctx, self + AEANIM_COUNTDOWN) - 1;
        g_w32(ctx, self + AEANIM_COUNTDOWN, countdown);
        if ((s32)countdown < 0
            && guest_call(ctx, PSO3_Field20_IsZero, g_u32(ctx, self + AEANIM_FADE)) == 0
            && (s32)r28 != 0
            && guest_call(ctx, PSO3_Object_Get3cF, g_u32(ctx, self + AEANIM_SOUND)) == 0) {
            g_w32(ctx, self + AEANIM_SKIP, 1);
            guest_call(ctx, PSO3_SE_Play_Thunk2, g_u32(ctx, self + AEANIM_SOUND));
        }
    }
    /* the tail steps the child clips once the intro time has passed, then counts the frame */
    /* shared tail (bbb1c) */
    {
        const u32 tail_frames = guest_call(ctx, PSO3_Global_Get6ca8) * 0x1A;
        ctx->gpr[3] = tail_frames;
        if ((s32)g_u32(ctx, self + AEANIM_FRAME) >= (s32)tail_frames || g_u32(ctx, self + AEANIM_TAIL_DONE) != 0) {
            const u32 aeFlags = guest_call(ctx, PSO3_Ae_Get4_8024F2EC, g_u32(ctx, self + AEANIM_CLIP_C) + AE_PLAYER);
            if (aeFlags & 0x20) {
                guest_call(ctx, PSO3_AeFlags4_Clear161, g_u32(ctx, self + AEANIM_CLIP_C) + AE_PLAYER);
                guest_call(ctx, PSO3_Object_SetPacked4, g_u32(ctx, self + AEANIM_CLIP_C) + AE_PLAYER, 0x10);
                guest_call(ctx, PSO3_AeFlags4_Clear161, g_u32(ctx, self + AEANIM_CLIP_D) + AE_PLAYER);
                guest_call(ctx, PSO3_Object_SetPacked4, g_u32(ctx, self + AEANIM_CLIP_D) + AE_PLAYER, 0x10);
            } else {
                if (guest_call(ctx, PSO3_TCAeFrm_Get8_8024ED20, g_u32(ctx, self + AEANIM_CLIP_C) + AE_PLAYER) == 0x1B7) {
                    if (guest_call(ctx, PSO3_CardObjFlags_Test80, g_u32(ctx, self + AEANIM_CLIP_C) + AE_PLAYER) != 0)
                        guest_call(ctx, PSO3_AeAnimPlayer_SetClip_Thunk, g_u32(ctx, self + AEANIM_CLIP_C) + AE_PLAYER, 0x1B5, 1);
                }
                if (guest_call(ctx, PSO3_TCAeFrm_Get8_8024ED20, g_u32(ctx, self + AEANIM_CLIP_D) + AE_PLAYER) == 0x1BB) {
                    if (guest_call(ctx, PSO3_CardObjFlags_Test80, g_u32(ctx, self + AEANIM_CLIP_D) + AE_PLAYER) != 0)
                        guest_call(ctx, PSO3_AeAnimPlayer_SetClip_Thunk, g_u32(ctx, self + AEANIM_CLIP_D) + AE_PLAYER, 0x1B9, 1);
                }
            }
        }
        if ((s32)was_confirmed != 0) g_w32(ctx, self + AEANIM_TAIL_DONE, 0);
        if (g_u32(ctx, self + AEANIM_TAIL_DONE) == 0
            && ((s32)g_u32(ctx, self + AEANIM_FRAME) == (s32)intro_frames || (s32)g_u32(ctx, self + AEANIM_STATE) == 1)) {
            guest_call(ctx, PSO3_AeFlags4_ClearE0, g_u32(ctx, self + AEANIM_CLIP_E) + AE_PLAYER);
            guest_call(ctx, PSO3_Object_SetPacked4, g_u32(ctx, self + AEANIM_CLIP_E) + AE_PLAYER, 0x10);
            if ((s32)was_confirmed != 0) guest_call(ctx, PSO3_AeAnim_SetMode_8024F1E4, g_u32(ctx, self + AEANIM_CLIP_E) + AE_PLAYER, 1);
            g_w32(ctx, self + AEANIM_TAIL_DONE, 1);
        }
        if (g_u32(ctx, self + AEANIM_SKIP) != 0 || (s32)g_u32(ctx, self + AEANIM_COUNTDOWN) > 0) {
            guest_call(ctx, PSO3_AeAnim_SetMode_8024F1E4, g_u32(ctx, self + AEANIM_CLIP_F) + AE_PLAYER, 0);
            guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, g_u32(ctx, self + AEANIM_CLIP_F) + AE_PLAYER);
        } else {
            guest_call(ctx, PSO3_AeFlags4_ClearE0, g_u32(ctx, self + AEANIM_CLIP_F) + AE_PLAYER);
        }
        const u32 cur_frame = g_u32(ctx, self + AEANIM_FRAME);
        ctx->gpr[3] = cur_frame;
        g_w32(ctx, self + AEANIM_FRAME, cur_frame + 1);
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801BC094 PSO3_CardLoadScreen_Draw (51 instructions). If bit 1 of the load flags is set, draws the two card load screen objects with 2D view state set up. */
void port_CardLoadScreen_Draw(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if ((g_u32(ctx, G_SCREEN_FLASH_FLAGS) & 2) != 0) {
        /* update (virtual +0xC) both load screen objects */
        u32 obj = g_u32(ctx, CARDLOAD_OBJ_A);
        ctx->gpr[3] = obj;
        if (obj != 0) q59_g2_vcall(ctx, obj, 0xC);
        obj = g_u32(ctx, CARDLOAD_OBJ_B);
        ctx->gpr[3] = obj;
        if (obj != 0) q59_g2_vcall(ctx, obj, 0xC);
        /* 2D view state: projection, Z mode, fog off, blend */
        q59_g2_lfs(ctx, 1, CARDLOAD_ASPECT);
        q59_g2_lfs(ctx, 2, CARDLOAD_NEAR);
        q59_g2_lfs(ctx, 3, CARDLOAD_FAR);
        guest_call(ctx, CARDLOAD_SET_PROJECTION, CARDLOAD_FOV);
        guest_call(ctx, PSO3_Gx_SetZModeAndCompLoc_8009EECC);
        guest_call(ctx, PSO3_Fog_Disable_800FB938);
        guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8);
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha_8009F584);
        obj = g_u32(ctx, CARDLOAD_OBJ_A);
        ctx->gpr[3] = obj;
        if (obj != 0) q59_g2_vcall(ctx, obj, 0x10);
        obj = g_u32(ctx, CARDLOAD_OBJ_B);
        ctx->gpr[3] = obj;
        if (obj != 0) q59_g2_vcall(ctx, obj, 0x10);
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha_8009F584);
        guest_call(ctx, PSO3_Gx_ApplyScreenShift_8001E674);
        guest_call(ctx, PSO3_Fog_Enable_800FB95C);
        guest_call(ctx, PSO3_Gx_ApplyAlphaZState_8009F09C);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801BF604 PSO3_TCheckMemoryCard_CheckMemCard (72 instructions). Step through probe/mount/close/check; returns a status code (1,4,2,8) or the saved-state code with bit 0x10 when the open fails. */
void port_TCheckMemoryCard_CheckMemCard(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* no card: 1; mount fails: 4; card busy (retry counted): 2; check fails: 8; else the saved result */
    if ((s32)guest_call(ctx, PSO3_MemCard_Probe, 0) == 0) {
        g_w32(ctx, self + MEMCHK_CHECKED, 0);
        ctx->gpr[3] = MEMCHK_RES_NO_CARD;
    } else if ((s32)guest_call(ctx, PSO3_MemCard_Mount, 0) == 0) {
        g_w32(ctx, self + MEMCHK_CHECKED, 0);
        ctx->gpr[3] = MEMCHK_RES_MOUNT;
    } else if ((s32)guest_call(ctx, PSO3_MemCard_FinishAndClose, 0) != 0) {
        g_w32(ctx, self + MEMCHK_RETRY, g_u32(ctx, self + MEMCHK_RETRY) + 1);
        g_w32(ctx, self + MEMCHK_CHECKED, 0);
        ctx->gpr[3] = MEMCHK_RES_BUSY;
    } else {
        g_w32(ctx, self + MEMCHK_RETRY, 0);
        if ((s32)guest_call(ctx, PSO3_MemCard_MountAndCheck, 0) != 0) {
            g_w32(ctx, self + MEMCHK_CHECKED, 0);
            ctx->gpr[3] = MEMCHK_RES_CHECK;
        } else if (g_u32(ctx, self + MEMCHK_CHECKED) != 0) {
            ctx->gpr[3] = g_u32(ctx, self + MEMCHK_RESULT);
        } else {
            g_w32(ctx, self + MEMCHK_CHECKED, 1);
            /* first check after a mount: read the system file, then try to open the data file (mode picks which) */
            u32 result = guest_call(ctx, PSO3_MemCard_ReadSystemFileChecked_Thunk, self);
            const u32 flag = g_u32(ctx, self + MEMCHK_MODE);
            ctx->gpr[31] = result;
            if (flag != 0) {
                if ((s32)guest_call(ctx, PSO3_MemCard_OpenByName_Thunk3, 0) == 0) { result |= MEMCHK_RES_OPEN; ctx->gpr[31] = result; }
            } else {
                if ((s32)guest_call(ctx, PSO3_MemCard_OpenSaveFileByName, 0) == 0) { result |= MEMCHK_RES_OPEN; ctx->gpr[31] = result; }
            }
            ctx->gpr[3] = result;
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801BFDC8 PSO3_TCheckMemoryCard_UpdateResultState (62 instructions). Maps the result flag word (self+0x28) to a new state:
 * bit 0 closes windows / polls the disc error, bits 2-4 go to state 3 (card present, self+0x40 set) or 1, zero goes to 2. */
void port_TCheckMemoryCard_UpdateResultState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 flags = g_u32(ctx, self + MEMCHK_RESULT);
    /* busy: wait. no card: close the windows and poll the disc error. other failures: state 3 (card present) or 1; no flags: state 2 */
    if (flags & MEMCHK_RES_BUSY) {
        /* nothing */
    } else if (flags & MEMCHK_RES_NO_CARD) {
        if (g_u32(ctx, self + MEMCHK_KEEP_WINDOWS) == 0) guest_call(ctx, PSO3_QuestMenu_CloseWindows_Thunk, self, 0, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_Disc_PollError_800C96DC, ctx->gpr[3]);
        if ((s8)ctx->gpr[3] != 0) guest_call(ctx, PSO3_Scene_ReturnToSaved, ctx->gpr[3]);
    } else if (flags & MEMCHK_RES_MOUNT) {
        guest_call(ctx, PSO3_TCheckMemoryCard_SetState, self, g_s32(ctx, self + MEMCHK_CARD_PRESENT) != 0 ? 3 : 1);
    } else if (flags & MEMCHK_RES_CHECK) {
        guest_call(ctx, PSO3_TCheckMemoryCard_SetState, self, g_s32(ctx, self + MEMCHK_CARD_PRESENT) != 0 ? 3 : 1);
    } else if (flags & MEMCHK_RES_OPEN) {
        guest_call(ctx, PSO3_TCheckMemoryCard_SetState, self, g_s32(ctx, self + MEMCHK_CARD_PRESENT) != 0 ? 3 : 1);
    } else if ((s32)flags == 0) {
        guest_call(ctx, PSO3_TCheckMemoryCard_SetState, self, 2);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80225688 PSO3_TCardModTex_Render (129 instructions). Sorts the queued draw entries by float key (+0x10) with fog off, draws each (text, font, object or card sprite), then clears the queue and sets a flag. */
void port_TCardModTex_Render_q59(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    /* bubble sort the queue by the float key (ENTRY_KEY), fog off */
    u32 swapped = 1;
    while (swapped != 0) {
        const s32 count = g_s32(ctx, self + CMT_COUNT);
        swapped = 0;
        if (count > 1) {
            for (u32 off = 4; off < (u32)(count - 1) * 4 + 4; off += 4) {
                const u32 slot = g_u32(ctx, self + CMT_QUEUE) + off;
                const u32 cur = g_u32(ctx, slot), prev = g_u32(ctx, slot - 4);
                set_fpr(ctx, 1, g_f32(ctx, cur + ENTRY_KEY));
                set_fpr(ctx, 0, g_f32(ctx, prev + ENTRY_KEY));
                if (ctx->fpr[1] < ctx->fpr[0]) { /* fcmpo f1,f0; bge skips */
                    g_w32(ctx, slot, prev);
                    swapped = 1;
                    g_w32(ctx, g_u32(ctx, self + CMT_QUEUE) + off - 4, cur);
                    break;
                }
            }
        }
    }
    /* draw every entry: negative kind = text, 0x15 = children, other >= 0x12 = object, else a card sprite */
    ctx->gpr[28] = 0;
    ctx->gpr[30] = 0;
    for (u32 i = 0, off = 0; (s32)i < g_s32(ctx, self + CMT_COUNT); i++, off += 4) {
        ctx->gpr[28] = i; ctx->gpr[30] = off;
        const u32 entry = g_u32(ctx, g_u32(ctx, self + CMT_QUEUE) + off);
        const s32 kind = g_s32(ctx, entry + ENTRY_KIND);
        s32 entry_other = 0;
        if (kind >= 0) entry_other = g_s32(ctx, entry + ENTRY_OTHER);
        if (kind < 0 || entry_other < 0) {
            if (kind >= 0) {
                const u32 scissor = g_u32(ctx, entry + ENTRY_SCISSOR);
                ctx->gpr[29] = scissor;
                if (scissor != 0) {
                    guest_call(ctx, SDK_GXGetScissor, sp + STK_SCISSOR_X, sp + STK_SCISSOR_Y, sp + STK_SCISSOR_W, sp + STK_SCISSOR_H);
                    guest_call(ctx, SDK_GXSetScissor, g_u32(ctx, scissor), g_u32(ctx, scissor + SCISSOR_TOP), g_u32(ctx, scissor + SCISSOR_WIDTH), g_u32(ctx, scissor + SCISSOR_HEIGHT));
                }
                const u32 entry_again = g_u32(ctx, g_u32(ctx, self + CMT_QUEUE) + off);
                set_fpr(ctx, 1, g_f32(ctx, entry_again + ENTRY_X));
                set_fpr(ctx, 2, g_f32(ctx, entry_again + ENTRY_Y));
                const u32 a3 = g_u32(ctx, entry_again), a4 = g_u32(ctx, entry_again + ENTRY_ARG);
                set_fpr(ctx, 3, g_f32(ctx, entry_again + ENTRY_KEY));
                guest_call(ctx, PSO3_Font_DrawString_Thunk, a3, a4);
                const u32 entry_after = g_u32(ctx, g_u32(ctx, self + CMT_QUEUE) + off);
                if (g_u32(ctx, entry_after + ENTRY_SCISSOR) != 0)
                    guest_call(ctx, SDK_GXSetScissor, g_u32(ctx, sp + STK_SCISSOR_X), g_u32(ctx, sp + STK_SCISSOR_Y), g_u32(ctx, sp + STK_SCISSOR_W), g_u32(ctx, sp + STK_SCISSOR_H));
            } else {
                set_fpr(ctx, 1, g_f32(ctx, entry + ENTRY_X));
                set_fpr(ctx, 2, g_f32(ctx, entry + ENTRY_Y));
                set_fpr(ctx, 3, g_f32(ctx, entry + ENTRY_KEY));
                guest_call(ctx, PSO3_FontSmall_DrawString, g_u32(ctx, entry + ENTRY_ARG), g_u32(ctx, entry));
            }
        } else if (kind >= 0x12) {
            if (kind == 0x15) {
                guest_call(ctx, PSO3_TObject_RenderChildren_80134750, g_u32(ctx, entry));
                guest_call(ctx, PSO3_Fog_Disable_800FB938);
            } else {
                const u32 obj = g_u32(ctx, entry);
                const u32 method = g_u32(ctx, g_u32(ctx, obj) + 0x10);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, obj);
            }
        } else {
            g_w32(ctx, sp + STK_SPRITE_ARG_9, 0);
            g_w32(ctx, sp + STK_SPRITE_ARG_10, 1);
            g_w32(ctx, sp + STK_SPRITE_ARG_11, 0);
            const u32 a4 = g_u32(ctx, entry + ENTRY_ARG), a7 = g_u32(ctx, entry + ENTRY_ARG2);
            set_fpr(ctx, 1, g_f32(ctx, entry + ENTRY_SCALE_X));
            set_fpr(ctx, 2, g_f32(ctx, entry + ENTRY_SCALE_Y));
            guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, entry + ENTRY_X, a4, (u32)kind, (u32)entry_other, a7, 0, 0, 0);
        }
    }
    /* clear the queue, fog back on, and set the "drawn" flag */
    g_w32(ctx, self + CMT_FLAG, 0);
    g_w32(ctx, self + CMT_COUNT, 0);
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    g_w32(ctx, SMALL_DATA(-0x4498), 1);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 80285468 PSO3_CardDB_LoadFromPRS (151 instructions). Loads the card relocation file and the PRS card data, remaps card record class bytes 3/4/11/13 -> 13 else 12 and marks them in the save image bitmap. */
void port_CardDB_LoadFromPRS(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    /* allocate the work buffer, load the card table file and apply its relocations */
    u32 work_buffer = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, CARDDB_WORK_SIZE);
    u32 table_root = 0, r29 = 0, card_id = 0;
    ctx->gpr[31] = work_buffer;
    if (work_buffer != 0) {
        const u32 rel_file = CARDDB_REL_FILE; /* lis -0x7fbe; addi -0x2300 */
        g_w32(ctx, CARDDB_REL_SIZE, guest_call(ctx, PSO3_File_GetSize_8004D4B4, rel_file));
        table_root = guest_call(ctx, PSO3_RelFile_ApplyRelocationsAndDtor, rel_file, work_buffer);
        ctx->gpr[30] = table_root;
        if (table_root != 0) {
            guest_call(ctx, PSO3_CardTable_LoadFromArray, g_u32(ctx, table_root));
            r29 = guest_call(ctx, PSO3_SaveImage_GetBase);
            ctx->gpr[29] = r29;
            if (r29 != 0) {
                /* every card id owned in the save image: remap the record class 3/4/0xB/0xD -> 0xD, others -> 0xC */
                for (card_id = 0; (s32)card_id < CARD_ID_COUNT; card_id++) {
                    ctx->gpr[28] = card_id;
                    const u32 card_bit = 1u << (card_id & 7);
                    const u32 bitmap_byte = (card_id >> 3) + CARDSAVE_BITMAP; /* addis 2; addi -0x6bd4 */
                    if (((u32)(s32)(s8)g_u8(ctx, r29 + bitmap_byte) & card_bit) == 0) continue;
                    const u32 card_rec = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, (u32)(s32)(s16)card_id);
                    if (card_rec == 0) continue;
                    const s32 card_class = (s8)g_u8(ctx, card_rec + CARDREC_CLASS);
                    if (card_class == 3 || card_class == 4 || card_class == 0xB || card_class == 0xD) g_w8(ctx, card_rec + CARDREC_CLASS, 0xD);
                    else g_w8(ctx, card_rec + CARDREC_CLASS, 0xC);
                }
            }
            guest_call(ctx, PSO3_Str_CopyN6, table_root, CARDDB_LOG_A /* lis -0x7fb1; addi -0x4118 */);
        }
    }
    /* 0x8028556c */
    /* in a card battle: decompress the PRS card data (if present) and mark all cards of class 0xC / 0xD in the save image */
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
        const u32 prs_blob = CARDDB_PRS_BLOB; /* lis -0x7fb3; addi 0x79c8 */
        u32 has_data = 0, scan_off = 0;
        for (u32 n = 0; n < 0x2400; n++) {
            scan_off = n * 4;
            if (g_u32(ctx, prs_blob + scan_off) != 0) { has_data = 1; break; }
            scan_off += 4;
        }
        if (!has_data) {
            ctx->gpr[3] = scan_off; /* r3 = 0x9000 after the full scan */
        } else {
            const u32 prs_size = guest_call(ctx, PSO3_PRS_Decompress, prs_blob, work_buffer);
            r29 = prs_size;
            ctx->gpr[29] = r29;
            if ((s32)prs_size <= 0x36EC0) {
                g_w32(ctx, CARDDB_PRS_SIZE, prs_size);
                guest_call(ctx, PSO3_Object_CtorThunk26, sp + STK_FILE_ENTRY);
                g_w32(ctx, sp + STK_FILE_ENTRY + FILEENT_BUFFER, work_buffer);
                g_w32(ctx, sp + STK_FILE_ENTRY + FILEENT_SIZE, prs_size);
                r29 = guest_call(ctx, PSO3_RelFile_ApplyRelocations, sp + STK_FILE_ENTRY);
                ctx->gpr[29] = r29;
                if (r29 != 0) {
                    guest_call(ctx, PSO3_CardDB_RefreshFromPRS, g_u32(ctx, r29));
                    guest_call(ctx, PSO3_Str_CopyN6, r29, CARDDB_LOG_B /* lis -0x7fb1; addi -0x40d8 */);
                }
                r29 = guest_call(ctx, PSO3_SaveImage_GetBase);
                ctx->gpr[29] = r29;
                if (r29 != 0) {
                    guest_call(ctx, SDK_memset, r29 + CARDSAVE_BITMAP /* addis 2; addi -0x6bd4 */, 0, 0x80);
                    ctx->gpr[30] = 1;
                    for (card_id = 0; (s32)card_id < CARD_ID_COUNT; card_id++) {
                        ctx->gpr[28] = card_id;
                        const u32 card_rec = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, (u32)(s32)(s16)card_id);
                        if (card_rec == 0) continue;
                        const s32 card_class = (s8)g_u8(ctx, card_rec + CARDREC_CLASS);
                        if (card_class != 0xC && card_class != 0xD) continue;
                        const u32 bitmap_byte = (card_id >> 3) + CARDSAVE_BITMAP;
                        g_w8(ctx, r29 + bitmap_byte, g_u8(ctx, r29 + bitmap_byte) | (1u << (card_id & 7)));
                    }
                }
                guest_call(ctx, PSO3_TFileEntry_Dtor, sp + STK_FILE_ENTRY, 0xFFFFFFFFu);
            }
        }
    }
    /* 0x802856a0 */
    /* free the work buffer */
    if (work_buffer != 0) guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, work_buffer);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/** 802C5BBC PSO3_CardCount_AddAndDateTime (60 instructions). For a save/card block: adds each positive per-card count, then copies up to 25 deck-entry records with name, payload, index and date. */
void port_CardCount_AddAndDateTime(CPUState* ctx) {
    const u32 block = ctx->gpr[3];
    u32 saved_gprs[8];
    for (u32 i = 0; i < 8; i++) saved_gprs[i] = ctx->gpr[24 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    ctx->gpr[31] = block;
    /* add each positive per-card count (128 s16 values in the deck table) to the block, then copy up to 25 deck entries */
    if (block != 0) {
        const u32 deck_table = CARDSAVE_BASE; /* lis -0x7fbe; addi 0x476c */
        ctx->gpr[3] = 0x80420000u;
        ctx->gpr[28] = 0;
        ctx->gpr[27] = deck_table;
        ctx->gpr[29] = 0;
        do {
            ctx->gpr[3] = ctx->gpr[27] + ctx->gpr[29];
            ctx->gpr[4] = (u32)(s32)g_s16(ctx, ctx->gpr[3] + CARDSAVE_COUNTS);
            const int starter = game_rules_starter((int)ctx->gpr[28]);   /* a pack's game rules: starter_cards */
            if (starter >= 0) ctx->gpr[4] = (u32)starter;
            if ((s32)ctx->gpr[4] >= 1) {
                ctx->gpr[3] = block;
                ctx->gpr[3] = guest_call(ctx, PSO3_CardCount_Add, block, ctx->gpr[4]);
            }
            ctx->gpr[28] += 1;
            ctx->gpr[29] += 2;
        } while ((s32)ctx->gpr[28] < 0x80);
        ctx->gpr[3] = 0x80420000u;
        ctx->gpr[27] = DECK_MAX_ENTRIES;
        ctx->gpr[0] = g_u32(ctx, CARDSAVE_BASE);
        if ((s32)ctx->gpr[0] < DECK_MAX_ENTRIES) ctx->gpr[27] = ctx->gpr[0];
        ctx->gpr[3] = 0x80420000u;
        ctx->gpr[26] = 0;
        ctx->gpr[28] = deck_table;
        ctx->gpr[30] = 0;
        ctx->gpr[29] = 0;
        /* per entry: name (from the text table), payload bytes, index and the current date / time */
        while ((s32)ctx->gpr[26] < (s32)ctx->gpr[27]) {
            ctx->gpr[3] = ctx->gpr[28] + ctx->gpr[29];
            ctx->gpr[24] = ctx->gpr[30] + OUT_ENTRIES;
            ctx->gpr[25] = ctx->gpr[3] + DECK_ENTRY_NAME;
            ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + DECK_ENTRY_NAME);
            ctx->gpr[24] = block + ctx->gpr[24];
            ctx->gpr[0] = guest_call(ctx, PSO3_Text_GetGroup34Safe, ctx->gpr[3]);
            guest_call(ctx, SDK_strncpy, ctx->gpr[24], ctx->gpr[0], OUT_NAME_LEN);
            guest_call(ctx, SDK_memmove, ctx->gpr[24] + OUT_PAYLOAD, ctx->gpr[25] + DECK_NAME_TO_PAYLOAD, OUT_PAYLOAD_LEN);
            g_w32(ctx, ctx->gpr[24] + OUT_INDEX, ctx->gpr[26]);
            guest_call(ctx, PSO3_DateTime_Get, ctx->gpr[24] + OUT_DATETIME);
            ctx->gpr[26] += 1;
            ctx->gpr[30] += OUT_ENTRY_STRIDE;
            ctx->gpr[29] += DECK_ENTRY_STRIDE;
        }
    }
    for (u32 i = 0; i < 8; i++) ctx->gpr[24 + i] = saved_gprs[i];
    port_frame_leave(ctx, 0x30);
}

/** 802FB910 PSO3_TCCAeCharaMakeBack_Render (8 instructions). Resets the full-screen view. */
void port_TCCAeCharaMakeBack_Render(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* only resets the full-screen view */
    guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8);
    port_frame_leave(ctx, 0x10);
}
