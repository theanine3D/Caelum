/* Batch64 readable ports: player stat growth, controller, packets, character select / make objects (temp/audit_1108/b64) (pso_ep3_ports_batch64.md). */
#include "port.h"

/* ---- Names for this file (enum values equal the literals they replace; the compiled code is unchanged) ---- */

/* TObjPlayer (the player object) fields */
enum {
    OBJPLY_FLAGS        = 0x30,   /* u32 status flag bits; the two buff groups own bits 0-1 and 2-5 */
    OBJPLY_POS_X        = 0x38,   /* f32 position x (y at +0x3C, z at +0x40) */
    OBJPLY_POS_Z        = 0x40,
    OBJPLY_STATS        = 0x2B0,  /* u32 -> the player's s16 stat table (see STAT_*) */
    OBJPLY_BUFF_VEC_0   = 0x254,  /* Vec3 of buff group 0; groups 1..3 follow at 0x260, 0x26C, 0x278 */
    OBJPLY_BUFF_VEC_1   = 0x260,
    OBJPLY_BUFF_VEC_2   = 0x26C,
    OBJPLY_BUFF_VEC_3   = 0x278,
    OBJPLY_STEP_X       = 0x308,  /* f32 per-frame movement x (z at +0x310) */
    OBJPLY_STEP_Z       = 0x310,
    OBJPLY_ACTION_ID    = 0x326,  /* s16 action started by Walk/Run Begin */
    OBJPLY_ACTION_STATE = 0x33C,  /* u32 movement state: 2 walking, 4 running */
    OBJPLY_SUB_34C      = 0x34C,  /* sub-object that receives the player id */
    OBJPLY_PARTICLES    = 0x380,  /* TPlyPtclObject (hand particles) */
    OBJPLY_CHAR_BYTE    = 0x3A1,  /* u8 passed to the tech-bonus check */
    OBJPLY_TECH_LEVELS  = 0x408,  /* u8[] indexed by tech number */
    OBJPLY_CONTROLLER   = 0x40C,  /* u32 -> controller object (vtable at +8) */
    OBJPLY_LOCKON       = 0x424,  /* u32 -> lock-on cursor */
    OBJPLY_MOVE_BITS    = 0x5EC,  /* Bits32 cleared when a move starts */
    OBJPLY_MOVE_SPEED   = 0x5E0,  /* move-speed sub-object (float at +8) */
    OBJPLY_LOOK_REQUEST = 0x5F0,  /* s16 look/turn action requested (0 = none) */
    OBJPLY_SLOT_NOTIFY  = 0x634   /* sub-object that notifies the player slots */
};
#define OBJPLY_ACT_WALK 2         /* movement state / action id: walk */
#define OBJPLY_ACT_RUN  4         /* movement state / action id: run */
#define OBJPLY_BY_ID_TABLE G_OBJPLY_BY_ID_TABLE   /* u32[]: player objects indexed by id, cleared by Destroy */
#define OBJPLY_UPDATE_STATUS_FN 0x800CCFA4u /* port_TObjPlayer_UpdateStatus634's address (lis -0x7ff3; addi -0x305c) */

/* The class table / player stat table: s16 stats at these byte offsets */
enum { STAT_MST = 2, STAT_EVP = 4, STAT_DFP = 8, STAT_ATA = 0xA, STAT_LCK = 0xC };

/* Stack slots */
enum {
    STK_PKT            = 8,      /* packet being built (player id u16 at +2) */
    STK_PKT_PLAYER_ID  = 0xA,
    STK_WALL_DX        = 8,      /* IsFacingWall: vector from the hit point to the probe (x, 0, z) */
    STK_WALL_DY        = 0xC,
    STK_WALL_DZ        = 0x10,
    STK_PROBE_X        = 0x14,   /* IsFacingWall: probe position (x, 0, z) */
    STK_PROBE_Y        = 0x18,
    STK_PROBE_Z        = 0x1C,
    STK_HIT_RECORD     = 0x20,   /* IsFacingWall: record filled by FindProximityHit */
    STK_HIT_FLAGS      = 0x38,
    STK_HIT_X          = 0x3C,
    STK_HIT_Z          = 0x44,
    STK_BUFF_SAVED_F31 = 0x30,   /* ClearBuffGroup: saved f31 */
    STK_RUN_SAVED_F31  = 0x10,   /* Run_Begin: saved f31 */
    STK_MAGIC_A        = 8,      /* ClearBuffGroup: int->float magic double slots and truncated result slots */
    STK_MAGIC_B        = 0x10,
    STK_MAGIC_C        = 0x18,
    STK_MAGIC_D        = 0x20,
    STK_PTCL_PARAM     = 8,      /* TCCAeCharaSelect fades: 4-word particle param (alpha float in word 0) */
    STK_PTCL_PARAM_1   = 0xC,
    STK_PTCL_PARAM_2   = 0x10,
    STK_PTCL_PARAM_3   = 0x14
};

/* TObject base */
enum { TOBJ_VTABLE = 0x18 };

/* Object base / TObjMotion fields (same names as the other port files) */
enum {
    OBJ_POS        = 0x38,   /* position vec3 (x, y, z at +0x38, +0x3C, +0x40) */
    OBJ_POS_Y      = 0x3C,
    OBJ_POS_Z      = 0x40,
    OBJ_ANGLE_X    = 0x5C,   /* rotation angles (Ninja BAMS); y at +0x60, z at +0x64 */
    OBJ_ANGLE_Y    = 0x60,
    OBJ_ANGLE_Z    = 0x64,
    MOTION_ID      = 0xB8,   /* s16: current motion id */
    MOTION_MTX_BUF = 0xE0    /* matrix buffer */
};

/* Controller object of a TObjPlayer (OBJPLY_CONTROLLER): vtable pointer at +8 and the slots called here */
enum { CTRL_VTABLE = 0x8, CTRL_VT_SET_U16 = 0x14, CTRL_VT_RESET = 0xC };

/* Helper objects built by the TObjPlayer sub-object constructors / destructors */
enum {
    STATUS550_FLOAT  = 0x8,    /* f32 1.0 constant */
    STATUS550_BITS   = 0xC,    /* Bits32 member */
    STATUS550_ARRAY  = 0x30,   /* member array */
    MAGHOLDER_BITS   = 0x4,    /* Bits32 member */
    MAGHOLDER_SUBS   = 0x18,   /* two sub-objects */
    TECHLV_BITS      = 0x10,   /* Bits32 member */
    TECHLV_ARRAY     = 0x20,   /* 10 entries of 4 bytes */
    LIST450_MEMBERS  = 0x4,    /* member list freed by the dtor */
    LIST450_VTABLE   = 0x8     /* vtable G_PLAYER_VTABLE_450B10 */
};

/* TCCAeCharaSelect: particle control of a selectable object */
enum { AEOBJ_PTCL_CTRL = 0x1C };

/* TCMCharacter part record: offset of the table copy inside the TAdSinglePlyChrSelectGC member-function table */
enum { CHRSEL_TABLE_LIVE = 0x9C };

/* TCharaMaking / TCMCharacter (character creation) globals and tables */
#define CM_CHAR_DATA     G_CHCR_OBJECT_STATE_8057D038   /* u32 -> the character data being made (set by TCharaMaking_Create) */
#define CM_SELF          G_CM_SELF   /* u32 -> the TCMCharacter object */
#define CM_MODEL         G_CM_MODEL   /* u32 -> the loaded costume model */
#define CM_TABLE         G_TCMCHAR_PTMF_BASE           /* TCMCharacter data block (lis -0x7fba; addi -0x2ac8) */
#define CM_PART_TABLE    G_CM_PART_TABLE           /* 128 part records of CM_PART_STRIDE bytes (lis -0x7fb5; addi 0x1528) */
#define CM_PART_STRIDE   0x46C

