/* Field NPC construction, model loading and release (the game side of the Caelum Modkit's NPC tab: which files an
 * NPC loads and how it is drawn). Read against the PAL instructions; compared with the original PPC code by
 * tools/check_ports_generic.py. See pso_ep3_caelum_modkit_port_scope.md, step 4 (section 1.8). */
#include "port.h"
#include <string.h>

#define g_u32(c, a) mem_read32((c), (a))
#define g_s16(c, a) ((s32)(int16_t)mem_read16((c), (a)))
#define g_w32(c, a, v) mem_write32((c), (a), (u32)(v))
#define g_w16(c, a, v) mem_write16((c), (a), (u16)(v))
#define g_w8(c, a, v) mem_write8((c), (a), (u8)(v))

/* Field offsets of the NPC / enemy object (TObjNpcBase : TObjEnemy : TObjEnemyBase : TObjMotion), all from the
 * original's constructors and the render path. Offsets that are only cleared by the constructors stay numeric. */
enum {
    OBJ_VTABLE = 24,           /* vtable pointer (slot +32: init, slot +40: visibility test) */
    OBJ_ID = 28,               /* u16 object id, given to the motion state */
    OBJ_TEXLIST = 36,          /* texture list drawn with */
    OBJ_FLAGS = 48,            /* flag word (0x44000000 on NPCs, |0x20000000 on enemies) */
    OBJ_MODEL = 52,            /* chunk model */
    OBJ_POS = 56,              /* position / transform */
    OBJ_ANGLE_Y = 96,          /* yaw angle used for the model rotation */
    OBJ_WALK_STATE = 152,      /* walk state, reset by TObjNpcBase_SetInt2 */
    OBJ_FLAGS2 = 176,          /* second flag word (bit 0 set by the enemy ctor) */
    OBJ_MOTION = 352,          /* motion state (V2Crypt_Init* object) */
    OBJ_LIST = 288,            /* 16-word list */
    OBJ_PARTS = 596,           /* five 12-byte entries (Vec3) */
    ENEMY_FLOATS = 852,        /* five f32 set from the constant pool */
    NPC_HOME_AREA = 856,       /* two f32 (x / z) of the home area */
    NPC_HOME_AREA_Z2 = 864,
    NPC_HOME_AREA_Z1 = 868,
    NPC_BIG_FLAG = 908,        /* set to 1 when a home-area value is not below the limit */
    NPC_DRAW_MODE = 912,       /* 1 = draw */
    NPC_IN_SCENE_F = 916,      /* 1 only in scene 0xF */
    NPC_VIS_ARG1 = 920,        /* f32 argument 1 of the visibility test */
    NPC_VIS_ARG2 = 924,        /* f32 argument 2 of the visibility test */
    NPC_HOME_INT = 928,        /* two integers from NPC_HOME_AREA */
    NPC_HOME_INT_A = 936,      /* integer of NPC_HOME_AREA_Z1 */
    NPC_HOME_INT_B = 940,      /* integer of NPC_HOME_AREA_Z2 */
    NPC_MODEL_ENTRY = 952      /* model entry (kind at +2, scale at +4) */
};

/* float constants from the pool (r2 - x), see tools/port_peek.py r2-0x... */
#define NPC_POOL_AREA_LIMIT 0x6DC0u   /* f32 1000.0: home-area limit */
#define NPC_POOL_VIS_ARG1 0x6DBCu     /* f32 400.0: default visibility argument 1 */
#define NPC_POOL_VIS_ARG2 0x6D80u     /* f32 20.0: default visibility argument 2 */
#define ENEMY_POOL_ZERO 0x7698u       /* f32 0.0: initial value of the five enemy floats */
#define NPC_POOL_SCALE_BASE 0x5108u   /* f32 0.0: scale argument of the model translate */

/* NPC kinds in the model entry (+2) drawn by TObjNpcEnemy_DrawByKind */
enum { NPC_KIND_ENVMAP = 0, NPC_KIND_SKINNED = 1, NPC_KIND_PLAIN = 2, NPC_KIND_MOTION_BLEND = 3 };

