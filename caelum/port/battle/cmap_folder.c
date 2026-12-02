/* battle2.c - battle port batch, group 2: the path projectiles, the field-item and env-map renderers, the
 * card-slot state, the map-folder (TCMapFolder) object loops and idle tests, the action context copy and the
 * camera-facing preset.
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All callees go
 * through guest_call (ported or not). Functions that save callee-saved registers (stmw / stw r31) need no code
 * for that: the port wrapper writes those frame words and a port simply never touches r28..r31.
 * Virtual calls: an object's vtable pointer sits at +0x18 (TObject family) or +0x8 / +0xC (other families); the
 * slot is read from the vtable and called through guest_call with the object as r3.
 *
 * Host-side effects: the renderers and Update functions change GX / Ninja state and draw. Not rewindable. */

#include "port.h"
#include "leafops.h"

void port_TPathProjectileA_Update(CPUState* ctx);
void port_TPathProjectileB_FollowPathAndSteer(CPUState* ctx);
void port_TPathProjectileB_Update(CPUState* ctx);
void port_TPathProjectileB_UpdateFadeState(CPUState* ctx);
void port_TItemEffectWeapon_DrawTrail(CPUState* ctx);
void port_TFieldItemRendererA_Render(CPUState* ctx);
void port_TFieldItemRendererA_Update(CPUState* ctx);
void port_TFieldItemRendererB_Render(CPUState* ctx);
void port_TFieldItemRendererB_Update(CPUState* ctx);
void port_CardSlotState_Init(CPUState* ctx);
void port_TEnvMapOverlay_UpdateFade(CPUState* ctx);
void port_TEnvMapOverlay_Render(CPUState* ctx);
void port_TCMapFolder_ManageAfterDisp_CallVt1CForAll(CPUState* ctx);
void port_TCMapFolder_ManageAfterDisp_CallVt18ForAll(CPUState* ctx);
void port_TCMapFolder_AreAllPlayersIdle_Thunk(CPUState* ctx);
void port_TCMapFolder_AreAllPlayersIdleViaThunk(CPUState* ctx);
void port_TCMapFolder_GetSeatPlayerObj(CPUState* ctx);
void port_TCMapFolder_Render2(CPUState* ctx);
void port_TCMapFolder_IsSelectable(CPUState* ctx);
void port_TCMapFolder_CallAllChildrenSlot4(CPUState* ctx);
void port_TCMapFolder_Render(CPUState* ctx);
void port_TCMapFolder_HasSettingsChanged(CPUState* ctx);
void port_TCMapFolder_AreAllPlayersIdle(CPUState* ctx);
void port_TCMapFolder_ManageAfterDisp_Render(CPUState* ctx);
void port_TCMapFolder_ManageAfterDisp_Render2(CPUState* ctx);
void port_ActionCtx_Copy(CPUState* ctx);
void port_CardReq_ExecAction_GetCardHighlightOrder(CPUState* ctx);
void port_CardReq_ExecAction_RefreshHandFlags(CPUState* ctx);
void port_ActionCtx_PrepareExec(CPUState* ctx);
void port_Battle_GetCameraFacingPreset(CPUState* ctx);

/* ---- named constants and field offsets (names only; values are exactly the literals they replace) ---- */
#define PROJ_F32_ZERO       G_PROJ_F32_ZERO     /* f32 0.0: path position / fade value reset */
#define PROJ_F32_ONE        CONST_POOL(-0x5234)     /* f32 1.0: fade value maximum */
#define PROJ_F32_FADE_STEP  CONST_POOL(-0x521C)     /* f32 0.1: fade step per call */
#define ENV_F32_FADE_STEP   CONST_POOL(-0x4888)     /* f32 0.01: env-map overlay fade step per call */
#define ENV_F32_ONE         CONST_POOL(-0x4884)     /* f32 1.0: overlay fade maximum / render offset */
#define ENV_F32_ZERO        CONST_POOL(-0x4880)     /* f32 0.0: overlay fade minimum */
#define CARDHL_F32_BASE     CONST_POOL(-0x4808)     /* f32 1.0: highlight order of the first card id */
#define CARDHL_F32_NONE     CONST_POOL(-0x4804)     /* f32 0.0: highlight order when the card is not listed */

/* vtable pointer offsets used with vcall() */
enum { VTOFF_ALT = 0x8, VTOFF_FAMILY_C = 0xC, VTOFF_TOBJECT = 0x18 };

/* path projectile object (TPathProjectileA / B) */
enum {
    PROJ_FADE_STATE = 0x98,      /* 0 wait, 1 fade down, 2 fade up, 3 full */
    PROJ_FADE_VALUE = 0x9C,      /* float 0..1 */
    PROJ_POS_A = 0xA0,           /* projectile A: float position along the path */
    PROJ_TRIGGER_VALUE = 0xA4,   /* compared with the lobby mode value to drive the fade */
    PROJ_MODEL = 0xA8,           /* path model entry (first argument of the path sampler) */
    PROJ_PATH_START = 0xB0,      /* start time handed to the path sampler */
    PROJ_PATH_RECORD = 0xAC,     /* path record; its +4 is the point count */
    PROJ_PATH_POS = 0xB4,        /* float position along the path */
    PROJ_LATERAL = 0xB8,         /* float lateral offset */
    PROJ_SAMPLE_POINT = 0xBC,    /* vec3: the last sampled path point */
    PROJ_HEADING_B = 0xC8,
    PROJ_HEADING_A = 0xCC,
    PROJ_BANK_ANGLE = 0xD0,      /* -0x2000..0x2000 */
    PROJ_BANK_RATE = 0xD4,       /* -0x200..0x200 */
    PROJ_TABLE_ROW = 0xD8,       /* index of the PROJ_TABLE row in use */
    PROJ_JITTER_COUNTDOWN = 0xDC,
    PROJ_ROW_SIZE = 0x14,
    PROJROW_POS_STEP = 0x4,      /* row: path position step per update */
    PROJROW_LATERAL_STEP = 0x8,  /* row: lateral offset step per update */
    PROJROW_LOOKAHEAD = 0xC,     /* row: how far ahead the second path sample is */
    PROJROW_TURN_RATE = 0x10     /* row: heading turn step */
};
/* stack slots of the projectile functions */
enum {
    STK_FOLLOW_POINT_AHEAD = 0x1C,   /* vec3 sampled ahead on the path */
    STK_FOLLOW_POINT_NOW = 0x28,     /* vec3 sampled at the current position */
    STK_FOLLOW_DIR = 0x10,           /* vec3 direction between the two samples */
    STK_FOLLOW_YAW = 0xC,
    STK_FOLLOW_PITCH = 0x8,
    STK_UPD_POINT = 0x8,             /* vec3 jittered point */
    STK_UPD_MATRIX = 0x14,
    STK_UPD_CVT_HI = 0x48,           /* int -> double conversion pair: high word 0x43300000 */
    STK_UPD_CVT_LO = 0x4C
};

/* object base (TObjMotion based): position and yaw */
enum { OBJ_POS = 0x38, OBJ_ANGLE_Y = 0x60 };
/* weapon trail effect (TItemEffectWeapon) */
enum { TRAIL_VERTS = 0x1C, TRAIL_COUNT = 0x20 };
/* card request object (TCardRequestBase) */
enum { REQUEST_KIND = 0x28, REQUEST_ACTION_CTX = 0x34 };

/* field item renderers: the list object behind r13-0x4954 / r13-0x4958 */
enum { ITEMLIST_IDS = 0x30, ITEMLIST_COUNT = 0xB0 };

/* card slot state record (0x4C bytes) */
enum {
    CARDSLOT_BYTE0 = 0x0, CARDSLOT_BYTE1 = 0x1,
    CARDSLOT_HALF_4 = 0x4, CARDSLOT_HALF_6 = 0x6, CARDSLOT_HALF_8 = 0x8,
    CARDSLOT_BYTE_19 = 0x19, CARDSLOT_BYTE_1A = 0x1A,
    CARDSLOT_BYTES_1D = 0x1D, CARDSLOT_BYTES_1E = 0x1E, CARDSLOT_BYTES_1F = 0x1F, CARDSLOT_BYTES_20 = 0x20,
    CARDSLOT_CLEAR_AREA = 0x2C, CARDSLOT_SIZE = 0x4C
};

