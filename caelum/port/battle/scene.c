/* battle1.c - battle port batch 1: small scene / object / UI helpers that sit around the battle code:
 * stub thunks, effect-object destructors and expiry checks, NPC reaction helpers, the field-scene frame tick
 * and its scene-pass helpers (map sections, draw pass mode, Sora scene render / update), the time-to-seconds
 * converter, the scripted-value skipper, the scroll tween, the scaled line strip / coloured quad UI drawers and
 * the path projectile (follow path and steer, draw, render).
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All callees go
 * through guest_call (ported or not). Registers an original sets up before a call (r3..r10, f1..f8) are set
 * here too; the callee-saved registers r29..r31 are never touched (the port wrapper writes their frame words),
 * the callee-saved FPRs a port does change are saved to the frame and put back exactly as the epilogue does.
 *
 * Host-side effects: several of these draw (GX / Ninja calls) or delete objects. Not rewindable by a fuzzer. */

#include "port.h"
#include "leafops.h"

void port_Stub_Return0_Thunk(CPUState* ctx);
void port_TExpireEffectB_Dtor(CPUState* ctx);
void port_TExpireEffectC_CheckExpire(CPUState* ctx);
void port_TObjFieldBase_CopyPosTo(CPUState* ctx);
void port_Quicksort_FloatKeyed8_Thunk2(CPUState* ctx);
void port_TObjNpcBase_ResetReaction(CPUState* ctx);
void port_TObjNpcBase_UpdateTarget(CPUState* ctx);
void port_Obj_GetIdForScene(CPUState* ctx);
void port_FieldScene_FrameTick(CPUState* ctx);
void port_TObjPlayer_IsSubScene0F(CPUState* ctx);
void port_TObjPlayer_IsChallengeOrBattleRules(CPUState* ctx);
void port_TObjFieldBase_NotifyAllPlayerSlots(CPUState* ctx);
void port_TObjPlayer_DoAction(CPUState* ctx);
void port_Item_BuildRecordIfClassMatchA(CPUState* ctx);
void port_Time_ToSecondsSince2000(CPUState* ctx);
void port_TScene_CallUpdateMemberThunk(CPUState* ctx);
void port_TScene_DrawMapSections(CPUState* ctx);
void port_TScene_GetDrawPassMode(CPUState* ctx);
void port_TScene_Update(CPUState* ctx);
void port_TSceneSora_Render(CPUState* ctx);
void port_TSceneSora_Update(CPUState* ctx);
void port_Stub_Return0_Thunk5(CPUState* ctx);
void port_ScriptStream_SkipValueAlt(CPUState* ctx);
void port_ScrollTween_Update(CPUState* ctx);
void port_Ui_DrawScaledLineStrip(CPUState* ctx);
void port_TGaugeBar_ClipAndScaleRect(CPUState* ctx);
void port_Ui_DrawColoredScaledQuad(CPUState* ctx);
void port_TPathProjectileA_FollowPathAndSteer(CPUState* ctx);
void port_TPathProjectileA_Draw(CPUState* ctx);
void port_TPathProjectileA_Render(CPUState* ctx);

/* the virtual function at byte `slot` of the vtable (pointer at +0x18) of `obj` */
#define VF18(obj, slot) g_u32(ctx, g_u32(ctx, (obj) + OBJ_VTABLE) + (slot))

/* ---- field offsets / stack slots / constants (names only; every value is the one the original uses) ---- */
enum {
    /* every game object */
    OBJ_VTABLE          = 0x18,    /* vtable pointer */
    OBJ_POSITION        = 0x38,    /* float[3] position (TObjFieldBase) */
    /* TExpireEffectC */
    EXPIRE_TIMER        = 0x58,    /* f32 timer */
    EXPIRE_VEC          = 0x3C,    /* vector handed to the length helper */
    /* path model (PROJ_MODEL) and the global path record at r13-0x4D90 */
    PATHMODEL_NODES     = 0x2C,    /* first node of the node list */
    PATHNODE_NEXT       = 0x30,
    PATHPARAM_STEP      = 0xC,     /* f32 step added to the path position */
    PATHPARAM_TURN      = 0x10,    /* angle step limit */
    /* TObjNpcBase */
    NPC_TARGET_PLAYER   = 0x2A8,   /* word: the TObjPlayer the NPC is looking at (0 = none) */
    NPC_REACTION_STATE  = 0x326,   /* s16: reaction state (0, 3, 4 = leave alone; 5 = no target update) */
    NPC_REACTION_EXTRA  = 0x328,   /* s16: second reaction halfword, cleared with the state */
    NPC_TARGET_SLOT     = 0x338,   /* u16: player slot of the target (0xFFFF = none) */
    NPC_VIEW_PARAM_PTR  = 0x350,   /* pointer to the float used as the view parameter (f1) */
    /* player table: player + PLAYER_SLOT_TABLE -> array of 0x124-byte slot records (first at +0x5C) */
    PLAYER_SLOT_TABLE   = 0x424,
    PLAYER_SLOT_EXTRA   = 0x510,   /* extra block passed to the lock-on target search */
    SLOTREC_SIZE        = 0x124,
    SLOTREC_FIRST       = 0x5C,
    SLOTREC_ITEMS       = 0x40,    /* embedded item list (count / item getters) */
    /* calendar record read by Time_ToSecondsSince2000 */
    CALTIME_MONTH       = 2,       /* u8 1..12 */
    CALTIME_DAY         = 3,       /* u8 */
    CALTIME_HOUR        = 4,       /* u8 */
    CALTIME_MINUTE      = 5,       /* u8 */
    CALTIME_SECOND      = 6,       /* u8 */
    /* map record (G_GAME_ANIM_SCRIPT_MGR) and its sections */
    MAP_SECTION_COUNT   = 8,       /* s16 */
    MAP_SECTIONS        = 0x10,    /* pointer to the section records */
    MAP_TEXTURE         = 0x14,    /* texture list (0 = none) */
    MAPSEC_SIZE         = 0x34,    /* bytes per section record */
    MAPSEC_POS          = 4,       /* float[3] translation */
    MAPSEC_ROT          = 0x10,    /* rotation record for Nj_RotateXYZ */
    MAPSEC_FLAGS        = 0x30,
    MAPSEC_FLAG_DRAW    = 0x10000,   /* section is drawn at all */
    MAPSEC_FLAG_BY_SCENE = 0x80000,  /* drawn without moving; pass mode depends on the sub-scene */
    MAPSEC_FLAG_PASS1   = 0x100000,  /* moved, then drawn with pass 1 */
    /* TSceneSora (sky) */
    SORA_YAW            = 0x60,    /* s32 Y rotation */
    SORA_MODEL          = 0x90,
    SORA_MOTION         = 0x94,    /* animation record (0 = none); +4 = frame count */
    SORA_ANIM_SPEED     = 0x9C,    /* f32 */
    SORA_ANIM_FRAME     = 0xA0,    /* f32 */
    SORA_STK_MAGIC      = 8,       /* int-to-float magic word pair (0x43300000, n - 1) */
    SORA_STK_MAGIC_LO   = 0xC,
    /* scroll tween */
    TWEEN_OWNER         = 0x00,    /* pointer handed to the step helper */
    TWEEN_RESULT        = 0x64,    /* s32 clamped to 0..0x3FFF */
    TWEEN_BASE_A        = 0x6C,
    TWEEN_BASE_B        = 0x70,
    TWEEN_OFFSET        = 0x78,    /* current offset */
    TWEEN_TARGET_OFFSET = 0x7C,
    TWEEN_TIME_LEFT     = 0x80,    /* s32 total; 0x88888888 = unset */
    TWEEN_ELAPSED       = 0x84,
    TWEEN_RESULT_BIAS   = 0x2000,
    TWEEN_RESULT_MAX    = 0x3FFF,
    /* TPathProjectileA */
    PROJ_POS            = 0x38,    /* float[3] */
    PROJ_YAW            = 0x60,
    PROJ_ACTIVE_NODE    = 0x84,    /* index of the path model node that stays visible */
    PROJ_MODEL          = 0x98,    /* path model object */
    PROJ_MOTION         = 0x9C,    /* path motion */
    PROJ_PATH_POS       = 0xA0,    /* f32 position along the path */
    PROJ_PATH_POINT     = 0xA4,    /* float[3] sampled point */
    PROJ_STEER_YAW      = 0xB0,
    PROJ_STEER_PITCH    = 0xB4,
    PROJ_BANK           = 0xB8,
    PROJ_BANK_RATE      = 0xBC,
    PROJ_STK_DIR_YAW    = 8,       /* second angle from Vec3_ToAngles */
    PROJ_STK_DIR_PITCH  = 0xC,     /* first angle from Vec3_ToAngles, later the yaw target */
    PROJ_STK_DIR        = 0x10,    /* direction vector C = B - A */
    PROJ_STK_SAMPLE_B   = 0x1C,    /* path sample at position + step */
    PROJ_STK_SAMPLE_B_Z = 0x24,
    PROJ_STK_SAMPLE_A   = 0x28,    /* path sample at the current position */
    PROJ_STK_SAMPLE_A_Z = 0x30,
    PROJ_STK_CTIWZ      = 0x38,
    PROJ_STEER_DEADZONE = 0x30,    /* angle difference below which the bank eases back */
    PROJ_BANK_RATE_STEP = 0x40,
    PROJ_BANK_RATE_MAX  = 0x200,
    PROJ_BANK_MAX       = 0x2000,
    PROJ_BANK_EASE      = 0x100,
};

/* ---- callees ---- */
static const u32 K_Scene_GetCurrentSub = PSO3_Scene_GetCurrentSub_8011BAB0;
static const u32 K_Scene_GetCurrent    = PSO3_Scene_GetCurrent_8000E9C8;
static const u32 K_Nj_PushMatrix       = PSO3_Nj_PushMatrix_803881B4;
static const u32 K_Nj_PopMatrix        = PSO3_Nj_PopMatrix_80388200;
static const u32 K_Nj_Translate        = PSO3_Nj_Translate_80388288;
static const u32 K_Nj_RotateY          = PSO3_Nj_RotateY_80387898;
static const u32 K_Nj_RotateZ          = PSO3_Nj_RotateZ_80387920;
static const u32 K_Nj_DrawObject       = PSO3_Nj_DrawObject_80389B50;
static const u32 K_Nj_SetTexture       = PSO3_Nj_SetTexList_80388E20;
static const u32 K_TObjPlayer_GetBySlot = PSO3_TObjPlayer_GetBySlot_800D7910;
static const u32 K_VecCopy             = PSO3_Vec3_Copy_8000EF4C;   /* 3-float copy */
static const u32 K_Delete              = PSO3_UIObject_MarkForDelete_80017B74;   /* mark an object for deletion */