static const u32 K_SysAlloc = PSO3_SysAlloc_8002C654, K_Motion_Release = PSO3_TBinModel_Release, K_TBinModel_LoadByName = PSO3_TBinModel_LoadByName_8001C990,
                 K_Rel_Load = PSO3_FileEntry_Create, K_LoadGvm = PSO3_LoadPvmFileTls;

static u32 frame(CPUState* ctx, u32 size, u32 first, u32 offset, u32* keep) {
    for (u32 r = first; r < 32; r++) keep[r - first] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, size);
    for (u32 r = first; r < 32; r++) g_w32(ctx, sp + offset + (r - first) * 4, keep[r - first]);
    return sp;
}
static void restore(CPUState* ctx, u32 first, const u32* keep) { for (u32 r = first; r < 32; r++) ctx->gpr[r] = keep[r - first]; }

static f64 lfs(CPUState* ctx, u32 a) {
    u32 b = g_u32(ctx, a);
    if ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu)) b |= 0x00400000u;   /* lfs quiets a signalling NaN */
    float f; memcpy(&f, &b, 4); return (f64)f;
}
static void stfs(CPUState* ctx, u32 a, f64 v) { float f = (float)v; u32 b; memcpy(&b, &f, 4); g_w32(ctx, a, b); }
/* fctiwz + stfd + lwz of the low word: the recompiler's conversion; a trapped conversion leaves the input's bits */
static u32 to_int(CPUState* ctx, f64 v) {
    u64 r; memcpy(&r, &v, 8);
    u64 out;
    if (ppc_fctiw(ctx, v, true, &out)) r = out;
    return (u32)r;
}

/** 800A6CB4 PSO3_TObjNpcBase_Ctor. r3 object: the enemy base (8004AD00), vtable 804476F4, draw mode +916 = 1
 * only in scene 0xF, +48 = 0x44000000; the home area +856 / +860 (minus r2-0x6DC0 when not below it, which also
 * sets +908) and +868 / +864 as integers at +928.. +940; +920 / +924 from r2-0x6DBC / -0x6D80; the walk state
 * (+152, 800A6E1C) reset. Returns the object. */
void port_TObjNpcBase_Ctor(CPUState* ctx) {
    u32 keep[1];
    const u32 o = ctx->gpr[3];
    frame(ctx, 0x20, 31, 0x1C, keep);
    /* the enemy base first, then our vtable and the object's class data */
    guest_call(ctx, PSO3_TObjEnemy_Ctor, o);
    g_w32(ctx, o + OBJ_VTABLE, VTABLE_TObjNpcBase);
    g_w32(ctx, o, g_u32(ctx, G_CLASSNAME_TOBJNPCBASE));
    g_w32(ctx, o + 904, 0);
    g_w32(ctx, o + NPC_DRAW_MODE, 1);
    g_w32(ctx, o + NPC_IN_SCENE_F, guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 15 ? 1 : 0);
    g_w16(ctx, o + 806, 0);
    const f64 k = lfs(ctx, ctx->gpr[2] - NPC_POOL_AREA_LIMIT);
    g_w32(ctx, o + OBJ_FLAGS, 0x44000000u);
    g_w32(ctx, o + NPC_BIG_FLAG, 0);
    /* the two home-area values to integers; values at or above the limit are reduced by it */
    for (u32 i = 0; i < 2; i++) {
        const f64 x = lfs(ctx, o + NPC_HOME_AREA + i * 4);
        u32 v;
        if (k < x || k == x) { g_w32(ctx, o + NPC_BIG_FLAG, 1); v = to_int(ctx, (f64)(float)(lfs(ctx, o + NPC_HOME_AREA + i * 4) - k)); }
        else v = to_int(ctx, x);
        g_w32(ctx, o + NPC_HOME_INT + i * 4, v);
    }
    const u32 a = to_int(ctx, lfs(ctx, o + NPC_HOME_AREA_Z1));
    g_w32(ctx, o + NPC_HOME_INT_A, a);
    const u32 b = to_int(ctx, lfs(ctx, o + NPC_HOME_AREA_Z2));
    g_w32(ctx, o + NPC_HOME_INT_B, b);
    /* default visibility-test arguments (f32 400.0 / 20.0) */
    stfs(ctx, o + NPC_VIS_ARG1, lfs(ctx, ctx->gpr[2] - NPC_POOL_VIS_ARG1));
    stfs(ctx, o + NPC_VIS_ARG2, lfs(ctx, ctx->gpr[2] - NPC_POOL_VIS_ARG2));
    guest_call(ctx, PSO3_TObjNpcBase_SetInt2, o + OBJ_WALK_STATE);
    g_w32(ctx, o + 944, 0);
    g_w32(ctx, o + 948, 0);
    restore(ctx, 31, keep);
    ctx->gpr[3] = o;
    port_frame_leave(ctx, 0x20);
}