/* env-map overlay object */
enum { ENVOVL_SCALE = 0xC, ENVOVL_FADE = 0x18, ENVOVL_FADE_TARGET = 0x1C, ENVOVL_MODE = 0x20 };

/* TCMapFolder object */
enum {
    MAPF_VTABLE = 0x18,
    MAPF_CHANGED = 0xAC, MAPF_IDLE = 0xB4,
    MAPF_CHILDREN = 0x1C,           /* 32 child object pointers */
    MAPF_COMMITTED_WAIT = 0xA0, MAPF_WAITING = 0xA4,
    MAPF_COUNTDOWN = 0xB0,
    MAPF_SELECTED_ID = 0xB8,
    MAPF_COMMITTED_MASK = 0xBC,           /* 4 seat ids */
    MAPF_TEAM_MASK = 0xCC, /* copy of the seat ids */
    MAPF_COMMITTED_TARGET = 0xDC, MAPF_TARGET = 0xE0,
    MAPF_COMMITTED_STATE = 0xE4, MAPF_STATE = 0xE8,
    MAPF_COMMITTED_TEAM_A = 0xEC, MAPF_TEAM_A = 0xF0
};

/* action context (0x64 bytes) */
enum { ACTCTX_HIGHLIGHT_IDS = 0x3C, ACTCTX_HIGHLIGHT_COUNT = 0x4C };
/* card entry */
enum { CARDENT_ID = 0x8 };
/* camera preset table: rows of 0x28 bytes */
enum { CAMPRESET_ROW_SIZE = 0x28 };

/* ---- single-precision register helpers, the recompiler's own semantics ---- */
static f64 read_f64(CPUState* ctx, u32 a) { return lf_f64(((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4)); }
static void f_lfs(CPUState* ctx, u32 d, u32 addr) { ctx->fpr[d] = (f64)g_f32(ctx, addr); ctx->ps1[d] = ctx->fpr[d]; }
static void f_adds(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] + ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_subs(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] - ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_muls(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] * ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_stfs(CPUState* ctx, u32 r, u32 addr) {
    union { f32 f; u32 u; } x; x.f = (f32)ctx->fpr[r]; g_w32(ctx, addr, x.u);
}
/* fctiwz f(b), then stfd + lwz of the low word: the truncated integer */
static u32 f_fctiwz_lo(CPUState* ctx, u32 b) {
    u64 res = 0;
    if (ppc_fctiw(ctx, ctx->fpr[b], true, &res)) return (u32)res;
    return (u32)lf_f64bits(ctx->fpr[b]);
}

/* the float table used by the path projectiles: rows of 0x14 bytes at 0x80411E60 */
#define PROJ_TABLE G_PROJ_TABLE

/* the virtual function at `slot` of the vtable stored at obj+vt_off, called with obj in r3 */
static u32 vcall(CPUState* ctx, u32 obj, u32 vt_off, u32 slot) {
    return guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + vt_off) + slot), obj);
}

/* the graphics-state save / restore pair the two renderers use: remember three r13 globals, run a GX state
 * routine and copy a state block (0x8053D370 <-> 0x804A0660) */
static void gx_save_state(CPUState* ctx) {
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha_8009F584);
    const u32 r6 = g_u32(ctx, G_NJ_RENDER_MODE), r5 = g_u32(ctx, G_NJ_CONST_ATTR_A), r0 = g_u32(ctx, G_NJ_CONST_ATTR_B);
    g_w32(ctx, G_GAME_SAVED_RENDER_MODE, r6);
    g_w32(ctx, G_ITEM_SAVE_B, r5);
    g_w32(ctx, G_ITEM_SAVE_C, r0);
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, G_GAME_RSTATE_BASE, G_NJ_ENV_VALUE);
}
static void gx_restore_state(CPUState* ctx) {
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha_8009F584);
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, G_NJ_ENV_VALUE, G_GAME_RSTATE_BASE);
    const u32 r4 = g_u32(ctx, G_ITEM_SAVE_B), r3 = g_u32(ctx, G_ITEM_SAVE_C), r0 = g_u32(ctx, G_GAME_SAVED_RENDER_MODE);
    g_w32(ctx, G_NJ_CONST_ATTR_A, r4);
    g_w32(ctx, G_NJ_CONST_ATTR_B, r3);
    g_w32(ctx, G_NJ_RENDER_MODE, r0);
}

/* =====================================================================================
 * 0x8019B0D8  PSO3_TPathProjectileA_Update  (20 instructions)
 * r3 = the projectile. Advances the float at +0xA0 by the float at +4 of the record behind r13-0x4D90, then
 * runs 0x8019ACA4(this); when that returns 0 the float at +0xA0 is reset to the constant at r2-0x5238.
 * ===================================================================================== */
void port_TPathProjectileA_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 rec = g_u32(ctx, G_PATH_PROJECTILE_PARAM_REC);
    f_lfs(ctx, 1, self + PROJ_POS_A);
    f_lfs(ctx, 0, rec + 4);
    f_adds(ctx, 0, 1, 0);
    f_stfs(ctx, 0, self + PROJ_POS_A);
    const u32 r = guest_call(ctx, PSO3_TPathProjectileA_FollowPathAndSteer, self, rec);
    if (r == 0) {
        f_lfs(ctx, 0, PROJ_F32_ZERO);
        f_stfs(ctx, 0, self + PROJ_POS_A);
    }
    ctx->gpr[3] = r;
}

/* =====================================================================================
 * 0x8019B3BC  PSO3_TPathProjectileB_FollowPathAndSteer  (142 instructions)
 * r3 = the projectile. Samples the path (0x8019C5D0) at its current position (+0xB4) and a little ahead
 * (+0xB4 plus the speed entry at +0xC of the 0x14-byte table row chosen by +0xD8), takes the direction between
 * the two points (0x803879F4 / 0x8009F874), turns the heading at +0xCC and +0xC8 toward it (0x8009FA0C) and
 * measures the heading error with 0x8001594C. The error then steers a bank angle: its rate (+0xD4, in
 * -0x200..0x200) grows by 0x40 per call while the error is beyond +-0x30 and the angle (+0xD0, in
 * -0x2000..0x2000) follows; inside the dead zone the rate is cleared and the angle relaxes by 0x100.
 * Returns the second path sample's result. Frame 0x50.
 * ===================================================================================== */