/* TAdSinglePlyChrSelectGC (single-player character select) */
enum {
    CHRSEL_STATE_FRAME = 0x1C,    /* u32 frames in the current state; reset to 0 on a state change */
    CHRSEL_STATE       = 0x20,    /* u32 current state (index into the member-function table) */
    CHRSEL_PREV_STATE  = 0x24,    /* u32 state seen on the previous Update */
    CHRSEL_PARENT      = 0x28,    /* u32 -> parent scene (Parent_GetState) */
    CHRSEL_DRAW_LINE   = 0x2C,    /* u32 -> the draw-line task / parent flag object */
    CHRSEL_MENU        = 0x38,    /* u32 -> TWindowMenu; +0x38..+0x48 are five owned UI objects */
    CHRSEL_UI_LAST     = 0x48,
    CHRSEL_WINDOW      = 0x50,    /* u32 -> WindowRef giving the player's menu choice */
    CHRSEL_RESULT      = 0x5C,    /* u32 result code (3 = confirmed) */
    CHRSEL_CHECK_OBJ   = 0x60     /* u32 -> object tested with Field34_Equals */
};
#define CHRSEL_STATE_TABLE   G_CHRSEL_STATE_TABLE   /* member-function table template (lis -0x7fba; addi 0x6dd0); the live copy is at +0x9C */
#define CHRSEL_TABLE_COPIED  SMALL_DATA(-0x4D38)   /* u8: the table copy at +0x9C has been made */

/* TAdChrSelASlotGC */
enum { ASLOT_CHILD_FIRST = 0x54, ASLOT_CHILD_LAST = 0x7C };
#define ASLOT_GLOBAL G_ASLOT_GLOBAL   /* u32 global cleared by the dtor */

/* TCCAeCharaMakeBack / TCCAeCharaSelect */
enum { MAKEBACK_STATE = 0x30 };
enum {
    AECS_OBJS_A       = 0x20,   /* u32[2] objects fed the fade value */
    AECS_OBJS_B       = 0x28,   /* u32[12] objects, indexed by AECS_SELECTED */
    AECS_SELECTED     = 0x60,   /* u32 index of the selected object */
    AECS_ARG_5C       = 0x5C,   /* u32 ctor arg r6 */
    AECS_ARG_68       = 0x68,   /* u32 ctor arg r5 */
    AECS_FADE         = 0x6C,   /* f32 fade value 0.0 .. 1.0 */
    AECS_COLOR        = 0x74,   /* u32 ARGB colour */
    AECS_STATE        = 0x80    /* u32 state: 2 faded in, 4 faded out */
};
#define AECS_FADE_STEP   (GUEST_R2 - 0x2F54)   /* f32 0.1: fade per frame */
#define AECS_FADE_MIN    (GUEST_R2 - 0x2F50)   /* f32 0.0 */
#define AECS_FADE_MAX    (GUEST_R2 - 0x2F4C)   /* f32 1.0 */
#define AECS_PARAM_FADEOUT G_AECS_PARAM_FADEOUT   /* f32[4] 0, 1, 1, 1: particle param template (lis -0x7fbd; addi -0x3608) */
#define AECS_PARAM_FADEIN  G_AECS_PARAM_FADEIN   /* f32[4] 0, 1, 1, 1 (lis -0x7fbd; addi -0x3618) */

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 2 */
static u32 q64_g2_scaled(CPUState* ctx, u32 sp, u32 hi, u32 stfd, s16 v) {
    g_w32(ctx, sp + hi + 4, (u32)(s32)v ^ 0x80000000u);
    ctx->fpr[1] = read_f64(ctx, G_GAME_MAGIC_S32_H /* lis -0x7fc1; addi -0x2b60 */);
    g_w32(ctx, sp + hi, 0x43300000u);
    double f0 = (float)(read_f64(ctx, sp + hi) - ctx->fpr[1]);
    f0 = (float)(f0 * ctx->fpr[31]);
    ctx->fpr[0] = f0;
    u64 bits;
    if (ppc_fctiw(ctx, ctx->fpr[0], true, &bits)) {
        union { u64 u; double d; } x; x.u = bits; ctx->fpr[0] = x.d;
    }
    {
        union { u64 u; double d; } x; x.d = ctx->fpr[0];
        g_w32(ctx, sp + stfd, (u32)(x.u >> 32));
        g_w32(ctx, sp + stfd + 4, (u32)x.u);
    }
    return g_u32(ctx, sp + stfd + 4);
}

/** 800CAEAC PSO3_TObjPlayer_IsGrowthX5Mode (18 instructions). Returns 1 when the global 54A8 flag is 1 and the mode variant kind is 1, else 0. */
void port_TObjPlayer_IsGrowthX5Mode(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 result = 0;
    ctx->gpr[31] = 0;
    /* only when the global 54A8 flag is 1 and the mode variant kind is 1 */
    if ((s32)guest_call(ctx, PSO3_TObjPlayer_IsGlobal54A8Eq1) != 0) {
        if ((s32)guest_call(ctx, PSO3_Mode_GetVariantKind) == 1) result = 1;
    }
    /* r31 holds the result while it is computed; r3 gets its low byte */
    ctx->gpr[31] = result;
    ctx->gpr[3] = result & 0xFFu;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
    (void)sp;
}