/* the seven model-REL NPC loaders: the REL (8004D21C) and its texture GVM (800FD360), both named from 803F0000+ */
static void load_rel_npc(CPUState* ctx, u32 rel_name, s32 rel_at, u32 gvm_name, s32 gvm_at) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, SMALL_DATA(rel_at), guest_call(ctx, K_Rel_Load, rel_name));
    g_w32(ctx, SMALL_DATA(gvm_at), guest_call(ctx, K_LoadGvm, gvm_name));
    port_frame_leave(ctx, 0x10);
}
/** 800A55B0 PSO3_Npc_LoadF00Body */
void port_Npc_LoadF00Body(CPUState* ctx) { load_rel_npc(ctx, 0x803F0000u - 18736, -22464, 0x803F0000u - 18716, -22460); }
/** 800A7FB4 PSO3_Npc_LoadA00Body */
void port_Npc_LoadA00Body(CPUState* ctx) { load_rel_npc(ctx, 0x803F0000u - 17992, -22368, 0x803F0000u - 17972, -22364); }
/** 800A8F88 PSO3_Npc_LoadH00Body */
void port_Npc_LoadH00Body(CPUState* ctx) { load_rel_npc(ctx, 0x803F0000u - 17504, -22296, 0x803F0000u - 17484, -22292); }
/** 800A915C PSO3_Npc_LoadH01Body */
void port_Npc_LoadH01Body(CPUState* ctx) { load_rel_npc(ctx, 0x803F0000u - 17448, -22288, 0x803F0000u - 17428, -22284); }
/** 800A9330 PSO3_Npc_LoadI00Body */
void port_Npc_LoadI00Body(CPUState* ctx) { load_rel_npc(ctx, 0x803F0000u - 17392, -22280, 0x803F0000u - 17372, -22276); }
/** 800A9504 PSO3_Npc_LoadB00Body */
void port_Npc_LoadB00Body(CPUState* ctx) { load_rel_npc(ctx, 0x803F0000u - 17336, -22272, 0x803F0000u - 17316, -22268); }
/** 800A7DE0 PSO3_TObjNpcHFW00_LoadAssets */
void port_TObjNpcHFW00_LoadAssets(CPUState* ctx) { load_rel_npc(ctx, 0x803F0000u - 18048, -22376, 0x803F0000u - 18028, -22372); }

/* a single-model NPC: a 1092-byte TBinModel loaded from the BML named at `name` (8001C990) */
static u32 load_bml(CPUState* ctx, u32 name) {
    u32 m = guest_call(ctx, K_SysAlloc, 1092);
    if (m) m = guest_call(ctx, K_TBinModel_LoadByName, m, 1, name, 0, 0, 0, 0);
    return m;
}
/* the hero / dark choice: r13-0x4408 nonzero selects the second name */
static void load_hero(CPUState* ctx, u32 light, u32 dark, s32 at) {
    port_frame_enter(ctx, 0x10);
    const u32 m = load_bml(ctx, g_u32(ctx, G_STORY_SIDE_WORD) ? dark : light);
    g_w32(ctx, SMALL_DATA(at), m);
    port_frame_leave(ctx, 0x10);
}
/** 802E0CA4 PSO3_TObjNpcHeroScientist_LoadModel */
void port_TObjNpcHeroScientist_LoadModel(CPUState* ctx) { load_hero(ctx, G_CARDRULER_HI + 14964, G_CARDRULER_HI + 15000, -15704); }
/** 802F552C PSO3_TObjNpcHeroAide_LoadModel */
void port_TObjNpcHeroAide_LoadModel(CPUState* ctx) { load_hero(ctx, G_CARDRULER_HI + 25192, G_CARDRULER_HI + 25224, -15224); }