void port_TPathProjectileB_FollowPathAndSteer(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x50);

    f_lfs(ctx, 1, self + PROJ_PATH_POS);
    guest_call(ctx, PSO3_NjMotion_SampleClamped, self, g_u32(ctx, self + PROJ_MODEL), g_u32(ctx, self + PROJ_PATH_START), sp + STK_FOLLOW_POINT_NOW);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + PROJ_SAMPLE_POINT, sp + STK_FOLLOW_POINT_NOW);

    /* second sample: a little further along the path (position + the row's look-ahead) */
    const u32 row = PROJ_TABLE + g_u32(ctx, self + PROJ_TABLE_ROW) * PROJ_ROW_SIZE;
    f_lfs(ctx, 1, self + PROJ_PATH_POS);
    f_lfs(ctx, 0, row + PROJROW_LOOKAHEAD);
    f_adds(ctx, 1, 1, 0);
    const u32 r31 = guest_call(ctx, PSO3_NjMotion_SampleClamped, self, g_u32(ctx, self + PROJ_MODEL), g_u32(ctx, self + PROJ_PATH_START), sp + STK_FOLLOW_POINT_AHEAD);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_FOLLOW_DIR, sp + STK_FOLLOW_POINT_AHEAD);
    guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, sp + STK_FOLLOW_DIR, sp + STK_FOLLOW_POINT_NOW);
    guest_call(ctx, PSO3_Vec3_ToAngles_8009F874, sp + STK_FOLLOW_DIR, sp + STK_FOLLOW_YAW, sp + STK_FOLLOW_PITCH);

    /* turn the heading toward the direction between the two samples */
    const u32 tab = PROJ_TABLE + PROJROW_TURN_RATE;                 /* r29 */
    u32 off = g_u32(ctx, self + PROJ_TABLE_ROW) * PROJ_ROW_SIZE;
    g_w32(ctx, self + PROJ_HEADING_A, guest_call(ctx, PSO3_S16_StepToward, g_u32(ctx, self + PROJ_HEADING_A), g_u32(ctx, sp + STK_FOLLOW_YAW), g_u32(ctx, tab + off)));

    f_lfs(ctx, 3, sp + STK_FOLLOW_POINT_AHEAD);
    f_lfs(ctx, 1, sp + STK_FOLLOW_POINT_NOW);
    f_lfs(ctx, 2, sp + 0x24);
    f_lfs(ctx, 0, sp + 0x30);
    f_subs(ctx, 1, 3, 1);
    const u32 r28 = g_u32(ctx, self + PROJ_HEADING_B);
    f_subs(ctx, 2, 2, 0);
    guest_call(ctx, PSO3_atan2f_8001594C);                        /* f1, f2 -> f1 */

    ctx->fpr[0] = read_f64(ctx, 0x80410000u + 0x1EC0u) * ctx->fpr[1];
    const u32 ang = f_fctiwz_lo(ctx, 0);
    g_w32(ctx, sp + STK_FOLLOW_YAW, ang);
    off = g_u32(ctx, self + PROJ_TABLE_ROW) * PROJ_ROW_SIZE;
    const u32 r5 = g_u32(ctx, tab + off);
    g_w32(ctx, self + PROJ_HEADING_B, guest_call(ctx, PSO3_S16_StepToward, r28, ang, r5));
    const s32 err = (s32)guest_call(ctx, PSO3_Math_SubHalfwords, r28, ang, r5);

    /* bank steering: the heading error drives the bank rate and angle; dead zone is +-0x30 */
    if (err > 0x30) {
        if (g_s32(ctx, self + PROJ_BANK_RATE) > 0) g_w32(ctx, self + PROJ_BANK_RATE, 0);
        g_w32(ctx, self + PROJ_BANK_RATE, g_u32(ctx, self + PROJ_BANK_RATE) - 0x40u);
        if (g_s32(ctx, self + PROJ_BANK_RATE) < -0x200) g_w32(ctx, self + PROJ_BANK_RATE, (u32)-0x200);
        g_w32(ctx, self + PROJ_BANK_ANGLE, g_u32(ctx, self + PROJ_BANK_ANGLE) + g_u32(ctx, self + PROJ_BANK_RATE));
        if (g_s32(ctx, self + PROJ_BANK_ANGLE) < -0x2000) g_w32(ctx, self + PROJ_BANK_ANGLE, (u32)-0x2000);
    } else if (err < -0x30) {
        if (g_s32(ctx, self + PROJ_BANK_RATE) < 0) g_w32(ctx, self + PROJ_BANK_RATE, 0);
        g_w32(ctx, self + PROJ_BANK_RATE, g_u32(ctx, self + PROJ_BANK_RATE) + 0x40u);
        if (g_s32(ctx, self + PROJ_BANK_RATE) > 0x200) g_w32(ctx, self + PROJ_BANK_RATE, 0x200);
        g_w32(ctx, self + PROJ_BANK_ANGLE, g_u32(ctx, self + PROJ_BANK_ANGLE) + g_u32(ctx, self + PROJ_BANK_RATE));
        if (g_s32(ctx, self + PROJ_BANK_ANGLE) > 0x2000) g_w32(ctx, self + PROJ_BANK_ANGLE, 0x2000);
    } else {
        g_w32(ctx, self + PROJ_BANK_RATE, 0);
        const s32 d0 = g_s32(ctx, self + PROJ_BANK_ANGLE);
        if (d0 > 0x100) g_w32(ctx, self + PROJ_BANK_ANGLE, (u32)d0 - 0x100u);
        else if (d0 < -0x100) g_w32(ctx, self + PROJ_BANK_ANGLE, (u32)d0 + 0x100u);
        else g_w32(ctx, self + PROJ_BANK_ANGLE, 0);
    }
    port_frame_leave(ctx, 0x50);
    ctx->gpr[3] = r31;
}

/* =====================================================================================
 * 0x8019B884  PSO3_TPathProjectileB_Update  (97 instructions)
 * r3 = the projectile. Runs the fade-state machine (0x8019BA08), advances the path position (+0xB4) and the
 * lateral offset (+0xB8) by the table row's step values (+4 and +8), follows the path (0x8019B3BC; when it
 * returns 0 the position is reset to the constant at r2-0x5238) and wraps the offset back to that constant
 * when it passes the path's point count minus one (+0xAC -> +4). When the countdown at +0xDC runs out it
 * builds a jittered sub-position: a unit matrix, the transforms at +0x38 / +0x60 / +0xBC, one point through
 * the matrix and a random number scaled into the next countdown. Frame 0x60.
 * ===================================================================================== */
void port_TPathProjectileB_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);

    /* fade state, then advance along the path and sideways by the row's steps */
    guest_call(ctx, PSO3_TPathProjectileB_UpdateFadeState, self);
    u32 row = PROJ_TABLE + g_u32(ctx, self + PROJ_TABLE_ROW) * PROJ_ROW_SIZE;
    f_lfs(ctx, 1, self + PROJ_PATH_POS);
    f_lfs(ctx, 0, row + PROJROW_POS_STEP);
    f_adds(ctx, 0, 1, 0);
    f_stfs(ctx, 0, self + PROJ_PATH_POS);
    if (guest_call(ctx, PSO3_TPathProjectileB_FollowPathAndSteer, self) == 0) {
        f_lfs(ctx, 0, PROJ_F32_ZERO);
        f_stfs(ctx, 0, self + PROJ_PATH_POS);
    }

    row = PROJ_TABLE + g_u32(ctx, self + PROJ_TABLE_ROW) * PROJ_ROW_SIZE;
    f_lfs(ctx, 2, self + PROJ_LATERAL);
    ctx->fpr[1] = read_f64(ctx, 0x80410000u + 0x1ED0u);
    g_w32(ctx, sp + STK_UPD_CVT_HI, 0x43300000u);
    f_lfs(ctx, 0, row + PROJROW_LATERAL_STEP);
    f_adds(ctx, 0, 2, 0);
    f_stfs(ctx, 0, self + PROJ_LATERAL);
    const u32 pts = g_u32(ctx, g_u32(ctx, self + PROJ_PATH_RECORD) + 4);
    f_lfs(ctx, 2, self + PROJ_LATERAL);
    g_w32(ctx, sp + STK_UPD_CVT_LO, pts - 1u);
    ctx->fpr[0] = read_f64(ctx, sp + STK_UPD_CVT_HI);
    f_subs(ctx, 0, 0, 1);
    if (ctx->fpr[2] > ctx->fpr[0]) {
        f_lfs(ctx, 0, PROJ_F32_ZERO);
        f_stfs(ctx, 0, self + PROJ_LATERAL);
    }

    /* countdown: when it runs out, build a jittered point and draw the next countdown from rand() */
    const u32 cd = g_u32(ctx, self + PROJ_JITTER_COUNTDOWN) - 1u;
    g_w32(ctx, self + PROJ_JITTER_COUNTDOWN, cd);
    if ((s32)cd < 0) {
        g_w32(ctx, sp + STK_UPD_POINT, g_u32(ctx, 0x80410000u + 0x1E9Cu));
        g_w32(ctx, sp + 0xC, g_u32(ctx, 0x80410000u + 0x1EA0u));
        g_w32(ctx, sp + 0x10, g_u32(ctx, 0x80410000u + 0x1EA4u));
        guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, sp + STK_UPD_MATRIX);
        guest_call(ctx, PSO3_Nj_TranslateV_80387300, sp + STK_UPD_MATRIX, self + OBJ_POS);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, sp + STK_UPD_MATRIX, g_u32(ctx, self + OBJ_ANGLE_Y));
        guest_call(ctx, PSO3_Nj_TranslateV_80387300, sp + STK_UPD_MATRIX, self + PROJ_SAMPLE_POINT);
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, sp + STK_UPD_MATRIX, sp + STK_UPD_POINT, sp + STK_UPD_POINT);
        const u32 rnd = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + STK_UPD_CVT_LO, rnd ^ 0x80000000u);
        g_w32(ctx, sp + STK_UPD_CVT_HI, 0x43300000u);
        ctx->fpr[1] = read_f64(ctx, 0x80410000u + 0x1EC8u);
        f_lfs(ctx, 3, G_F32_RAND_SCALE);
        ctx->fpr[0] = read_f64(ctx, sp + STK_UPD_CVT_HI);
        f_lfs(ctx, 2, G_F32_4_0);
        f_subs(ctx, 4, 0, 1);
        f_lfs(ctx, 1, G_F32_30_0);
        f_lfs(ctx, 0, G_F32_150_0_80582118);
        f_muls(ctx, 3, 3, 4);
        f_muls(ctx, 2, 2, 3);
        lf_fma(ctx, 0, 1, 2, 0, 1, 0, 0);               /* fmadds f0, f1, f2, f0 */
        g_w32(ctx, self + PROJ_JITTER_COUNTDOWN, f_fctiwz_lo(ctx, 0));
    }
    port_frame_leave(ctx, 0x60);
}