/** 800CB794 PSO3_TObjPlayer_Controller_SetU16 (15 instructions). Calls vtable slot 0x14 of the controller at +0x40C with a 16-bit value, if one exists. */
void port_TObjPlayer_Controller_SetU16(CPUState* ctx) {
    const u32 self = ctx->gpr[3], value = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* nothing to do without a controller */
    const u32 controller = g_u32(ctx, self + OBJPLY_CONTROLLER);
    ctx->gpr[3] = controller;
    if (controller) {
        /* virtual call: controller->vtable[0x14](controller, value & 0xFFFF) */
        const u32 vtable = g_u32(ctx, controller + CTRL_VTABLE);
        const u32 method = g_u32(ctx, vtable + CTRL_VT_SET_U16);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, controller, value & 0xFFFFu);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800CB7D8 PSO3_TObjPlayer_Controller_Call1950f8 (8 instructions). Tail-style wrapper: calls 801950F8 with the same r3. */
void port_TObjPlayer_Controller_Call1950f8(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* forward self to the sub-object lookup */
    guest_call(ctx, PSO3_Object_GetSubOrNull, self);
    port_frame_leave(ctx, 0x10);
}

/** 800CBDD0 PSO3_TObjPlayer_Controller_GetValue (10 instructions). Returns the sign-extended 16-bit value of the controller at +0x40C. */
void port_TObjPlayer_Controller_GetValue(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* ask the controller for its value, then sign-extend the 16-bit result */
    const u32 result = guest_call(ctx, PSO3_TObjPlayer_Controller_Call1950f8, g_u32(ctx, self + OBJPLY_CONTROLLER));
    ctx->gpr[3] = (u32)(s32)(s16)result;
    port_frame_leave(ctx, 0x10);
}

/** 800CCFA4 PSO3_TObjPlayer_UpdateStatus634 (18 instructions). Notifies slots through self+0x634; when the state check says 2, clears flag 0x400000 at +0x334. */
void port_TObjPlayer_UpdateStatus634(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* notify the player slots, then clear the +0x334 flag when the 324 state is 2 */
    guest_call(ctx, PSO3_TObjPlayer_SetFlagAndNotifyForSlots, self + OBJPLY_SLOT_NOTIFY);
    if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq2, self) != 0) guest_call(ctx, PSO3_TObjPlayer_ClearFlag334_400000, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CDE08 PSO3_TObjPlayer_SendSub23_Local (16 instructions). Builds a sub-0x23 packet at sp+8, stamps the local player's id and sends it. */
void port_TObjPlayer_SendSub23_Local(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* build the packet header on the stack */
    guest_call(ctx, PSO3_TObjPlayer_InitSub23, sp + STK_PKT);
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetLocalPlayer);
    /* only send when a local player exists: stamp its id and send */
    if (player) {
        const u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0);
        g_w16(ctx, sp + STK_PKT_PLAYER_ID, id);
        guest_call(ctx, PSO3_TObjPlayer_SendSub23_Inner, sp + STK_PKT);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800CDE48 PSO3_TObjPlayer_SendSub23_Inner (13 instructions). Byte-swaps the sub header, then sends via dispatch. */
void port_TObjPlayer_SendSub23_Inner(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* convert the header to wire byte order, then send */
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSubHeader, self);
    guest_call(ctx, PSO3_Net_SendViaDispatch, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CDFB8 PSO3_TObjPlayer_SendSub22_Local (16 instructions). Builds a sub-22 packet on the stack and sends it with the local player's u16 at +0x1C. */
void port_TObjPlayer_SendSub22_Local(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* build the packet header on the stack */
    guest_call(ctx, PSO3_TObjPlayer_InitSub22, sp + STK_PKT);
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetLocalPlayer);
    /* only send when a local player exists: stamp its id and send */
    if (player != 0) {
        const u32 player_id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, player);
        g_w16(ctx, sp + STK_PKT_PLAYER_ID, player_id & 0xFFFFu);
        guest_call(ctx, PSO3_TObjPlayer_SendSub22_Inner, sp + STK_PKT);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800CDFF8 PSO3_TObjPlayer_SendSub22_Inner (13 instructions). Byte-swaps the sub-header of the packet, then sends it through the dispatcher. */
void port_TObjPlayer_SendSub22_Inner(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* convert the header to wire byte order, then send */
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSubHeader, self);
    guest_call(ctx, PSO3_Net_SendViaDispatch, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* One "scaled stat delta" step of ClearBuffGroup: v (a signed 16-bit stat) is converted through the
 * 2^52+2^31 magic double (words at sp+hi / sp+hi+4), minus the constant at 0x803ED4A0 (lis -0x7fc1; addi -0x2b60,
 * left in f1), times f31, truncated with fctiwz and stored (stfd) at sp+stfd; returns the low word (lwz sp+stfd+4). */

/** 800CEE34 PSO3_TObjPlayer_ClearBuffGroup (143 instructions). Clears one buff group (type 0..3 from *r4): drops its flag bits, subtracts the scaled stat(s) and zeroes the group's Vec3. */
void port_TObjPlayer_ClearBuffGroup(CPUState* ctx) {
    const u32 self = ctx->gpr[3], typePtr = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const f64 save_ps0 = ctx->fpr[31], save_ps1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    port_save_fpr(ctx, sp + STK_BUFF_SAVED_F31, 31);
    ctx->gpr[31] = self;
    const s32 type = g_s32(ctx, typePtr);
    /* group 0: drop flag bits 0-1, subtract the scaled stat 2C4 from 2CC, zero its Vec3 */
    if (type == 0) {
        g_w32(ctx, self + OBJPLY_FLAGS, g_u32(ctx, self + OBJPLY_FLAGS) & 0xFFFFFFFCu);
        guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 0);
        ctx->fpr[31] = -ctx->fpr[1];
        s16 stat = (s16)guest_call(ctx, PSO3_TObjPlayer_GetS16_2C4, self);
        u32 delta = q64_g2_scaled(ctx, sp, STK_MAGIC_A, STK_MAGIC_B, stat);
        guest_call(ctx, PSO3_TObjPlayer_AddStat2CC, self, delta);
        guest_call(ctx, PSO3_Vec3_Zero, self + OBJPLY_BUFF_VEC_0);
    } else if (type == 1) {
        /* group 1: drop flag bits 2-5, same stats as group 0 */
        g_w32(ctx, self + OBJPLY_FLAGS, g_u32(ctx, self + OBJPLY_FLAGS) & 0xFFFFFFC3u);
        guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 1);
        ctx->fpr[31] = -ctx->fpr[1];
        s16 stat = (s16)guest_call(ctx, PSO3_TObjPlayer_GetS16_2C4, self);
        u32 delta = q64_g2_scaled(ctx, sp, STK_MAGIC_B, STK_MAGIC_A, stat);
        guest_call(ctx, PSO3_TObjPlayer_AddStat2CC, self, delta);
        guest_call(ctx, PSO3_Vec3_Zero, self + OBJPLY_BUFF_VEC_1);
    } else if (type == 2) {
        /* group 2: subtracts both the 2C0 -> 2C8 and 2C2 -> 2CA stat pairs */
        guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 2);
        ctx->fpr[31] = -ctx->fpr[1];
        s16 stat = (s16)guest_call(ctx, PSO3_TObjPlayer_GetBaseStat2C0, self);
        u32 delta = q64_g2_scaled(ctx, sp, STK_MAGIC_B, STK_MAGIC_A, stat);
        guest_call(ctx, PSO3_TObjPlayer_AddStat2C8, self, delta);
        guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 2);
        ctx->fpr[31] = -ctx->fpr[1];
        stat = (s16)guest_call(ctx, PSO3_TObjPlayer_GetBaseStat2C2, self);
        delta = q64_g2_scaled(ctx, sp, STK_MAGIC_C, STK_MAGIC_D, stat);
        guest_call(ctx, PSO3_TObjPlayer_AddStat2CA, self, delta);
        guest_call(ctx, PSO3_Vec3_Zero, self + OBJPLY_BUFF_VEC_2);
    } else if (type == 3) {
        /* group 3: subtracts the 2C6 -> 2CE stat */
        guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 3);
        ctx->fpr[31] = -ctx->fpr[1];
        s16 stat = (s16)guest_call(ctx, PSO3_TObjPlayer_GetBaseStat2C6, self);
        u32 delta = q64_g2_scaled(ctx, sp, STK_MAGIC_D, STK_MAGIC_C, stat);
        guest_call(ctx, PSO3_TObjPlayer_AddStat2CE, self, delta);
        guest_call(ctx, PSO3_Vec3_Zero, self + OBJPLY_BUFF_VEC_3);
    } else {
        ctx->gpr[3] = self;
    }
    /* restore f31 (both halves) and r31 */
    ctx->fpr[31] = save_ps0;
    ctx->ps1[31] = (f64)(f32)save_ps1;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 800CF208 PSO3_TObjPlayer_ByteSwapSub0D (13 instructions). Byte-swaps the 16-bit field at +2, then the 32-bit pair at +4. */