/** 8027274C PSO3_TObjNpcWalkingMeka_Hero_LoadModel: the walking meka BML (8047E404) to r13-0x42B0, -0x42AC = 0. */
void port_TObjNpcWalkingMeka_Hero_LoadModel(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 m = load_bml(ctx, G_CARDRULER_HI - 7164);
    g_w32(ctx, G_HERO_BANK, m);
    g_w32(ctx, SMALL_DATA(-0x42AC), 0);
    port_frame_leave(ctx, 0x10);
}

/** 802F536C PSO3_TObjNpcHeroAide_GetModelEntry. r4 variant: model 0..2 of the aide's BML (r13-0x3B78). Hero side
 * (r13-0x4408 == 0): 0 -> 0, 1 / 2 -> 1, anything else -> 2; dark side: the variant itself, 0 outside 0..2. */
void port_TObjNpcHeroAide_GetModelEntry(CPUState* ctx) {
    s32 v = (s32)ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, G_STORY_SIDE_WORD) == 0) {
        if (v == 3 || v >= 3) v = 2;        /* cmpwi 3: equal or not below -> 2 */
        else if (v == 0) v = 0;
        else if (v < 0) v = 2;
        else v = 1;
    } else {
        if (v < 0) v = 0;
        if (v >= 3) v = 0;
    }
    guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_SD_HEROAIDE_MODEL), (u32)v);
    port_frame_leave(ctx, 0x10);
}

/** 8004AD00 PSO3_TObjEnemy_Ctor. r3 object: the enemy base (80017904), vtable 804389B8 (0x80440000 - 30408),
 * counters and links cleared, +824 = 0xFFFF, +830 = +812, five floats +852.. = r2-0x7698, flag 0x20000000 in +48
 * and bit 0 in +176. Returns the object. */
void port_TObjEnemy_Ctor(CPUState* ctx) {
    u32 keep[1];
    const u32 o = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    guest_call(ctx, PSO3_TObjEnemyBase_Ctor, o);
    const f64 k = lfs(ctx, ctx->gpr[2] - ENEMY_POOL_ZERO);
    g_w32(ctx, o + OBJ_VTABLE, 0x80440000u - 30408);
    g_w32(ctx, o, g_u32(ctx, G_VTBL_PTR_TOBJENEMY));
    g_w16(ctx, o + 824, 0xFFFF);
    g_w32(ctx, o + 872, 0); g_w32(ctx, o + 876, 0); g_w32(ctx, o + 880, 0); g_w32(ctx, o + 820, 0);
    g_w32(ctx, o + 832, 0); g_w32(ctx, o + 836, 0); g_w32(ctx, o + 840, 0); g_w32(ctx, o + 844, 0); g_w32(ctx, o + 848, 0);
    g_w16(ctx, o + 826, 0); g_w16(ctx, o + 828, 0);
    g_w16(ctx, o + 830, (u32)g_s16(ctx, o + 812));
    for (u32 i = 0; i < 5; i++) stfs(ctx, o + ENEMY_FLOATS + i * 4, k);
    g_w32(ctx, o + OBJ_FLAGS, g_u32(ctx, o + OBJ_FLAGS) | 0x20000000u);
    g_w32(ctx, o + OBJ_FLAGS2, g_u32(ctx, o + OBJ_FLAGS2) | 1);
    restore(ctx, 31, keep);
    ctx->gpr[3] = o;
    port_frame_leave(ctx, 0x10);
}

/** 80017904 PSO3_TObjEnemyBase_Ctor. r3 object: the object base (800A0EC0), vtable 80434590, the 16-word list
 * at +288 cleared (80017B24), the motion state +352 (8002A8AC), five 12-byte entries at +596 constructed
 * (803403D0 with 8000FB84 ... the original's array constructor), the vtable's +32 init, all the state fields
 * cleared, the motion state given the object's id (+28, 8002A7E8), 80017AE4(o, 0), the five entries reset
 * (8000FB84), four links reset (8000FC50), then 80017AD8 and 80017ACC. Returns the object. */