/* ---- single-precision register helpers, the recompiler's own semantics ---- */
static void f_lfs(CPUState* ctx, u32 d, u32 addr) { ctx->fpr[d] = (f64)g_f32(ctx, addr); ctx->ps1[d] = ctx->fpr[d]; }
static void f_c(CPUState* ctx, u32 d, s32 r2off) { f_lfs(ctx, d, CONST_POOL(r2off)); }
static void f_adds(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] + ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_subs(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] - ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_muls(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] * ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_divs(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] / ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_stfs(CPUState* ctx, u32 r, u32 addr) {
    union { f32 f; u32 u; } x; x.f = (f32)ctx->fpr[r]; g_w32(ctx, addr, x.u);
}
static f64 read_f64(CPUState* ctx, u32 a) { return lf_f64(((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4)); }
/* stfd of f<r> to the guest stack word pair at `at` */
static void f_stfd(CPUState* ctx, u32 r, u32 at) {
    const u64 bits = lf_f64bits(ctx->fpr[r]);
    g_w32(ctx, at, (u32)(bits >> 32));
    g_w32(ctx, at + 4, (u32)bits);
}
/* fctiwz f0,f0 followed by stfd f0,at(sp): the converted word (low half of the stored double) */
static u32 f_ctiwz_store(CPUState* ctx, u32 at) {
    lf_fctiw(ctx, 0, 0, 1);
    f_stfd(ctx, 0, at);
    return g_u32(ctx, at + 4);
}
/* the epilogue's psq_l / lfd of a callee-saved FPR: ps0 comes back exact, ps1 through a single */
static void f_restore(CPUState* ctx, u32 r, f64 ps0, f64 ps1) { ctx->fpr[r] = ps0; ctx->ps1[r] = (f64)(f32)ps1; }

/* =====================================================================================
 * 0x800315F8  PSO3_Stub_Return0_Thunk  (17 instructions)
 * Asks 0x800C64F0(). If that says no (0) it runs 0x8038AFAC(0) and 0x8038AF98(0) and clears bit 12
 * (0x00080000) of the word at r13-0x3194. The result is whatever the last callee returned.
 * ===================================================================================== */
void port_Stub_Return0_Thunk(CPUState* ctx)
{
    u32 r = guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0);
    if (r == 0) {
        guest_call(ctx, 0x8038AFACu, 0u);
        r = guest_call(ctx, 0x8038AF98u, 0u);
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) & ~0x00080000u);
    }
    ctx->gpr[3] = r;
}

/* =====================================================================================
 * 0x80039F6C  PSO3_TExpireEffectB_Dtor  (22 instructions)
 * r3 = this, r4 = delete flag. For a non-null object: puts the class vtable (0x80436AD0) at +0x18, runs the
 * base destructor 0x80033D28(this, 0) and, when the flag (signed halfword) is positive, frees the memory
 * (0x80033EC4). Returns this.
 * ===================================================================================== */
void port_TExpireEffectB_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 flag = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_GAME_PARTICLE_ALT_VTABLE);
        guest_call(ctx, PSO3_TBillboardSprite_Dtor, self, 0u);
        if ((s32)(s16)flag > 0) guest_call(ctx, PSO3_TBillboardSprite_OperatorDelete, self);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x8003A8D8  PSO3_TExpireEffectC_CheckExpire  (22 instructions)
 * r3 = the effect. Reads the float timer at +0x58 (f1). If it is already >= the limit (r2-0x79D8) the effect is
 * deleted (0x80017B74). Otherwise 0x80387384(effect + 0x3C) runs (with f1 = the timer) and the effect is
 * deleted only if f1 then equals the constant r2-0x79D4 exactly.
 * ===================================================================================== */
void port_TExpireEffectC_CheckExpire(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    f_c(ctx, 0, -0x79D8);
    f_lfs(ctx, 1, self + EXPIRE_TIMER);
    if (!(ctx->fpr[1] >= ctx->fpr[0])) {
        guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, self + EXPIRE_VEC);
        f_c(ctx, 0, -0x79D4);
        if (!(ctx->fpr[0] == ctx->fpr[1])) return;
    }
    guest_call(ctx, K_Delete, self);
}

/* =====================================================================================
 * 0x8003CEBC  PSO3_TObjFieldBase_CopyPosTo  (9 instructions)
 * r3 = the object, r4 = the destination. Calls the 3-float copy 0x8000EF4C(object + 0x38, r4); returns its result.
 * ===================================================================================== */
void port_TObjFieldBase_CopyPosTo(CPUState* ctx)
{
    const u32 obj = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, K_VecCopy, obj + OBJ_POSITION);   /* r4 stays the caller's destination */
}

/* =====================================================================================
 * 0x8009C76C  PSO3_Quicksort_FloatKeyed8_Thunk2  (27 instructions)
 * r3 = a table, r4 = an index. The entry is at r3 + index * 0x124 + 0x5C. When 0x8009BBF4(entry) says yes it
 * asks 0x8009B810(entry + 0x40) for a count n and 0x8009B7FC(entry + 0x40, 0) for the first item, then runs
 * 0x8009BA20(entry, first, 0, n - 1) (the sort). Returns the last result.
 * ===================================================================================== */
void port_Quicksort_FloatKeyed8_Thunk2(CPUState* ctx)
{
    const u32 entry = ctx->gpr[3] + ctx->gpr[4] * SLOTREC_SIZE + SLOTREC_FIRST;
    u32 r = guest_call(ctx, PSO3_Record_TestNotBit2_Thunk, entry);
    if (r != 0) {
        const u32 n = guest_call(ctx, PSO3_Object_Get0WordI, entry + SLOTREC_ITEMS);
        const u32 first = guest_call(ctx, PSO3_Object_GetAt8B, entry + SLOTREC_ITEMS, 0u);
        r = guest_call(ctx, PSO3_Quicksort_FloatKeyed8_Thunk, entry, first, 0u, n - 1u);
    }
    ctx->gpr[3] = r;
}

/* =====================================================================================
 * 0x800A6878  PSO3_TObjNpcBase_ResetReaction  (24 instructions)
 * r3 = the NPC. The reaction state is the signed halfword at +0x326. States 0, 3 and 4 leave it alone; any other
 * value clears the halfwords at +0x326 and +0x328 and calls the object's virtual method +0x14C (vtable at +0x18)
 * with (npc, 0).
 * ===================================================================================== */
void port_TObjNpcBase_ResetReaction(CPUState* ctx)
{
    const u32 npc = ctx->gpr[3];
    const s32 st = g_s16(ctx, npc + NPC_REACTION_STATE);
    if (st == 0 || st == 3 || st == 4) return;
    /* any other state: clear it and tell the NPC (virtual method +0x14C) */
    g_w16(ctx, npc + NPC_REACTION_STATE, 0);
    g_w16(ctx, npc + NPC_REACTION_EXTRA, 0);
    const u32 fn = VF18(npc, 0x14C);
    ctx->gpr[12] = fn;
    ctx->gpr[3] = guest_call(ctx, fn, npc, 0u);
}

/* =====================================================================================
 * 0x800A68D8  PSO3_TObjNpcBase_UpdateTarget  (34 instructions)
 * r3 = the NPC. Unless the reaction state (halfword +0x326) is 5, asks the virtual method +0x4C (npc, 0x1E); when
 * that answers nonzero it runs 0x800106CC(npc, 0, p) with f1 = the float at p = [npc + 0x350] and stores the
 * result as a halfword at +0x338. If that halfword is not 0xFFFF the word at +0x2A8 becomes the TObjPlayer of that
 * slot (0x800D7910), otherwise 0.
 * ===================================================================================== */
void port_TObjNpcBase_UpdateTarget(CPUState* ctx)
{
    const u32 npc = ctx->gpr[3];
    if (g_s16(ctx, npc + NPC_REACTION_STATE) == 5) return;
    const u32 fn = VF18(npc, 0x4C);
    ctx->gpr[12] = fn;
    if (guest_call(ctx, fn, npc, 0x1Eu) == 0) return;

    /* find the nearest player in view and remember its slot */
    const u32 p = g_u32(ctx, npc + NPC_VIEW_PARAM_PTR);
    f_lfs(ctx, 1, p);
    const u32 r = guest_call(ctx, PSO3_TObjEnemyBase_FindNearestPlayerInView, npc, 0u, p);
    g_w16(ctx, npc + NPC_TARGET_SLOT, r);
    /* resolve the slot to a player object (or none) */
    const u32 slot = g_u16(ctx, npc + NPC_TARGET_SLOT);
    if (slot != 0xFFFFu) {
        const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
        g_w32(ctx, npc + NPC_TARGET_PLAYER, player);
    } else {
        g_w32(ctx, npc + NPC_TARGET_PLAYER, 0);
    }
}

/* scene objects with two ids (port_Obj_GetIdForScene) */
enum {
    SCENEOBJ_RANGE      = 0x1C,    /* u16: ids from 0x1000 up always use the default id */
    SCENEOBJ_ID_DEFAULT = 0x28,    /* s16: the id in most sub-scenes */
    SCENEOBJ_ID_ALT     = 0x2E,    /* s16: the id in sub-scenes 1, 2, 0xC, 0x20 (or when the thunk-6 check says so) */
    SCENEOBJ_RANGE_ALWAYS_DEFAULT = 0x1000,
    SUBSCENE_NONE       = 0,
    SUBSCENE_0C         = 0xC,
    SUBSCENE_12         = 0x12,
    SUBSCENE_20         = 0x20,
};

/* =====================================================================================
 * 0x800C5A0C  PSO3_Obj_GetIdForScene  (38 instructions)
 * r3 = an object with two signed halfword ids (+0x28 and +0x2E) and a halfword at +0x1C. Returns 0 when there is
 * no current sub-scene or it is 0x12. If +0x1C is >= 0x1000 the id is +0x28. Otherwise, for sub-scenes 1 and 2,
 * or when 0x8011B964(scene) is nonzero, or for sub-scenes 0xC and 0x20, it is +0x2E; else +0x28.
 * ===================================================================================== */
void port_Obj_GetIdForScene(CPUState* ctx)
{
    const u32 obj = ctx->gpr[3];
    /* no id outside a sub-scene, or in sub-scene 0x12 */
    const u32 sub = guest_call(ctx, K_Scene_GetCurrentSub);
    if (sub == SUBSCENE_NONE || guest_call(ctx, K_Scene_GetCurrentSub) == SUBSCENE_12) {
        ctx->gpr[3] = 0;
        return;
    }
    /* high ids: always the default id */
    if (g_u16(ctx, obj + SCENEOBJ_RANGE) >= (u32)SCENEOBJ_RANGE_ALWAYS_DEFAULT) {
        ctx->gpr[3] = (u32)g_s16(ctx, obj + SCENEOBJ_ID_DEFAULT);
        return;
    }
    /* otherwise the alternate id in sub-scenes 1, 2, 0xC, 0x20 (or when the thunk-6 check answers nonzero) */
    const u32 scene = guest_call(ctx, K_Scene_GetCurrentSub);
    if ((scene - 1u) <= 1u || guest_call(ctx, PSO3_Scene_GetCurrentSub_Thunk6, scene) != 0 || scene == SUBSCENE_0C || scene == SUBSCENE_20)
        ctx->gpr[3] = (u32)g_s16(ctx, obj + SCENEOBJ_ID_ALT);
    else
        ctx->gpr[3] = (u32)g_s16(ctx, obj + SCENEOBJ_ID_DEFAULT);
}