void port_TObjPlayer_ByteSwapSub0D(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapPair32, self + 4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CF31C PSO3_TObjPlayer_SendSub0D_Inner (13 instructions). Byte-swaps the sub-0x0D packet then sends it through the dispatcher. */
void port_TObjPlayer_SendSub0D_Inner(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSub0D, self);
    guest_call(ctx, PSO3_Net_SendViaDispatch, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D2FE0 PSO3_TObjPlayer_IsFacingWall (50 instructions). Probes the field registry near the player; returns 1 when the hit surface faces against the player (dot < 0). */
void port_TObjPlayer_IsFacingWall(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    const double zero = g_f32(ctx, GUEST_R2 - 0x69B8 /* f32 0.0 */);
    ctx->gpr[31] = self;
    /* probe point = position + step, stored as (x, 0, z) at sp+0x14 */
    {
        const double a = g_f32(ctx, self + OBJPLY_POS_X), b = g_f32(ctx, self + OBJPLY_STEP_X);
        const double sx = (float)(a + b);
        write_f32(ctx, sp + STK_PROBE_Y, zero);
        write_f32(ctx, sp + STK_PROBE_X, sx);
        set_fpr(ctx, 2, a);
        set_fpr(ctx, 1, sx);
    }
    {
        const double a = g_f32(ctx, self + OBJPLY_POS_Z), b = g_f32(ctx, self + OBJPLY_STEP_Z);
        const double sz = (float)(a + b);
        write_f32(ctx, sp + STK_PROBE_Z, sz);
        set_fpr(ctx, 1, a);
        set_fpr(ctx, 0, sz);
    }
    /* no hit, or a hit with flag 0x100: not facing a wall */
    if (guest_call(ctx, PSO3_FieldObjRegistry_FindProximityHit, self, self, sp + STK_PROBE_X, sp + STK_HIT_RECORD) == 0) {
        ctx->gpr[3] = 0;
    } else if ((g_u32(ctx, sp + STK_HIT_FLAGS) & 0x100u) != 0) {
        ctx->gpr[3] = 0;
    } else {
        /* vector from the hit point to the probe; wall counts when it points against the step (dot < 0) */
        const double dx = (float)(g_f32(ctx, sp + STK_PROBE_X) - g_f32(ctx, sp + STK_HIT_X));
        const double dz = (float)(g_f32(ctx, sp + STK_PROBE_Z) - g_f32(ctx, sp + STK_HIT_Z));
        write_f32(ctx, sp + STK_WALL_DX, dx);
        write_f32(ctx, sp + STK_WALL_DY, zero);
        write_f32(ctx, sp + STK_WALL_DZ, dz);
        guest_call(ctx, PSO3_Nj_Vec3_Dot_80387044, sp + STK_WALL_DX, self + OBJPLY_STEP_X);
        {
            const double dot = ctx->fpr[1];
            set_fpr(ctx, 0, zero);
            /* fcmpo f1,f0 ; bge -> not less (true for NaN) */
            ctx->gpr[3] = (dot < zero) ? 1 : 0;
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/** 800D34B8 PSO3_Player_GrowLCK (17 instructions). Applies stat growth for the class-table entry's s16 at +0xC. */
void port_Player_GrowLCK(CPUState* ctx) {
    const u32 self = ctx->gpr[3], target = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = target;
    /* growth value from the class table entry, applied to the LCK stat of the player table */
    const u32 entry = guest_call(ctx, PSO3_ClassTable_GetForPlayer, self);
    const u32 stats = g_u32(ctx, self + OBJPLY_STATS) + STAT_LCK;
    const u32 growth = (u32)(s32)g_s16(ctx, entry + STAT_LCK);
    guest_call(ctx, PSO3_ApplyStatGrowth, target, stats, growth);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D34FC PSO3_Player_GrowEVP (17 instructions). Looks up the player's class table entry and applies stat growth with its s16 at +4. */
void port_Player_GrowEVP(CPUState* ctx) {
    const u32 self = ctx->gpr[3], target = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = target;
    /* growth value from the class table entry, applied to the EVP stat of the player table */
    const u32 table = guest_call(ctx, PSO3_ClassTable_GetForPlayer, self);
    const u32 stat = g_u32(ctx, self + OBJPLY_STATS) + STAT_EVP;
    const u32 growth = (u32)(s32)g_s16(ctx, table + STAT_EVP);
    guest_call(ctx, PSO3_ApplyStatGrowth, target, stat, growth);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D3540 PSO3_Player_GrowATA (17 instructions). Applies stat growth to arg4 using the player's class-table entry. */
void port_Player_GrowATA(CPUState* ctx) {
    const u32 self = ctx->gpr[3], target = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = target;
    /* growth value from the class table entry, applied to the ATA stat of the player table */
    const u32 entry = guest_call(ctx, PSO3_ClassTable_GetForPlayer, self);
    const u32 dest = g_u32(ctx, self + OBJPLY_STATS) + STAT_ATA;
    const u32 growth = (u32)(s32)g_s16(ctx, entry + STAT_ATA);
    guest_call(ctx, PSO3_ApplyStatGrowth, target, dest, growth);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D3584 PSO3_Player_GrowMST (17 instructions). Applies the class table's stat growth to the target using the player's table at +0x2B0 (+2). */
void port_Player_GrowMST(CPUState* ctx) {
    const u32 self = ctx->gpr[3], target = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = target;
    /* growth value from the class table entry, applied to the MST stat of the player table */
    const u32 cls = guest_call(ctx, PSO3_ClassTable_GetForPlayer, self);
    const u32 tab = g_u32(ctx, self + OBJPLY_STATS);
    const u32 growth = (u32)(s32)g_s16(ctx, cls + STAT_MST);
    guest_call(ctx, PSO3_ApplyStatGrowth, target, tab + STAT_MST, growth);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
    (void)sp;
}

/** 800D360C PSO3_Player_GrowDFP (17 instructions). Applies stat growth with the DFP entry (+8) of the class table to the stats at +0x2B0 + 8. */
void port_Player_GrowDFP(CPUState* ctx) {
    const u32 self = ctx->gpr[3], target = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = target;
    /* growth value from the class table entry, applied to the DFP stat of the player table */
    const u32 table = guest_call(ctx, PSO3_ClassTable_GetForPlayer, self, target);
    const u32 stats = g_u32(ctx, self + OBJPLY_STATS) + STAT_DFP;
    const u32 entry = (u32)(s32)g_s16(ctx, table + STAT_DFP);
    guest_call(ctx, PSO3_ApplyStatGrowth, target, stats, entry);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D3650 PSO3_Player_GrowATP (16 instructions). Applies stat growth with the ATP entry (+0) of the class table to the stats at +0x2B0. */
void port_Player_GrowATP(CPUState* ctx) {
    const u32 self = ctx->gpr[3], target = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = target;
    /* growth value (offset 0, ATP) from the class table entry, applied to the first stat of the player table */
    const u32 table = guest_call(ctx, PSO3_ClassTable_GetForPlayer, self, target);
    const u32 entry = (u32)(s32)g_s16(ctx, table);
    const u32 stats = g_u32(ctx, self + OBJPLY_STATS);
    guest_call(ctx, PSO3_ApplyStatGrowth, target, stats, entry);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D7524 PSO3_TObjPlayer_CheckInterrupts (78 instructions). Picks a forced action (status/flag/down/look); returns 1 if one was started. */
void port_TObjPlayer_CheckInterrupts(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 result;
    /* priority order: status-20 field effect, flag +0x30 & 0x200, down, look request; each starts an action */
    if (guest_call(ctx, PSO3_TObjPlayer_HasStatus20InField, self) != 0) {
        guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 0x13, 5);
        result = 1;
    } else if (guest_call(ctx, PSO3_TObjPlayer_TestFlag30_200, self) != 0) {
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x400) != 0) {
            guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 0xE, 5);
        } else {
            guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 0xD, 5);
        }
        result = 1;
    } else if (guest_call(ctx, PSO3_TObjPlayer_IsDownAndNotPbCharge, self) != 0) {
        guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 0xA, 5);
        result = 1;
    } else if (guest_call(ctx, PSO3_TObjPlayer_IsLookRequested, self) != 0) {
        const u32 look = guest_call(ctx, PSO3_TObjPlayer_GetS16At2, self + OBJPLY_LOOK_REQUEST);
        if ((s16)look == 0x10) {
            guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 0x10, 5);
        } else {
            guest_call(ctx, PSO3_TObjMotion_ClearFlags30, self, 0x10000);
            const u32 act = guest_call(ctx, PSO3_TObjPlayer_GetS16At2, self + OBJPLY_LOOK_REQUEST);
            guest_call(ctx, PSO3_TObjPlayer_DoAction, self, act, 5);
            guest_call(ctx, PSO3_TObjPlayer_SetU16At2_b, self + OBJPLY_LOOK_REQUEST, 0);
        }
        result = 1;
    } else {
        result = 0;
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D7EC8 PSO3_TObjPlayer_SendSub1F_Inner (13 instructions). Byte-swaps the sub-1F packet, then sends it to the room. */
void port_TObjPlayer_SendSub1F_Inner(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = pkt;
    /* convert to wire byte order, then send to the room */
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSub1F, pkt);
    guest_call(ctx, PSO3_TObjPlayer_SendSubToRoom, pkt);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
    (void)sp;
}

/** 800D8AE4 PSO3_TObjPlayer_Destroy (20 instructions). Runs the teardown thunk and field unregister, then clears the player's slot in the table at 0x804A2D78. */
void port_TObjPlayer_Destroy(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* teardown, unregister from the field, then clear this player's slot (id * 4, masked) in the by-id table */
    guest_call(ctx, PSO3_TObjPlayer_Thunk_b26a0, self);
    guest_call(ctx, PSO3_TObjPlayer_UnregisterFromField, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = 0;
    const u32 idx = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
    const u32 table = OBJPLY_BY_ID_TABLE; /* lis -0x7fb6; addi 0x2d78 */
    g_w32(ctx, table + ((idx << 2) & 0x0003FFFCu), 0);
    ctx->gpr[3] = table;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
    (void)sp;
}

/** 800D926C PSO3_TObjPlayer_Thunk_cfbd8 (8 instructions). Tail thunk to 800CFBD8 (clear flags). */
void port_TObjPlayer_Thunk_cfbd8(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* tail call: clear the +0x334 flags */
    guest_call(ctx, PSO3_TObjPlayer_ClearFlags334_Thunk);
    port_frame_leave(ctx, 0x10);
}

/** 800D9330 PSO3_TObjPlayer_UpdateLockOnCursor (11 instructions). When the lock-on cursor at +0x424 exists, builds its cursor objects. */
void port_TObjPlayer_UpdateLockOnCursor(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 cursor = g_u32(ctx, ctx->gpr[3] + OBJPLY_LOCKON);
    ctx->gpr[3] = cursor;
    if (cursor != 0) guest_call(ctx, PSO3_TLOC_BuildCursorObjects, cursor);
    port_frame_leave(ctx, 0x10);
}

/** 800D9D70 PSO3_TObjPlayer_Controller_Reset (15 instructions). Calls vtable slot 3 (+0xC) of the controller object at +0x40C with argument 1, if present. */
void port_TObjPlayer_Controller_Reset(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, self + OBJPLY_CONTROLLER);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        /* virtual call: obj->vtable[0xC](obj, 1) */
        const u32 vt = g_u32(ctx, obj + CTRL_VTABLE);
        const u32 method = g_u32(ctx, vt + CTRL_VT_RESET);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, obj, 1);
    }
    port_frame_leave(ctx, 0x10);
    (void)sp;
}

/** 800D9F94 PSO3_TObjPlayer_OnStatusRefresh (22 instructions). Recreates both hand particles, flags the slots, and if state 324 == 1 runs ForEachPlayer with 0x800CCFA4. */
void port_TObjPlayer_OnStatusRefresh(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* rebuild the hand particles, flag the slots, and refresh every player when state 324 is 1 */
    guest_call(ctx, PSO3_TPlyPtclObject_CreateBothHands, self + OBJPLY_PARTICLES, self);
    guest_call(ctx, PSO3_TObjPlayer_SetFlagAndNotifyForSlots, self + OBJPLY_SLOT_NOTIFY);
    if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, self) != 0)
        guest_call(ctx, PSO3_TObjPlayer_ForEachPlayer, OBJPLY_UPDATE_STATUS_FN /* lis -0x7ff3; addi -0x305c */);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DA02C PSO3_TObjPlayer_SetOwnerIds (22 instructions). Copies the player's 16-bit id into the sub-objects at +0x634, +0x380 and +0x34C. */
void port_TObjPlayer_SetOwnerIds(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* hand the player id to each sub-object */
    u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
    guest_call(ctx, PSO3_TObjPlayer_SetU16At0_b, self + OBJPLY_SLOT_NOTIFY, id);
    guest_call(ctx, PSO3_TObj_GetU16_1C_Thunk6, self + OBJPLY_PARTICLES, self);
    id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
    guest_call(ctx, PSO3_TObjPlayer_SetU16At2_c, self + OBJPLY_SUB_34C, id);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DA214 PSO3_TObjPlayer_CharData_GetTechBonus (16 instructions). Reads byte at self+idx+0x408, calls the not-FF thunk, returns the byte. */
void port_TObjPlayer_CharData_GetTechBonus(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* read the tech byte, run the not-FF check on it, and return the byte */
    const u32 value = g_u8(ctx, self + idx + OBJPLY_TECH_LEVELS);
    ctx->gpr[31] = value;
    guest_call(ctx, PSO3_U8_IsNotFF_ThunkA, g_u8(ctx, self + OBJPLY_CHAR_BYTE), (u32)(s32)(s16)idx, value);
    ctx->gpr[3] = value;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DAE30 PSO3_TObjPlayer_List450b10_Dtor (23 instructions). Sets vtable 0x80450B10, frees member list at +4, optionally frees self. */
void port_TObjPlayer_List450b10_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    /* destructor: reset vtable, free the member list, free self when flags > 0 */
    if (self != 0) {
        g_w32(ctx, self + LIST450_VTABLE, G_PLAYER_VTABLE_450B10 /* vtable; lis -0x7fbb; addi 0xb10 */);
        guest_call(ctx, PSO3_SysFree_ThunkAC, self + LIST450_MEMBERS, 0xFFFFFFFFu);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DAE8C PSO3_TObjPlayer_Sub_DtorWrap (19 instructions). Runs the sub dtor with flag 0, optionally frees self. */
void port_TObjPlayer_Sub_DtorWrap(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    /* run the sub dtor (no free), then free self when flags > 0 */
    if (self != 0) {
        guest_call(ctx, PSO3_TObjPlayer_Sub_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB1FC PSO3_TObjPlayer_Status550_Ctor (19 instructions). Constructs the Bits32 (+0xC) and array (+0x30) members, stores the float constant at +8, inits floats, returns self. */
void port_TObjPlayer_Status550_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* construct members, store the 1.0 constant at +8, init the floats */
    guest_call(ctx, PSO3_Bits32_Ctor, self + STATUS550_BITS);
    guest_call(ctx, PSO3_ConstructArray_Thunk5, self + STATUS550_ARRAY);
    const double f0 = g_f32(ctx, GUEST_R2 - 0x699C /* f32 1.0 */);
    set_fpr(ctx, 0, f0);
    write_f32(ctx, self + STATUS550_FLOAT, f0);
    guest_call(ctx, PSO3_Struct30_InitFloats, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB350 PSO3_TObjPlayer_BitsEntry_Ctor (14 instructions). Constructs the Bits32 base, clears bits and the u32 at +4; returns self. */
void port_TObjPlayer_BitsEntry_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* construct the Bits32 base, then clear the bits and the u32 at +4 */
    guest_call(ctx, PSO3_Bits32_Ctor, self);
    guest_call(ctx, PSO3_TObjPlayer_ClearBitsAndU32At4, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB4B8 PSO3_TObjPlayer_MagHolder4AC_Ctor (17 instructions). Constructs bits32 at +4, two subs at +0x18, clears; returns self. */
void port_TObjPlayer_MagHolder4AC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* construct the bits, the two sub-objects at +0x18, then clear */
    guest_call(ctx, PSO3_Bits32_Ctor, self + MAGHOLDER_BITS);
    guest_call(ctx, PSO3_Object_InitTwoSubs, self + MAGHOLDER_SUBS);
    guest_call(ctx, PSO3_Bits32_Clear_Thunk6, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB5C4 PSO3_TObjPlayer_TechLevels428_Ctor (22 instructions). Constructs Bits32 at +0x10 and an array of 10 entries (size 4) at +0x20, then sets bytes/floats; returns self. */
void port_TObjPlayer_TechLevels428_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* construct the bits, the 10-entry array (element size 4) and the default bytes/floats */
    guest_call(ctx, PSO3_Bits32_Ctor, self + TECHLV_BITS);
    guest_call(ctx, SDK___construct_array, self + TECHLV_ARRAY, PSO3_TNpcPlayer_TargetPair_CtorRet /* lis -0x7ff5; addi -0x311c */, 0, 4, 0xA);
    guest_call(ctx, PSO3_TObjPlayer_SetBytesAndFloats, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB6B8 PSO3_TObjPlayer_Sub1d4bb4_Ctor (12 instructions). Calls the motion stub thunk, returns self. */
void port_TObjPlayer_Sub1d4bb4_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* only the motion stub thunk runs */
    guest_call(ctx, PSO3_Motion_None_Stub_Thunk, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E7EF4 PSO3_PlayerAct_Run_Begin (47 instructions). Sets state 4 at +0x33C, starts the run action, applies move speed and sets +0xD0 to motion speed * speed float. */
void port_PlayerAct_Run_Begin(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const f64 s0 = ctx->fpr[31], s1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    port_save_fpr(ctx, sp + STK_RUN_SAVED_F31, 31);
    ctx->gpr[30] = self;
    /* state = run; start the run action */
    g_w32(ctx, self + OBJPLY_ACTION_STATE, OBJPLY_ACT_RUN);
    const u32 act = (u32)(s32)g_s16(ctx, self + OBJPLY_ACTION_ID);
    guest_call(ctx, PSO3_TObjPlayer_DoAction, self, act, 6);
    /* clear the move bits, read the controller input, set the B0 bit when the flag test says so */
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, self + OBJPLY_MOVE_BITS);
    const u32 pad = (u32)(s32)(s16)guest_call(ctx, PSO3_TObjPlayer_Controller_Vf78, self);
    ctx->gpr[31] = pad;
    if (guest_call(ctx, PSO3_TObjPlayer_TestFlagB0_4_Thunk, self, pad) != 0) guest_call(ctx, PSO3_Object_SetB0Bit80, self);
    /* apply the move speed, set the action, then +0xD0 = motion frame speed * move speed (kept in f31) */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x68C4 /* f32 1.5: move speed */));
    guest_call(ctx, PSO3_TPlyOnCountOver_MoveSpeed_ApplyAndSet, self + OBJPLY_MOVE_SPEED, self);
    guest_call(ctx, PSO3_TObjPlayer_SetAction, self, OBJPLY_ACT_RUN, pad);
    guest_call(ctx, PSO3_Object_GetFloat8, self + OBJPLY_MOVE_SPEED);
    ctx->fpr[31] = ctx->fpr[1];
    ctx->ps1[31] = ctx->ps1[1];
    guest_call(ctx, PSO3_TObjPlayer_GetMotionFrameSpeed, self);
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[31]));
    guest_call(ctx, PSO3_Object_SetFloatD0, self);
    ctx->fpr[31] = s0;
    ctx->ps1[31] = s1;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800E87DC PSO3_PlayerAct_Walk_Begin (44 instructions). Starts the walk action: sets state 2, plays the motion, scales the frame speed by the move speed. */
void port_PlayerAct_Walk_Begin(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double oldf31 = ctx->fpr[31], oldps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self;
    /* state = walk; start the walk action */
    g_w32(ctx, self + OBJPLY_ACTION_STATE, OBJPLY_ACT_WALK);
    guest_call(ctx, PSO3_TObjPlayer_DoAction, self, (u32)(s32)g_s16(ctx, self + OBJPLY_ACTION_ID), 6);
    u32 stage = guest_call(ctx, PSO3_Scene_IsInBattleStage_Thunk2, self);
    stage = (u32)(s32)(s16)stage;
    ctx->gpr[31] = stage;
    if (guest_call(ctx, PSO3_TObjPlayer_TestFlagB0_4_Thunk, self, stage) != 0) guest_call(ctx, PSO3_Object_SetB0Bit80, self);
    /* reset the move speed, set the action, then +0xD0 = motion frame speed * move speed (kept in f31) */
    guest_call(ctx, PSO3_TPlyOnCountOver_MoveSpeed_ResetAndSet, self + OBJPLY_MOVE_SPEED, self);
    guest_call(ctx, PSO3_TObjPlayer_SetAction, self, OBJPLY_ACT_WALK, stage);
    guest_call(ctx, PSO3_Object_GetFloat8, self + OBJPLY_MOVE_SPEED);
    ctx->fpr[31] = ctx->fpr[1];
    ctx->ps1[31] = ctx->ps1[1];
    guest_call(ctx, PSO3_TObjPlayer_GetMotionFrameSpeed, self);
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[31]));
    guest_call(ctx, PSO3_Object_SetFloatD0, self);
    ctx->fpr[31] = oldf31;
    ctx->ps1[31] = oldps31;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800ECE50 PSO3_TObjPlayer_SetFloat_Thunk3 (12 instructions). Calls SetFloat_Thunk(self) and returns self. */
void port_TObjPlayer_SetFloat_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* run the thunk, return self */
    guest_call(ctx, PSO3_TObjPlayer_SetFloat_Thunk, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80187184 PSO3_TCharaMaking_Update (16 instructions). If Global_Check4ed0Is1() is non-zero returns CheckFinished(self), else returns 0 (the check's result). */
void port_TCharaMaking_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* result stays 0 (the check's result) unless the check passes */
    u32 result = guest_call(ctx, PSO3_Global_Check4ed0Is1, self);
    if (result != 0) result = guest_call(ctx, PSO3_TCharaMaking_CheckFinished, self);
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801871C4 PSO3_TCharaMaking_Create (19 instructions). Stores arg4 in the global at -0x4EE8(r13), allocates 0x24 bytes and constructs a TCharaMaking; returns it (or 0). */
void port_TCharaMaking_Create(CPUState* ctx) {
    const u32 owner = ctx->gpr[3], char_data = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = owner;
    /* remember the character data, allocate 0x24 bytes and construct the TCharaMaking */
    g_w32(ctx, CM_CHAR_DATA, char_data);
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x24);
    if (obj) obj = guest_call(ctx, PSO3_TCharaMaking_Ctor, obj, owner);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801892B4 PSO3_TCMCharacter_Ctor (99 instructions). Builds the character-model object: motion base, vtable, loads the costume model, clears the 128-entry part table, loads parts/voice bank; returns self. */
void port_TCMCharacter_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 tbl = CM_TABLE; /* lis -0x7fba; addi -0x2ac8 */
    ctx->gpr[31] = self;
    ctx->gpr[30] = tbl;
    /* motion base class, then vtable and globals */
    guest_call(ctx, PSO3_TObjMotion_Ctor, self);
    g_w32(ctx, self + TOBJ_VTABLE, tbl + 0x64C); /* 0x8045DB84 */
    g_w32(ctx, self, g_u32(ctx, G_TCMCHARACTER_CLASS_NAME_PTR));
    g_w32(ctx, G_QVM_G_WRITING, 1);
    const u32 chr = g_u32(ctx, CM_CHAR_DATA);
    ctx->gpr[28] = chr;
    g_w32(ctx, G_SD_TCMCHAR_STATE, 0);
    g_w32(ctx, G_TCMCHAR_DRAWING_FLAG, 0);
    g_w32(ctx, CM_SELF, self);
    /* load the costume model (0x444 bytes) named by the table entry for the effective costume */
    u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    ctx->gpr[29] = model;
    if (model != 0) {
        const u32 costume = guest_call(ctx, PSO3_CharVisual_GetEffectiveCostume, chr);
        const u32 name = g_u32(ctx, tbl + 0x490 + (costume << 2)); /* 0x8045D9C8 */
        model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 6, name, 0, 0, 0, 0);
        ctx->gpr[29] = model;
    }
    g_w32(ctx, CM_MODEL, model);
    /* clear the 128-entry part table (record stride 0x46C; six words per record zeroed) */
    {
        u32 entry = CM_PART_TABLE; /* lis -0x7fb5; addi 0x1528 */
        const u32 entry_end = G_CMCHAR_TINT_TABLE; /* 0x804B1528 + 0x20000 + 0x3600 */
        const u32 count = (0x20000u + 0x3A6Bu) / CM_PART_STRIDE; /* divwu: 128 */
        if (entry < entry_end) {
            for (u32 i = 0; i < count; i++) {
                g_w32(ctx, entry, 0);
                g_w32(ctx, entry + 0x14, 0);
                g_w32(ctx, entry + 0x188, 0);
                g_w32(ctx, entry + 0x2FC, 0);
                g_w32(ctx, entry + 0x10, 0);
                g_w32(ctx, entry + 0x184, 0);
                g_w32(ctx, entry + 0x2F8, 0);
                entry += CM_PART_STRIDE;
            }
        }
    }
    /* request the first part load; set the motion tables and the load-phase motion */
    g_w32(ctx, G_CMCHAR_CUR_PART_REC, 0);
    guest_call(ctx, PSO3_TCMCharacter_RequestPartLoad, 0);
    g_w32(ctx, G_CMCHAR_CUR_PART_REC, 0);
    guest_call(ctx, PSO3_TObjMotion_Set_D8, self, tbl + 0x4DC); /* 0x8045DA14 */
    guest_call(ctx, PSO3_TObjMotion_Set_DC, self, g_u32(ctx, g_u32(ctx, G_CHARAMAKE_MOTION_MODEL) + 0x434));
    const u32 phase = guest_call(ctx, PSO3_TCMCharacter_GetLoadPhase, g_u32(ctx, CM_CHAR_DATA));
    g_w16(ctx, self + MOTION_ID, (u16)phase);
    guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, (u32)(s32)g_s16(ctx, self + MOTION_ID));
    g_w32(ctx, self + MOTION_MTX_BUF, guest_call(ctx, PSO3_OperatorNew_800A5494, 0xC00));
    /* allocate the 0xC00 buffer at +0xE0 and zero the position (+0x38..0x40) and +0x5C..0x64 */
    const double zero = g_f32(ctx, GUEST_R2 - 0x5798 /* f32 0.0 */);
    set_fpr(ctx, 0, zero);
    write_f32(ctx, self + OBJ_POS_Z, zero);
    write_f32(ctx, self + OBJ_POS_Y, zero);
    write_f32(ctx, self + OBJ_POS, zero);
    g_w32(ctx, self + OBJ_ANGLE_Z, 0);
    g_w32(ctx, self + OBJ_ANGLE_Y, 0);
    g_w32(ctx, self + OBJ_ANGLE_X, 0);
    /* load the voice bank and reset the turntable yaw */
    ctx->gpr[3] = self;
    guest_call(ctx, PSO3_TCMCharacter_LoadVoiceBank, self);
    guest_call(ctx, PSO3_TCMCharacter_ResetTurntableYaw, ctx->gpr[3]); /* r3 passes through unchanged (LoadVoiceBank's result) */
    g_w32(ctx, G_CMCHAR_LOAD_STATE, 0);
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801A1FA8 PSO3_TAdSinglePlyChrSelectGC_StateConfirmCopy (53 instructions). State 1 of the parent resets +0x20 to 0; otherwise reacts to the window choice: entry 0 sets +0x5C=3, +0x20=0xC; entry 1 or flag 4 undoes the menu close, sets parent field 700 and state 5. */
void port_TAdSinglePlyChrSelectGC_StateConfirmCopy(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    int close_menu = 0;
    /* parent state 1: back to state 0; otherwise react to the window choice */
    const u32 state = guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT));
    if ((s32)state == 1) {
        g_w32(ctx, self + CHRSEL_STATE, 0);
    } else if (guest_call(ctx, PSO3_WindowRef_GetFlag2, g_u32(ctx, self + CHRSEL_WINDOW)) != 0) {
        const s32 entry = (s32)guest_call(ctx, PSO3_WindowRef_GetCurrentEntry, g_u32(ctx, self + CHRSEL_WINDOW));
        if (entry == 1) {
            close_menu = 1;
        } else if (entry < 1 && entry >= 0) { /* entry == 0 */
            ctx->gpr[3] = 3;
            g_w32(ctx, self + CHRSEL_RESULT, 3);
            g_w32(ctx, self + CHRSEL_STATE, 0xC);
        }
        /* entry > 1 or entry < 0: nothing */
    } else if (guest_call(ctx, PSO3_WindowRef_GetFlag4, g_u32(ctx, self + CHRSEL_WINDOW)) != 0) {
        close_menu = 1;
    }
    /* cancel: undo the menu close, set the parent field, go to state 5 */
    if (close_menu) {
        guest_call(ctx, PSO3_TWindowMenu_UndoStartClose, g_u32(ctx, self + CHRSEL_MENU));
        guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_SetField700, g_u32(ctx, self + CHRSEL_DRAW_LINE), 1);
        g_w32(ctx, self + CHRSEL_STATE, 5);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801A2DCC PSO3_TAdSinglePlyChrSelectGC_Update (151 instructions). Updates the camera/light, fixes the scene flag bits, copies the member-function table once, then calls the current state's member function and tracks state changes. */
void port_TAdSinglePlyChrSelectGC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved[18];
    for (unsigned i = 0; i < 18; i++) saved[i] = ctx->gpr[14 + i];
    const u32 sp = port_frame_enter(ctx, 0x90);
    const u32 base = CHRSEL_STATE_TABLE; /* lis -0x7fba; addi 0x6dd0 */
    ctx->gpr[30] = self;
    ctx->gpr[31] = base;
    /* camera and light, then toggle the draw-line flag from the check object */
    guest_call(ctx, PSO3_MenuScene_SetCameraAndLight, self);
    {
        const u32 p = g_u32(ctx, self + CHRSEL_CHECK_OBJ);
        if (p != 0) {
            if ((s32)guest_call(ctx, PSO3_Field34_Equals_ThunkB, p) != 0) {
                guest_call(ctx, PSO3_Flags4_ClearBit1, g_u32(ctx, self + CHRSEL_DRAW_LINE));
            } else {
                guest_call(ctx, PSO3_TAdDrawLineTask_SetFlag4, g_u32(ctx, self + CHRSEL_DRAW_LINE));
            }
        }
    }
    /* first Update: copy the member-function table to base+0x9C */
    if ((s8)g_u8(ctx, CHRSEL_TABLE_COPIED) == 0) {
        const u32 dst = base + CHRSEL_TABLE_LIVE;
        ctx->gpr[19] = dst;
        /* word pipeline through the stack temporaries; stores in the original order */
        {
            static const u32 slot[14] = { 0x3C, 0x8, 0xC, 0x10, 0x14, 0x18, 0x1C, 0x20, 0x24, 0x28, 0x2C, 0x30, 0x34, 0x38 };
            static const u32 off[14]  = { 0x64, 0x68, 0x6C, 0x70, 0x74, 0x78, 0x7C, 0x80, 0x84, 0x88, 0x8C, 0x90, 0x94, 0x98 };
            g_w32(ctx, sp + slot[0], g_u32(ctx, base + off[0]));
            g_w32(ctx, dst + 0x5C, g_u32(ctx, base + 0x5C));
            for (unsigned k = 1; k < 13; k++) {
                g_w32(ctx, sp + slot[k], g_u32(ctx, base + off[k]));
                g_w32(ctx, dst + off[k - 1], g_u32(ctx, sp + slot[k - 1]));
            }
            /* loads of the first 0x5C bytes happen here, before the remaining stores */
            const u32 r16 = g_u32(ctx, base + 0x0), r17 = g_u32(ctx, base + 0x4), r18 = g_u32(ctx, base + 0x8);
            u32 mid[20];
            for (unsigned k = 0; k < 20; k++) mid[k] = g_u32(ctx, base + 0xC + 4 * k); /* 0xC .. 0x58 */
            const u32 r14 = g_u32(ctx, base + 0x60);
            g_w32(ctx, dst + off[12], g_u32(ctx, sp + slot[12])); /* 0x94 */
            g_w32(ctx, dst + off[13], g_u32(ctx, base + 0x98));   /* 0x98 */
            g_w32(ctx, sp + slot[13], g_u32(ctx, base + 0x98));
            g_w32(ctx, base + CHRSEL_TABLE_LIVE, r16);
            g_w32(ctx, base + 0xA0, r17);
            g_w32(ctx, base + 0xA4, r18);
            for (unsigned k = 0; k < 20; k++) g_w32(ctx, dst + 0xC + 4 * k, mid[k]);
            g_w32(ctx, dst + 0x60, r14);
        }
        g_w8(ctx, CHRSEL_TABLE_COPIED, 1);
    }
    {
        /* call the current state's member function (12-byte pointer-to-member entries) */
        const u32 idx = g_u32(ctx, self + CHRSEL_STATE);
        ctx->gpr[12] = base + CHRSEL_TABLE_LIVE + idx * 12u;
        guest_call(ctx, SDK___ptmf_scall, self);
    }
    {
        /* a changed state restarts the state frame counter */
        const u32 cur = g_u32(ctx, self + CHRSEL_STATE);
        ctx->gpr[3] = cur;
        if ((s32)cur != (s32)g_u32(ctx, self + CHRSEL_PREV_STATE)) g_w32(ctx, self + CHRSEL_STATE_FRAME, 0);
        g_w32(ctx, self + CHRSEL_PREV_STATE, g_u32(ctx, self + CHRSEL_STATE));
    }
    for (unsigned i = 0; i < 18; i++) ctx->gpr[14 + i] = saved[i];
    port_frame_leave(ctx, 0x90);
}

/** 801A3028 PSO3_TAdSinglePlyChrSelectGC_IsBackupAvailable (10 instructions). Returns 1 when the global flag test returns nonzero, else 0. */
void port_TAdSinglePlyChrSelectGC_IsBackupAvailable(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 v = guest_call(ctx, PSO3_GlobalFlag_TestBoolViaThunk);
    ctx->gpr[3] = (v != 0) ? 1u : 0u;
    port_frame_leave(ctx, 0x10);
    (void)sp;
}

/** 801A30A4 PSO3_TAdSinglePlyChrSelectGC_Dtor (53 instructions). Sets vtable 0x80466F08, marks 5 UI objects (+0x38..+0x48) for delete and zeroes them, base dtor, optional free. */
void port_TAdSinglePlyChrSelectGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    /* reset vtable, delete the five owned UI objects, base dtor, free when flags > 0 */
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TAdSinglePlyChrSelectGC);
        for (u32 off = CHRSEL_MENU; off <= CHRSEL_UI_LAST; off += 4) {
            const u32 obj = g_u32(ctx, self + off);
            ctx->gpr[3] = obj;
            if (obj != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
                g_w32(ctx, self + off, 0);
            }
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AE680 PSO3_TAdChrSelASlotGC_Dtor (94 instructions). Resets the vtable, marks the ten child UI objects (+0x54..+0x7C) for delete, clears the global, runs the base dtor and frees if arg4 > 0. */
void port_TAdChrSelASlotGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    /* reset vtable, delete the ten child UI objects, clear the global, base dtor, free when flags > 0 */
    if (self) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TAdChrSelASlotGC);
        for (u32 off = ASLOT_CHILD_FIRST; off <= ASLOT_CHILD_LAST; off += 4) {
            const u32 child = g_u32(ctx, self + off);
            ctx->gpr[3] = child;
            if (child) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
                g_w32(ctx, self + off, 0);
            }
        }
        if (g_u32(ctx, ASLOT_GLOBAL)) g_w32(ctx, ASLOT_GLOBAL, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802FB930 PSO3_TCCAeCharaMakeBack_Update (17 instructions). Switch on state +0x30: 0 -> TryCreateLayers(self), 1 -> ApplyPendingParent(self), else nothing (r3 stays self). */
void port_TCCAeCharaMakeBack_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 state = g_s32(ctx, self + MAKEBACK_STATE);
    /* state 1 applies the pending parent, state 0 creates the layers */
    if (state == 1) guest_call(ctx, PSO3_TCCAeCharaMakeBack_ApplyPendingParent, self);
    else if (state == 0) guest_call(ctx, PSO3_TCCAeCharaMakeBack_TryCreateLayers, self);
    port_frame_leave(ctx, 0x10);
}

/** 802FC634 PSO3_TCCAeCharaSelect_Step_FadeOut (59 instructions). Decrements alpha at +0x6C (clamped), pushes it to particle ctrls, sets state 4 at +0x80 when clamped. */
void port_TCCAeCharaSelect_Step_FadeOut(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[28] = self;
    const double step = g_f32(ctx, AECS_FADE_STEP);
    const double lim = g_f32(ctx, AECS_FADE_MIN);
    /* fade value -= 0.1, clamped at 0.0; r30 = 1 once clamped */
    ctx->gpr[30] = 0;
    set_fpr(ctx, 2, g_f32(ctx, self + AECS_FADE));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] - step));
    write_f32(ctx, self + AECS_FADE, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + AECS_FADE));
    set_fpr(ctx, 0, lim);
    if (ctx->fpr[1] < lim) { /* fcmpo + bge: runs body when f1 < f0 */
        write_f32(ctx, self + AECS_FADE, lim);
        ctx->gpr[30] = 1;
    }
    /* particle param = template copy with the fade value as word 0 */
    const u32 src = AECS_PARAM_FADEOUT /* lis -0x7fbd; addi -0x3608 */;
    ctx->gpr[6] = src;
    g_w32(ctx, sp + STK_PTCL_PARAM, g_u32(ctx, src));
    g_w32(ctx, sp + STK_PTCL_PARAM_1, g_u32(ctx, src + 4));
    g_w32(ctx, sp + STK_PTCL_PARAM_2, g_u32(ctx, src + 8));
    g_w32(ctx, sp + STK_PTCL_PARAM_3, g_u32(ctx, src + 0xC));
    set_fpr(ctx, 0, g_f32(ctx, self + AECS_FADE));
    write_f32(ctx, sp + STK_PTCL_PARAM, ctx->fpr[0]);
    /* feed the selected object, then the two others, their particle controls */
    ctx->gpr[0] = g_u32(ctx, self + AECS_SELECTED) << 2;
    u32 obj = g_u32(ctx, self + ctx->gpr[0] + AECS_OBJS_B);
    ctx->gpr[3] = obj;
    if (obj != 0) guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, obj + AEOBJ_PTCL_CTRL, sp + STK_PTCL_PARAM);
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0;
    do {
        obj = g_u32(ctx, self + ctx->gpr[31] + AECS_OBJS_A);
        ctx->gpr[3] = obj;
        if (obj != 0) guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, obj + AEOBJ_PTCL_CTRL, sp + STK_PTCL_PARAM);
        ctx->gpr[29]++;
        ctx->gpr[31] += 4;
    } while ((s32)ctx->gpr[29] < 2);
    /* fully faded out: state 4 */
    if (ctx->gpr[30] != 0) {
        g_w32(ctx, self + AECS_STATE, 4);
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802FC724 PSO3_TCCAeCharaSelect_Step_FadeIn (59 instructions). Advances the fade value at +0x6C, clamps it, feeds it to the particle controls of the selected and two other objects, and switches state to 2 when the fade is complete. */
void port_TCCAeCharaSelect_Step_FadeIn(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[28] = self;
    set_fpr(ctx, 1, g_f32(ctx, AECS_FADE_STEP));
    set_fpr(ctx, 0, g_f32(ctx, AECS_FADE_MAX));
    /* fade value += 0.1, clamped at 1.0; done once clamped */
    u32 done = 0;
    ctx->gpr[30] = 0;
    set_fpr(ctx, 2, g_f32(ctx, self + AECS_FADE));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));
    write_f32(ctx, self + AECS_FADE, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + AECS_FADE));
    if (ctx->fpr[1] > ctx->fpr[0]) {            /* fcmpo + ble: NaN does not clamp */
        write_f32(ctx, self + AECS_FADE, ctx->fpr[0]);
        done = 1;
        ctx->gpr[30] = 1;
    }
    /* particle param = template copy with the fade value as word 0 */
    const u32 table = AECS_PARAM_FADEIN /* lis -0x7fbd; addi -0x3618 */;
    ctx->gpr[6] = table;
    const u32 w0 = g_u32(ctx, table), w1 = g_u32(ctx, table + 4), w2 = g_u32(ctx, table + 8), w3 = g_u32(ctx, table + 0xC);
    ctx->gpr[5] = w0;
    ctx->gpr[4] = w1;
    ctx->gpr[3] = w2;
    ctx->gpr[0] = w3;
    g_w32(ctx, sp + STK_PTCL_PARAM, w0);
    g_w32(ctx, sp + STK_PTCL_PARAM_1, w1);
    g_w32(ctx, sp + STK_PTCL_PARAM_2, w2);
    g_w32(ctx, sp + STK_PTCL_PARAM_3, w3);
    set_fpr(ctx, 0, g_f32(ctx, self + AECS_FADE));
    write_f32(ctx, sp + STK_PTCL_PARAM, ctx->fpr[0]);
    /* feed the selected object, then the two others, their particle controls */
    ctx->gpr[0] = g_u32(ctx, self + AECS_SELECTED) << 2;
    u32 obj = g_u32(ctx, self + ctx->gpr[0] + AECS_OBJS_B);
    ctx->gpr[3] = obj;
    if (obj) guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, obj + AEOBJ_PTCL_CTRL, sp + STK_PTCL_PARAM);
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0;
    for (u32 i = 0; (s32)i < 2; i++) {
        ctx->gpr[29] = i;
        ctx->gpr[31] = i * 4;
        ctx->gpr[0] = i * 4 + 0x20;
        obj = g_u32(ctx, self + i * 4 + AECS_OBJS_A);
        ctx->gpr[3] = obj;
        if (obj) guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, obj + AEOBJ_PTCL_CTRL, sp + STK_PTCL_PARAM);
    }
    ctx->gpr[0] = 2;
    /* fully faded in: state 2 */
    if (done) g_w32(ctx, self + AECS_STATE, 2);
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TCCAeCharaSelect fields (named in readability round 3). */
enum {
    AECS_PACKAGE = 0x1C,   /* -> AE package, cleared in ctor */
    AECS_PREV = 0x64,   /* s32 previously highlighted slot */
    AECS_FLAGS = 0x84,   /* flags, bit 0: refresh slot highlight + caption */
    AECS_NAME_PTR = 0x70,   /* -> name string shown in the panel */
};