void port_TObjEnemyBase_Ctor(CPUState* ctx) {
    u32 keep[3];
    const u32 o = ctx->gpr[3];
    frame(ctx, 0x20, 29, 0x14, keep);
    ctx->gpr[31] = o;
    guest_call(ctx, PSO3_TObjMotion_Ctor, o);
    g_w32(ctx, o + OBJ_VTABLE, 0x80430000u + 17808);
    guest_call(ctx, PSO3_Object_ProcessI, o + OBJ_LIST);
    guest_call(ctx, PSO3_V2Crypt_InitZero, o + OBJ_MOTION);
    guest_call(ctx, SDK___construct_array, o + OBJ_PARTS, 0x80010000u + 31476, 0, 12, 5);
    g_w32(ctx, o + 144, o + OBJ_LIST);
    g_w16(ctx, o + 806, 0);
    /* the vtable's init (bctrl through +32 of the vtable at +24) */
    guest_call(ctx, g_u32(ctx, g_u32(ctx, o + OBJ_VTABLE) + 32), o);
    g_w32(ctx, o + 688, 0); g_w32(ctx, o + 680, 0); g_w32(ctx, o + 788, 0); g_w32(ctx, o + 792, 0); g_w32(ctx, o + 796, 0);
    static const u16 halves[] = {702, 700, 814, 812, 698, 696, 282, 712, 704, 714, 706, 716, 708, 718, 710, 722, 720};
    for (u32 i = 0; i < sizeof halves / sizeof *halves; i++) g_w16(ctx, o + halves[i], 0);
    g_w32(ctx, o + 736, 0);
    static const u16 halves2[] = {752, 750, 748, 746, 744, 762, 760, 758, 756, 754};
    for (u32 i = 0; i < sizeof halves2 / sizeof *halves2; i++) g_w16(ctx, o + halves2[i], 0);
    guest_call(ctx, PSO3_V2Crypt_Init, o + OBJ_MOTION, mem_read16(ctx, o + OBJ_ID));
    g_w32(ctx, o + 740, 0);
    guest_call(ctx, PSO3_TObjEnemyBase_OrElementFlags2E4, o, 0);
    g_w16(ctx, o + 804, 0);
    g_w16(ctx, o + 728, 0xFFFF);
    for (u32 i = 0; i < 6; i++) g_w8(ctx, o + 272 + i, 0);
    for (u32 i = 0; i < 5; i++) {
        ctx->gpr[29] = i; ctx->gpr[30] = i * 12;
        guest_call(ctx, PSO3_Vec3_Zero, o + OBJ_PARTS + i * 12);
    }
    g_w16(ctx, o + 278, 0);
    g_w16(ctx, o + 280, 0);
    g_w16(ctx, o + 726, 0xFFFF);
    guest_call(ctx, PSO3_List_InitFour, o);
    g_w32(ctx, o + 816, 0);
    guest_call(ctx, PSO3_TObjEnemyBase_SetU16_96, o);
    guest_call(ctx, PSO3_TObjEnemyBase_ClearU16_11C, o);
    restore(ctx, 29, keep);
    ctx->gpr[3] = o;
    port_frame_leave(ctx, 0x20);
}

/** 8000FC50 PSO3_List_InitFour: 8000FC94(r3, i) for i = 0..3. */
void port_List_InitFour(CPUState* ctx) {
    u32 keep[2];
    const u32 o = ctx->gpr[3];
    frame(ctx, 0x10, 30, 0x8, keep);
    for (u32 i = 0; i < 4; i++) guest_call(ctx, PSO3_Struct_SetFFFFAtFc, o, i);
    restore(ctx, 30, keep);
    port_frame_leave(ctx, 0x10);
}

/* r3 -> callee(r3), returns r3 */
static void thunk_self(CPUState* ctx, u32 callee) {
    u32 keep[1];
    const u32 o = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    guest_call(ctx, callee, o);
    restore(ctx, 31, keep);
    ctx->gpr[3] = o;
    port_frame_leave(ctx, 0x10);
}
/** 80017AF4 PSO3_Vec3_Zero_Thunk: 8000FB84(r3), returns r3. */
void port_Vec3_Zero_Thunk(CPUState* ctx) { thunk_self(ctx, PSO3_Vec3_Zero); }
/** 80017B24 PSO3_Object_ProcessI: 80017B54(r3), returns r3. */
void port_Object_ProcessI(CPUState* ctx) { thunk_self(ctx, PSO3_Array_Clear16Words); }
/** 80019A7C PSO3_Bits32_Ctor: 80019AAC(r3), returns r3. */
void port_Bits32_Ctor(CPUState* ctx) { thunk_self(ctx, PSO3_Bits32_Clear_80019AAC); }