/* r13-relative globals used by the field scene tick (all zero-initialised data) */
enum {
    SD_DEMO_RUNNING      = -0x596C,   /* s32: nonzero while a demo runs (skips the memory-card poll) */
    SD_CARD_POLL_COUNT   = -0x55E4,   /* s32: frames the card probe has said "not ready" in a row */
    SD_CARD_LOBBY_FLAG   = -0x55F0,   /* s16: 1 = enter the card lobby */
    SD_DISC_ERROR_FLAG   = -0x5984,   /* s32: 1 = leave through the disc error exit */
    CARD_POLL_LIMIT      = 0xC,       /* the count above which the net is disconnected */
};

/* =====================================================================================
 * 0x800C7F38  PSO3_FieldScene_FrameTick  (86 instructions)
 * The per-frame update of the field scene: runs a fixed list of subsystem updates (0x8038B558, 0x800C97E8,
 * 0x800C9790, five calls on the list at 0x804AA294, 0x8004DBB0, 0x80130860, 0x8011A13C, 0x801BE3E0, 0x8002B534).
 * While no demo is running (r13-0x596C == 0) and the current player's slot has a valid entry
 * (0x800FA3C8 != -1) it either clears the counter at r13-0x55E4 (0x800FA6B0 says yes) or counts it up and,
 * once it passes 12, runs 0x80091FF0. Then 0x800C8384 and three optional pairs (if 0x8000EA14 / 0x8000EA5C /
 * 0x8000EA34 answer nonzero: 0x800C7998+0x8000EA28, 0x800C7B50+0x8000EA70, 0x800C77FC+0x8000EA50), 0x800C75B4
 * when r13-0x55F0 == 1, 0x800C7384 when 0x800C96DC answers a nonzero signed byte or r13-0x5984 == 1, and
 * finally 0x80098958 + 0x8000EA98(0) if 0x8004D418 says so, and 0x800FC81C.
 * ===================================================================================== */
void port_FieldScene_FrameTick(CPUState* ctx)
{
    /* fixed subsystem updates: viewport, pad, input, the object list passes, file server, sound, card, snapshot */
    guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);
    guest_call(ctx, PSO3_Pad_Update_800C97E8);
    guest_call(ctx, PSO3_Input_UpdateFrame_800C9790);
    const u32 list = G_GAME_SPECIALCAM_OBJ;
    guest_call(ctx, PSO3_ObjList_PreUpdate_Stub_80133498, list);
    guest_call(ctx, PSO3_Task_UpdateWithLayerMask_80133E70, list);
    guest_call(ctx, PSO3_TMainTask_Render2_80133F28, list);
    guest_call(ctx, PSO3_ObjList_Draw_80133834, list);
    guest_call(ctx, PSO3_ObjList_Present_80133440, list);
    guest_call(ctx, PSO3_FileServer_AsyncReadUpdate_8004DBB0);
    guest_call(ctx, PSO3_Sound_FrameUpdate_80130860);
    guest_call(ctx, PSO3_MemCard_OpStateMachine_8011A13C);
    guest_call(ctx, PSO3_Stub_Nop_AV_801BE3E0);
    guest_call(ctx, PSO3_Snapshot_CaptureAndSave_8002B534);

    /* no demo running: poll the memory card slot; count the not-ready frames and drop the net link after 12 */
    if (g_s32(ctx, SMALL_DATA(SD_DEMO_RUNNING)) == 0) {
        u32 r = guest_call(ctx, PSO3_GetGlobalByte5E38);
        r = guest_call(ctx, PSO3_MemCard_FinishAndClose, (u32)(s32)(int8_t)r);
        if ((s32)r != -1) {
            r = guest_call(ctx, PSO3_GetGlobalByte5E38);
            r = guest_call(ctx, PSO3_MemCard_Probe, (u32)(s32)(int8_t)r);
            if (r != 0) {
                g_w32(ctx, SMALL_DATA(SD_CARD_POLL_COUNT), 0);
            } else {
                const u32 old = g_u32(ctx, SMALL_DATA(SD_CARD_POLL_COUNT));
                const u32 nxt = old + 1u;
                g_w32(ctx, SMALL_DATA(SD_CARD_POLL_COUNT), nxt);
                if ((s32)nxt > CARD_POLL_LIMIT) guest_call(ctx, PSO3_Net_DisconnectIfConnected, old);
            }
        }
    }
    /* pending scene reloads: quest field, field, lobby */
    guest_call(ctx, PSO3_Stub_Nop_DV);
    if (guest_call(ctx, PSO3_PendingReload_GetA_8000EA14) != 0) {
        guest_call(ctx, PSO3_Scene_EnterQuestFieldBlocking);
        guest_call(ctx, PSO3_PendingReload_ClearA_8000EA28);
    }
    if (guest_call(ctx, PSO3_PendingReload_GetB_8000EA5C) != 0) {
        guest_call(ctx, PSO3_Scene_ReloadFieldBlocking);
        guest_call(ctx, PSO3_PendingReload_ClearB_8000EA70);
    }
    if (guest_call(ctx, PSO3_PendingReload_IsC) != 0) {
        guest_call(ctx, PSO3_Scene_ReloadLobbyBlocking);
        guest_call(ctx, PSO3_PendingReload_ClearC);
    }
    if (g_s16(ctx, SMALL_DATA(SD_CARD_LOBBY_FLAG)) == 1) guest_call(ctx, PSO3_Scene_EnterCardLobbyBlocking);
    /* disc error (signed byte from the poll) or the exit flag: leave the field scene */
    const u32 k = guest_call(ctx, PSO3_Disc_PollError_800C96DC);
    if ((int8_t)k != 0 || g_s32(ctx, SMALL_DATA(SD_DISC_ERROR_FLAG)) == 1) guest_call(ctx, PSO3_FieldScene_HandleDiscErrorExit);
    /* loader ready: disconnect and request scene 0 */
    if (guest_call(ctx, PSO3_Loader_WaitIdleThenIsReady_8004D418) != 0) {
        guest_call(ctx, PSO3_Net_Snd05_Disconnect_Thunk);
        guest_call(ctx, PSO3_Scene_Request_8000EA98, 0u);
    }
    guest_call(ctx, PSO3_Frame_End_800FC81C);
}

/* =====================================================================================
 * 0x800CBFEC  PSO3_TObjPlayer_IsSubScene0F  (11 instructions)
 * Returns 1 when the current sub-scene (0x8011BAB0) is 0xF, else 0.
 * ===================================================================================== */
void port_TObjPlayer_IsSubScene0F(CPUState* ctx)
{
    ctx->gpr[3] = (guest_call(ctx, K_Scene_GetCurrentSub) == 0xFu) ? 1u : 0u;
}

/* =====================================================================================
 * 0x800CCEB4  PSO3_TObjPlayer_IsChallengeOrBattleRules  (19 instructions)
 * Returns 1 when 0x8001216C() == 1 and the signed byte returned by 0x800CCF00() is 1, else 0.
 * ===================================================================================== */
void port_TObjPlayer_IsChallengeOrBattleRules(CPUState* ctx)
{
    u32 res = 0;
    if (guest_call(ctx, PSO3_Global_Get55c4) == 1) {
        const u32 r = guest_call(ctx, PSO3_TObjPlayer_GetRulesMode);
        if ((int8_t)r == 1) res = 1;
    }
    ctx->gpr[3] = res & 0xFFu;
}

/* =====================================================================================
 * 0x800D1380  PSO3_TObjFieldBase_NotifyAllPlayerSlots  (44 instructions)
 * r3 = a message/event object (nothing happens when it is 0). Walks the four player objects of the table at
 * 0x804A2D78; for each one that exists and has a slot array at +0x424 it walks the four 0x124-byte slot records
 * (array + i * 0x124 + 0x5C) and, for every record that 0x8009BBF4 accepts, calls
 * 0x8009B454(record, message, player, [player+0x424] + 0x510).
 * ===================================================================================== */
void port_TObjFieldBase_NotifyAllPlayerSlots(CPUState* ctx)
{
    const u32 msg = ctx->gpr[3];
    if (msg == 0) return;
    for (u32 i = 0; i < 4; i++) {
        const u32 player = g_u32(ctx, G_OBJPLY_BY_ID_TABLE + 4 * i);
        if (player == 0) continue;
        if (g_u32(ctx, player + PLAYER_SLOT_TABLE) == 0) continue;
        for (u32 j = 0; j < 4; j++) {
            const u32 rec = g_u32(ctx, player + PLAYER_SLOT_TABLE) + j * SLOTREC_SIZE + SLOTREC_FIRST;
            if (guest_call(ctx, PSO3_Record_TestNotBit2_Thunk, rec) != 0)
                guest_call(ctx, PSO3_LockOnCursor_FindTarget, rec, msg, player, g_u32(ctx, player + PLAYER_SLOT_TABLE) + PLAYER_SLOT_EXTRA);
        }
    }
}

/* =====================================================================================
 * 0x800E9558  PSO3_TObjPlayer_DoAction  (84 instructions)
 * r3 = the player, r4 = the action number (signed halfword), r5 = the action's argument. A switch on the action
 * (0..24, jump table 0x80450F04): each used action calls its own handler with (player, argument). The handler
 * addresses, indexed by action: 1 0x800E94DC, 2 0x800E8CA4, 3 0x800E8404, 4 0x800E8348, 5 0x800E7C10,
 * 6 0x800E65EC, 7 0x800E6148, 8 0x800E5CCC, 9 0x800E4BDC, 10 0x800E3944, 11 0x800E31C8, 12 0x800E34F0,
 * 13 0x800E2F7C, 14 0x800E2AA0, 15 0x800E23F8, 16 0x800E131C, 18 0x800E17EC, 19 0x800E0DA8, 20 0x800E0848,
 * 21 0x800E024C, 22 0x800DFF3C, 23 0x800DFB28, 24 0x800DEC94. Actions 0, 17 and anything outside 0..24 do nothing.
 * ===================================================================================== */
void port_TObjPlayer_DoAction(CPUState* ctx)
{
    static const u32 handler[25] = {
        0,          PSO3_TObjPlayer_Action01_Idle, PSO3_TObjPlayer_Action02_Walk, PSO3_TObjPlayer_Action03_Act03, PSO3_TObjPlayer_Action04_Run, PSO3_TObjPlayer_Action05_Attack1, PSO3_TObjPlayer_Action06_Attack2, PSO3_TObjPlayer_Action07_Attack3,
        PSO3_TObjPlayer_Action08_CastTech, PSO3_TObjPlayer_Action09_PhotonBlast, PSO3_TObjPlayer_Action0A_TakeDamage, PSO3_TObjPlayer_Action0B_Act0B, PSO3_TObjPlayer_Action0C_Act0C, PSO3_TObjPlayer_Action0D_KnockbackA, PSO3_TObjPlayer_Action0E_KnockbackB, PSO3_TObjPlayer_Action0F_Die,
        PSO3_TObjPlayer_Action10_AnimState, 0,          PSO3_TObjPlayer_Action12_Revived, PSO3_TObjPlayer_Action13_Act13, PSO3_TObjPlayer_Action14_Act14, PSO3_TObjPlayer_Action15_Act15, PSO3_TObjPlayer_Action16_Act16, PSO3_TObjPlayer_Action17_LobbyAction,
        PSO3_TObjPlayer_Action18_PhotonChair,
    };
    const u32 player = ctx->gpr[3];
    const u32 action = (u32)(s32)(int16_t)ctx->gpr[4];
    const u32 arg = ctx->gpr[5];
    if (action > 0x18u) return;
    if (handler[action] == 0) return;
    ctx->gpr[3] = guest_call(ctx, handler[action], player, arg, arg);   /* r4 = r5, r5 unchanged */
}