/** 802FCBC8 PSO3_TCCAeCharaSelect_Ctor (51 instructions). TObject ctor, then sets the vtable/fields (args r5 -> +0x68, r6 -> +0x5C) and zeroes two arrays; returns self. */
void port_TCCAeCharaSelect_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg5;
    ctx->gpr[31] = arg6;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5, arg6);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCCAeCharaSelect);
    /* fade starts at 0.0, state 0, no selection, colour 0xFF333333; both object arrays cleared */
    const double f0 = g_f32(ctx, AECS_FADE_MIN);
    set_fpr(ctx, 0, f0);
    g_w32(ctx, self + 0, g_u32(ctx, G_TCCAE_CHARA_SELECT_VTABLE_PTR));
    g_w32(ctx, self + AECS_STATE, 0);
    g_w32(ctx, self + AECS_ARG_68, arg5);
    g_w32(ctx, self + AECS_PACKAGE, 0);
    g_w32(ctx, self + 0x58, 0);
    g_w32(ctx, self + AECS_ARG_5C, arg6);
    g_w32(ctx, self + AECS_SELECTED, 0);
    g_w32(ctx, self + AECS_PREV, 0);
    g_w32(ctx, self + AECS_FLAGS, 0);
    write_f32(ctx, self + AECS_FADE, f0);
    g_w32(ctx, self + AECS_COLOR, 0xFF333333u /* lis -0xcd; addi 0x3333 */);
    g_w32(ctx, self + 0x78, 1);
    g_w32(ctx, self + AECS_NAME_PTR, 0);
    for (u32 i = 0; i < 2; i++) g_w32(ctx, self + AECS_OBJS_A + 4 * i, 0);
    for (u32 i = 0; i < 12; i++) g_w32(ctx, self + AECS_OBJS_B + 4 * i, 0);
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}