/* =====================================================================================
 * 0x8019BA08  PSO3_TPathProjectileB_UpdateFadeState  (59 instructions)
 * r3 = the projectile. Fade state machine on +0x98: state 0 waits until 0x8019B380(this) equals the value at
 * +0xA4, then goes to 2; state 2 fades the float at +0x9C up by the constant at r2-0x521C until it reaches
 * the constant at r2-0x5234, then goes to 3; state 1 fades it down to the constant at r2-0x5238 and returns to
 * 0; any other state (3 and above, or negative) drops to 1 as soon as 0x8019B380(this) differs from +0xA4.
 * ===================================================================================== */
void port_TPathProjectileB_UpdateFadeState(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const s32 st = g_s32(ctx, self + PROJ_FADE_STATE);
    if (st == 0) {
        const u32 v = guest_call(ctx, PSO3_Lobby_GetValidMode598C_Thunk, self);
        if (g_u32(ctx, self + PROJ_TRIGGER_VALUE) == v) g_w32(ctx, self + PROJ_FADE_STATE, 2);
    } else if (st == 2) {
        f_lfs(ctx, 2, self + PROJ_FADE_VALUE);
        f_lfs(ctx, 1, PROJ_F32_FADE_STEP);
        f_lfs(ctx, 0, PROJ_F32_ONE);
        f_adds(ctx, 1, 2, 1);
        f_stfs(ctx, 1, self + PROJ_FADE_VALUE);
        f_lfs(ctx, 1, self + PROJ_FADE_VALUE);
        if (ctx->fpr[1] >= ctx->fpr[0]) {               /* cror eq,gt,eq; unordered does not pass */
            f_stfs(ctx, 0, self + PROJ_FADE_VALUE);
            g_w32(ctx, self + PROJ_FADE_STATE, 3);
        }
    } else if (st == 1) {
        f_lfs(ctx, 2, self + PROJ_FADE_VALUE);
        f_lfs(ctx, 1, PROJ_F32_FADE_STEP);
        f_lfs(ctx, 0, PROJ_F32_ZERO);
        f_subs(ctx, 1, 2, 1);
        f_stfs(ctx, 1, self + PROJ_FADE_VALUE);
        f_lfs(ctx, 1, self + PROJ_FADE_VALUE);
        if (ctx->fpr[1] <= ctx->fpr[0]) {               /* cror eq,lt,eq */
            f_stfs(ctx, 0, self + PROJ_FADE_VALUE);
            g_w32(ctx, self + PROJ_FADE_STATE, 0);
        }
    } else {
        const u32 v = guest_call(ctx, PSO3_Lobby_GetValidMode598C_Thunk, self);
        if (g_u32(ctx, self + PROJ_TRIGGER_VALUE) != v) g_w32(ctx, self + PROJ_FADE_STATE, 1);
    }
}

/* =====================================================================================
 * 0x801D6904  PSO3_TItemEffectWeapon_DrawTrail  (46 instructions)
 * r3 = the effect. If bit 0x200 of the flags returned by 0x8001E930(0x804AA294) is clear the effect is simply
 * released (0x801344D0). Otherwise, with a model pointer (+0x1C) and a count (+0x20) set, it draws: the
 * 3D state is entered (0x800FB938), the r13-0x3194 draw flags are saved at r13-0x58A8 and OR'ed with 0x8000,
 * blending states are set up (0x8009EFB0, 0x8009F5B8), counts above 2 draw the trail through the
 * 0x8038DF7C(1) / 0x8038DDF8(model, count) / 0x8038DDD8 sequence, then the state is restored
 * (0x8009F584, r13-0x3194, 0x8009F09C, 0x800FB95C).
 * ===================================================================================== */
void port_TItemEffectWeapon_DrawTrail(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 flags = guest_call(ctx, PSO3_Obj_Get1C_8001E930, G_GAME_SPECIALCAM_OBJ);
    if ((flags & 0x200u) == 0) {
        guest_call(ctx, PSO3_Object_Set4Bit200, self);
        return;
    }
    if (g_s32(ctx, self + TRAIL_COUNT) == 0) return;
    if (g_u32(ctx, self + TRAIL_VERTS) == 0) return;

    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    g_w32(ctx, G_GAME_SAVED_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE));
    guest_call(ctx, PSO3_Gfx_ResetZState_8009EFB0);
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | 0x8000u);
    guest_call(ctx, PSO3_Nj_SetAlphaBlendDefault_8009F5B8);
    if (g_s32(ctx, self + TRAIL_COUNT) > 2) {
        guest_call(ctx, 0x8038DF7Cu, 1u);
        guest_call(ctx, 0x8038DDF8u, g_u32(ctx, self + TRAIL_VERTS), g_u32(ctx, self + TRAIL_COUNT));
        guest_call(ctx, 0x8038DDD8u);
    }
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha_8009F584);
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
    guest_call(ctx, PSO3_Gx_ApplyAlphaZState_8009F09C);
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
}

/* =====================================================================================
 * 0x801D6BAC  PSO3_TFieldItemRendererA_Render  (49 instructions)
 * Takes no argument. Saves the draw state, then walks the list of the renderer behind r13-0x4954 (count at
 * +0xB0, object ids from +0x30): for each id that resolves to an object (0x8005BC14) it calls the object's
 * virtual slot 0x68 and re-establishes the draw state before the next one.
 * ===================================================================================== */
void port_TFieldItemRendererA_Render(CPUState* ctx)
{
    /* draw every item object in the list, restoring the GX state after each */
    gx_save_state(ctx);
    const u32 list = g_u32(ctx, G_FIELD_ITEM_LIST);
    s32 n = g_s32(ctx, list + ITEMLIST_COUNT);
    u32 ids = list + ITEMLIST_IDS;
    while (n != 0) {
        const u32 id = g_u32(ctx, ids);
        ids += 4;
        const u32 obj = guest_call(ctx, PSO3_TItem_GetIfKind2, id);
        if (obj != 0) {
            vcall(ctx, obj, VTOFF_TOBJECT, 0x68);
            gx_restore_state(ctx);
        }
        n--;
    }
}

/* =====================================================================================
 * 0x801D6C70  PSO3_TFieldItemRendererA_Update  (9 instructions)
 * Runs 0x801D7310 on the renderer behind r13-0x4954.
 * ===================================================================================== */
void port_TFieldItemRendererA_Update(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_Array30_Init32xMinus1, g_u32(ctx, G_FIELD_ITEM_LIST));
}

/* =====================================================================================
 * 0x801D6DDC  PSO3_TFieldItemRendererB_Render  (75 instructions)
 * Like renderer A but over the renderer behind r13-0x4958 and with two passes per object: layer 1
 * (0x8009EDC8(1)) then layer 2 (0x8009EDC8(2)), each calling the object's virtual slot 0x70 and restoring the
 * draw state. After the walk 0x8009ED9C runs and the object count at +0xB0 is cleared.
 * ===================================================================================== */