enum {
    ITEMNODE_FIRST_CHILD  = 0x14,   /* tree node: first child */
    ITEMNODE_NEXT_SIBLING = 0x0C,   /* tree node: next sibling */
    ITEMSTK_RECORD        = 8,      /* sp: the item record built for the comparison */
    SD_ITEM_CLASS         = -0x5580,  /* word: the class value to look for */
};

/* =====================================================================================
 * 0x800EBCCC  PSO3_Item_BuildRecordIfClassMatchA  (37 instructions)
 * r3 = a tree node (first child at +0x14, next sibling at +0x0C). Walks the children: for a child that passes
 * 0x800EADFC and whose 0x800EBDF4 gives a record, the record is built into a local (0x8005D5B4(record, sp+8))
 * and compared with the class value at r13-0x5580 (0x8005FEF0(sp+8, class)); a match returns that child.
 * Otherwise the search recurses into the child; a nonzero result of the recursion is returned. 0 if nothing
 * matches. Frame 0x30 (the local record at sp+8).
 * ===================================================================================== */
void port_Item_BuildRecordIfClassMatchA(CPUState* ctx)
{
    const u32 node = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 result = 0;
    for (u32 child = g_u32(ctx, node + ITEMNODE_FIRST_CHILD); child != 0; child = g_u32(ctx, child + ITEMNODE_NEXT_SIBLING)) {
        /* a live child with an item record: build the record and compare its class */
        if (guest_call(ctx, PSO3_TObj_IsAliveInLayer, child) != 0) {
            const u32 rec = guest_call(ctx, PSO3_ObjRef1C_GetIfAlive, child);
            if (rec != 0) {
                guest_call(ctx, PSO3_TItem_BuildItemRecord, rec, sp + ITEMSTK_RECORD);
                if (guest_call(ctx, PSO3_ItemCode_MatchesByClass, sp + ITEMSTK_RECORD, g_u32(ctx, SMALL_DATA(SD_ITEM_CLASS))) != 0) {
                    result = child;
                    break;
                }
            }
        }
        /* no match here: search the child's own children */
        const u32 sub = guest_call(ctx, PSO3_Item_BuildRecordIfClassMatchA, child);
        if (sub != 0) { result = sub; break; }
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x30);
}

/* =====================================================================================
 * 0x800FB564  PSO3_Time_ToSecondsSince2000  (43 instructions)
 * r3 = a calendar record (+0 year halfword, +2 month 1..12, +3 day, +4 hour, +5 minute, +6 second), r4 = where
 * to store the result (a word). The result is the number of seconds since 2000-01-01 00:00:00: whole years
 * (365 days each, plus one per four years, minus one for Jan/Feb of a leap year) plus the days before the month
 * (a 12-word cumulative-days table at 0x803EFA78, which the original copies to its stack frame and reads back
 * from there - the same words are left at sp+8..sp+0x34), plus day - 1. Leaf function, frame 0x40 (only the back
 * chain is written).
 * ===================================================================================== */
void port_Time_ToSecondsSince2000(CPUState* ctx)
{
    const u32 tm = ctx->gpr[3];
    const u32 out = ctx->gpr[4];
    const u32 sp = ctx->gpr[1] - 0x40u;
    g_w32(ctx, sp, ctx->gpr[1]);
    for (u32 k = 0; k < 12; k++) g_w32(ctx, sp + 8 + 4 * k, g_u32(ctx, G_DAYS_BEFORE_MONTH_TABLE + 4 * k));

    const u32 yrs = g_u16(ctx, tm) - 0x7D0u;            /* years since 2000 (wraps below 2000) */
    /* whole days: 365 per year plus one per four years, minus one for Jan/Feb of a leap year */
    u32 days = (yrs >> 2) + yrs * 0x16Du;
    if ((yrs & 3u) == 0 && g_u8(ctx, tm + CALTIME_MONTH) <= 2u) days -= 1;
    days += g_u32(ctx, sp + 4 + ((g_u8(ctx, tm + CALTIME_MONTH) << 2) & 0xFFFFFFFCu));
    days = g_u8(ctx, tm + CALTIME_DAY) + days;
    days -= 1;
    /* days -> hours -> minutes -> seconds */
    u32 v = g_u8(ctx, tm + CALTIME_HOUR) + days * 0x18u;
    v = g_u8(ctx, tm + CALTIME_MINUTE) + v * 0x3Cu;
    const u32 sec = g_u8(ctx, tm + CALTIME_SECOND);
    v = sec + v * 0x3Cu;
    g_w32(ctx, out, v);
    ctx->gpr[3] = sec;
}

enum {
    /* scene member-pointer table (G_RENDER_TABLE): six source words are copied once into the live slots */
    SCENETAB_SRC_0        = 0xD8,
    SCENETAB_SRC_1        = 0xDC,
    SCENETAB_SRC_2        = 0xE0,
    SCENETAB_SRC_3        = 0xE4,
    SCENETAB_SRC_4        = 0xE8,
    SCENETAB_SRC_5        = 0xEC,
    SCENETAB_LIVE_0       = 0xF0,    /* live copy; the record chosen by the index is at LIVE_0 + index * 12 */
    SCENETAB_LIVE_1       = 0xF4,
    SCENETAB_LIVE_2       = 0xF8,
    SCENETAB_LIVE_3       = 0xFC,
    SCENETAB_LIVE_4       = 0x100,
    SCENETAB_LIVE_5       = 0x104,
    SCENETAB_RECORD_SIZE  = 12,      /* one pointer-to-member record */
    SD_TABLE_COPIED       = -0x5317, /* byte: 1 once the source words have been copied */
    SD_UPDATE_RECORD_INDEX = -0x5378,/* word: which member record to call */
};

/* =====================================================================================
 * 0x8011C4CC  PSO3_TScene_CallUpdateMemberThunk  (33 instructions)
 * r3 = the scene object. The first time (byte r13-0x5317 is 0) it copies six words of the member-pointer table at
 * 0x80455540 (+0xD8..+0xEC) to +0xF0..+0x104 and sets the byte to 1. Then it calls the pointer-to-member
 * function record at 0x80455630 + [r13-0x5378] * 12 through the member-call helper 0x803406B0 (r12 = the record,
 * r3 = the scene object).
 * ===================================================================================== */
void port_TScene_CallUpdateMemberThunk(CPUState* ctx)
{
    const u32 tab = G_RENDER_TABLE;
    /* first call only: copy the six table words to the live slots */
    if ((int8_t)g_u8(ctx, SMALL_DATA(SD_TABLE_COPIED)) == 0) {
        const u32 w0 = g_u32(ctx, tab + SCENETAB_SRC_0), w1 = g_u32(ctx, tab + SCENETAB_SRC_1), w2 = g_u32(ctx, tab + SCENETAB_SRC_2);
        const u32 w3 = g_u32(ctx, tab + SCENETAB_SRC_3), w4 = g_u32(ctx, tab + SCENETAB_SRC_4), w5 = g_u32(ctx, tab + SCENETAB_SRC_5);
        g_w32(ctx, tab + SCENETAB_LIVE_0, w0);
        g_w32(ctx, tab + SCENETAB_LIVE_1, w1);
        g_w32(ctx, tab + SCENETAB_LIVE_2, w2);
        g_w32(ctx, tab + SCENETAB_LIVE_3, w3);
        g_w32(ctx, tab + SCENETAB_LIVE_4, w4);
        g_w32(ctx, tab + SCENETAB_LIVE_5, w5);
        g_w8(ctx, SMALL_DATA(SD_TABLE_COPIED), 1);
        /* the registers the original leaves behind for the member call */
        ctx->gpr[4] = w5; ctx->gpr[5] = w4; ctx->gpr[6] = w3;
        ctx->gpr[7] = tab + SCENETAB_LIVE_0; ctx->gpr[8] = w2; ctx->gpr[9] = w1; ctx->gpr[10] = w0;
    }
    /* call the member record selected by the index through the member-call helper (r12 = record) */
    ctx->gpr[11] = tab;
    ctx->gpr[12] = tab + SCENETAB_LIVE_0 + g_u32(ctx, SMALL_DATA(SD_UPDATE_RECORD_INDEX)) * SCENETAB_RECORD_SIZE;
    guest_call(ctx, SDK___ptmf_scall);
}

/* =====================================================================================
 * 0x8011DD08  PSO3_TScene_DrawMapSections  (108 instructions)
 * r3 = the scene. Does nothing when the map record (r13-0x5394) is missing. Otherwise: 0x80031C2C(scene), the
 * optional hook function at r13-0x536C, the map's texture (0x80388E20 when the word at map+0x14 is set), 0x8038AD5C
 * (begin) and a loop over the map's sections (halfword count at map+8; 0x34-byte records from map[+0x10]). A
 * section whose flags word (+0x30) has bit 0x10000 set is drawn inside a pushed matrix: with flag 0x80000 the
 * pass mode depends on the sub-scene (0, 0xF and 0x12 give 0, others 1) and both the section's draw routines
 * 0x8011D980 and 0x8011D6BC are run with it; with flag 0x100000, or neither, the section is first moved
 * (0x80388288 on +4, 0x80388080 on +0x10 with 1) and drawn with pass 1 or 0 respectively. The word at
 * r13-0x3194 is saved to r13-0x58A8 around the loop and put back, then 0x8038AE50 (end).
 * ===================================================================================== */