/** 80017B54 PSO3_Array_Clear16Words: sixteen words at r3 = 0. */
void port_Array_Clear16Words(CPUState* ctx) {
    for (u32 i = 0; i < 16; i++) g_w32(ctx, ctx->gpr[3] + i * 4, 0);
}

/** 801A5324 PSO3_TObjNpcEnemy_DrawByKind. r3 NPC: by the kind (+2 of the model entry at +952): 0 the chunk model
 * +52 drawn with 80393ADC, 2 the same with 80389B50, 1 800A0704, 3 800A0784, anything else nothing. */
void port_TObjNpcEnemy_DrawByKind(CPUState* ctx) {
    u32 keep[1];
    const u32 o = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    const s32 kind = (s32)mem_read16(ctx, g_u32(ctx, o + NPC_MODEL_ENTRY) + 2);
    if (kind == NPC_KIND_PLAIN || kind == NPC_KIND_ENVMAP) {
        guest_call(ctx, PSO3_Nj_MotionRotAltInterpOn_80393FE4);
        guest_call(ctx, kind == NPC_KIND_ENVMAP ? PSO3_Nj_DrawObjectEnvMap_80393ADC : PSO3_Nj_DrawObject_80389B50, g_u32(ctx, o + OBJ_MODEL));
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha_8009F584);
        guest_call(ctx, PSO3_Nj_MotionRotAltInterpOff_80393FF0);
    } else if (kind == NPC_KIND_SKINNED) {
        guest_call(ctx, PSO3_TObjMotion_DrawSkinned);
    } else if (kind == NPC_KIND_MOTION_BLEND) {
        guest_call(ctx, PSO3_Nj_DrawMotionWithBlendA);
    }
    restore(ctx, 31, keep);
    port_frame_leave(ctx, 0x10);
}

/** 801A53BC PSO3_TObjNpcEnemy_Render. r3 NPC with a model entry (+952): when the visibility test (vtable +40
 * with +920 / +924) passes and the draw mode +912 is 1: the model matrix (8008EDA0), the fog bit of r13-0x3194 for
 * fogged NPCs (801A50B8), the texture list +36, the transform (+56) and scale (the entry's +4 with r2-0x5108),
 * the motion +96, the model by kind (801A5324), then the state restored (8008ECB8) and 80010198(o, 0, 0). */
void port_TObjNpcEnemy_Render_npc(CPUState* ctx) {
    u32 keep[1];
    const u32 o = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    if (g_u32(ctx, o + NPC_MODEL_ENTRY)) {
        const u32 vt = g_u32(ctx, o + OBJ_VTABLE);
        ctx->fpr[1] = ctx->ps1[1] = lfs(ctx, o + NPC_VIS_ARG1);
        ctx->fpr[2] = ctx->ps1[2] = lfs(ctx, o + NPC_VIS_ARG2);
        if (guest_call(ctx, g_u32(ctx, vt + 40), o) && g_u32(ctx, o + NPC_DRAW_MODE) == 1) {
            guest_call(ctx, PSO3_TObjEnemyBase_ApplyObjectLighting_8008EDA0, o);
            if (guest_call(ctx, PSO3_TObjNpcEnemy_IsIdNot3F, o)) g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | 1);
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, o + OBJ_TEXLIST));
            guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, 0);
            guest_call(ctx, PSO3_Nj_TranslateV_80387300, 0, o + OBJ_POS);
            const f64 s = lfs(ctx, ctx->gpr[2] - NPC_POOL_SCALE_BASE);
            ctx->fpr[1] = ctx->ps1[1] = s;
            ctx->fpr[3] = ctx->ps1[3] = s;
            ctx->fpr[2] = ctx->ps1[2] = lfs(ctx, g_u32(ctx, o + NPC_MODEL_ENTRY) + 4);
            guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0, g_u32(ctx, o + NPC_MODEL_ENTRY));
            guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, o + OBJ_ANGLE_Y));
            guest_call(ctx, PSO3_TObjNpcEnemy_DrawByKind, o);
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            if (guest_call(ctx, PSO3_TObjNpcEnemy_IsIdNot3F, o)) g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) & ~1u);
            guest_call(ctx, PSO3_Light_ApplySceneLight_8008ECB8);
            guest_call(ctx, PSO3_Screen_DrawTransformedBorderQuads, o, 0, 0);
        }
    }
    restore(ctx, 31, keep);
    port_frame_leave(ctx, 0x10);
}