void port_TFieldItemRendererB_Render(CPUState* ctx)
{
    /* 2026-11-19 (sweep 3, card 32): the original's 0x20 frame and its r29 (object) / r30 (count) / r31
     * (id cursor) during the calls - callees save those registers into their frames and later draws read
     * the stack leftovers, so the port must sit at the same depth with the same values. */
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    gx_save_state(ctx);
    const u32 list = g_u32(ctx, G_GAME_MAG_FADE_STATE);
    s32 n = g_s32(ctx, list + ITEMLIST_COUNT);
    u32 ids = list + ITEMLIST_IDS;
    ctx->gpr[30] = (u32)n;
    ctx->gpr[31] = ids;
    while (n != 0) {
        const u32 id = g_u32(ctx, ids);
        ids += 4;
        ctx->gpr[31] = ids;
        const u32 obj = guest_call(ctx, PSO3_TItem_GetIfKind2, id);
        ctx->gpr[29] = obj;
        if (obj != 0) {
            guest_call(ctx, PSO3_Nj_SetModel_8009EDC8, 1u);
            vcall(ctx, obj, VTOFF_TOBJECT, 0x70);
            gx_restore_state(ctx);
            guest_call(ctx, PSO3_Nj_SetModel_8009EDC8, 2u);
            vcall(ctx, obj, VTOFF_TOBJECT, 0x70);
            gx_restore_state(ctx);
        }
        n--;
        ctx->gpr[30] = (u32)n;
    }
    guest_call(ctx, PSO3_Call38af88With804a07d8_8009ED9C);
    g_w32(ctx, g_u32(ctx, G_GAME_MAG_FADE_STATE) + ITEMLIST_COUNT, 0);
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* TFieldItemRendererB fields (named in readability round 3). */
enum {
    BINENTRY_TITEM = 0x2C,   /* TItem pointer of the kind-5 bin entry whose UI vertices are shifted */
};

/* =====================================================================================
 * 0x801D6F08  PSO3_TFieldItemRendererB_Update  (19 instructions)
 * Looks up the object of kind 5 (0x8006B564(5, &obj, &aux)); if there is one it calls 0x8005BC6C(obj+0x2C,
 * 2, 2, 0xB). Frame 0x10 (the two out-values live at +0xC and +8).
 * ===================================================================================== */
void port_TFieldItemRendererB_Update(CPUState* ctx)
{
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_BinModel_GetEntryAndAux, 5u, sp + 0xC, sp + 0x8);
    const u32 obj = g_u32(ctx, sp + 0xC);
    if (obj != 0)
        guest_call(ctx, PSO3_TItem_ShiftUiVerticesAndSync, g_u32(ctx, obj + BINENTRY_TITEM), 2u, 2u, 0xBu);
    port_frame_leave(ctx, 0x10);
}

/* =====================================================================================
 * 0x801DEAC0  PSO3_CardSlotState_Init  (37 instructions)
 * r3 = the record (0x4C bytes). Zeroes it and then marks the slots empty: bytes +0, +1, +0x19, +0x1A, +0x1D..
 * +0x20 and halfwords +6, +8 become -1, halfword +4 becomes 0x1B, and bytes +0x2C..+0x4B are cleared again.
 * Returns 0.
 * ===================================================================================== */
void port_CardSlotState_Init(CPUState* ctx)
{
    const u32 p = ctx->gpr[3];
    /* zero the record, then mark the slots empty (-1) */
    guest_call(ctx, SDK_memset, p, 0u, CARDSLOT_SIZE);
    g_w8(ctx, p + CARDSLOT_BYTE0, 0xFF);
    g_w8(ctx, p + CARDSLOT_BYTE1, 0xFF);
    g_w16(ctx, p + CARDSLOT_HALF_8, 0xFFFF);
    g_w8(ctx, p + CARDSLOT_BYTE_1A, 0xFF);
    g_w8(ctx, p + CARDSLOT_BYTE_19, 0xFF);
    g_w16(ctx, p + CARDSLOT_HALF_4, 0x1B);
    g_w16(ctx, p + CARDSLOT_HALF_6, 0xFFFF);
    for (u32 i = 0; i < 0x20; i++) g_w8(ctx, p + CARDSLOT_CLEAR_AREA + i, 0);
    g_w8(ctx, p + CARDSLOT_BYTES_1D, 0xFF);
    g_w8(ctx, p + CARDSLOT_BYTES_1E, 0xFF);
    g_w8(ctx, p + CARDSLOT_BYTES_1F, 0xFF);
    g_w8(ctx, p + CARDSLOT_BYTES_20, 0xFF);
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x801DED08  PSO3_TEnvMapOverlay_UpdateFade  (55 instructions)
 * r3 = the overlay. Moves the float at +0x18 by the step at r2-0x4888: in mode 0 (+0x20) toward the target at
 * +0x1C (up while below, down while above) and never above the constant at r2-0x4884; in mode 1 down toward the
 * constant at r2-0x4880 (no lower than it). Then it fetches the object of the global at r13-0x4910
 * (0x8001B6B0(g, 0)) and calls 0x801498B0(obj[4][4], 1, 0, 0).
 * ===================================================================================== */
void port_TEnvMapOverlay_UpdateFade(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const s32 mode = g_s32(ctx, self + ENVOVL_MODE);
    if (mode == 1) {
        f_lfs(ctx, 1, self + ENVOVL_FADE);
        f_lfs(ctx, 0, ENV_F32_ZERO);
        if (ctx->fpr[1] > ctx->fpr[0]) {
            f_lfs(ctx, 0, ENV_F32_FADE_STEP);
            f_subs(ctx, 0, 1, 0);
            f_stfs(ctx, 0, self + ENVOVL_FADE);
        }
        f_lfs(ctx, 1, self + ENVOVL_FADE);
        f_lfs(ctx, 0, ENV_F32_ZERO);
        if (ctx->fpr[1] < ctx->fpr[0]) f_stfs(ctx, 0, self + ENVOVL_FADE);
    } else if (mode == 0) {
        f_lfs(ctx, 1, self + ENVOVL_FADE);
        f_lfs(ctx, 0, self + ENVOVL_FADE_TARGET);
        if (ctx->fpr[1] < ctx->fpr[0]) {                /* bge skips; unordered skips too */
            f_lfs(ctx, 0, ENV_F32_FADE_STEP);
            f_adds(ctx, 0, 1, 0);
            f_stfs(ctx, 0, self + ENVOVL_FADE);
        }
        f_lfs(ctx, 1, self + ENVOVL_FADE);
        f_lfs(ctx, 0, self + ENVOVL_FADE_TARGET);
        if (ctx->fpr[1] > ctx->fpr[0]) {
            f_lfs(ctx, 0, ENV_F32_FADE_STEP);
            f_subs(ctx, 0, 1, 0);
            f_stfs(ctx, 0, self + ENVOVL_FADE);
        }
        f_lfs(ctx, 1, self + ENVOVL_FADE);
        f_lfs(ctx, 0, ENV_F32_ONE);
        if (ctx->fpr[1] > ctx->fpr[0]) f_stfs(ctx, 0, self + ENVOVL_FADE);
    }
    const u32 o = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_ENV_MAP_OVERLAY_BIN_MODEL), 0u);
    const u32 inner = g_u32(ctx, g_u32(ctx, o + 4) + 4);
    ctx->gpr[3] = guest_call(ctx, PSO3_Ui2D_ShiftGroupVertices, inner, 1u, 0u, 0u);
}

/* =====================================================================================
 * 0x801DEDE4  PSO3_TEnvMapOverlay_Render  (52 instructions)
 * r3 = the overlay. Saves the GX state block on the stack (0x8022199C(sp+8)), clears bit 0x10 and sets 0x8820
 * in the draw flags at r13-0x3194, stores (overlay.f[0x18] - the constant at r2-0x4884) at 0x8046D268 and
 * sets up the depth/blend registers (0x8038D528(&that), 0x8038D51C(0xFF00, 0x800), 0x80392B74(0x2100)). It
 * then draws inside a pushed matrix: 0x8001B69C(global r13-0x4910, 0), 0x80388E20, push (0x803881B4),
 * translate by the overlay (0x80388288), rotate Y 0x6000 and X 0xE38 (0x80387898 / 0x80387D2C, matrix 0),
 * scale by overlay+0xC (0x80388228), 0x8001B6B0(global, 0), 0x80393ADC, pop (0x80388200) and restores the
 * GX state (0x80221934(sp+8, -1)). Frame 0x30.
 * ===================================================================================== */