void port_TScene_DrawMapSections(CPUState* ctx)
{
    const u32 scene = ctx->gpr[3];
    if (g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) == 0) return;

    ctx->gpr[3] = guest_call(ctx, PSO3_Shadow_BindTexture, scene);
    const u32 hook = g_u32(ctx, G_SCENE_PRE_DRAW_HOOK);
    if (hook != 0) {
        ctx->gpr[12] = hook;
        guest_call(ctx, hook);
    }
    u32 map = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
    const u32 tex = g_u32(ctx, map + MAP_TEXTURE);
    if (tex != 0) guest_call(ctx, K_Nj_SetTexture, tex);
    map = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
    u32 sect = g_u32(ctx, map + MAP_SECTIONS);
    guest_call(ctx, 0x8038AD5Cu, map);
    g_w32(ctx, G_GAME_SAVED_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE));

    /* draw every section that is flagged visible */
    for (s32 i = 0; ; i++, sect += MAPSEC_SIZE) {
        map = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
        if (!(i < g_s16(ctx, map + MAP_SECTION_COUNT))) break;
        const u32 flags = g_u32(ctx, sect + MAPSEC_FLAGS);
        if ((flags & MAPSEC_FLAG_DRAW) == 0) continue;
        if (flags & MAPSEC_FLAG_BY_SCENE) {
            guest_call(ctx, K_Nj_PushMatrix);
            const u32 sub = guest_call(ctx, K_Scene_GetCurrentSub);
            const u32 pass = (sub == 0xFu || sub == 0 || sub == 0x12u) ? 0u : 1u;
            guest_call(ctx, PSO3_TScene_DrawStaticModels, scene, sect, pass);
            guest_call(ctx, PSO3_TScene_DrawAnimatedModels, scene, sect, pass);
            guest_call(ctx, K_Nj_PopMatrix);
        } else if (flags & MAPSEC_FLAG_PASS1) {
            guest_call(ctx, K_Nj_PushMatrix);
            guest_call(ctx, K_Nj_Translate, sect + MAPSEC_POS);
            guest_call(ctx, PSO3_Nj_RotateXYZ_80388080, sect + MAPSEC_ROT, 1u);
            guest_call(ctx, PSO3_TScene_DrawStaticModels, scene, sect, 1u);
            guest_call(ctx, PSO3_TScene_DrawAnimatedModels, scene, sect, 1u);
            guest_call(ctx, K_Nj_PopMatrix);
        } else {
            guest_call(ctx, K_Nj_PushMatrix);
            guest_call(ctx, K_Nj_Translate, sect + MAPSEC_POS);
            guest_call(ctx, PSO3_Nj_RotateXYZ_80388080, sect + MAPSEC_ROT, 1u);
            guest_call(ctx, PSO3_TScene_DrawStaticModels, scene, sect, 0u);
            guest_call(ctx, PSO3_TScene_DrawAnimatedModels, scene, sect, 0u);
            guest_call(ctx, K_Nj_PopMatrix);
        }
    }
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
    guest_call(ctx, 0x8038AE50u);
}

enum {
    SD_PASS_FORCE_2      = -0x5340,   /* word: nonzero forces pass mode 2 */
    SD_PASS_FORCE_3      = -0x5380,   /* s32: 1 forces pass mode 3 */
    SCENE_E              = 0xE,
    SCENE_F              = 0xF,
};

/* =====================================================================================
 * 0x8011DEB8  PSO3_TScene_GetDrawPassMode  (43 instructions)
 * Returns the draw pass mode: 2 when r13-0x5340 is set; 3 when r13-0x5380 == 1; in scene 0xE: 1 when
 * 0x800C64F0() == 1 and the sub-scene is 1, else 0; in scene 0xF: 1 for sub-scenes 1 and 2, else 0; 0 otherwise.
 * ===================================================================================== */
void port_TScene_GetDrawPassMode(CPUState* ctx)
{
    u32 res;
    /* forced modes first, then the scene-dependent ones */
    if (g_u32(ctx, SMALL_DATA(SD_PASS_FORCE_2)) != 0) {
        res = 2;
    } else if (g_s32(ctx, SMALL_DATA(SD_PASS_FORCE_3)) == 1) {
        res = 3;
    } else {
        const s32 scene = (s32)guest_call(ctx, K_Scene_GetCurrent);
        if (scene == SCENE_E) {
            if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) == 1 && guest_call(ctx, K_Scene_GetCurrentSub) == 1) res = 1;
            else res = 0;
        } else if (scene == SCENE_F) {
            const s32 sub = (s32)guest_call(ctx, K_Scene_GetCurrentSub);
            res = (sub < 3 && sub >= 1) ? 1u : 0u;
        } else {
            res = 0;
        }
    }
    ctx->gpr[3] = res;
}

/* =====================================================================================
 * 0x8011E128  PSO3_TScene_Update  (15 instructions)
 * r3 = the scene. Runs 0x8011E110(scene), 0x8011C550(scene) and 0x8011C4CC(scene), in that order.
 * ===================================================================================== */
void port_TScene_Update(CPUState* ctx)
{
    const u32 scene = ctx->gpr[3];
    guest_call(ctx, PSO3_TScene_SetDefaultTexFormat);                 /* r3 is still the scene */
    guest_call(ctx, PSO3_TScene_AdvanceTextureAnimations, scene);
    guest_call(ctx, PSO3_TScene_CallUpdateMemberThunk, scene);
}

/* =====================================================================================
 * 0x8011F870  PSO3_TSceneSora_Render  (33 instructions)
 * r3 = the sky scene object. When the flag r13-0x79B0 is set: 0x800FB938, selects the texture
 * (0x8001B69C(r13-0x530C, 0), 0x80388E20), pushes a matrix, rotates Y by the word at +0x60, draws the model at +0x90
 * - with its animation (0x8038AFF0(model, anim, f1 = float at +0xA0)) when +0x94 is set, plainly
 * (Nj_DrawObject) otherwise - pops the matrix and runs 0x800FB95C.
 * ===================================================================================== */
void port_TSceneSora_Render(CPUState* ctx)
{
    const u32 sky = ctx->gpr[3];
    if (g_s32(ctx, G_MOTION_DONE) == 0) return;
    /* PC: draw-scope markers around the sky for the lighting debug tools (host.c host_light_scope) */
    extern void host_light_scope(CPUState* ctx, unsigned kind);
    host_light_scope(ctx, 5);
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, G_MOTION_MODEL), 0u);
    guest_call(ctx, K_Nj_SetTexture);
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_RotateY, 0u, g_u32(ctx, sky + SORA_YAW));
    const u32 anim = g_u32(ctx, sky + SORA_MOTION);
    if (anim != 0) {
        f_lfs(ctx, 1, sky + SORA_ANIM_FRAME);
        guest_call(ctx, PSO3_Nj_DrawMotion_8038AFF0, g_u32(ctx, sky + SORA_MODEL), anim);
    } else {
        guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, sky + SORA_MODEL), 0u);
    }
    guest_call(ctx, K_Nj_PopMatrix);
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    host_light_scope(ctx, 6);
}

/* =====================================================================================
 * 0x8011F8F4  PSO3_TSceneSora_Update  (42 instructions)
 * r3 = the sky scene object. With an animation record at +0x94: the frame float at +0xA0 advances by the speed
 * float at +0x9C (single precision) and, when it passes (float)([record+4] - 1), it is reset to the constant
 * r2-0x6620. Without an animation, in sub-scenes 1 and 2 the integer at +0x60 (the Y rotation) is incremented.
 * Frame 0x20 (the int-to-float magic-number word pair at sp+8).
 * ===================================================================================== */
void port_TSceneSora_Update(CPUState* ctx)
{
    const u32 sky = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, sky + SORA_MOTION) != 0) {
        f_lfs(ctx, 1, sky + SORA_ANIM_FRAME);
        f_lfs(ctx, 0, sky + SORA_ANIM_SPEED);
        g_w32(ctx, sp + SORA_STK_MAGIC, 0x43300000u);
        f_adds(ctx, 0, 1, 0);
        ctx->fpr[1] = read_f64(ctx, 0x803F0000u + 0x498u);
        f_stfs(ctx, 0, sky + SORA_ANIM_FRAME);
        const u32 rec = g_u32(ctx, sky + SORA_MOTION);
        f_lfs(ctx, 2, sky + SORA_ANIM_FRAME);
        const u32 n = g_u32(ctx, rec + 4);
        g_w32(ctx, sp + SORA_STK_MAGIC_LO, n - 1u);
        ctx->fpr[0] = read_f64(ctx, sp + SORA_STK_MAGIC);
        f_subs(ctx, 0, 0, 1);
        if (ctx->fpr[2] > ctx->fpr[0]) {
            f_c(ctx, 0, -0x6620);
            f_stfs(ctx, 0, sky + SORA_ANIM_FRAME);
        }
    } else {
        const s32 sub = (s32)guest_call(ctx, K_Scene_GetCurrentSub);
        if (sub < 3 && sub >= 1) g_w32(ctx, sky + SORA_YAW, g_u32(ctx, sky + SORA_YAW) + 1u);
    }
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * 0x8012A1D0  PSO3_Stub_Return0_Thunk5  (12 instructions)
 * Takes the index from 0x8012EA50() and returns the word at 0x804A8288 + ((index * 4) & 0x3FFFC).
 * ===================================================================================== */
void port_Stub_Return0_Thunk5(CPUState* ctx)
{
    const u32 idx = guest_call(ctx, PSO3_SplitScreen_GateValue_8012EA50);
    ctx->gpr[3] = g_u32(ctx, G_MEDICAL_CENTER_MES_SLOTS + ((idx << 2) & 0x0003FFFCu));
}

/* =====================================================================================
 * 0x80149A04  PSO3_ScriptStream_SkipValueAlt  (50 instructions)
 * r3 = the address of a stream cursor (a pointer to halfword items). The item's low byte is its type: 0xFF, 0, 1,
 * 2, 3, 5 and 4 take one halfword (the cursor moves by 2), 8 takes two (4 bytes), and every other type is
 * followed by a signed halfword length n at +2 and takes (n + 2) halfwords (the cursor moves by (n + 2) * 2).
 * Leaf function.
 * ===================================================================================== */
void port_ScriptStream_SkipValueAlt(CPUState* ctx)
{
    const u32 pcur = ctx->gpr[3];
    const u32 cur = g_u32(ctx, pcur);
    const u32 type = (u32)g_s16(ctx, cur) & 0xFFu;
    u32 step;
    ctx->gpr[5] = cur;
    ctx->gpr[4] = type;
    switch (type) {
        case 0xFF: case 0: case 1: case 2: case 3: case 5: case 4: step = 2; break;
        case 8: step = 4; break;
        default: {
            const u32 n = (u32)g_s16(ctx, cur + 2);
            ctx->gpr[4] = n;
            step = (n + 2u) << 1;
            break;
        }
    }
    g_w32(ctx, pcur, cur + step);
}

/* =====================================================================================
 * 0x8014C600  PSO3_ScrollTween_Update  (60 instructions)
 * r3 = the tween object. If the remaining-time word at +0x80 holds the "unset" marker 0x88888888 the tween is
 * stopped (+0x84 = +0x80 = 0, +0x78 = +0x7C). If time remains (+0x80 > 0): with an elapsed count (+0x84) > 0 the
 * current offset +0x78 = +0x7C * (total - elapsed) / total (signed divide, 0 on divide by zero) and the helper
 * 0x8014C6F0([+0x00], total) is run, its result subtracted from +0x84; with elapsed <= 0 the tween is stopped.
 * Finally +0x64 = +0x6C + +0x70 + +0x78 + 0x2000, clamped to 0..0x3FFF.
 * ===================================================================================== */