/* ---- release paths: the NPC class's model (8001C7F8(model, 1)) and its pointer cleared ---- */
static void release_model(CPUState* ctx, s32 at) {
    port_frame_enter(ctx, 0x10);
    const u32 m = g_u32(ctx, SMALL_DATA(at));
    if (m) { guest_call(ctx, K_Motion_Release, m, 1); g_w32(ctx, SMALL_DATA(at), 0); }
    port_frame_leave(ctx, 0x10);
}
void port_TObjNpcFemaleBase_Release(CPUState* ctx) { release_model(ctx, -22440); }   /* PSO3_TObjNpcMaleBase_Release ... */
void port_TObjNpcFemaleChild_Release(CPUState* ctx) { release_model(ctx, -22432); }
void port_TObjNpcFemaleDwarf_Release(CPUState* ctx) { release_model(ctx, -22424); }
void port_TObjNpcFemaleFat_Release(CPUState* ctx) { release_model(ctx, -22416); }
void port_TObjNpcFemaleMacho_Release(CPUState* ctx) { release_model(ctx, -22408); }
void port_TObjNpcFemaleOld_Release(CPUState* ctx) { release_model(ctx, -22400); }
void port_TObjNpcFemaleTall_Release(CPUState* ctx) { release_model(ctx, -22392); }
void port_TObjNpcMaleBase_Release(CPUState* ctx) { release_model(ctx, -22352); }
void port_TObjNpcMaleChild_Release(CPUState* ctx) { release_model(ctx, -22344); }
void port_TObjNpcMaleDwarf_Release(CPUState* ctx) { release_model(ctx, -22336); }
void port_TObjNpcMaleFat_Release(CPUState* ctx) { release_model(ctx, -22328); }
void port_TObjNpcMaleMacho_Release(CPUState* ctx) { release_model(ctx, -22320); }
void port_TObjNpcMaleOld_Release(CPUState* ctx) { release_model(ctx, -22312); }
void port_TObjNpcMaleTall_Release(CPUState* ctx) { release_model(ctx, -22304); }
void port_TObjNpcSoldierBase_Release(CPUState* ctx) { release_model(ctx, -22264); }
void port_TObjNpcSoldierMacho_Release(CPUState* ctx) { release_model(ctx, -22256); }
void port_TObjNpcWalkingMeka_Hero_ReleaseModel(CPUState* ctx) { release_model(ctx, -17072); }   /* WalkingMeka_Hero_ReleaseModel */
void port_TObjNpcHeroAide_ReleaseModel(CPUState* ctx) { release_model(ctx, -15224); }   /* HeroAide_ReleaseModel */

/** 800A7D8C PSO3_TObjNpcHFW00_ReleaseAssets: its GVM (r13-0x5764: textures released, buffer freed) and its REL
 * (r13-0x5768, 8004CCAC), both pointers cleared. */
void port_TObjNpcHFW00_ReleaseAssets(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, G_NPC_HFW00_GVM)) {
        guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, g_u32(ctx, G_NPC_HFW00_GVM));
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, G_NPC_HFW00_GVM));
        g_w32(ctx, G_NPC_HFW00_GVM, 0);
    }
    if (g_u32(ctx, G_NPC_HFW00_REL)) {
        guest_call(ctx, PSO3_FileCache_ReleaseByOwner, g_u32(ctx, G_NPC_HFW00_REL));
        g_w32(ctx, G_NPC_HFW00_REL, 0);
    }
    port_frame_leave(ctx, 0x10);
}