void port_TEnvMapOverlay_Render(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);

    /* save GX state, set the draw flags and the depth/blend registers */
    guest_call(ctx, PSO3_NjStateSave_Ctor_8022199C, sp + 0x8);
    u32 fl = g_u32(ctx, G_NJ_RENDER_MODE);
    f_lfs(ctx, 1, self + ENVOVL_FADE);
    f_lfs(ctx, 0, ENV_F32_ONE);
    fl &= 0xFFFFFFEFu;
    g_w32(ctx, G_NJ_RENDER_MODE, fl);
    fl |= 0x8820u;
    f_subs(ctx, 0, 1, 0);
    g_w32(ctx, G_NJ_RENDER_MODE, fl);
    f_stfs(ctx, 0, G_ENVMAP_OVERLAY_CONST_MATERIAL);
    guest_call(ctx, PSO3_Nj_SetConstantMaterial_8038D528, G_ENVMAP_OVERLAY_CONST_MATERIAL);
    guest_call(ctx, PSO3_Nj_SetConstantAttr_8038D51C, 0xFF00u, 0x800u);
    guest_call(ctx, 0x80392B74u, 0x2100u);
    /* draw the env-mapped model inside a pushed matrix, then restore the GX state */
    guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, G_ENV_MAP_OVERLAY_BIN_MODEL), 0u);
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20);
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_Translate_80388288, self);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0u, 0x6000u);
    guest_call(ctx, PSO3_Nj_RotateX_80387D2C, 0u, 0xE38u);
    guest_call(ctx, PSO3_Nj_ScaleV_80388228, self + ENVOVL_SCALE);
    guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_ENV_MAP_OVERLAY_BIN_MODEL), 0u);
    guest_call(ctx, PSO3_Nj_DrawObjectEnvMap_80393ADC);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    guest_call(ctx, PSO3_NjStateSave_Dtor_80221934, sp + 0x8, 0xFFFFFFFFu);
    port_frame_leave(ctx, 0x30);
}

/* =====================================================================================
 * 0x801DF02C  PSO3_TCMapFolder_ManageAfterDisp_CallVt1CForAll  (21 instructions)
 * For seats 0..7: looks the player object up with 0x801DF278(i) and, if there is one, calls its virtual
 * slot 0x1C.
 * ===================================================================================== */
void port_TCMapFolder_ManageAfterDisp_CallVt1CForAll(CPUState* ctx)
{
    for (u32 i = 0; i < 8; i++) {
        const u32 obj = guest_call(ctx, PSO3_Table8046d298_Get8, i);
        if (obj != 0) vcall(ctx, obj, VTOFF_TOBJECT, 0x1C);
    }
}

/* =====================================================================================
 * 0x801DF080  PSO3_TCMapFolder_ManageAfterDisp_CallVt18ForAll  (22 instructions)
 * Same walk as 0x801DF02C but calls virtual slot 0x18.
 * ===================================================================================== */
void port_TCMapFolder_ManageAfterDisp_CallVt18ForAll(CPUState* ctx)
{
    for (u32 i = 0; i < 8; i++) {
        const u32 obj = guest_call(ctx, PSO3_Table8046d298_Get8, i);
        if (obj != 0) vcall(ctx, obj, VTOFF_TOBJECT, 0x18);
    }
}

/* =====================================================================================
 * 0x801DF3CC  PSO3_TCMapFolder_AreAllPlayersIdle_Thunk  (46 instructions)
 * r3 = the folder. When +0xEC differs from +0xF0 and 0x801E03D4(this) says some player is busy, the result is
 * 0. Otherwise it asks the folder's own virtual slot 0x30 for the object of seat -1; if that object's virtual
 * slot 0x14 (vtable at +8) answers 3 the result is (+0xAC == 0 && +0xB4 > 0x1B), else (+0xAC == 0).
 * ===================================================================================== */
void port_TCMapFolder_AreAllPlayersIdle_Thunk(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    if (g_s32(ctx, self + MAPF_COMMITTED_TEAM_A) != g_s32(ctx, self + MAPF_TEAM_A)) {
        if (guest_call(ctx, PSO3_TCMapFolder_AreAllPlayersIdle, self) != 0) { ctx->gpr[3] = 0; return; }
    }
    const u32 obj = guest_call(ctx, g_u32(ctx, g_u32(ctx, self + MAPF_VTABLE) + 0x30), self, 0xFFFFFFFFu);
    if (obj != 0) {
        const u32 kind = guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + 0x8) + 0x14), obj);
        if (kind == 3) {
            u32 r = 0;
            if (g_s32(ctx, self + MAPF_CHANGED) == 0 && g_s32(ctx, self + MAPF_IDLE) > 0x1B) r = 1;
            ctx->gpr[3] = r & 0xFFu;
            return;
        }
    }
    ctx->gpr[3] = (g_s32(ctx, self + MAPF_CHANGED) == 0) ? 1u : 0u;
}

/* =====================================================================================
 * 0x801DF48C  PSO3_TCMapFolder_AreAllPlayersIdleViaThunk  (17 instructions)
 * r3 = the folder. Result 1 when +0xEC differs from +0xF0, otherwise the opposite of 0x801DF3CC(this).
 * ===================================================================================== */
void port_TCMapFolder_AreAllPlayersIdleViaThunk(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    if (g_s32(ctx, self + MAPF_COMMITTED_TEAM_A) == g_s32(ctx, self + MAPF_TEAM_A)) {
        if (guest_call(ctx, PSO3_TCMapFolder_AreAllPlayersIdle_Thunk_801DF3CC, self) != 0) { ctx->gpr[3] = 0; return; }
    }
    ctx->gpr[3] = 1;
}

/* =====================================================================================
 * 0x801DF4D0  PSO3_TCMapFolder_GetSeatPlayerObj  (17 instructions)
 * r3 = the folder, r4 = the seat. A seat below 4 whose slot (+0xBC + 4 * seat) holds a non-negative id gives
 * the object for that id (0x801EC080); anything else gives 0.
 * ===================================================================================== */
void port_TCMapFolder_GetSeatPlayerObj(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const s32 seat = (s32)ctx->gpr[4];
    if (seat < 4) {
        const s32 id = g_s32(ctx, self + ((u32)seat << 2) + MAPF_COMMITTED_MASK);
        if (id >= 0) {
            ctx->gpr[3] = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, (u32)id, (u32)seat);
            return;
        }
    }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x801DF64C  PSO3_TCMapFolder_Render2  (42 instructions)
 * r3 = the folder. Unless the folder is hidden (+0xB0 nonzero) and when it is selectable (0x801DF6F4) it
 * sets bit 0x400 of its halfword +4 (0x800499F0), enters the 3D state (0x800FB938), calls virtual slot 0x18
 * (vtable at +0xC) of each of its 32 child objects (+0x1C ...), leaves the 3D state (0x800FB95C) and clears
 * the bit again (0x800499E0). 0x801E58C8 (an empty function) is called at the same places as in the original.
 * ===================================================================================== */
void port_TCMapFolder_Render2(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    if (g_s32(ctx, self + MAPF_COUNTDOWN) != 0) return;
    guest_call(ctx, PSO3_Stub_NoOp);
    if (guest_call(ctx, PSO3_TCMapFolder_IsSelectable_801DF6F4, self) != 0) {
        guest_call(ctx, PSO3_TObjEnemy_SetFlag400_800499F0, self);
        guest_call(ctx, PSO3_Fog_Disable_800FB938);
        for (u32 i = 0; i < 0x20; i++) {
            const u32 child = g_u32(ctx, self + MAPF_CHILDREN + 4 * i);
            if (child != 0) {
                vcall(ctx, child, VTOFF_FAMILY_C, 0x18);
                guest_call(ctx, PSO3_Stub_NoOp);
            }
        }
        guest_call(ctx, PSO3_Fog_Enable_800FB95C);
        guest_call(ctx, PSO3_TObjEnemy_ClearFlag400_800499E0, self);
    }
    guest_call(ctx, PSO3_Stub_NoOp);
}

/* =====================================================================================
 * 0x801DF6F4  PSO3_TCMapFolder_IsSelectable  (25 instructions)
 * r3 = the folder. 0 when hidden (+0xB0 nonzero); otherwise 1 when +0xB8 is negative or equals the value of
 * 0x8001DB4C, else 0.
 * ===================================================================================== */