void port_ScrollTween_Update(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    if (g_u32(ctx, t + TWEEN_TIME_LEFT) == 0x88888888u) {
        g_w32(ctx, t + TWEEN_ELAPSED, 0);
        g_w32(ctx, t + TWEEN_TIME_LEFT, 0);
        g_w32(ctx, t + TWEEN_OFFSET, g_u32(ctx, t + TWEEN_TARGET_OFFSET));
    }
    const s32 total = g_s32(ctx, t + TWEEN_TIME_LEFT);
    if (total > 0) {
        const s32 elapsed = g_s32(ctx, t + TWEEN_ELAPSED);
        if (elapsed > 0) {
            const s32 span = total - elapsed;
            const s32 prod = (s32)((u32)g_s32(ctx, t + TWEEN_TARGET_OFFSET) * (u32)span);
            g_w32(ctx, t + TWEEN_OFFSET, (u32)port_div(prod, total));
            const u32 r = guest_call(ctx, PSO3_Object_Get308, g_u32(ctx, t), (u32)total);
            g_w32(ctx, t + TWEEN_ELAPSED, g_u32(ctx, t + TWEEN_ELAPSED) - r);
        } else {
            g_w32(ctx, t + TWEEN_ELAPSED, 0);
            g_w32(ctx, t + TWEEN_TIME_LEFT, 0);
            g_w32(ctx, t + TWEEN_OFFSET, g_u32(ctx, t + TWEEN_TARGET_OFFSET));
        }
    }
    /* result = bases + offset + bias, clamped to 0..TWEEN_RESULT_MAX */
    u32 v = g_u32(ctx, t + TWEEN_BASE_A) + (g_u32(ctx, t + TWEEN_BASE_B) + g_u32(ctx, t + TWEEN_OFFSET));
    g_w32(ctx, t + TWEEN_RESULT, v);
    v = g_u32(ctx, t + TWEEN_RESULT) + TWEEN_RESULT_BIAS;
    g_w32(ctx, t + TWEEN_RESULT, v);
    if (g_s32(ctx, t + TWEEN_RESULT) < 0) g_w32(ctx, t + TWEEN_RESULT, 0);
    if (g_s32(ctx, t + TWEEN_RESULT) > TWEEN_RESULT_MAX) g_w32(ctx, t + TWEEN_RESULT, TWEEN_RESULT_MAX);
}

/* ---- Ui_DrawScaledLineStrip: fields, stack slots and constant-pool entries ---- */
#define LS_PIVOT_DATA G_F64_I2D_BIAS   /* data word handed to Vec2_ScaleAboutPivot (its high half is the 0x43300000 magic) */
enum {
    UIOBJ_LIMIT        = 0x4C,    /* f32 of the UI object: upper limit of the progress value */
    UIRECT_X           = 0,       /* rectangle record: f32 x */
    UIRECT_Y           = 4,       /* f32 y */
    UIRECT_WIDTH       = 8,       /* f32 width */
    UIRECT_SCALE       = 0x38,    /* f32 scale of the strip */
    /* stack: three vertex colours, the vertex block (points ptr, colours ptr, 0, 3), three (x, y) points */
    LS_STK_COLOUR_0    = 8,
    LS_STK_COLOUR_1    = 0xC,
    LS_STK_BLOCK       = 0x14,    /* block: +0 points pointer */
    LS_STK_BLOCK_COLOURS = 0x18,  /* block: +4 colours pointer */
    LS_STK_BLOCK_FLAGS = 0x1C,
    LS_STK_BLOCK_COUNT = 0x20,    /* block: vertex count 3 */
    LS_STK_P0_X        = 0x24,
    LS_STK_P0_Y        = 0x28,
    LS_STK_P1_X        = 0x2C,
    LS_STK_P1_Y        = 0x30,
    LS_STK_P2_X        = 0x34,
    LS_STK_P2_Y        = 0x38,
    LS_STK_CTIWZ_A     = 0x40,    /* fctiwz result slot, alpha for t above the knee */
    LS_STK_CTIWZ_B     = 0x48,    /* fctiwz result slot, alpha for t below the knee */
    LS_STK_MAGIC_HI    = 0x50,    /* int-to-float magic word pair (0x43300000, n ^ 0x80000000) */
    LS_STK_MAGIC_LO    = 0x54,
    /* constant pool (r2-relative, f32) */
    LS_C_ZERO          = -0x6274, /* f32 0.0: lower bound of t */
    LS_C_24_0          = -0x620C, /* f32 24.0: margin below the limit and the fade width */
    LS_C_0_5           = -0x623C, /* f32 0.5: knee of the two alpha ramps */
    LS_C_1_0           = -0x6280, /* f32 1.0 */
    LS_C_255_0         = -0x61D0, /* f32 255.0: alpha range */
    LS_C_2_0           = -0x625C, /* f32 2.0 */
    LS_C_12_0          = -0x61CC, /* f32 12.0: x offset of the strip */
    LS_C_4_0           = -0x6234, /* f32 4.0: y offset of the strip */
};

/* =====================================================================================
 * 0x80150434  PSO3_Ui_DrawScaledLineStrip  (109 instructions)
 * r3 = the UI object (float limit at +0x4C), r4 = an int (converted to float), r5 = the rectangle record (floats
 * +0 x, +4 y, +8 width, +0x38 scale), f1 = the progress value t. Nothing is drawn unless
 * c(r2-0x6274) < t < object.f[0x4C] - c(r2-0x620C). The line colour is 0x282828 with the alpha byte set from
 * the ratio t / (width - c(r2-0x620C)) (two different scalings above / below c(r2-0x623C)); a vertex block at
 * sp+0x14 (3 entries: the three points built at sp+0x24 / +0x2C / +0x34 from x, y, width, t and the int) is
 * transformed by the helper 0x80158554 once per point and the strip is drawn with 0x800FBD6C(block, 3, 0x14)
 * and f1 = the scale. Frame 0x80; f31 is saved at sp+0x70 and put back.
 * ===================================================================================== */
static void ui_line_strip_body(CPUState* ctx, u32 obj, u32 ival, u32 rect, u32 sp)
{
    /* draw only while 0 < t < limit - 24 */
    f_c(ctx, 0, LS_C_ZERO);
    if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) return;
    f_lfs(ctx, 0, obj + UIOBJ_LIMIT);
    f_c(ctx, 3, LS_C_24_0);
    f_subs(ctx, 0, 0, 3);
    if (ctx->fpr[1] > ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) return;

    /* vertex block: points pointer, colours pointer, 0, count 3; all three colours 0x282828 */
    g_w32(ctx, sp + LS_STK_BLOCK, sp + LS_STK_P0_X);
    g_w32(ctx, sp + LS_STK_BLOCK_COLOURS, sp + LS_STK_COLOUR_0);
    g_w32(ctx, sp + LS_STK_BLOCK_FLAGS, 0);
    g_w32(ctx, sp + LS_STK_BLOCK_COUNT, 3);
    f_c(ctx, 0, LS_C_0_5);
    f_lfs(ctx, 2, rect + UIRECT_WIDTH);
    f_lfs(ctx, 31, rect + UIRECT_SCALE);
    f_subs(ctx, 2, 2, 3);
    g_w32(ctx, sp + LS_STK_COLOUR_0, 0x282828u);
    f_divs(ctx, 3, 1, 2);
    g_w32(ctx, sp + LS_STK_COLOUR_1, 0x282828u);
    g_w32(ctx, g_u32(ctx, sp + LS_STK_BLOCK_COLOURS) + 8, 0x282828u);
    const u32 r5 = g_u32(ctx, sp + LS_STK_BLOCK_COLOURS);
    u32 colour = g_u32(ctx, r5 + 4);
    /* alpha from t / (width - 24): two ramps either side of the 0.5 knee */
    u32 alpha;
    if (ctx->fpr[3] > ctx->fpr[0]) {
        f_c(ctx, 0, LS_C_1_0);
        f_c(ctx, 2, LS_C_255_0);
        f_subs(ctx, 0, 0, 3);
        f_c(ctx, 3, LS_C_2_0);
        f_muls(ctx, 0, 2, 0);
        f_muls(ctx, 0, 3, 0);
        alpha = f_ctiwz_store(ctx, sp + LS_STK_CTIWZ_A);
    } else {
        f_c(ctx, 0, LS_C_2_0);
        f_c(ctx, 2, LS_C_255_0);
        f_muls(ctx, 0, 0, 3);
        f_muls(ctx, 0, 2, 0);
        alpha = f_ctiwz_store(ctx, sp + LS_STK_CTIWZ_B);
    }
    colour |= (alpha & 0xFFu) << 24;
    const u32 ibits = ival ^ 0x80000000u;
    g_w32(ctx, sp + LS_STK_MAGIC_LO, ibits);
    f_c(ctx, 7, LS_C_12_0);
    g_w32(ctx, r5 + 4, colour);
    f_c(ctx, 3, LS_C_4_0);
    f_lfs(ctx, 6, rect + UIRECT_X);
    g_w32(ctx, sp + LS_STK_MAGIC_HI, 0x43300000u);
    f_adds(ctx, 0, 7, 6);
    ctx->fpr[2] = read_f64(ctx, 0x803F0000u + 0x2850u);
    f_stfs(ctx, 0, sp + LS_STK_P0_X);
    f_adds(ctx, 4, 0, 1);
    ctx->fpr[0] = read_f64(ctx, sp + LS_STK_MAGIC_HI);
    f_lfs(ctx, 5, rect + UIRECT_WIDTH);
    f_subs(ctx, 1, 0, 2);
    f_adds(ctx, 0, 6, 5);
    f_stfs(ctx, 4, sp + LS_STK_P1_X);
    f_subs(ctx, 0, 0, 7);
    f_stfs(ctx, 0, sp + LS_STK_P2_X);
    f_lfs(ctx, 0, rect + UIRECT_Y);
    f_adds(ctx, 0, 7, 0);
    lf_fma(ctx, 0, 3, 1, 0, 1, 0, 0);               /* fmadds f0, f3, f1, f0 */
    f_stfs(ctx, 0, sp + LS_STK_P0_Y);
    f_stfs(ctx, 0, sp + LS_STK_P1_Y);
    f_stfs(ctx, 0, sp + LS_STK_P2_Y);
    /* scale the three points about the rectangle and draw the strip */
    guest_call(ctx, PSO3_Vec2_ScaleAboutPivot, rect, sp + LS_STK_P0_X, LS_PIVOT_DATA, 0u, sp + LS_STK_COLOUR_0);
    guest_call(ctx, PSO3_Vec2_ScaleAboutPivot, rect, sp + LS_STK_P1_X);
    guest_call(ctx, PSO3_Vec2_ScaleAboutPivot, rect, sp + LS_STK_P2_X);
    ctx->fpr[1] = ctx->fpr[31];
    guest_call(ctx, PSO3_Gfx_DrawLineStrip2D_800FBD6C, sp + LS_STK_BLOCK, 3u, 0x14u);
}

void port_Ui_DrawScaledLineStrip(CPUState* ctx)
{
    const u32 obj = ctx->gpr[3];
    const u32 ival = ctx->gpr[4];
    const u32 rect = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x80);
    const f64 s0 = ctx->fpr[31], s1 = ctx->ps1[31];
    port_save_fpr(ctx, sp + 0x70, 31);
    ui_line_strip_body(ctx, obj, ival, rect, sp);
    f_restore(ctx, 31, s0, s1);
    port_frame_leave(ctx, 0x80);
}