void port_TCMapFolder_IsSelectable(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    if (g_s32(ctx, self + MAPF_COUNTDOWN) != 0) { ctx->gpr[3] = 0; return; }
    const s32 sel = g_s32(ctx, self + MAPF_SELECTED_ID);
    if (sel < 0) { ctx->gpr[3] = 1; return; }
    const u32 cur = guest_call(ctx, PSO3_Global_GetSignedHalf5da0, self);
    ctx->gpr[3] = ((u32)sel == cur) ? 1u : 0u;
}

/* =====================================================================================
 * 0x801DF7F0  PSO3_TCMapFolder_CallAllChildrenSlot4  (34 instructions)
 * r3 = the folder. When not hidden (+0xB0 == 0) and selectable (0x801DF6F4) it calls virtual slot 0x10
 * (vtable at +0xC) of each of the 32 child objects (+0x1C ...). 0x801E58C8 (empty) is called as in the
 * original.
 * ===================================================================================== */
void port_TCMapFolder_CallAllChildrenSlot4(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    if (g_s32(ctx, self + MAPF_COUNTDOWN) != 0) return;
    guest_call(ctx, PSO3_Stub_NoOp);
    if (guest_call(ctx, PSO3_TCMapFolder_IsSelectable_801DF6F4, self) != 0) {
        for (u32 i = 0; i < 0x20; i++) {
            const u32 child = g_u32(ctx, self + MAPF_CHILDREN + 4 * i);
            if (child != 0) {
                vcall(ctx, child, VTOFF_FAMILY_C, 0x10);
                guest_call(ctx, PSO3_Stub_NoOp);
            }
        }
    }
    guest_call(ctx, PSO3_Stub_NoOp);
}

/* =====================================================================================
 * 0x801DF910  PSO3_TCMapFolder_Render  (34 instructions)
 * Same as 0x801DF7F0 but calls virtual slot 0xC of each child.
 * ===================================================================================== */
void port_TCMapFolder_Render(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    if (g_s32(ctx, self + MAPF_COUNTDOWN) != 0) return;
    guest_call(ctx, PSO3_Stub_NoOp);
    if (guest_call(ctx, PSO3_TCMapFolder_IsSelectable_801DF6F4, self) != 0) {
        for (u32 i = 0; i < 0x20; i++) {
            const u32 child = g_u32(ctx, self + MAPF_CHILDREN + 4 * i);
            if (child != 0) {
                vcall(ctx, child, VTOFF_FAMILY_C, 0xC);
                guest_call(ctx, PSO3_Stub_NoOp);
            }
        }
    }
    guest_call(ctx, PSO3_Stub_NoOp);
}

/* =====================================================================================
 * 0x801E031C  PSO3_TCMapFolder_HasSettingsChanged  (46 instructions)
 * r3 = the folder. 1 when any setting differs from the confirmed copy: +0xEC vs +0xF0, +0xA0 vs +0xA4, the four
 * seat ids (+0xBC + 4i) vs their copies (+0xCC + 4i), the value at +0xE8 when it is 3 (+0xE4 must equal it),
 * and +0xDC vs +0xE0 when no seat has an id. Otherwise 0.
 * ===================================================================================== */
void port_TCMapFolder_HasSettingsChanged(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    u32 filled = 0;
    if (g_s32(ctx, self + MAPF_COMMITTED_TEAM_A) != g_s32(ctx, self + MAPF_TEAM_A) || g_s32(ctx, self + MAPF_COMMITTED_WAIT) != g_s32(ctx, self + MAPF_WAITING)) {
        ctx->gpr[3] = 1; return;
    }
    for (u32 i = 0; i < 4; i++) {
        const s32 id = g_s32(ctx, self + MAPF_COMMITTED_MASK + 4 * i);
        if (id >= 0) filled++;
        if (id != g_s32(ctx, self + MAPF_TEAM_MASK + 4 * i)) { ctx->gpr[3] = 1; return; }
    }
    const s32 mode = g_s32(ctx, self + MAPF_STATE);
    if (mode >= 0 && mode == 3 && g_s32(ctx, self + MAPF_COMMITTED_STATE) != mode) { ctx->gpr[3] = 1; return; }
    if (filled == 0 && g_s32(ctx, self + MAPF_TARGET) != g_s32(ctx, self + MAPF_COMMITTED_TARGET)) { ctx->gpr[3] = 1; return; }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x801E03D4  PSO3_TCMapFolder_AreAllPlayersIdle  (62 instructions)
 * r3 = the folder. Checks the ids at +0xE0, +0xDC and then, for each of four seats, +0xCC+4i and +0xBC+4i: an
 * id that is non-negative and resolves to an object (0x801EC080) must also pass 0x801E9E10(obj) or the
 * answer is 0. All pass: 1.
 * ===================================================================================== */
static int map_folder_id_idle(CPUState* ctx, s32 id)
{
    if (id >= 0) {
        const u32 obj = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, (u32)id);
        if (obj != 0 && guest_call(ctx, PSO3_PlayerState_IsIdleAtTarget, obj) == 0) return 0;
    }
    return 1;
}
void port_TCMapFolder_AreAllPlayersIdle(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    if (!map_folder_id_idle(ctx, g_s32(ctx, self + MAPF_TARGET))) { ctx->gpr[3] = 0; return; }
    if (!map_folder_id_idle(ctx, g_s32(ctx, self + MAPF_COMMITTED_TARGET))) { ctx->gpr[3] = 0; return; }
    for (u32 i = 0; i < 4; i++) {
        if (!map_folder_id_idle(ctx, g_s32(ctx, self + 4 * i + MAPF_TEAM_MASK))) { ctx->gpr[3] = 0; return; }
        if (!map_folder_id_idle(ctx, g_s32(ctx, self + 4 * i + MAPF_COMMITTED_MASK))) { ctx->gpr[3] = 0; return; }
    }
    ctx->gpr[3] = 1;
}

/* =====================================================================================
 * 0x801E0690  PSO3_TCMapFolder_ManageAfterDisp_Render  (8 instructions)
 * Forwards to 0x801DF080 (virtual slot 0x18 of every seat object).
 * ===================================================================================== */
void port_TCMapFolder_ManageAfterDisp_Render(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_TCMapFolder_ManageAfterDisp_CallVt18ForAll, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x801E06B0  PSO3_TCMapFolder_ManageAfterDisp_Render2  (8 instructions)
 * Forwards to 0x801DF02C (virtual slot 0x1C of every seat object).
 * ===================================================================================== */
void port_TCMapFolder_ManageAfterDisp_Render2(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_TCMapFolder_ManageAfterDisp_CallVt1CForAll, ctx->gpr[3]);
}

/* ActionCtx fields (named in readability round 3). */
enum {
    ACTCTX_ACTOR = 0x4,   /* s16 actor card handle */
    ACTCTX_TARGET = 0x62,   /* s16 target of the action */
};

/* =====================================================================================
 * 0x801E23B4  PSO3_ActionCtx_Copy  (33 instructions)
 * r3 = destination, r4 = source action context. Copies its 0x64 bytes: the halfword at +0, bytes +2 and +3,
 * halfwords +4 and +6, then the words +8..+0x4F and +0x50..+0x5F in 8-byte steps, and halfwords +0x60 and
 * +0x62.
 * ===================================================================================== */
void port_ActionCtx_Copy(CPUState* ctx)
{
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    g_w16(ctx, dst + 0x0, g_u16(ctx, src + 0x0));
    g_w8(ctx, dst + 0x2, g_u8(ctx, src + 0x2));
    g_w8(ctx, dst + 0x3, g_u8(ctx, src + 0x3));
    g_w16(ctx, dst + ACTCTX_ACTOR, g_u16(ctx, src + ACTCTX_ACTOR));
    g_w16(ctx, dst + 0x6, g_u16(ctx, src + 0x6));
    u32 s = src + 4, d = dst + 4;
    for (int i = 0; i < 9; i++) {
        const u32 a = g_u32(ctx, s + 4);
        s += 8;
        const u32 b = g_u32(ctx, s);
        g_w32(ctx, d + 4, a);
        d += 8;
        g_w32(ctx, d, b);
    }
    d = dst + ACTCTX_HIGHLIGHT_COUNT; s = src + ACTCTX_HIGHLIGHT_COUNT;
    for (int i = 0; i < 2; i++) {
        const u32 a = g_u32(ctx, s + 4);
        s += 8;
        const u32 b = g_u32(ctx, s);
        g_w32(ctx, d + 4, a);
        d += 8;
        g_w32(ctx, d, b);
    }
    g_w16(ctx, d + 4, g_u16(ctx, s + 4));
    g_w16(ctx, dst + ACTCTX_TARGET, g_u16(ctx, src + ACTCTX_TARGET));
}