/* =====================================================================================
 * 0x80158AD8  PSO3_TGaugeBar_ClipAndScaleRect  (20 instructions)
 * r3 = the gauge, r4 = a rectangle. Asks 0x80158960(gauge, rect); when that says no it returns 0, otherwise it
 * runs 0x801585A0(gauge, rect) and returns 1.
 * ===================================================================================== */
void port_TGaugeBar_ClipAndScaleRect(CPUState* ctx)
{
    const u32 gauge = ctx->gpr[3];
    const u32 rect = ctx->gpr[4];
    /* clipped away entirely: report 0 */
    if (guest_call(ctx, PSO3_Sprite_ClipToWindowRect_80158960, gauge, rect) == 0) {
        ctx->gpr[3] = 0;
        return;
    }
    /* visible: scale the rectangle to the window and report 1 */
    guest_call(ctx, PSO3_Window_ScaleRect_801585A0, gauge, rect);
    ctx->gpr[3] = 1;
}

/* ---- Ui_DrawColoredScaledQuad: fields, stack slots and constant-pool entries ---- */
#define CQ_SIZE_TABLE G_CQ_SIZE_TABLE   /* table of (width, height) f32 pairs, 8 bytes per index */
enum {
    CQ_POS_X           = 0,       /* position record: f32 x */
    CQ_POS_Y           = 4,       /* f32 y */
    CQ_SIZE_W          = 0,       /* table entry: f32 width */
    CQ_SIZE_H          = 4,       /* table entry: f32 height */
    /* stack: the 8-word rectangle block (coordinates, then the same scaled) handed to ScaleRect and DrawSpriteQuad */
    CQ_STK_BLOCK_0     = 8,
    CQ_STK_BLOCK_1     = 0xC,
    CQ_STK_BLOCK_2     = 0x10,
    CQ_STK_BLOCK_3     = 0x14,
    CQ_STK_BLOCK_4     = 0x18,
    CQ_STK_BLOCK_5     = 0x1C,
    CQ_STK_BLOCK_6     = 0x20,
    CQ_STK_BLOCK_7     = 0x24,
    /* constant pool (r2-relative, f32) */
    CQ_C_20_0          = -0x5CC4, /* f32 20.0: ratio helper argument, rectangle offset and minimum height */
    CQ_C_ZERO          = -0x5CF8, /* f32 0.0: fade at or below this draws nothing */
    CQ_C_1_0           = -0x5D10, /* f32 1.0: fade below this scales the alpha */
    CQ_C_255_0         = -0x5CC0, /* f32 255.0: alpha range */
    CQ_C_10_0          = -0x5D00, /* f32 10.0: edge thickness */
    CQ_C_SCALE         = -0x5CE4, /* f32 0.00390625 (1/256): scale of the block's second half */
};

/* =====================================================================================
 * 0x80169098  PSO3_Ui_DrawColoredScaledQuad  (145 instructions)
 * r3 = the UI object, r4 = a position record (floats x, y), r5 = the colour word, r6 = a table index; f1 = x
 * offset, f2 = y offset, f3 = the height/limit, f4 = the draw scale. 0x80168554(object, pos, colour, index) with
 * f4 = c(r2-0x5CC4) returns a fade value in f1: nothing is drawn if it is <= c(r2-0x5CF8); if it is below
 * c(r2-0x5D10) the colour's alpha byte is replaced by (c(r2-0x5CC0) * fade) converted through 0x803406D8. The size
 * pair of table entry 0x803F316C + index * 8 gives three rectangles - the top edge, the left and right edge
 * - each built as a 7-float block at sp+8 (rectangle coordinates plus the same scaled by c(r2-0x5CE4)), clipped
 * by 0x801585A0(object, block) and drawn with 0x8038D670(block) with f1 = the scale. The third rectangle only
 * when the height f3 > c(r2-0x5CC4). Frame 0xA0; f26..f31 are saved at sp+0x40..sp+0x90 and put back.
 * ===================================================================================== */
static void ui_coloured_quad_body(CPUState* ctx, u32 r3in, u32 pos, u32 colour, u32 index, u32 sp)
{
    /* fade value for this index; nothing at or below 0, alpha scaled below 1 */
    ctx->fpr[28] = ctx->fpr[4];
    f_c(ctx, 4, CQ_C_20_0);
    ctx->fpr[29] = ctx->fpr[1];
    ctx->fpr[26] = ctx->fpr[2];
    ctx->fpr[27] = ctx->fpr[3];
    guest_call(ctx, PSO3_Progress_ComputeRatio, r3in, pos, colour, index);

    f_c(ctx, 0, CQ_C_ZERO);
    if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) return;
    f_c(ctx, 0, CQ_C_1_0);
    if (ctx->fpr[1] < ctx->fpr[0]) {
        f_c(ctx, 0, CQ_C_255_0);
        f_muls(ctx, 1, 0, 1);
        const u32 a = guest_call(ctx, SDK___cvt_fp2unsigned);
        colour = (colour & 0x00FFFFFFu) | ((a & 0xFFu) << 24);
    }
    f_lfs(ctx, 1, pos + CQ_POS_X);
    f_lfs(ctx, 0, pos + CQ_POS_Y);
    const u32 idx8 = index << 3;
    f_adds(ctx, 29, 29, 1);
    f_adds(ctx, 26, 26, 0);
    const u32 tab = CQ_SIZE_TABLE + idx8;
    guest_call(ctx, PSO3_Nj_SetColorARGB_8038D954, colour, idx8);

    /* rectangle 1: the top edge */
    f_c(ctx, 1, CQ_C_10_0);
    f_c(ctx, 0, CQ_C_20_0);
    f_lfs(ctx, 3, tab + CQ_SIZE_W);
    f_adds(ctx, 30, 1, 29);
    f_lfs(ctx, 2, tab + CQ_SIZE_H);
    f_adds(ctx, 31, 0, 26);
    f_c(ctx, 4, CQ_C_SCALE);
    f_adds(ctx, 1, 1, 3);
    f_adds(ctx, 0, 0, 2);
    f_muls(ctx, 3, 3, 4);
    f_stfs(ctx, 29, sp + CQ_STK_BLOCK_0);
    f_muls(ctx, 2, 2, 4);
    f_muls(ctx, 1, 1, 4);
    f_stfs(ctx, 26, sp + CQ_STK_BLOCK_1);
    f_muls(ctx, 0, 0, 4);
    f_stfs(ctx, 30, sp + CQ_STK_BLOCK_2);
    f_stfs(ctx, 31, sp + CQ_STK_BLOCK_3);
    f_stfs(ctx, 3, sp + CQ_STK_BLOCK_4);
    f_stfs(ctx, 2, sp + CQ_STK_BLOCK_5);
    f_stfs(ctx, 1, sp + CQ_STK_BLOCK_6);
    f_stfs(ctx, 0, sp + CQ_STK_BLOCK_7);
    guest_call(ctx, PSO3_Window_ScaleRect_801585A0, pos, sp + CQ_STK_BLOCK_0);
    ctx->fpr[1] = ctx->fpr[28];
    guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, sp + CQ_STK_BLOCK_0);

    /* rectangle 2 */
    f_c(ctx, 5, CQ_C_10_0);
    f_adds(ctx, 6, 29, 27);
    f_lfs(ctx, 1, tab + CQ_SIZE_W);
    f_c(ctx, 0, CQ_C_20_0);
    f_lfs(ctx, 2, tab + CQ_SIZE_H);
    f_c(ctx, 4, CQ_C_SCALE);
    f_adds(ctx, 3, 5, 1);
    f_adds(ctx, 1, 0, 1);
    f_stfs(ctx, 26, sp + CQ_STK_BLOCK_1);
    f_adds(ctx, 0, 0, 2);
    f_subs(ctx, 29, 6, 5);
    f_stfs(ctx, 6, sp + CQ_STK_BLOCK_2);
    f_muls(ctx, 3, 3, 4);
    f_muls(ctx, 2, 2, 4);
    f_stfs(ctx, 31, sp + CQ_STK_BLOCK_3);
    f_muls(ctx, 1, 1, 4);
    f_muls(ctx, 0, 0, 4);
    f_stfs(ctx, 29, sp + CQ_STK_BLOCK_0);
    f_stfs(ctx, 3, sp + CQ_STK_BLOCK_4);
    f_stfs(ctx, 2, sp + CQ_STK_BLOCK_5);
    f_stfs(ctx, 1, sp + CQ_STK_BLOCK_6);
    f_stfs(ctx, 0, sp + CQ_STK_BLOCK_7);
    guest_call(ctx, PSO3_Window_ScaleRect_801585A0, pos, sp + CQ_STK_BLOCK_0);
    ctx->fpr[1] = ctx->fpr[28];
    guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, sp + CQ_STK_BLOCK_0);

    /* rectangle 3 (only when the height is above 20) */
    f_c(ctx, 0, CQ_C_20_0);
    if (ctx->fpr[27] < ctx->fpr[0] || ctx->fpr[27] == ctx->fpr[0]) return;
    f_lfs(ctx, 1, tab + CQ_SIZE_H);
    f_c(ctx, 4, CQ_C_10_0);
    f_lfs(ctx, 3, tab + CQ_SIZE_W);
    f_adds(ctx, 0, 0, 1);
    f_c(ctx, 2, CQ_C_SCALE);
    f_adds(ctx, 3, 4, 3);
    f_stfs(ctx, 30, sp + CQ_STK_BLOCK_0);
    f_muls(ctx, 1, 1, 2);
    f_muls(ctx, 0, 0, 2);
    f_stfs(ctx, 26, sp + CQ_STK_BLOCK_1);
    f_muls(ctx, 2, 3, 2);
    f_stfs(ctx, 29, sp + CQ_STK_BLOCK_2);
    f_stfs(ctx, 31, sp + CQ_STK_BLOCK_3);
    f_stfs(ctx, 2, sp + CQ_STK_BLOCK_4);
    f_stfs(ctx, 1, sp + CQ_STK_BLOCK_5);
    f_stfs(ctx, 2, sp + CQ_STK_BLOCK_6);
    f_stfs(ctx, 0, sp + CQ_STK_BLOCK_7);
    guest_call(ctx, PSO3_Window_ScaleRect_801585A0, pos, sp + CQ_STK_BLOCK_0);
    ctx->fpr[1] = ctx->fpr[28];
    guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, sp + CQ_STK_BLOCK_0);
}

void port_Ui_DrawColoredScaledQuad(CPUState* ctx)
{
    const u32 r3in = ctx->gpr[3], pos = ctx->gpr[4], colour = ctx->gpr[5], index = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    f64 s0[6], s1[6];
    for (u32 k = 0; k < 6; k++) {
        s0[k] = ctx->fpr[26 + k];
        s1[k] = ctx->ps1[26 + k];
        port_save_fpr(ctx, sp + 0x40 + 0x10 * k, 26 + k);
    }
    ui_coloured_quad_body(ctx, r3in, pos, colour, index, sp);
    for (u32 k = 0; k < 6; k++) f_restore(ctx, 26 + k, s0[k], s1[k]);
    port_frame_leave(ctx, 0xA0);
}

/* =====================================================================================
 * 0x8019ACA4  PSO3_TPathProjectileA_FollowPathAndSteer  (134 instructions)
 * r3 = the projectile (path at +0x98 / +0x9C, path position float at +0xA0, position vector +0xA4, steering
 * state +0xB0..+0xBC). Samples the path at the current position (0x8019C5D0 -> vector A at sp+0x28, copied to
 * +0xA4) and at position + the step constant (global record r13-0x4D90, float at +0xC): vector B at sp+0x1C, the
 * second sample's result is the return value. The direction C = B - A (sp+0x10) gives two angle values
 * (0x8009F874 -> sp+0xC / sp+8); the pitch at +0xB4 is blended toward the first by 0x8009FA0C; the yaw at +0xB0 is
 * blended toward the angle of atan(B.x - A.x, B.z - A.z) (0x8001594C, scaled by the double at 0x80411EC0 and
 * truncated). The angle difference (0x8009F610) then drives the bank: above +0x30 the bank rate (+0xBC) falls by
 * 0x40 (floor -0x200) and the bank (+0xB8) follows it (floor -0x2000); below -0x30 the mirror; in between the
 * rate is zeroed and the bank eases back to 0 by 0x100 a frame. Returns the second sample's result. Frame 0x50.
 * ===================================================================================== */
void port_TPathProjectileA_FollowPathAndSteer(CPUState* ctx)
{
    const u32 pj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x50);

    /* sample the path at the current position (A) and remember it as the point */
    f_lfs(ctx, 1, pj + PROJ_PATH_POS);
    guest_call(ctx, PSO3_NjMotion_SampleClamped, pj, g_u32(ctx, pj + PROJ_MODEL), g_u32(ctx, pj + PROJ_MOTION), sp + PROJ_STK_SAMPLE_A);
    guest_call(ctx, K_VecCopy, pj + PROJ_PATH_POINT, sp + PROJ_STK_SAMPLE_A);
    u32 g = g_u32(ctx, G_PATH_PROJECTILE_PARAM_REC);
    f_lfs(ctx, 1, pj + PROJ_PATH_POS);
    f_lfs(ctx, 0, g + PATHPARAM_STEP);
    f_adds(ctx, 1, 1, 0);
    const u32 res = guest_call(ctx, PSO3_NjMotion_SampleClamped, pj, g_u32(ctx, pj + PROJ_MODEL), g_u32(ctx, pj + PROJ_MOTION), sp + PROJ_STK_SAMPLE_B);
    guest_call(ctx, K_VecCopy, sp + PROJ_STK_DIR, sp + PROJ_STK_SAMPLE_B);
    guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, sp + PROJ_STK_DIR, sp + PROJ_STK_SAMPLE_A);
    guest_call(ctx, PSO3_Vec3_ToAngles_8009F874, sp + PROJ_STK_DIR, sp + PROJ_STK_DIR_PITCH, sp + PROJ_STK_DIR_YAW);
    g = g_u32(ctx, G_PATH_PROJECTILE_PARAM_REC);
    const u32 pitch = guest_call(ctx, PSO3_S16_StepToward, g_u32(ctx, pj + PROJ_STEER_PITCH), g_u32(ctx, sp + PROJ_STK_DIR_PITCH), g_u32(ctx, g + PATHPARAM_TURN));
    g_w32(ctx, pj + PROJ_STEER_PITCH, pitch);

    /* yaw: blend toward atan2(B - A) */
    f_lfs(ctx, 3, sp + PROJ_STK_SAMPLE_B);
    f_lfs(ctx, 1, sp + PROJ_STK_SAMPLE_A);
    f_lfs(ctx, 2, sp + PROJ_STK_SAMPLE_B_Z);
    f_lfs(ctx, 0, sp + PROJ_STK_SAMPLE_A_Z);
    f_subs(ctx, 1, 3, 1);
    const u32 yaw0 = g_u32(ctx, pj + PROJ_STEER_YAW);
    f_subs(ctx, 2, 2, 0);
    guest_call(ctx, PSO3_atan2f_8001594C);
    ctx->fpr[0] = read_f64(ctx, 0x80410000u + 0x1EC0u);
    ctx->fpr[0] = ctx->fpr[0] * ctx->fpr[1];
    const u32 ang = f_ctiwz_store(ctx, sp + PROJ_STK_CTIWZ);
    g_w32(ctx, sp + PROJ_STK_DIR_PITCH, ang);
    g = g_u32(ctx, G_PATH_PROJECTILE_PARAM_REC);
    const u32 yaw = guest_call(ctx, PSO3_S16_StepToward, yaw0, ang, g_u32(ctx, g + PATHPARAM_TURN));
    g_w32(ctx, pj + PROJ_STEER_YAW, yaw);
    const s32 diff = (s32)guest_call(ctx, PSO3_Math_SubHalfwords, yaw0, g_u32(ctx, sp + PROJ_STK_DIR_PITCH));

    /* bank into the turn: the angle difference drives the bank rate and the bank */
    if (diff > PROJ_STEER_DEADZONE) {
        if (g_s32(ctx, pj + PROJ_BANK_RATE) > 0) g_w32(ctx, pj + PROJ_BANK_RATE, 0);
        g_w32(ctx, pj + PROJ_BANK_RATE, g_u32(ctx, pj + PROJ_BANK_RATE) - PROJ_BANK_RATE_STEP);
        if (g_s32(ctx, pj + PROJ_BANK_RATE) < -PROJ_BANK_RATE_MAX) g_w32(ctx, pj + PROJ_BANK_RATE, (u32)-PROJ_BANK_RATE_MAX);
        g_w32(ctx, pj + PROJ_BANK, g_u32(ctx, pj + PROJ_BANK) + g_u32(ctx, pj + PROJ_BANK_RATE));
        if (g_s32(ctx, pj + PROJ_BANK) < -PROJ_BANK_MAX) g_w32(ctx, pj + PROJ_BANK, (u32)-PROJ_BANK_MAX);
    } else if (diff < -PROJ_STEER_DEADZONE) {
        if (g_s32(ctx, pj + PROJ_BANK_RATE) < 0) g_w32(ctx, pj + PROJ_BANK_RATE, 0);
        g_w32(ctx, pj + PROJ_BANK_RATE, g_u32(ctx, pj + PROJ_BANK_RATE) + PROJ_BANK_RATE_STEP);
        if (g_s32(ctx, pj + PROJ_BANK_RATE) > PROJ_BANK_RATE_MAX) g_w32(ctx, pj + PROJ_BANK_RATE, PROJ_BANK_RATE_MAX);
        g_w32(ctx, pj + PROJ_BANK, g_u32(ctx, pj + PROJ_BANK) + g_u32(ctx, pj + PROJ_BANK_RATE));
        if (g_s32(ctx, pj + PROJ_BANK) > PROJ_BANK_MAX) g_w32(ctx, pj + PROJ_BANK, PROJ_BANK_MAX);
    } else {
        g_w32(ctx, pj + PROJ_BANK_RATE, 0);
        const s32 bank = g_s32(ctx, pj + PROJ_BANK);
        if (bank > PROJ_BANK_EASE) g_w32(ctx, pj + PROJ_BANK, (u32)(bank - PROJ_BANK_EASE));
        else if (bank >= -PROJ_BANK_EASE) g_w32(ctx, pj + PROJ_BANK, 0);
        else g_w32(ctx, pj + PROJ_BANK, (u32)(bank + PROJ_BANK_EASE));
    }
    ctx->gpr[3] = res;
    port_frame_leave(ctx, 0x50);
}

/* =====================================================================================
 * 0x8019AFA0  PSO3_TPathProjectileA_Draw  (60 instructions)
 * r3 = the projectile. When 0x8002E728(projectile) == 1 and 0x80017DA8() == 0 it first runs
 * 0x8019C504(projectile, [+0x98], [+0x9C]) with f1 = c(r2-0x5234). Then it walks four nodes of the path model
 * list (first node at [[+0x98] + 0x2C], next at +0x30): the node whose index equals the word at +0x84 has bit 3
 * of its flags word cleared, the others get it set. It then selects the texture (0x8001B69C(r13-0x4D94, 0),
 * 0x80388E20), pushes a matrix, translates to +0x38, rotates Y by +0x60, translates to +0xA4, rotates Y by +0xB0
 * and Z by +0xB8, draws the model ([+0x98]) with 0x80393ADC and pops the matrix.
 * ===================================================================================== */
void port_TPathProjectileA_Draw(CPUState* ctx)
{
    const u32 pj = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Global5CF4_ActiveAndModeNot2or4, pj) == 1 && guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance) == 0) {
        f_c(ctx, 1, -0x5234);
        guest_call(ctx, PSO3_Gfx_DrawDottedCurve, pj, g_u32(ctx, pj + PROJ_MODEL), g_u32(ctx, pj + PROJ_MOTION));
    }
    /* show only the node whose index is the active one (bit 3 = hidden) */
    u32 node = g_u32(ctx, g_u32(ctx, pj + PROJ_MODEL) + PATHMODEL_NODES);
    for (u32 i = 0; i < 4; i++) {
        if (g_u32(ctx, pj + PROJ_ACTIVE_NODE) == i) g_w32(ctx, node, g_u32(ctx, node) & ~0x8u);
        else                            g_w32(ctx, node, g_u32(ctx, node) | 0x8u);
        node = g_u32(ctx, node + PATHNODE_NEXT);
    }
    /* draw the model at the projectile, then at its path point with yaw and bank */
    guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, G_SDA_PATH_BINMODEL), 0u);
    guest_call(ctx, K_Nj_SetTexture);
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, pj + PROJ_POS);
    guest_call(ctx, K_Nj_RotateY, 0u, g_u32(ctx, pj + PROJ_YAW));
    guest_call(ctx, K_Nj_Translate, pj + PROJ_PATH_POINT);
    guest_call(ctx, K_Nj_RotateY, 0u, g_u32(ctx, pj + PROJ_STEER_YAW));
    guest_call(ctx, K_Nj_RotateZ, 0u, g_u32(ctx, pj + PROJ_BANK));
    guest_call(ctx, PSO3_Nj_DrawObjectEnvMap_80393ADC, g_u32(ctx, pj + PROJ_MODEL));
    guest_call(ctx, K_Nj_PopMatrix);
}

/* =====================================================================================
 * 0x8019B090  PSO3_TPathProjectileA_Render  (18 instructions)
 * r3 = the projectile. When 0x80017DA8(projectile) is not 1, calls the object's virtual method +0x38
 * (vtable at +0x18) with the projectile.
 * ===================================================================================== */
void port_TPathProjectileA_Render(CPUState* ctx)
{
    const u32 pj = ctx->gpr[3];
    /* unless the check says 1, call the object's virtual render method (vtable slot +0x38) */
    if (guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance, pj) != 1) {
        const u32 fn = VF18(pj, 0x38);
        ctx->gpr[12] = fn;
        guest_call(ctx, fn, pj);
    }
}