/* =====================================================================================
 * 0x801E24FC  PSO3_CardReq_ExecAction_GetCardHighlightOrder  (29 instructions)
 * r3 = the action context, r4 = a card entry. Walks the signed count of halfword card ids at ctx+0x4C
 * (ids from ctx+0x3C); the first one equal to the halfword at card+8 gives the float (constant at r2-0x4808 +
 * its index), no match (or a count <= 0) gives the constant at r2-0x4804. Result in f1.
 * ===================================================================================== */
void port_CardReq_ExecAction_GetCardHighlightOrder(CPUState* ctx)
{
    const u32 act = ctx->gpr[3], card = ctx->gpr[4];
    const s32 n = g_s8(ctx, act + ACTCTX_HIGHLIGHT_COUNT);
    if (n > 0) {
        const s32 want = g_s16(ctx, card + CARDENT_ID);
        for (s32 i = 0; i < n; i++) {
            if (g_s16(ctx, act + ACTCTX_HIGHLIGHT_IDS + 2u * (u32)i) == want) {
                f_lfs(ctx, 2, CARDHL_F32_BASE);
                ctx->fpr[0] = lf_f64(((u64)0x43300000u << 32) | ((u32)i ^ 0x80000000u));
                ctx->fpr[1] = read_f64(ctx, 0x80410000u + 0x4A00u);
                f_subs(ctx, 0, 0, 1);
                f_adds(ctx, 1, 2, 0);
                return;
            }
        }
    }
    f_lfs(ctx, 1, CARDHL_F32_NONE);
}

/* CardReq_ExecAction fields (named in readability round 3). */
enum {
    EXEC_TEAM_MASK = 0x14,   /* u32 team mask of the action source */
    EXEC_CARD_LIST = 0x188,   /* s16[] card ids to flag in hand (mode 5) */
    EXEC_CARD_LIST_COUNT = 0x1D0,   /* s32 number of entries in EXEC_CARD_LIST */
    EXEC_TARGET_CARD = 0x32,   /* s16 second card id (REQUEST_CARD+2), -1 none */
};

/* =====================================================================================
 * 0x801E2710  PSO3_CardReq_ExecAction_RefreshHandFlags  (54 instructions)
 * r3 = the action object, r4 = an argument passed through. Gathers its parameters and hands them to
 * 0x801E27E8: r3 = +0x28 (mode), r4 = 0x801EB3BC(0x801DD2DC(...)), r5 = the signed halfword result of
 * 0x801DD2DC, r6 = +0x14 (or +0x6C of the object 0x801E5E20 returns when the mode is 3), r7 = +0x2C,
 * r8 = +0x1C, r9 = signed halfword +0x32, r10 = (0x801E5F88 result)+0x220 and on the stack: this+0x188,
 * +0x1D0, r4, the result of 0x801E5E54, this+0x34, and the result of the virtual slot 0x58 (vtable at +8).
 * Frame 0x40.
 * ===================================================================================== */
void port_CardReq_ExecAction_RefreshHandFlags(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x40);

    u32 r27 = g_u32(ctx, self + EXEC_TEAM_MASK);
    if (g_s32(ctx, self + REQUEST_KIND) == 3) {
        const u32 o = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self, arg);
        r27 = g_u32(ctx, o + 0x6C);
    }
    guest_call(ctx, PSO3_ActionList_FindActive, self, arg);
    const u32 r28 = vcall(ctx, self, 0x8, 0x58);
    const u32 r29 = guest_call(ctx, PSO3_ActionList_FindActive_Thunk, self);
    const u32 r30 = guest_call(ctx, PSO3_ActionList_FindActive, self);
    const u32 t = guest_call(ctx, PSO3_ActionList_FindActive, self);
    const u32 dd = guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, t);
    const u32 r31 = (u32)(s32)(int16_t)dd;
    const u32 r4 = guest_call(ctx, PSO3_Battle_GetRuleByte5, dd);

    g_w32(ctx, sp + 0x8, self + EXEC_CARD_LIST);
    g_w32(ctx, sp + 0xC, g_u32(ctx, self + EXEC_CARD_LIST_COUNT));
    g_w32(ctx, sp + 0x10, arg);
    g_w32(ctx, sp + 0x14, r29);
    g_w32(ctx, sp + 0x18, self + REQUEST_ACTION_CTX);
    g_w32(ctx, sp + 0x1C, r28);
    const u32 res = guest_call(ctx, PSO3_CardReq_ExecAction_UpdateHandCardFlags,
        g_u32(ctx, self + REQUEST_KIND), r4, r31, r27, g_u32(ctx, self + 0x2C), g_u32(ctx, self + TRAIL_VERTS),
        (u32)g_s16(ctx, self + EXEC_TARGET_CARD), r30 + 0x220u);
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = res;
}

/* =====================================================================================
 * 0x801E50A4  PSO3_ActionCtx_PrepareExec  (12 instructions)
 * r3 = the action context. Runs 0x801E50D4(this) and returns this.
 * ===================================================================================== */
void port_ActionCtx_PrepareExec(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_Record64_InitMinus1, self);
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x801E521C  PSO3_Battle_GetCameraFacingPreset  (69 instructions)
 * r3 = a seat/card reference, r4 = a camera table row (0..3, otherwise 0), r5 = the output record. Works out
 * which quarter of the circle the reference's facing angle (0x801E61C8 on the object 0x80158288(0x801E5F88))
 * is in: -0x2000..0x2000 gives 0, up to 0x6000 gives 1, down to -0x6000 gives 3, otherwise 2 (0 when
 * there is no object). It copies the row (0x28 bytes at 0x8046D488 + row * 0x28) to the output
 * (0x801E5330) and then overwrites words +0, +8 and +0xC with those of the row (quarter + row + 2) mod 4.
 * ===================================================================================== */
void port_Battle_GetCameraFacingPreset(CPUState* ctx)
{
    const u32 who = ctx->gpr[3];
    u32 row = ctx->gpr[4];
    const u32 out = ctx->gpr[5];
    u32 quarter = 0;

    u32 t = guest_call(ctx, PSO3_ActionList_FindActive, who);
    if (guest_call(ctx, PSO3_Obj_Get61A0_80158288, t) != 0) {
        t = guest_call(ctx, PSO3_ActionList_FindActive, who);
        t = guest_call(ctx, PSO3_Obj_Get61A0_80158288, t);
        const s32 ang = (s32)(int16_t)guest_call(ctx, PSO3_Object_Get67f8, t);
        if (ang > -0x2000 && ang <= 0x2000) quarter = 0;
        else if (ang > 0x2000 && ang <= 0x6000) quarter = 1;
        else if (ang < -0x2000 && ang > -0x6000) quarter = 3;
        else quarter = 2;
    }
    if ((s32)row < 0 || (s32)row >= 4) row = 0;
    const u32 tab = 0x80470000u - 0x2B78u;
    guest_call(ctx, PSO3_Struct28_CopyWords, out, tab + row * CAMPRESET_ROW_SIZE);

    const u32 idx = quarter + (row + 2u);
    const u32 hi = (idx << 30) & 0xC0000000u;                    /* rlwinm r0,idx,30,0,1 */
    const u32 sign = (idx >> 31) & 1u;                           /* rlwinm r4,idx,1,31,31 */
    u32 m = hi - sign;
    m = (m << 2) | (m >> 30);
    m += sign;
    const u32 src = tab + m * CAMPRESET_ROW_SIZE;
    g_w32(ctx, out + 0x0, g_u32(ctx, src + 0x0));
    g_w32(ctx, out + 0x8, g_u32(ctx, src + 0x8));
    g_w32(ctx, out + 0xC, g_u32(ctx, src + 0xC));
}
