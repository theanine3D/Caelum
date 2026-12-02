/* Batch85 readable ports: 2026-11-10 recordings audit (Modkit-useful, larger ready functions) (pso_ep3_ports_batch85.md). */
#include "port.h"

/* Names the helpers below need before the per-subsystem blocks (the blocks further down use them too). */
enum {
    DREC_COLOR_A    = 0x14,   /* card-draw record: four f32 colour channels 0..1 (same record as in battle_ctx.c) */
    DREC_COLOR_B    = 0x18,
    DREC_COLOR_C    = 0x1C,
    DREC_COLOR_D    = 0x20,
    NJNODE_MODEL    = 0x04,   /* Ninja node: -> model (0 = none) */
    NJNODE_POS      = 0x08,   /* Ninja node: f32[3] translation */
    NJNODE_CHILD    = 0x2C,   /* Ninja node: -> first child node */
    NJMODEL_CENTER  = 0x14,   /* Ninja model: f32[3] bounding sphere centre */
    STAGECOMP_PROPS = 0x430,  /* stage component / model bank: table of the stage's models/node trees (16-byte rows) */
    SEPROP_STRIDE   = 0x10,   /* bytes per row of STAGECOMP_PROPS */
    SEPROP_OBJ      = 0x08,   /* row: -> the prop's node tree */
    TOWER_SD_MODELS = -0x4298,      /* small data: -> model bank (part table at STAGECOMP_PROPS) */
    TOWER_YAW       = 0x10,   /* prop: s32 rotation about Y */
    CULLOBJ_FLAGS   = 0x30,   /* scene object: u32 flags (CULL_FLAG_*) */
    CULLSELF_VISIBLE_N = 0x1C,  /* this scene: u32 number of visible objects counted this frame */
    CULL_FLAG_VISIBLE = 0x00010000,  /* set when the object is visible this frame */
    TARGETS_COUNT   = 0x80,   /* tech-area target list: s32 number of entries (objects at +0, hit info at +0x40) */
    TARGET_RECORD_HIT_INFO = 0x40,  /* target list: hit-info words, parallel to the objects */
    MOVER_FROM      = 0x60,   /* camera mover: f32[3] look-at path start */
    MOVER_TO        = 0x6C,   /* camera mover: f32[3] look-at path end */
};

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
/* Batch85 group 1: box faces, card sprites, tower prop render, deck edit card callback, camera path. */

/* group 1 helpers */
static float a85_g1_c(CPUState* c, s32 off) { return g_f32(c, GUEST_R2 + (u32)off); }   /* lfs off(r2) */
static float a85_g1_sd(CPUState* c, s32 off) { return g_f32(c, SMALL_DATA(off)); }            /* lfs off(r13) */
static void a85_g1_ctiw(CPUState* c, unsigned d, unsigned b) {                          /* fctiwz d, b */
    union { u64 u; double d; } x;
    u64 res;
    if (ppc_fctiw(c, c->fpr[b], true, &res)) { x.u = res; c->fpr[d] = x.d; }
}
static void a85_g1_stfd(CPUState* c, u32 a, unsigned r) {                               /* stfd r, a */
    union { u64 u; double d; } x;
    x.d = c->fpr[r];
    g_w32(c, a, (u32)(x.u >> 32));
    g_w32(c, a + 4, (u32)x.u);
}
static void a85_g1_rf(CPUState* c, unsigned r, double a, double b) { c->fpr[r] = a; c->ps1[r] = (float)b; }   /* psq_l + lfd restore */
/* the four fctiwz'd colour channels packed as 0xAARRGGBB-style word (used by the two card draw functions) */
static u32 a85_g1_pack(CPUState* c, u32 sp, u32 self, double f4) {
    set_fpr(c, 4, f4);
    set_fpr(c, 1, g_f32(c, self + DREC_COLOR_A));
    set_fpr(c, 0, g_f32(c, self + DREC_COLOR_B));
    set_fpr(c, 2, g_f32(c, self + DREC_COLOR_C));
    set_fpr(c, 1, (float)(c->fpr[4] * c->fpr[1]));
    set_fpr(c, 0, (float)(c->fpr[4] * c->fpr[0]));
    set_fpr(c, 3, g_f32(c, self + DREC_COLOR_D));
    set_fpr(c, 2, (float)(c->fpr[4] * c->fpr[2]));
    set_fpr(c, 3, (float)(c->fpr[4] * c->fpr[3]));
    a85_g1_ctiw(c, 1, 1);
    a85_g1_ctiw(c, 0, 0);
    a85_g1_ctiw(c, 2, 2);
    a85_g1_stfd(c, sp + 0x150, 1);
    a85_g1_ctiw(c, 1, 3);
    a85_g1_stfd(c, sp + 0x158, 0);
    const u32 r4 = g_u32(c, sp + 0x154);
    a85_g1_stfd(c, sp + 0x148, 2);
    const u32 r0 = g_u32(c, sp + 0x15C);
    a85_g1_stfd(c, sp + 0x140, 1);
    const u32 r5 = g_u32(c, sp + 0x14C);
    const u32 r6 = g_u32(c, sp + 0x144);
    return r6 | ((r5 << 8) | ((r4 << 24) | (r0 << 16)));
}
/* one tower-part block: GetEntryAux0C(idx); SetTexList; Push; Translate(part+8); RotateY; DrawModel; Pop */
static void a85_g1_tp(CPUState* c, u32 self, u32 idx) {
    const u32 aux = guest_call(c, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(c, SMALL_DATA(TOWER_SD_MODELS)), idx);
    guest_call(c, PSO3_Nj_SetTexList_80388E20, aux);
    const u32 part = g_u32(c, g_u32(c, g_u32(c, SMALL_DATA(TOWER_SD_MODELS)) + STAGECOMP_PROPS) + idx * SEPROP_STRIDE + SEPROP_OBJ);
    c->gpr[23] = part;
    guest_call(c, PSO3_Nj_PushMatrix_803881B4);
    guest_call(c, PSO3_Nj_Translate_80388288, part + NJNODE_POS);
    guest_call(c, PSO3_Nj_RotateY_80387898, 0, g_u32(c, self + TOWER_YAW));
    guest_call(c, PSO3_Nj_DrawModel_80389BF0, g_u32(c, part + NJNODE_MODEL));
    guest_call(c, PSO3_Nj_PopMatrix_80388200);
}
/* DrawModel / DrawObject of a part when the pointers are set */
static void a85_g1_drawopt(CPUState* c, u32 part) {
    u32 r3 = g_u32(c, part + NJNODE_MODEL);
    c->gpr[3] = r3;
    if (r3) guest_call(c, PSO3_Nj_DrawModel_80389BF0, r3);
    r3 = g_u32(c, part + NJNODE_CHILD);
    c->gpr[3] = r3;
    if (r3) guest_call(c, PSO3_Nj_DrawObject_80389B50, r3);
}

/* helper from draft 2 */
/* Batch85 group 2 draft: thunks, quest ops, board view, card draw, deck check, two constructors. */

/* fctiwz (toward zero) of `v`, then `stfd` of the 64-bit result at `at`; returns the low word, *reg gets the register image */
static u32 a85_g2_ctiwz(CPUState* c, double v, u32 at, double* reg) {
    u64 r = 0;
    union { u64 u; double d; } x;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("a85g2: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    x.u = r;
    if (reg) *reg = x.d;
    return (u32)r;
}
/* the stored image of a nonvolatile FPR (psq_st/psq_l round-trip): the second lane comes back as a single */
static void a85_g2_restf(CPUState* c, unsigned r, double fpr, double ps1) { c->fpr[r] = fpr; c->ps1[r] = (double)(float)ps1; }

/* helper from draft 3 */
static void a85_g3_mark_visible(CPUState* ctx, u32 obj, u32 self) {
    g_w32(ctx, obj + CULLOBJ_FLAGS, g_u32(ctx, obj + CULLOBJ_FLAGS) | CULL_FLAG_VISIBLE);
    g_w32(ctx, self + CULLSELF_VISIBLE_N, g_u32(ctx, self + CULLSELF_VISIBLE_N) + 1);
}
static void a85_g3_clear_visible(CPUState* ctx, u32 addr) {
    g_w32(ctx, addr, g_u32(ctx, addr) & ~(u32)CULL_FLAG_VISIBLE);
}

/* helper from draft 3 */
static u32 a85_g3_humor_index(s32 id) {
    switch (id) {
    case 1: return 4;     case 2: return 3;     case 3: return 0xA;   case 5: return 0xD;
    case 6: return 0xB;   case 7: return 0x16;  case 8: return 0xE;   case 0x110: return 5;
    case 0x111: return 8; case 0x112: return 6; case 0x113: return 7; case 0x114: return 9;
    case 0x115: return 0xC; case 0x116: return 0x10; case 0x117: return 0x12; case 0x118: return 0x17;
    case 0x119: return 0x18; case 0x11A: return 0x11; case 0x11B: return 0x13; case 0x11C: return 0x15;
    case 0x11D: return 0xF; case 0x11E: return 0x14; case 0x11F: return 0x19;
    default: return 2;
    }
}

/* helper from draft 4 */
/* Batch85 group 4: card figure / card draw / flashlight / card rules / dice layout / ability list. */
#define G4_R(n) (ctx->gpr[n])
#define G4_LFS(d, a) set_fpr(ctx, (d), g_f32(ctx, (a)))
#define G4_FSUB(d, a, b) set_fpr(ctx, (d), (float)(ctx->fpr[a] - ctx->fpr[b]))
#define G4_FADD(d, a, b) set_fpr(ctx, (d), (float)(ctx->fpr[a] + ctx->fpr[b]))
#define G4_FMUL(d, a, b) set_fpr(ctx, (d), (float)(ctx->fpr[a] * ctx->fpr[b]))
#define G4_FDIV(d, a, b) set_fpr(ctx, (d), (float)(ctx->fpr[a] / ctx->fpr[b]))
#define G4_STFS(r, a) write_f32(ctx, (a), ctx->fpr[r])
#define G4_SAVE(lo) u32 a85_g4_sv[32]; for (unsigned a85_g4_i = (lo); a85_g4_i < 32; a85_g4_i++) a85_g4_sv[a85_g4_i] = ctx->gpr[a85_g4_i];
#define G4_REST(lo) for (unsigned a85_g4_i = (lo); a85_g4_i < 32; a85_g4_i++) ctx->gpr[a85_g4_i] = a85_g4_sv[a85_g4_i];
#define G4_FSAVE(lo) double a85_g4_fv[32], a85_g4_pv[32]; for (unsigned a85_g4_j = (lo); a85_g4_j < 32; a85_g4_j++) { a85_g4_fv[a85_g4_j] = ctx->fpr[a85_g4_j]; a85_g4_pv[a85_g4_j] = ctx->ps1[a85_g4_j]; }
#define G4_FREST(lo) for (unsigned a85_g4_j = (lo); a85_g4_j < 32; a85_g4_j++) { ctx->fpr[a85_g4_j] = a85_g4_fv[a85_g4_j]; ctx->ps1[a85_g4_j] = a85_g4_pv[a85_g4_j]; }

/* fmadds / fmsubs / fnmsubs: dest = +-(fpr[a] * fpr[m] +- fpr[b]) rounded to single */
static void a85_g4_fma(CPUState* c, unsigned d, unsigned a, unsigned m, unsigned b, int sub, int neg) {
    double value;
    if (ppc_fma(c, c->fpr[a], c->fpr[m], c->fpr[b], true, sub != 0, neg != 0, &value)) set_fpr(c, d, value);
}
/* fmadd (double precision), result only in the FPR */
static void a85_g4_fmadd(CPUState* c, unsigned d, unsigned a, unsigned m, unsigned b) {
    double value;
    if (ppc_fma(c, c->fpr[a], c->fpr[m], c->fpr[b], false, false, false, &value)) c->fpr[d] = value;
}
/* int -> double trick: stw 0x43300000 at addr, stw (value ^ 0x80000000) at addr+4, lfd fpr[d] */
static void a85_g4_i2d(CPUState* c, unsigned d, u32 addr, u32 value) {
    g_w32(c, addr, 0x43300000u);
    g_w32(c, addr + 4, value ^ 0x80000000u);
    c->fpr[d] = read_f64(c, addr);
}
/* fctiwz fpr[d], fpr[b] */
static void a85_g4_ctiwz(CPUState* c, unsigned d, unsigned b) {
    u64 converted;
    if (ppc_fctiw(c, c->fpr[b], true, &converted)) {
        union { u64 u; double d; } v = { converted };
        c->fpr[d] = v.d;
    }
}
/* stfd fpr[r], addr */
static void a85_g4_stfd(CPUState* c, u32 addr, unsigned r) {
    union { double d; u64 u; } v = { c->fpr[r] };
    g_w32(c, addr, (u32)(v.u >> 32));
    g_w32(c, addr + 4, (u32)v.u);
}

/* helper from draft 5 */
/* Batch85 group 5 ports (drafted for the merge step; header and set_fpr/write_f32/read_f64/fmadds_to_fpr helpers come from the brief). */

/* fctiwz f<dest>, v; stfd f<dest>, at(r1): returns the low word the original reloads with lwz at+4 */
static u32 a85_g5_ctiw(CPUState* c, unsigned dest, double v, u32 at) {
    u64 r = 0;
    if (ppc_fctiw(c, v, true, &r)) { union { u64 u; double d; } x; x.u = r; c->fpr[dest] = x.d; }
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* the hit-list append used by PSO3_TechArea_CollectTargets: returns 1 when the list is full (count forced to 15) */
static int a85_g5_push(CPUState* ctx, u32 base, u32 hit, u32 obj) {
    u32 i = g_u32(ctx, base + TARGETS_COUNT);
    g_w32(ctx, base + TARGET_RECORD_HIT_INFO + i * 4, hit);
    i = g_u32(ctx, base + TARGETS_COUNT);
    g_w32(ctx, base + i * 4, obj);
    i = g_u32(ctx, base + TARGETS_COUNT) + 1;
    g_w32(ctx, base + TARGETS_COUNT, i);
    if ((s32)i >= 0x10) { g_w32(ctx, base + TARGETS_COUNT, 0xF); return 1; }
    return 0;
}

/* one "obj[off] += f31 * sd + sd(-0x6B3C)" step of the tower light adjust (fmadds f1 = f31*f2 + f1, then fadds) */
static void a85_g5_light_add(CPUState* ctx, u32 obj, u32 off, s32 sdoff) {
    set_fpr(ctx, 2, g_f32(ctx, SMALL_DATA(sdoff)));
    set_fpr(ctx, 1, g_f32(ctx, G_TOWER_LIGHT_ADD_BIAS));
    set_fpr(ctx, 3, g_f32(ctx, obj + off));
    fmadds_to_fpr(ctx, 1, 31, 2, 1);
    set_fpr(ctx, 1, (float)(ctx->fpr[3] + ctx->fpr[1]));
    write_f32(ctx, obj + off, ctx->fpr[1]);
}

/* "if (obj[off] > 1.0f) obj[off] = 1.0f" with f1 left holding the loaded value */
static void a85_g5_light_clamp(CPUState* ctx, u32 obj, u32 off) {
    const double v = g_f32(ctx, obj + off);
    set_fpr(ctx, 1, v);
    const double lim = g_f32(ctx, GUEST_R2 - 0x3C50);
    if (v > lim) write_f32(ctx, obj + off, lim);
}

/* camera mover: dst[k] = a[k] * (1 - t) + b[k] * t for the vectors at self+MOVER_FROM / self+MOVER_TO */
static void a85_g5_lerp(CPUState* ctx, u32 self, u32 dst, double t) {
    set_fpr(ctx, 4, t);
    const double f3 = (float)(g_f32(ctx, GUEST_R2 - 0x2CDC) - t);
    for (u32 k = 0; k < 3; k++) {
        const double a = g_f32(ctx, self + MOVER_FROM + 4 * k), b = g_f32(ctx, self + MOVER_TO + 4 * k);
        set_fpr(ctx, 0, (float)(b * t));
        set_fpr(ctx, 2, a);
        set_fpr(ctx, 3, f3);
        fmadds_to_fpr(ctx, 0, 2, 3, 0);
        write_f32(ctx, dst + 4 * k, ctx->fpr[0]);
    }
}

/* TObjEnemy: object layout used by the forwarding thunk. */
enum {
    ENEMY_VTABLE   = 0x18,    /* -> virtual method table */
    ENEMY_VSLOT_80 = 0x140,   /* vtable byte offset of the forwarded virtual method (index 0x140 / 4) */
};

/** 8004A508 PSO3_TObjEnemy_ForwardToSlot80 (11 instructions). Calls the virtual method at vtable offset 0x140 with the same arguments. */
void port_TObjEnemy_ForwardToSlot80(CPUState* ctx) {
    /* keep all six argument registers: they are forwarded unchanged */
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7], arg8 = ctx->gpr[8];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* method = self->vtable[0x140 / 4] */
    const u32 method = g_u32(ctx, g_u32(ctx, self + ENEMY_VTABLE) + ENEMY_VSLOT_80);
    ctx->gpr[12] = method; ctx->ctr = method;
    /* mtctr/bctrl style call: r12 and CTR hold the target as in the original */
    guest_call(ctx, method, self, arg4, arg5, arg6, arg7, arg8);
    port_frame_leave(ctx, 0x10);
}

/** 80077ED8 PSO3_TItemPmtManager_InitItemPMTAndDrop (11 instructions). Loads the item PMT, creates the item-drop object and stores it in the global. */
void port_TItemPmtManager_InitItemPMTAndDrop(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* load the item parameter table (ItemPMT) */
    guest_call(ctx, PSO3_ItemPMT_Load);
    /* create the item-drop object and publish it in the small-data global */
    const u32 drop = guest_call(ctx, PSO3_TItemDrop_Create, 0);
    g_w32(ctx, G_ITEM_DROP_OBJ, drop);
    port_frame_leave(ctx, 0x10);
}

/* TItem object layout. */
enum {
    ITEM_OWNER_ID = 0x7CC,   /* embedded owner id record (validated by ValidatedId0_OrZero) */
};

/** 80078FB4 PSO3_TItem_GetOwnerTechKind (9 instructions). Tail-style call: returns PSO3_ValidatedId0_OrZero(this + 0x7CC). */
void port_TItem_GetOwnerTechKind(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the owner id lives at item + 0x7CC; the callee result stays in r3 for our caller */
    guest_call(ctx, PSO3_ValidatedId0_OrZero, self + ITEM_OWNER_ID);
    port_frame_leave(ctx, 0x10);
}

/** 800B266C PSO3_TObjEnemy_RunCollisions (13 instructions). Collides the enemy with the players, then with other enemies. */
void port_TObjEnemy_RunCollisions(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r31 holds this across the two calls, as in the original */
    ctx->gpr[31] = self;
    /* first against the players, then against the other enemies */
    guest_call(ctx, PSO3_TObjEnemyBase_CollideWithPlayers, self);
    guest_call(ctx, PSO3_TObjEnemyBase_CollideWithEnemies, self);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TObjMapCsn (map collision box): object fields and the face-record layout built by BuildBoxFaces. */
enum {
    CSN_YAW          = 0x60,   /* s32 rotation about Y (angle units) */
    CSN_SIZE_X       = 0x68,   /* f32 box size along X (half = size * 0.5) */
    CSN_SIZE_Y       = 0x6C,   /* f32 box height (used as is) */
    CSN_SIZE_Z       = 0x70,   /* f32 box size along Z (half = size * 0.5) */
    CSN_FACE_TYPE    = 0x88,   /* u32 value copied into every face record (+6) */
    CSN_FACES        = 0xD4,   /* 8 face records, stride CSN_FACE_STRIDE */
    CSN_CORNERS      = 0x1F4,  /* 8 world-space corner points (3 x f32 each) */
    CSN_POS          = 0x38,   /* f32[3] world position of the box */
    CSN_CORNER_SIZE  = 0xC,    /* bytes per corner point */
    CSN_FACE_STRIDE  = 0x24,   /* bytes per face record */
    FACE_VERT0       = 0x0,    /* face: u16 corner index 0 */
    FACE_VERT1       = 0x2,    /* face: u16 corner index 1 */
    FACE_VERT2       = 0x4,    /* face: u16 corner index 2 */
    FACE_TYPE        = 0x6,    /* face: u16 type copied from CSN_FACE_TYPE */
    FACE_NORMAL      = 0x8,    /* face: f32[3] normal (CalcVector of the direction table) */
    FACE_CENTRE      = 0x14,   /* face: f32[3] centroid of the three corners */
    FACE_RADIUS_SQ   = 0x20,   /* face: f32 squared bounding radius */
    STK_BOX_LOCAL    = 0x2C,   /* stack: 8 local corner points before the transform */
    STK_BOX_TRI0     = 0x08,   /* stack: scratch copy of corner 0 of the current face */
    STK_BOX_TRI1     = 0x14,   /* stack: scratch copy of corner 1 */
    STK_BOX_TRI2     = 0x20,   /* stack: scratch copy of corner 2 */
};

/** 800BD9B4 PSO3_TObjMapCsn_BuildBoxFaces (153 instructions). Builds the 8 box corner points and the 8 face records (normal, centre, radius^2). */
void port_TObjMapCsn_BuildBoxFaces(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 sv[7];
    for (int i = 0; i < 7; i++) sv[i] = ctx->gpr[25 + i];
    const double sv31 = ctx->fpr[31], sv31b = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0xC0);
    port_save_fpr(ctx, sp + 0xB0, 31);
    /* step 1: local box corners on the stack: half sizes (f32 0.5 * size) with +-X, +-Z around 0 */
    ctx->gpr[25] = self;
    float f1 = a85_g1_c(ctx, -0x6B20);   /* f32 0.5 */
    float f0 = g_f32(ctx, self + CSN_SIZE_X);
    const float f3 = a85_g1_c(ctx, -0x6B1C);   /* f32 0.0: the bottom of the box */
    const float f5 = f1 * f0;
    const u32 faceTab = 0x8044EF20u;   /* lis -0x7fbb; addi -0x10e0 */
    const u32 dirTab = 0x8044EF38u;    /* lis -0x7fbb; addi -0x10c8 */
    ctx->gpr[28] = faceTab;
    ctx->gpr[26] = dirTab;
    ctx->gpr[27] = self + CSN_FACES;
    write_f32(ctx, sp + 0x30, f3);
    const float f4 = -f5;
    write_f32(ctx, sp + STK_BOX_LOCAL, f4);
    f0 = g_f32(ctx, self + CSN_SIZE_Z);
    float f2 = f1 * f0;
    write_f32(ctx, sp + 0x38, f4);
    write_f32(ctx, sp + 0x34, f2);
    f0 = -f2;
    f1 = g_f32(ctx, self + CSN_SIZE_Y);
    write_f32(ctx, sp + 0x3C, f1);
    write_f32(ctx, sp + 0x40, f2);
    write_f32(ctx, sp + 0x44, f5);
    write_f32(ctx, sp + 0x48, f1);
    write_f32(ctx, sp + 0x4C, f2);
    write_f32(ctx, sp + 0x50, f5);
    write_f32(ctx, sp + 0x54, f3);
    write_f32(ctx, sp + 0x58, f2);
    write_f32(ctx, sp + 0x5C, f4);
    write_f32(ctx, sp + 0x60, f3);
    write_f32(ctx, sp + 0x64, f0);
    write_f32(ctx, sp + 0x68, f4);
    write_f32(ctx, sp + 0x6C, f1);
    write_f32(ctx, sp + 0x70, f0);
    write_f32(ctx, sp + 0x74, f5);
    write_f32(ctx, sp + 0x78, f1);
    write_f32(ctx, sp + 0x7C, f0);
    write_f32(ctx, sp + 0x80, f5);
    write_f32(ctx, sp + 0x84, f3);
    write_f32(ctx, sp + 0x88, f0);
    /* step 2: transform the local corners into world space (push matrix, translate to the box, rotate by yaw) */
    ctx->gpr[3] = G_NJ_ENVMAP_MATRIX;   /* lis -0x7fac; addi -0x2cc0 */
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);
    guest_call(ctx, PSO3_Nj_TranslateV_80387300, 0, self + CSN_POS);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + CSN_YAW));
    for (u32 i = 0, off = 0; i < 8; i++, off += 0xC) {
        ctx->gpr[30] = i;
        ctx->gpr[29] = off;
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_BOX_LOCAL + off, self + CSN_CORNERS + off);
    }
    /* step 3: the eight face records; f32 3.0 averages the three corners for the centre */
    set_fpr(ctx, 31, a85_g1_c(ctx, -0x6B18));
    const float div = (float)ctx->fpr[31];
    u32 r28 = faceTab, r26 = dirTab, r27 = self + CSN_FACES;
    ctx->gpr[31] = sp + 0x14;
    for (u32 i = 0; i < 8; i++) {
        ctx->gpr[30] = sp + 0x20;
        ctx->gpr[29] = i;
        g_w16(ctx, r27, (u32)g_s8(ctx, r28));
        g_w16(ctx, r27 + 2, (u32)g_s8(ctx, r28 + 1));
        const u32 r0b = (u32)g_s8(ctx, r28 + 2);
        r28 += 3;
        g_w16(ctx, r27 + 4, r0b);
        ctx->gpr[28] = r28;
        guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, r26, r27 + FACE_NORMAL);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_BOX_TRI0, self + CSN_CORNERS + g_u16(ctx, r27 + FACE_VERT0) * CSN_CORNER_SIZE);
        r26 += 0xC;
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_BOX_TRI1, self + CSN_CORNERS + g_u16(ctx, r27 + FACE_VERT1) * CSN_CORNER_SIZE);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_BOX_TRI2, self + CSN_CORNERS + g_u16(ctx, r27 + FACE_VERT2) * CSN_CORNER_SIZE);
        f1 = g_f32(ctx, sp + 8);
        f0 = g_f32(ctx, sp + 0x14);
        f2 = g_f32(ctx, sp + 0x20);
        f0 = f1 + f0; f0 = f2 + f0; f0 = f0 / div;
        write_f32(ctx, r27 + FACE_CENTRE, f0);
        f1 = g_f32(ctx, sp + 0xC);
        f0 = g_f32(ctx, sp + 0x18);
        f2 = g_f32(ctx, sp + 0x24);
        f0 = f1 + f0; f0 = f2 + f0; f0 = f0 / div;
        write_f32(ctx, r27 + FACE_CENTRE + 4, f0);
        f1 = g_f32(ctx, sp + 0x10);
        f0 = g_f32(ctx, sp + 0x1C);
        f2 = g_f32(ctx, sp + 0x28);
        f0 = f1 + f0; f0 = f2 + f0; f0 = f0 / div;
        write_f32(ctx, r27 + FACE_CENTRE + 8, f0);
        /* radius^2: (0.5 * size)^2 along X for the X-facing faces, along Z for the others */
        if ((i & 2) == 0) {
            f1 = a85_g1_c(ctx, -0x6B20);
            f0 = g_f32(ctx, self + CSN_SIZE_X);
        } else {
            f1 = a85_g1_c(ctx, -0x6B20);
            f0 = g_f32(ctx, self + CSN_SIZE_Z);
        }
        f0 = f1 * f0; f0 = f0 * f0;
        write_f32(ctx, r27 + FACE_RADIUS_SQ, f0);
        g_w16(ctx, r27 + FACE_TYPE, g_u32(ctx, self + CSN_FACE_TYPE));
        r27 += CSN_FACE_STRIDE;
        ctx->gpr[27] = r27;
    }
    set_fpr(ctx, 1, f1);
    set_fpr(ctx, 0, f0);
    /* step 4: pop the matrix, restore the saved callee registers */
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    ctx->fpr[31] = sv31; ctx->ps1[31] = (float)sv31b;
    for (int i = 0; i < 7; i++) ctx->gpr[25 + i] = sv[i];
    port_frame_leave(ctx, 0xC0);
}

/* TObjQuestColALock object layout. */
enum {
    QCOL_TRIGGER = 0xB0,   /* quest trigger id/pointer passed to QuestThread_SpawnForTrigger */
};

/** 800BF1DC PSO3_TObjQuestColALock_StartQuestThread (13 instructions). Deletes the global quest-collision instance and spawns the quest thread for the trigger at +0xB0. */
void port_TObjQuestColALock_StartQuestThread(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* drop the global quest-collision instance first, then start the quest thread for our trigger */
    guest_call(ctx, PSO3_TObjQuestCol2_DeleteGlobalInstance, self);
    guest_call(ctx, PSO3_QuestThread_SpawnForTrigger, g_u32(ctx, self + QCOL_TRIGGER));
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80106818 PSO3_QOp_EB_set_bgm (11 instructions). Passes the object stored at 0x804A6438 to SetStateAndNotify. */
void port_QOp_EB_set_bgm(CPUState* ctx) {
    const u32 arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* pass the shared quest-argument object to SetStateAndNotify with the opcode argument */
    const u32 obj = g_u32(ctx, G_ARG_SLOTS /* lis -0x7fb6; addi 0x6438 */);
    guest_call(ctx, PSO3_Object_SetStateAndNotify, obj, arg4);
    port_frame_leave(ctx, 0x10);
}

/** 80108088 PSO3_QOp_73_enable_movement1 (11 instructions). Calls IsState2AndGet with the low half of the word at 0x804A6438. */
void port_QOp_73_enable_movement1(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the quest-argument slot value (low 16 bits) selects the player */
    const u32 v = g_u32(ctx, G_ARG_SLOTS /* lis -0x7fb6; lwz 0x6438 */);
    ctx->gpr[0] = v;
    guest_call(ctx, PSO3_TObjPlayer_IsState2AndGet, v & 0xFFFFu);
    port_frame_leave(ctx, 0x10);
}

/** 801080B4 PSO3_QOp_72_disable_movement1 (11 instructions). Calls GetIfState2 with the low half of the word at 0x804A6438. */
void port_QOp_72_disable_movement1(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the quest-argument slot value (low 16 bits) selects the player */
    const u32 v = g_u32(ctx, G_ARG_SLOTS /* lis -0x7fb6; lwz 0x6438 */);
    ctx->gpr[0] = v;
    guest_call(ctx, PSO3_TObjPlayer_GetIfState2, v & 0xFFFFu);
    port_frame_leave(ctx, 0x10);
}

/** 8010C35C PSO3_SysInit_CardCollSave_Init (8 instructions). Calls PSO3_CardColl_SaveIfMulti and returns its result. */
void port_SysInit_CardCollSave_Init(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* forward the argument; the callee result stays in r3 */
    guest_call(ctx, PSO3_CardColl_SaveIfMulti, arg3);
    port_frame_leave(ctx, 0x10);
}

/* TScene cull: scene object list (G_GAME_ANIM_SCRIPT_MGR), scene objects, camera object, small-data globals. */
enum {
    CULLMGR_COUNT    = 0x08,    /* scene list: s16 number of objects */
    CULLMGR_FAR_DIST = 0x0C,    /* scene list: f32 far cull distance used outside split screen */
    CULLMGR_OBJECTS  = 0x10,    /* scene list: -> array of scene objects, stride CULLOBJ_STRIDE */
    CULLOBJ_STRIDE   = 0x34,
    CULLOBJ_X        = 0x04,    /* scene object: f32 position x */
    CULLOBJ_Y        = 0x08,    /* scene object: f32 position y */
    CULLOBJ_Z        = 0x0C,    /* scene object: f32 position z */
    CULLOBJ_RADIUS   = 0x1C,    /* scene object: f32 bounding radius */
    CULLOBJ_PARTS    = 0x20,    /* scene object: -> sub-part array (stride CULLPART_STRIDE) */
    CULLOBJ_RECS     = 0x24,    /* scene object: -> record array (stride CULLREC_STRIDE) */
    CULLOBJ_PART_N   = 0x28,    /* scene object: s32 number of sub-parts */
    CULLOBJ_REC_N    = 0x2C,    /* scene object: s32 number of records */
    CULLPART_STRIDE  = 0x10,
    CULLPART_FLAGS   = 0x0C,    /* sub-part: u32 flags (CULL_FLAG_VISIBLE) */
    CULLREC_STRIDE   = 0x20,
    CULLREC_FLAGS    = 0x1C,    /* record: u32 flags (CULL_FLAG_VISIBLE) */
    CAM_POS_X        = 0x178,   /* camera: f32 position x */
    CAM_POS_Z        = 0x180,   /* camera: f32 position z */
    CAM_YAW_LEFT     = 0x194,   /* camera: field-of-view edge angle used for the view direction */
    CAM_YAW_RIGHT    = 0x19C,   /* camera: field-of-view edge angle (also tested negated) */
    STK_CULL_VIEW    = 0x20,    /* stack: view-direction vector (reference vector rotated) */
    STK_CULL_VIEWN   = 0x38,    /* stack: normalised view direction */
    STK_CULL_SPHERE  = 0x14,    /* stack: sphere centre (x, 0, z) for Camera_IsPointVisible */
    STK_CULL_TO_OBJ  = 0x2C,    /* stack: vector camera -> object */
    STK_CULL_POINT   = 0x08,    /* stack: world point of the sub-part / record being tested */
    CULL_SD_NEAR     = -0x532C, /* small data: f32 near cull distance */
    CULL_SD_FAR      = -0x5324, /* small data: f32 far cull distance */
    CULL_SD_MARGIN   = -0x531C, /* small data: f32 margin added to the near distance */
    CULL_SD_NEAR_SET = -0x5328, /* small data: s8 "near distance initialised" */
    CULL_SD_FAR_SET  = -0x5320, /* small data: s8 "far distance initialised" */
    CULL_SD_MARGIN_SET = -0x5318, /* small data: s8 "margin initialised" */
    CULL_FLAG_SELF_TEST = 0x00080000,  /* object updates its own visibility (UpdateVisibleFlags) */
    CULL_FLAG_HAS_PARTS = 0x00100000,  /* object has sub-parts / records to test individually */
};
#define CULL_DEFAULT_NEAR  (GUEST_R2 - 0x6640)   /* f32 520.0 */
#define CULL_DEFAULT_FAR   (GUEST_R2 - 0x663C)   /* f32 800.0 */
#define CULL_DEFAULT_MARGIN (GUEST_R2 - 0x6638)  /* f32 80.0 */
#define CULL_SPLIT_NEAR    (GUEST_R2 - 0x6634)   /* f32 480.0: near distance in split screen */
#define CULL_SPLIT_FAR     (GUEST_R2 - 0x6630)   /* f32 500.0: far distance in split screen */
#define CULL_FULL_NEAR     (GUEST_R2 - 0x662C)   /* f32 600.0: near distance in full screen */
#define CULL_F32_HALF      (GUEST_R2 - 0x6628)   /* f32 0.5: view-cone cosine limit */
#define CULL_F32_ZERO      (GUEST_R2 - 0x6650)   /* f32 0.0 */
#define CULL_F32_100       (GUEST_R2 - 0x6648)   /* f32 100.0 */

/** 8011CCCC PSO3_TScene_CullVisibleObjects (316 instructions). Per frame: set the near/far cull distances, then mark every scene object (and each of its sub-parts) visible or hidden against the camera. */
void port_TScene_CullVisibleObjects_a85(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    ctx->gpr[29] = self;
    /* step 1: first call only: load the default near / far distances and margin into small data */
    if (g_s8(ctx, SMALL_DATA(CULL_SD_NEAR_SET)) == 0) {
        set_fpr(ctx, 0, g_f32(ctx, CULL_DEFAULT_NEAR));
        g_w8(ctx, SMALL_DATA(CULL_SD_NEAR_SET), 1);
        write_f32(ctx, SMALL_DATA(CULL_SD_NEAR), ctx->fpr[0]);
    }
    if (g_s8(ctx, SMALL_DATA(CULL_SD_FAR_SET)) == 0) {
        set_fpr(ctx, 0, g_f32(ctx, CULL_DEFAULT_FAR));
        g_w8(ctx, SMALL_DATA(CULL_SD_FAR_SET), 1);
        write_f32(ctx, SMALL_DATA(CULL_SD_FAR), ctx->fpr[0]);
    }
    if (g_s8(ctx, SMALL_DATA(CULL_SD_MARGIN_SET)) == 0) {
        set_fpr(ctx, 0, g_f32(ctx, CULL_DEFAULT_MARGIN));
        g_w8(ctx, SMALL_DATA(CULL_SD_MARGIN_SET), 1);
        write_f32(ctx, SMALL_DATA(CULL_SD_MARGIN), ctx->fpr[0]);
    }
    /* step 2: copy the reference direction vector to the stack */
    const u32 tbl = G_REF_VECTOR; /* lis -0x7fc1; addi 0x31c */
    const u32 sceneList = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
    ctx->gpr[4] = g_u32(ctx, tbl);
    ctx->gpr[3] = g_u32(ctx, tbl + 4);
    g_w32(ctx, sp + 0x20, ctx->gpr[4]);
    g_w32(ctx, sp + 0x24, ctx->gpr[3]);
    g_w32(ctx, sp + 0x28, g_u32(ctx, tbl + 8));
    if (sceneList != 0) {
        /* step 3: pick the near / far cull distances (split screen uses fixed ones) */
        if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
            set_fpr(ctx, 1, g_f32(ctx, CULL_SPLIT_NEAR));
            set_fpr(ctx, 0, g_f32(ctx, CULL_SPLIT_FAR));
            write_f32(ctx, SMALL_DATA(CULL_SD_NEAR), ctx->fpr[1]);
            write_f32(ctx, SMALL_DATA(CULL_SD_FAR), ctx->fpr[0]);
        } else {
            set_fpr(ctx, 0, g_f32(ctx, CULL_FULL_NEAR));
            ctx->gpr[3] = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
            write_f32(ctx, SMALL_DATA(CULL_SD_NEAR), ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, ctx->gpr[3] + CULLMGR_FAR_DIST));
            write_f32(ctx, SMALL_DATA(CULL_SD_FAR), ctx->fpr[0]);
        }
        /* step 4: rotate the reference vector by the camera angle -> normalised view direction */
        g_w32(ctx, self + CULLSELF_VISIBLE_N, 0);
        guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX /* lis -0x7fac; addi -0x2cc0 */);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAM_YAW_LEFT)); /* RotateY */
        guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, sp + STK_CULL_VIEW, sp + STK_CULL_VIEWN);                           /* CalcVector */
        guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_CULL_VIEWN);                                         /* Vec3_Normalize */
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);                                                    /* PopMatrix */

        /* step 5: per scene object: set or clear CULL_FLAG_VISIBLE by distance, then by the view cone */
        u32 idx = 0;
        u32 obj = g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + CULLMGR_OBJECTS);
        for (;; idx++) {
            const u32 scene = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
            ctx->gpr[3] = scene;
            if (!((s32)idx < g_s16(ctx, scene + CULLMGR_COUNT))) break;
            ctx->gpr[30] = idx; ctx->gpr[31] = obj;
            const u32 flags = g_u32(ctx, obj + CULLOBJ_FLAGS);
            ctx->gpr[4] = flags;
            if (flags & CULL_FLAG_SELF_TEST) {
                guest_call(ctx, PSO3_SceneObjList_UpdateVisibleFlags, self, obj);
            } else {
                set_fpr(ctx, 4, g_f32(ctx, obj + CULLOBJ_X));
                set_fpr(ctx, 2, g_f32(ctx, CULL_F32_ZERO));
                write_f32(ctx, sp + STK_CULL_SPHERE, ctx->fpr[4]);
                const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
                ctx->gpr[3] = cam;
                set_fpr(ctx, 0, (float)(ctx->fpr[2] * ctx->fpr[2]));
                write_f32(ctx, sp + STK_CULL_SPHERE + 4, ctx->fpr[2]);
                set_fpr(ctx, 3, g_f32(ctx, obj + CULLOBJ_Z));
                write_f32(ctx, sp + STK_CULL_SPHERE + 8, ctx->fpr[3]);
                set_fpr(ctx, 1, g_f32(ctx, cam + CAM_POS_X));
                set_fpr(ctx, 1, (float)(ctx->fpr[4] - ctx->fpr[1]));
                write_f32(ctx, sp + STK_CULL_TO_OBJ + 4, ctx->fpr[2]);
                write_f32(ctx, sp + STK_CULL_TO_OBJ, ctx->fpr[1]);
                set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[1]));
                set_fpr(ctx, 2, g_f32(ctx, cam + CAM_POS_Z));
                set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
                set_fpr(ctx, 1, (float)(ctx->fpr[3] - ctx->fpr[2]));
                write_f32(ctx, sp + STK_CULL_TO_OBJ + 8, ctx->fpr[1]);
                set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[1]));
                set_fpr(ctx, 2, g_f32(ctx, obj + CULLOBJ_RADIUS));
                set_fpr(ctx, 1, (float)(ctx->fpr[1] + ctx->fpr[0]));
                set_fpr(ctx, 0, (float)(ctx->fpr[2] * ctx->fpr[2]));
                if (ctx->fpr[1] < ctx->fpr[0]) {                      /* inside the near radius: always visible */
                    a85_g3_mark_visible(ctx, obj, self);
                } else {
                    set_fpr(ctx, 0, g_f32(ctx, SMALL_DATA(CULL_SD_FAR)));
                    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[0]));
                    if (ctx->fpr[1] > ctx->fpr[0]) {                  /* beyond the far distance: hidden */
                        a85_g3_clear_visible(ctx, obj + CULLOBJ_FLAGS);
                    } else {
                        guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_CULL_TO_OBJ);                    /* Vec3_Normalize */
                        guest_call(ctx, PSO3_Nj_Vec3_Dot_80387044, sp + STK_CULL_VIEWN, sp + STK_CULL_TO_OBJ);         /* Vec3_Dot -> f1 */
                        set_fpr(ctx, 0, g_f32(ctx, CULL_F32_ZERO));
                        if (ctx->fpr[1] < ctx->fpr[0]) {
                            a85_g3_clear_visible(ctx, obj + CULLOBJ_FLAGS);
                        } else {
                            bool visible = false;
                            if (!(ctx->fpr[1] >= ctx->fpr[0])) {              /* unordered */
                                visible = true;
                            } else {
                                set_fpr(ctx, 0, g_f32(ctx, CULL_F32_HALF));
                                if (!(ctx->fpr[1] < ctx->fpr[0])) visible = true;
                            }
                            if (visible) {
                                a85_g3_mark_visible(ctx, obj, self);
                            } else {
                                guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX /* lis -0x7fac; addi -0x2cc0 */);
                                guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAM_YAW_RIGHT));
                                guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, sp + STK_CULL_VIEWN, sp + STK_CULL_VIEW);
                                guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_CULL_VIEW);
                                guest_call(ctx, PSO3_Nj_PopMatrixN_80387EE0, 1);                    /* PopMatrixN */
                                set_fpr(ctx, 1, g_f32(ctx, obj + CULLOBJ_RADIUS));
                                u32 vis = guest_call(ctx, PSO3_Camera_IsPointVisible, self, sp + STK_CULL_SPHERE, sp + STK_CULL_TO_OBJ, sp + STK_CULL_VIEW);
                                if (vis != 0) {
                                    a85_g3_mark_visible(ctx, obj, self);
                                } else {
                                    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX /* lis -0x7fac; addi -0x2cc0 */);
                                    const u32 ang = g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAM_YAW_RIGHT);
                                    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, (u32)(0u - ang));
                                    guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, sp + STK_CULL_VIEWN, sp + STK_CULL_VIEW);
                                    guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_CULL_VIEW);
                                    guest_call(ctx, PSO3_Nj_PopMatrixN_80387EE0, 1);
                                    set_fpr(ctx, 1, g_f32(ctx, obj + CULLOBJ_RADIUS));
                                    vis = guest_call(ctx, PSO3_Camera_IsPointVisible, self, sp + STK_CULL_SPHERE, sp + STK_CULL_TO_OBJ, sp + STK_CULL_VIEW);
                                    if (vis != 0) a85_g3_mark_visible(ctx, obj, self);
                                    else a85_g3_clear_visible(ctx, obj + CULLOBJ_FLAGS);
                                }
                            }
                        }
                    }
                }
            }
            obj += CULLOBJ_STRIDE;
        }

        /* step 6: objects with sub-parts / records: test each one's world point */
        idx = 0;
        obj = g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + CULLMGR_OBJECTS);
        for (;; idx++, obj += CULLOBJ_STRIDE) {
            const u32 scene = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
            ctx->gpr[3] = scene;
            if (!((s32)idx < g_s16(ctx, scene + CULLMGR_COUNT))) break;
            ctx->gpr[30] = idx; ctx->gpr[31] = obj;
            if ((g_u32(ctx, obj + CULLOBJ_FLAGS) & CULL_FLAG_HAS_PARTS) == 0) continue;
            u32 part = g_u32(ctx, obj + CULLOBJ_PARTS);                       /* r28 */
            u32 n = 0;                                               /* r27 */
            while ((s32)n < g_s32(ctx, obj + CULLOBJ_PART_N)) {
                ctx->gpr[27] = n; ctx->gpr[28] = part;
                const u32 p3 = guest_call(ctx, PSO3_GetPtrOrDoubleDeref_8011B92C, self, part);
                set_fpr(ctx, 1, g_f32(ctx, obj + CULLOBJ_X));
                set_fpr(ctx, 0, g_f32(ctx, p3 + NJNODE_POS));
                const u32 p5 = g_u32(ctx, p3 + NJNODE_MODEL);
                set_fpr(ctx, 2, (float)(ctx->fpr[1] + ctx->fpr[0]));
                set_fpr(ctx, 1, g_f32(ctx, SMALL_DATA(CULL_SD_NEAR)));
                set_fpr(ctx, 3, g_f32(ctx, p5 + NJMODEL_CENTER));
                set_fpr(ctx, 0, g_f32(ctx, SMALL_DATA(CULL_SD_MARGIN)));
                set_fpr(ctx, 3, (float)(ctx->fpr[3] + ctx->fpr[2]));
                set_fpr(ctx, 2, g_f32(ctx, CULL_F32_100));
                set_fpr(ctx, 1, (float)(ctx->fpr[1] + ctx->fpr[0]));
                write_f32(ctx, sp + STK_CULL_POINT, ctx->fpr[3]);
                set_fpr(ctx, 3, g_f32(ctx, obj + CULLOBJ_Y));
                set_fpr(ctx, 0, g_f32(ctx, p3 + NJNODE_POS + 4));
                set_fpr(ctx, 4, g_f32(ctx, p5 + NJMODEL_CENTER + 4));
                set_fpr(ctx, 0, (float)(ctx->fpr[3] + ctx->fpr[0]));
                set_fpr(ctx, 0, (float)(ctx->fpr[4] + ctx->fpr[0]));
                write_f32(ctx, sp + STK_CULL_POINT + 4, ctx->fpr[0]);
                set_fpr(ctx, 0, g_f32(ctx, p3 + NJNODE_POS + 8));
                set_fpr(ctx, 3, g_f32(ctx, obj + CULLOBJ_Z));
                set_fpr(ctx, 4, g_f32(ctx, p5 + NJMODEL_CENTER + 8));
                set_fpr(ctx, 0, (float)(ctx->fpr[3] + ctx->fpr[0]));
                set_fpr(ctx, 0, (float)(ctx->fpr[4] + ctx->fpr[0]));
                write_f32(ctx, sp + STK_CULL_POINT + 8, ctx->fpr[0]);
                ctx->gpr[4] = sp + STK_CULL_POINT;
                if (guest_call(ctx, PSO3_Nj_CalcPoint_Thunk3, self, sp + STK_CULL_POINT) != 0)
                    g_w32(ctx, part + CULLPART_FLAGS, g_u32(ctx, part + CULLPART_FLAGS) | CULL_FLAG_VISIBLE);
                else
                    a85_g3_clear_visible(ctx, part + CULLPART_FLAGS);
                n++;
                part += CULLPART_STRIDE;
            }
            u32 rec = g_u32(ctx, obj + CULLOBJ_RECS);                        /* r27 */
            u32 m = 0;                                               /* r28 */
            while ((s32)m < g_s32(ctx, obj + CULLOBJ_REC_N)) {
                ctx->gpr[27] = rec; ctx->gpr[28] = m;
                const u32 p3 = guest_call(ctx, PSO3_Object_GetIndirect_8011B90C, self, rec);
                set_fpr(ctx, 2, g_f32(ctx, obj + CULLOBJ_X));
                set_fpr(ctx, 0, g_f32(ctx, p3 + NJNODE_POS));
                set_fpr(ctx, 1, g_f32(ctx, SMALL_DATA(CULL_SD_NEAR)));
                set_fpr(ctx, 3, (float)(ctx->fpr[2] + ctx->fpr[0]));
                set_fpr(ctx, 0, g_f32(ctx, SMALL_DATA(CULL_SD_MARGIN)));
                set_fpr(ctx, 2, g_f32(ctx, CULL_F32_100));
                set_fpr(ctx, 1, (float)(ctx->fpr[1] + ctx->fpr[0]));
                write_f32(ctx, sp + STK_CULL_POINT, ctx->fpr[3]);
                set_fpr(ctx, 3, g_f32(ctx, obj + CULLOBJ_Y));
                set_fpr(ctx, 0, g_f32(ctx, p3 + NJNODE_POS + 4));
                set_fpr(ctx, 0, (float)(ctx->fpr[3] + ctx->fpr[0]));
                write_f32(ctx, sp + STK_CULL_POINT + 4, ctx->fpr[0]);
                set_fpr(ctx, 0, g_f32(ctx, p3 + NJNODE_POS + 8));
                set_fpr(ctx, 3, g_f32(ctx, obj + CULLOBJ_Z));
                set_fpr(ctx, 0, (float)(ctx->fpr[3] + ctx->fpr[0]));
                write_f32(ctx, sp + STK_CULL_POINT + 8, ctx->fpr[0]);
                ctx->gpr[4] = sp + STK_CULL_POINT;
                if (guest_call(ctx, PSO3_Nj_CalcPoint_Thunk3, self, sp + STK_CULL_POINT) != 0)
                    g_w32(ctx, rec + CULLREC_FLAGS, g_u32(ctx, rec + CULLREC_FLAGS) | CULL_FLAG_VISIBLE);
                else
                    a85_g3_clear_visible(ctx, rec + CULLREC_FLAGS);
                m++;
                rec += CULLREC_STRIDE;
            }
        }
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/* TechArea object: collider and position fields. */
enum {
    TECH_POS         = 0x20,   /* f32[3] position of the tech area */
    TECH_DIR         = 0x54,   /* f32[3] direction copied into the collider */
    TECH_COLLIDER    = 0x128,  /* -> collider object (0 = none) */
    TECH_RADIUS      = 0x12C,  /* f32 collider radius */
    COLL_SHAPE       = 0xA4,   /* collider: -> shape record */
    COLL_POS         = 0x38,   /* collider: f32[3] centre */
    COLL_DIR         = 0x5C,   /* collider: 12-byte direction */
    SHAPE_RADIUS     = 0x10,   /* shape: f32 radius */
    SHAPE_LENGTH     = 0x0C,   /* shape: f32 length */
    STK_TECH_DELTA   = 0x08,   /* stack: centre minus object-at-0x78 position */
    STK_TECH_CENTRE  = 0x14,   /* stack: collider centre */
    FIELDOBJ_FLAGS   = 0x30,   /* hit object: u32 flags */
    FIELDOBJ_HIT_FLAGS = 0x18, /* hit record: u32 flags */
    HITF_HURT        = 0x20000000,  /* flags: object can be hurt by a tech area */
    HITF_PLAYER_ONLY = 0x10000000,  /* flags: object is hit in the 4-seat case */
};
#define TECH_RANGE_SQ_FIELD   (GUEST_R2 - 0x6408)   /* f32 62500.0: squared range in scene sub 0xE */
#define TECH_RANGE_SQ_DEFAULT (GUEST_R2 - 0x6404)   /* f32 10000.0: squared range otherwise */
#define TECH_F32_HALF         (GUEST_R2 - 0x6410)   /* f32 0.5: centre is the midpoint */
#define TECH_F64_HALF         G_TECH_F64_HALF           /* f64 0.5 */
#define TECH_HIT_LIST         G_TECH_HIT_LIST           /* 16-entry hit list (objects, hits, count) */

/** 80141F0C PSO3_TechArea_CollectTargets (189 instructions). Positions the tech-area collider and collects the objects it hits into the 16-entry hit list at 0x804AA4D0. */
void port_TechArea_CollectTargets(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    u32 old[32];
    for (unsigned r = 25; r <= 31; r++) old[r] = ctx->gpr[r];
    const double oldf31 = ctx->fpr[31], oldp31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 list = TECH_HIT_LIST;
    /* step 1: choose the squared range (larger in scene sub 0xE) and snapshot the area position */
    ctx->gpr[26] = self; ctx->gpr[27] = arg4;
    if ((s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0xE) set_fpr(ctx, 31, g_f32(ctx, TECH_RANGE_SQ_FIELD));
    else set_fpr(ctx, 31, g_f32(ctx, TECH_RANGE_SQ_DEFAULT));
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_TECH_CENTRE, self + TECH_POS);
    guest_call(ctx, PSO3_StaticInit_8045a4d0);
    if (g_u32(ctx, self + TECH_COLLIDER) == 0) goto done;

    /* step 2: size and position the collider: radius, length from the distance to the object at +0x78, centre at the midpoint */

    const u32 obj78 = guest_call(ctx, PSO3_Object_GetAt78, self);
    ctx->gpr[25] = obj78;
    write_f32(ctx, sp + STK_TECH_DELTA, (float)(g_f32(ctx, sp + STK_TECH_CENTRE) - g_f32(ctx, obj78)));
    write_f32(ctx, sp + STK_TECH_DELTA + 4, (float)(g_f32(ctx, sp + STK_TECH_CENTRE + 4) - g_f32(ctx, obj78 + 4)));
    write_f32(ctx, sp + STK_TECH_DELTA + 8, (float)(g_f32(ctx, sp + STK_TECH_CENTRE + 8) - g_f32(ctx, obj78 + 8)));
    set_fpr(ctx, 2, g_f32(ctx, sp + STK_TECH_CENTRE + 4));
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_TECH_CENTRE + 8));
    guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + STK_TECH_DELTA);
    {
        const double len = ctx->fpr[1];
        const u32 rec = g_u32(ctx, self + TECH_COLLIDER);
        const double f2 = g_f32(ctx, self + TECH_RADIUS);
        const double scaled = read_f64(ctx, TECH_F64_HALF) * len;
        const double f3 = g_f32(ctx, TECH_F32_HALF);
        u32 p = g_u32(ctx, rec + COLL_SHAPE);
        write_f32(ctx, p + SHAPE_RADIUS, f2);
        p = g_u32(ctx, g_u32(ctx, self + TECH_COLLIDER) + COLL_SHAPE);
        write_f32(ctx, p + SHAPE_LENGTH, (float)scaled);
        {
            const double x = g_f32(ctx, sp + STK_TECH_CENTRE), y = g_f32(ctx, sp + STK_TECH_CENTRE + 4), z = g_f32(ctx, sp + STK_TECH_CENTRE + 8);
            write_f32(ctx, sp + STK_TECH_CENTRE, (float)(f3 * (float)(x + g_f32(ctx, obj78))));
            write_f32(ctx, sp + STK_TECH_CENTRE + 4, (float)(f3 * (float)(y + g_f32(ctx, obj78 + 4))));
            write_f32(ctx, sp + STK_TECH_CENTRE + 8, (float)(f3 * (float)(z + g_f32(ctx, obj78 + 8))));
            set_fpr(ctx, 1, z);
        }
    }
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, g_u32(ctx, self + TECH_COLLIDER) + COLL_POS, sp + STK_TECH_CENTRE);
    guest_call(ctx, PSO3_Copy12Bytes, g_u32(ctx, self + TECH_COLLIDER) + COLL_DIR, self + TECH_DIR);
    /* step 3: collect hits: team below 4 = test every field object of another team; otherwise test the four seats */
    if ((guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, arg4) & 0xFFFF) < 4) {
        const s32 count = (s32)guest_call(ctx, PSO3_Global_Get56e0);
        ctx->gpr[30] = (u32)count; ctx->gpr[31] = list;
        for (s32 i = 0; i < count; i++) {
            ctx->gpr[28] = (u32)i;
            const u32 other = guest_call(ctx, PSO3_FieldObjRegistry_At, (u32)i);
            ctx->gpr[29] = other;
            if (other == 0) continue;
            const u32 mine = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, arg4) & 0xFFFF;
            ctx->gpr[25] = mine;
            if ((guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, other) & 0xFFFF) == mine) continue;
            set_fpr(ctx, 1, ctx->fpr[31]);
            const u32 hit = guest_call(ctx, PSO3_TObjEnemyBase_CollideWith, g_u32(ctx, self + TECH_COLLIDER), other);
            if (hit == 0) continue;
            const u32 flags = g_u32(ctx, other + FIELDOBJ_FLAGS);
            if (!(flags & HITF_HURT) && !(flags & HITF_PLAYER_ONLY)) continue;
            const u32 hflags = g_u32(ctx, hit + FIELDOBJ_HIT_FLAGS);
            if (!(hflags & 1) && (hflags & 0x02000000u)) continue;
            if (a85_g5_push(ctx, list, hit, other)) break;
        }
    } else {
        ctx->gpr[31] = list;
        for (s32 i = 0; i < 4; i++) {
            ctx->gpr[28] = (u32)i;
            const u32 other = guest_call(ctx, PSO3_FieldObj_FindById_800B0D30, (u32)i & 0xFFFF);
            ctx->gpr[25] = other;
            if (other == 0) continue;
            const u32 mine = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, arg4) & 0xFFFF;
            ctx->gpr[29] = mine;
            if ((guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, other) & 0xFFFF) == mine) continue;
            set_fpr(ctx, 1, g_f32(ctx, TECH_RANGE_SQ_DEFAULT));
            const u32 hit = guest_call(ctx, PSO3_TObjEnemyBase_CollideWith, g_u32(ctx, self + TECH_COLLIDER), other);
            if (hit == 0) continue;
            if (!(g_u32(ctx, other + FIELDOBJ_FLAGS) & HITF_PLAYER_ONLY)) continue;
            if (a85_g5_push(ctx, list, hit, other)) break;
        }
    }
done:
    /* returns the hit list address in r3 */
    ctx->gpr[3] = list;
    ctx->fpr[31] = oldf31; ctx->ps1[31] = oldp31;
    for (unsigned r = 25; r <= 31; r++) ctx->gpr[r] = old[r];
    port_frame_leave(ctx, 0x50);
}

/** 8017394C PSO3_QuestWindow_New_Thunk (10 instructions). Forwards to QuestWindow_New with r4 = 0x40 and r5 = the global at SD(-0x5BB8). */
void port_QuestWindow_New_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* QuestWindow_New(self, 0x40, hud seat global) */
    guest_call(ctx, PSO3_QuestWindow_New, self, 0x40, g_u32(ctx, G_GAME_HUD_SEAT));
    port_frame_leave(ctx, 0x10);
}

/** 801DB8D4 PSO3_StageComp_AnimModelB_InitHeightGrid (13 instructions). Sets the prop slot value, then builds the board height grid. */
void port_StageComp_AnimModelB_InitHeightGrid(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r31 keeps this across both calls; first store the prop value, then build the grid */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_Prop_SetU32_4Slot8, self, arg4);
    guest_call(ctx, PSO3_BoardMesh_BuildHeightGrid, self);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* Defense request check: the defense request object ("self"), the request record and the hand cards it scans. */
enum {
    DEFQ_KIND        = 0x14,   /* self: s32 request kind (3 = attacker slot is checked, 1 = second slot at DEFQ_SLOT2) */
    DEFQ_SLOT2       = 0x26,   /* self: s16 second slot id (-1 = none) */
    DEFQ_CARD_ID     = 0x28,   /* self: s16 card id the defender must match */
    DEFR_SEAT        = 0x00,   /* req: s8 seat of the attacked player */
    DEFR_SLOT        = 0x08,   /* req: s16 slot id attacked */
    DEFR_DEFENDABLE  = 0x0C,   /* req: u32 flags, bit 0 = some hand card can defend */
    HANDCARD_ID      = 0x00,   /* team hand card: s16 card id */
    HANDCARD_SLOT    = 0x18,   /* team hand card: s16 slot id */
    HANDCARD_USED    = 0x1A,   /* team hand card: s16, -1 while unused */
    DEFSLOT_FLAGS    = 0x28,   /* slot record: u32 flags, 0x8 = cannot defend */
    DEF_ACTION_SLOTS = 0x220,  /* action record: slot table base */
};

/** 801E64A4 PSO3_CardReq_Defense_FlagDefendableSlots (152 instructions). Sets bit 0 of req+0xC when the active player's team hand holds a card that can defend (checked for the attacker slot, then for the second one at +0x26). */
void port_CardReq_Defense_FlagDefendableSlots(CPUState* ctx) {
    const u32 self = ctx->gpr[3], req = ctx->gpr[4];
    u32 old[7];
    for (int i = 0; i < 7; i++) old[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = self; ctx->gpr[31] = req;
    /* case 1 (kind 3): the attacked seat is the active player's seat; scan that team's hand for a card that can defend */
    if (g_s32(ctx, self + DEFQ_KIND) == 3) {
        u32 act = guest_call(ctx, PSO3_ActionList_FindActive, self);
        ctx->gpr[3] = (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, act);       /* PSO3_Card_GetSeatIndex, extsh */
        if ((s32)(s8)g_u8(ctx, req + DEFR_SEAT) == (s32)ctx->gpr[3]) {
            act = guest_call(ctx, PSO3_ActionList_FindActive, self);
            const u32 seat = (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, act);
            ctx->gpr[3] = seat; ctx->gpr[25] = seat;
            act = guest_call(ctx, PSO3_ActionList_FindActive, self);
            const u32 count = guest_call(ctx, PSO3_Battle_TeamHandCount, act);
            ctx->gpr[29] = count;
            for (u32 i = 0; (s32)i < (s32)count; i++) {
                ctx->gpr[26] = i;
                act = guest_call(ctx, PSO3_ActionList_FindActive, self);
                const u32 card = guest_call(ctx, PSO3_Battle_GetTeamHandCardAt, act, i);
                ctx->gpr[28] = card;
                if (card == 0) continue;
                if (g_s16(ctx, card + HANDCARD_USED) != -1) continue;
                ctx->gpr[3] = (u32)g_s16(ctx, card);
                if ((s32)ctx->gpr[3] == -1) continue;
                const u32 slotId = (u32)g_s16(ctx, card + HANDCARD_SLOT);
                ctx->gpr[27] = slotId;
                if ((s32)slotId == -1) continue;
                if ((s32)ctx->gpr[3] != g_s16(ctx, self + DEFQ_CARD_ID)) continue;
                act = guest_call(ctx, PSO3_ActionList_FindActive, self);
                const u32 slot = guest_call(ctx, PSO3_Card_FindSlotByIdOffset220, act, slotId);
                if (slot == 0) continue;
                if (g_u32(ctx, slot + DEFSLOT_FLAGS) & 0x8u) continue;
                if (g_s16(ctx, card + HANDCARD_USED) != -1) continue;
                act = guest_call(ctx, PSO3_ActionList_FindActive, self);
                ctx->gpr[3] = (u32)g_s16(ctx, card + HANDCARD_SLOT);
                if (guest_call(ctx, PSO3_CardReq_Defense_CanUseDefense, (u32)g_s16(ctx, card + HANDCARD_SLOT), (u32)g_s16(ctx, req + DEFR_SLOT),
                               (u32)g_s16(ctx, card), seat, act + DEF_ACTION_SLOTS, 0, 0, 0) == 0)      /* PSO3_CardReq_Defense_CanUseDefense */
                    continue;
                g_w32(ctx, req + DEFR_DEFENDABLE, g_u32(ctx, req + DEFR_DEFENDABLE) | 1);
                break;
            }
        }
    }
    /* case 2 (kind 1, second slot set): same scan, but the defended slot must be the one in the request */
    if (g_s32(ctx, self + DEFQ_KIND) == 1 && g_s16(ctx, self + DEFQ_SLOT2) != -1) {
        u32 act = guest_call(ctx, PSO3_ActionList_FindActive, self);
        const u32 seat = (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, act);
        ctx->gpr[3] = seat; ctx->gpr[26] = seat;
        act = guest_call(ctx, PSO3_ActionList_FindActive, self);
        const u32 count = guest_call(ctx, PSO3_Battle_TeamHandCount, act);
        ctx->gpr[28] = count;
        for (u32 i = 0; (s32)i < (s32)count; i++) {
            ctx->gpr[25] = i;
            act = guest_call(ctx, PSO3_ActionList_FindActive, self);
            const u32 card = guest_call(ctx, PSO3_Battle_GetTeamHandCardAt, act, i);
            ctx->gpr[29] = card;
            if (card == 0) continue;
            if (g_s16(ctx, card + HANDCARD_USED) != -1) continue;
            ctx->gpr[3] = (u32)g_s16(ctx, card);
            if ((s32)ctx->gpr[3] == -1) continue;
            const u32 slotId = (u32)g_s16(ctx, card + HANDCARD_SLOT);
            ctx->gpr[27] = slotId;
            if ((s32)slotId == -1) continue;
            if ((s32)ctx->gpr[3] != g_s16(ctx, self + DEFQ_CARD_ID)) continue;
            if ((s32)slotId != g_s16(ctx, req + DEFR_SLOT)) continue;
            act = guest_call(ctx, PSO3_ActionList_FindActive, self);
            const u32 slot = guest_call(ctx, PSO3_Card_FindSlotByIdOffset220, act, slotId);
            if (slot == 0) continue;
            if (g_u32(ctx, slot + DEFSLOT_FLAGS) & 0x8u) continue;
            if (g_s16(ctx, card + HANDCARD_USED) != -1) continue;
            act = guest_call(ctx, PSO3_ActionList_FindActive, self);
            ctx->gpr[3] = (u32)g_s16(ctx, card + HANDCARD_SLOT);
            if (guest_call(ctx, PSO3_CardReq_Defense_CanUseDefense, (u32)g_s16(ctx, card + HANDCARD_SLOT), (u32)g_s16(ctx, self + DEFQ_SLOT2),
                           (u32)g_s16(ctx, card), seat, act + DEF_ACTION_SLOTS, 0, 0, 0) == 0)
                continue;
            g_w32(ctx, req + DEFR_DEFENDABLE, g_u32(ctx, req + DEFR_DEFENDABLE) | 1);
            break;
        }
    }
    for (int i = 0; i < 7; i++) ctx->gpr[25 + i] = old[i];
    port_frame_leave(ctx, 0x30);
}

/* Board view: 4 players x 17 slots; each slot has a card record in the action list and a screen-point record in the view. */
enum {
    BV_ACT_PLAYER_STRIDE = 0x175C,  /* action list: bytes per player */
    BV_ACT_SLOT_STRIDE   = 0x4C,    /* action list: bytes per card slot */
    BV_ACT_SLOTS         = 0x250,   /* action list: first card slot of player 0 */
    BV_VIEW_PLAYER_STRIDE = 0xCC,   /* view: bytes per player */
    BV_VIEW_SLOT_STRIDE  = 0xC,     /* view: bytes per slot (one f32[3] point) */
    BV_PT_A              = 0x88,    /* view: first projected point (x, y on screen) */
    BV_PT_B              = 0x3B8,   /* view: second projected point */
    BV_PT_C              = 0x6E8,   /* view: third projected point (z-ordered) */
    BV_CARD_FLAGS        = 0x0C,    /* card slot: u32 flags, bit 0 = on the board */
    BV_CARD_FLAGS2       = 0x24,    /* card slot: u32 flags, bit 1 = not selectable */
    STK_BV_PT_A          = 0x2C,    /* stack: copy of BV_PT_A */
    STK_BV_PT_B          = 0x20,    /* stack: copy of BV_PT_B */
    STK_BV_PT_C          = 0x14,    /* stack: copy of BV_PT_C */
    STK_BV_DELTA         = 0x08,    /* stack: vector from the current position to the candidate */
};
#define BV_F32_ZERO   (GUEST_R2 - 0x47F0u)   /* f32 0.0 */
#define BV_F32_640    (GUEST_R2 - 0x47ECu)   /* f32 640.0: screen width */
#define BV_F32_480    (GUEST_R2 - 0x47E8u)   /* f32 480.0: screen height */
#define BV_F32_1      (GUEST_R2 - 0x47E4u)   /* f32 1.0 */
#define BV_F32_5      (GUEST_R2 - 0x47E0u)   /* f32 5.0: minimum direction component */
#define BV_F32_8      (GUEST_R2 - 0x47DCu)   /* f32 8.0: weight of the off-axis distance */

/** 801E82E8 PSO3_TBoardViewHelpers_FindNearestCardInDirection (190 instructions). Over 4 players x 17 slots finds the card whose projected position is on screen and nearest in the requested direction; writes its slot and player index. */
void port_TBoardViewHelpers_FindNearestCardInDirection(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pos = ctx->gpr[4], dirv = ctx->gpr[5], force = ctx->gpr[6], out_slot = ctx->gpr[7], out_player = ctx->gpr[8];
    u32 oldr[17];
    for (unsigned i = 0; i < 17; i++) oldr[i] = ctx->gpr[15 + i];
    const double old_f31 = ctx->fpr[31], old_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x90);
#define A85_F(n) (ctx->fpr[n])
#define A85_LF(r, a) set_fpr(ctx, (r), g_f32(ctx, (a)))
    /* best distance so far (f32 0.0 until the first candidate) */
    A85_LF(31, BV_F32_ZERO);
    s32 best_slot = -1, best_player = -1;           /* r27, r26 */
    u32 r18 = 0, r19 = 0;
    for (s32 player = 0; player < 4; player++, r18 += BV_ACT_PLAYER_STRIDE, r19 += BV_VIEW_PLAYER_STRIDE) {
        const u32 base = self + r19;                /* r30 */
        u32 r17 = 0, r16 = 0;
        for (s32 slot = 0; slot < 0x11; slot++, r16 += BV_ACT_SLOT_STRIDE, r17 += BV_VIEW_SLOT_STRIDE) {
            u32 card;                               /* r31 */
            if (slot < 0x10) card = guest_call(ctx, PSO3_ActionList_FindActive, self) + (r18 + r16 + BV_ACT_SLOTS);
            else card = 0;
            const u32 rec = base + r17;             /* r15 */
            /* step 1: copy the three projected points of this slot */
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_BV_PT_A, rec + BV_PT_A);
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_BV_PT_B, rec + BV_PT_B);
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_BV_PT_C, rec + BV_PT_C);
            if (!(force != 0 || slot >= 0x10 || (card != 0 && (g_u32(ctx, card + BV_CARD_FLAGS) & 1)))) continue;
            /* step 2: skip slots whose points are off screen (0..640 x 0..480) or behind the camera (z <= 1) */
            A85_LF(3, sp + STK_BV_PT_A); A85_LF(2, BV_F32_ZERO);
            if (!(A85_F(3) > A85_F(2) || A85_F(3) == A85_F(2))) continue;
            A85_LF(1, BV_F32_640);
            if (!(A85_F(3) < A85_F(1))) continue;
            A85_LF(4, sp + STK_BV_PT_A + 4);
            if (!(A85_F(4) > A85_F(2) || A85_F(4) == A85_F(2))) continue;
            A85_LF(0, BV_F32_480);
            if (!(A85_F(4) < A85_F(0))) continue;
            A85_LF(4, sp + STK_BV_PT_B);
            if (!(A85_F(4) > A85_F(2) || A85_F(4) == A85_F(2))) continue;
            if (!(A85_F(4) < A85_F(1))) continue;
            A85_LF(1, sp + STK_BV_PT_B + 4);
            if (!(A85_F(1) > A85_F(2) || A85_F(1) == A85_F(2))) continue;
            if (!(A85_F(1) < A85_F(0))) continue;
            A85_LF(0, sp + STK_BV_PT_C); A85_LF(1, BV_F32_1);
            if (!(A85_F(0) > A85_F(1))) continue;
            A85_LF(0, sp + STK_BV_PT_C + 4);
            if (!(A85_F(0) > A85_F(1))) continue;
            if (card != 0 && (g_u32(ctx, card + BV_CARD_FLAGS2) & 2)) continue;
            /* step 3: distance from the current position, weighted by the requested direction; remember the nearest */
            A85_LF(0, pos); A85_LF(4, sp + STK_BV_PT_A + 4);
            set_fpr(ctx, 3, (float)(A85_F(3) - A85_F(0)));
            A85_LF(1, dirv); A85_LF(2, sp + STK_BV_PT_A + 8); A85_LF(0, BV_F32_5);
            write_f32(ctx, sp + STK_BV_DELTA, A85_F(3));
            set_fpr(ctx, 1, (float)(A85_F(1) * A85_F(3)));
            A85_LF(3, pos + 4);
            const int c1 = A85_F(1) > A85_F(0);
            set_fpr(ctx, 1, (float)(A85_F(4) - A85_F(3)));
            write_f32(ctx, sp + STK_BV_DELTA + 4, A85_F(1));
            A85_LF(0, pos + 8);
            set_fpr(ctx, 2, (float)(A85_F(2) - A85_F(0)));
            write_f32(ctx, sp + STK_BV_DELTA + 8, A85_F(2));
            if (c1) {
                A85_LF(0, BV_F32_8);
                set_fpr(ctx, 1, (float)(A85_F(1) * A85_F(0)));
                set_fpr(ctx, 0, (float)(A85_F(2) * A85_F(0)));
                write_f32(ctx, sp + STK_BV_DELTA + 4, A85_F(1)); write_f32(ctx, sp + STK_BV_DELTA + 8, A85_F(0));
                guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + STK_BV_DELTA);       /* Nj_Vec3_Length -> f1 */
                if (best_slot < 0 || A85_F(31) > A85_F(1)) { ctx->fpr[31] = A85_F(1); best_slot = slot; best_player = player; }
            }
            A85_LF(2, dirv + 4); A85_LF(1, sp + STK_BV_DELTA + 4); A85_LF(0, BV_F32_5);
            set_fpr(ctx, 1, (float)(A85_F(2) * A85_F(1)));
            if (A85_F(1) > A85_F(0)) {
                A85_LF(1, sp + STK_BV_DELTA); A85_LF(2, BV_F32_8); A85_LF(0, sp + STK_BV_DELTA + 8);
                set_fpr(ctx, 1, (float)(A85_F(1) * A85_F(2)));
                set_fpr(ctx, 0, (float)(A85_F(0) * A85_F(2)));
                write_f32(ctx, sp + STK_BV_DELTA, A85_F(1)); write_f32(ctx, sp + STK_BV_DELTA + 8, A85_F(0));
                guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + STK_BV_DELTA);
                if (best_slot < 0 || A85_F(31) > A85_F(1)) { ctx->fpr[31] = A85_F(1); best_slot = slot; best_player = player; }
            }
            A85_LF(2, dirv + 8); A85_LF(1, sp + STK_BV_DELTA + 8); A85_LF(0, BV_F32_5);
            set_fpr(ctx, 1, (float)(A85_F(2) * A85_F(1)));
            if (!(A85_F(1) > A85_F(0))) continue;
            A85_LF(1, sp + STK_BV_DELTA); A85_LF(2, BV_F32_8); A85_LF(0, sp + STK_BV_DELTA + 4);
            set_fpr(ctx, 1, (float)(A85_F(1) * A85_F(2)));
            set_fpr(ctx, 0, (float)(A85_F(0) * A85_F(2)));
            write_f32(ctx, sp + STK_BV_DELTA, A85_F(1)); write_f32(ctx, sp + STK_BV_DELTA + 4, A85_F(0));
            guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + STK_BV_DELTA);
            if (best_slot < 0 || A85_F(31) > A85_F(1)) { ctx->fpr[31] = A85_F(1); best_slot = slot; best_player = player; }
        }
    }
    /* step 4: report the winner (slot index and player index) when found */
    if (out_slot != 0 && best_slot >= 0) g_w32(ctx, out_slot, (u32)best_slot);
    if (out_player != 0 && best_player >= 0) g_w32(ctx, out_player, (u32)best_player);
#undef A85_F
#undef A85_LF
    a85_g2_restf(ctx, 31, old_f31, old_ps31);
    for (unsigned i = 0; i < 17; i++) ctx->gpr[15 + i] = oldr[i];
    port_frame_leave(ctx, 0x90);
}

/* Battle object ("self") fields used by GetActiveCardInput. */
enum {
    BATTLE_ME        = 0x5C,    /* s16 own seat index */
    BATTLE_INPUT_BITS = 0x60,   /* u32 input bits (low nibble = own index in the side order) */
    BATTLE_SLOT_MAP  = 0x80,    /* -> externally supplied seat->slot map (0 = build our own) */
    BATTLE_PLAYER_SLOT = 0x224, /* per-player u32 slot, stride BATTLE_PLAYER_STRIDE */
    BATTLE_PLAYER_STRIDE = 0x175C,
    STK_SIDE_MINE    = 0x18,    /* stack: seats on the active player's side */
    STK_SIDE_OTHER   = 0x08,    /* stack: seats on the other side */
    STK_SEAT_SLOTS   = 0x28,    /* stack: u32[4] seat -> slot map */
};

/** 801EF6D0 PSO3_Battle_GetActiveCardInput (171 instructions). Sorts the four seats into the active player's side and the others, builds a seat->slot map, and stores the map and the input bits into the battle object. */
void port_Battle_GetActiveCardInput(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 old[32];
    for (unsigned r = 20; r <= 31; r++) old[r] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, 0x70);
    const u32 ruler = G_PLAYER_TABLE;
    s32 mineRuler = -1;
    u32 mineBlock = 0;
    const s32 me = g_s16(ctx, self + BATTLE_ME);
    ctx->gpr[24] = self; ctx->gpr[27] = (u32)me;
    if (guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, (u32)me)) {
        mineRuler = (s32)guest_call(ctx, PSO3_TCardRuler_Get24, g_u32(ctx, ruler + (u32)me * 4));
        mineBlock = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)me);
    }
    /* step 1: split the active seats into "my side" (same ruler and team block) and "other side" */
    s32 cntA = 0, cntB = 0, myIndex = 0;
    for (s32 i = 0; i < 4; i++) {
        if (guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, (u32)i) == 0) continue;
        const u32 block = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)(s32)(s16)i);
        const s32 theirRuler = (s32)guest_call(ctx, PSO3_TCardRuler_Get24, g_u32(ctx, ruler + (u32)i * 4));
        int sameSide;
        if (mineRuler == theirRuler && guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) == 0 && block != 0 && mineBlock != 0 &&
            (s8)g_u8(ctx, mineBlock + 7) == (s8)g_u8(ctx, block + 7))
            sameSide = 1;
        else
            sameSide = (i == me);
        if (sameSide) {
            if (i == me) myIndex = cntA;
            g_w32(ctx, sp + STK_SIDE_MINE + (u32)cntA * 4, (u32)i);
            cntA++;
        } else {
            g_w32(ctx, sp + STK_SIDE_OTHER + (u32)cntB * 4, (u32)i);
            cntB++;
        }
    }
    /* step 2: seat -> slot map: my side first, then the others, offset by 7 (two on my side) or 3 */
    for (u32 k = 0; k < 4; k++) g_w32(ctx, sp + STK_SEAT_SLOTS + k * 4, 0);
    {
        const s32 bias = (cntA == 2) ? 7 : 3;
        for (s32 i = 0; i < cntA; i++) g_w32(ctx, sp + STK_SEAT_SLOTS + g_u32(ctx, sp + STK_SIDE_MINE + (u32)i * 4) * 4, (u32)(i + bias));
        for (s32 i = 0; i < cntB; i++) g_w32(ctx, sp + STK_SEAT_SLOTS + g_u32(ctx, sp + STK_SIDE_OTHER + (u32)i * 4) * 4, (u32)(i + cntA + bias));
    }
    /* step 3: store the map and input bits into the battle object (use our own map when none was supplied) */
    u32 slots = g_u32(ctx, self + BATTLE_SLOT_MAP);
    u32 bits = g_u32(ctx, self + BATTLE_INPUT_BITS);
    if (slots == 0) {
        slots = sp + STK_SEAT_SLOTS;
        bits &= 0xFFFFFFF0u;
        const s32 v = (s32)guest_call(ctx, PSO3_TCCGetCardInput_GetRecordValueIfActive, (u32)me);
        if (v >= 0) bits |= (u32)v;
        else bits |= (u32)myIndex;
    }
    for (u32 k = 0; k < 4; k++) g_w32(ctx, self + BATTLE_PLAYER_SLOT + k * BATTLE_PLAYER_STRIDE, g_u32(ctx, slots + k * 4));
    g_w32(ctx, self + BATTLE_INPUT_BITS, bits);
    ctx->gpr[3] = 0x5D70; /* last r3: 4 * 0x175C */
    for (unsigned r = 20; r <= 31; r++) ctx->gpr[r] = old[r];
    port_frame_leave(ctx, 0x70);
}

/** 801EFFE4 PSO3_TCardPlayerSub_Thunk_Battle_ClientTickSlot3 (2 instructions). Thunk: this - 0x14, then tail call PSO3_Battle_ClientTick. */
void port_TCardPlayerSub_Thunk_Battle_ClientTickSlot3(CPUState* ctx) {
    /* adjust this by the base-class offset (0x14), then continue with the battle client tick */
    ctx->gpr[3] = ctx->gpr[3] - 0x14;
    guest_call(ctx, PSO3_Battle_ClientTick, ctx->gpr[3]);
}

/* Appearance record tables (stride HUMOR_RECORD_SIZE bytes per record). */
#define HUMOR_BATTLE_PLAYERS  G_HUMOR_BATTLE_PLAYERS   /* per-player battle records (stride 0x43C), appearance at +0x390 */
#define HUMOR_TABLE_2AA       G_HUMOR_TABLE_2AA   /* appearance records for card ids 0x2AA..0x2B5 */
#define HUMOR_TABLE_47        G_HUMOR_TABLE_47   /* appearance records for card ids 0x47..0x53 (id 0x49 excluded) */
#define HUMOR_TABLE_DEFAULT   G_HUMOR_TABLE_DEFAULT   /* appearance records indexed by a85_g3_humor_index(id) */
enum {
    HUMOR_RECORD_SIZE = 0x50,
    HUMOR_BATTLE_STRIDE = 0x43C,    /* per-player battle record size */
    HUMOR_BATTLE_APPEAR = 0x390,    /* appearance record offset inside a battle record */
    HUMOR_IDENTITY_APPEAR = 0x370,  /* appearance record offset inside the current identity */
};

/** 80200170 PSO3_TCFigureHumor_GetAppearanceForCard (165 instructions). Returns the address of the appearance record for a card id: the player's own (story character) record, or an entry of a fixed 0x50-byte table picked by the id. */
void port_TCFigureHumor_GetAppearanceForCard(CPUState* ctx) {
    const u32 card = ctx->gpr[3], player = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = card; ctx->gpr[31] = player;
    const s32 id = (s32)card;
    u32 result;
    /* story-character cards use the player's own record; other ids index fixed tables */
    if (guest_call(ctx, PSO3_Card_IsStoryCharOwned_801E9AA4, (u32)(s32)(s16)card) != 0) {
        if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0)
            result = HUMOR_BATTLE_PLAYERS + player * HUMOR_BATTLE_STRIDE + HUMOR_BATTLE_APPEAR;
        else
            result = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, player) + HUMOR_IDENTITY_APPEAR;
    } else if (id >= 0x2AA && id <= 0x2B5) {
        result = HUMOR_TABLE_2AA + (u32)(id - 0x2AA) * HUMOR_RECORD_SIZE;
    } else if (id >= 0x47 && id <= 0x53 && id != 0x49) {
        if (id > 0x49) result = HUMOR_TABLE_47 + (u32)(id - 0x48) * HUMOR_RECORD_SIZE;
        else           result = HUMOR_TABLE_47 + (u32)(id - 0x47) * HUMOR_RECORD_SIZE;
    } else {
        result = HUMOR_TABLE_DEFAULT + a85_g3_humor_index(id) * HUMOR_RECORD_SIZE;
    }
    ctx->gpr[3] = result;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802009CC PSO3_TCFigureHumor_ClassInit (9 instructions). Runs the stub, then loads the player effect model assets. */
void port_TCFigureHumor_ClassInit(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* empty stub, kept for call-order fidelity */
    guest_call(ctx, PSO3_Stub_Nop_AN);
    guest_call(ctx, PSO3_PlayerEffModel_LoadAssets);
    port_frame_leave(ctx, 0x10);
}

/* Card figure overlay: draw packet fields and the global overlay state (G_GAME_OVERLAY_FIG). */
enum {
    PKT_TYPE        = 0x00,   /* draw packet: u8 type (1) */
    PKT_SUBTYPE     = 0x01,   /* draw packet: u8 sub-type (0xC) */
    PKT_COUNT       = 0x02,   /* draw packet: u16 number of point-list entries */
    PKT_KIND        = 0x04,   /* draw packet: u32 kind (0x41) */
    PKT_POINTS      = 0x08,   /* draw packet: -> point list (f32[3] each) */
    PKT_POINT_BYTES = 0x0C,   /* draw packet: number of points (buffer size argument) */
    OVL_POINT_SIZE  = 0x0C,   /* bytes per point */
    OVL_BUILD_FLAG  = 0x458,  /* overlay state: u32 flag, 0 = built by the callback, 1 = by ComputeOverlayTransform */
    OVL_DEPTH_LIMIT = 0x460,  /* overlay state: f32 depth below which anchors are recorded */
    OVL_DEPTH_MAX   = 0x46C,  /* overlay state: f32 largest depth seen */
    OVL_DEPTH_MIN   = 0x470,  /* overlay state: f32 smallest depth seen */
    OVL_ANCHOR_N    = 0x4A8,  /* overlay state: s32 number of recorded anchor points (max 4) */
    OVL_ANCHORS     = 0x4AC,  /* overlay state: anchor points (f32[3] each) */
    OVL_SCALE       = 0x4EC,  /* overlay state: f32 scale (compared against 0.01) */
    STK_OVL_WORLD   = 0x20,   /* stack: transformed point */
    STK_OVL_LOCAL   = 0x14,   /* stack: point back in model space */
    STK_OVL_OFFSET  = 0x08,   /* stack: scratch offset vector (x, y, z) */
};
#define OVL_F32_ZERO     (GUEST_R2 - 0x441C)   /* f32 0.0 */
#define OVL_F32_EPSILON  (GUEST_R2 - 0x43B0)   /* f32 0.01 */
#define OVL_F32_MIN_DIST (GUEST_R2 - 0x43D4)   /* f32 5.0: anchors closer than this are duplicates */
#define OVL_F32_POS_BIG  (GUEST_R2 - 0x43F4)   /* f32 500.0: initial depth max sentinel */
#define OVL_F32_NEG_BIG  (GUEST_R2 - 0x43F0)   /* f32 -500.0: initial depth min sentinel */
#define OVL_SD_VIEW_MATRIX (-0x4534)           /* small data: -> current view matrix */

/** 80211C78 PSO3_CardFigure_DrawOverlayCallback (195 instructions). For a type-1/0xC/0x41 draw packet: transforms each point of its list into a freshly allocated buffer, tracks the min/max depth and records new overlay anchor points in the global state. */
void port_CardFigure_DrawOverlayCallback(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    u32 old[7];
    for (int i = 0; i < 7; i++) old[i] = ctx->gpr[25 + i];
    f64 oldf[3], oldp[3];
    for (int i = 0; i < 3; i++) { oldf[i] = ctx->fpr[29 + i]; oldp[i] = (f64)(f32)ctx->ps1[29 + i]; }
    const u32 sp = port_frame_enter(ctx, 0x80);
    port_save_fpr(ctx, sp + 0x70, 31);
    port_save_fpr(ctx, sp + 0x60, 30);
    port_save_fpr(ctx, sp + 0x50, 29);
    ctx->gpr[30] = pkt;
    /* step 1: only the type-1 / 0xC / 0x41 packet is handled; copy its point list into a pool buffer */
    if (g_u8(ctx, pkt + PKT_TYPE) == 1 && g_u8(ctx, pkt + PKT_SUBTYPE) == 0x0C && g_u32(ctx, pkt + PKT_KIND) == 0x41) {
        u32 src = g_u32(ctx, pkt + PKT_POINTS);                                         /* r27 */
        ctx->gpr[3] = g_u32(ctx, pkt + PKT_POINT_BYTES);
        const u32 dstBase = guest_call(ctx, PSO3_Pool_AllocStepping, ctx->gpr[3]);
        u32 dst = dstBase;                                                     /* r26 */
        ctx->gpr[31] = dstBase; ctx->gpr[26] = dstBase;
        if (dst != 0) {
            u32 g = g_u32(ctx, G_GAME_OVERLAY_FIG);
            g_w32(ctx, g + OVL_BUILD_FLAG, 0);
            u32 count = g_u16(ctx, pkt + PKT_COUNT);                                   /* r28 */
            guest_call(ctx, PSO3_Nj_GetMatrix_80386FE8, g_u32(ctx, SMALL_DATA(OVL_SD_VIEW_MATRIX)));
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
            guest_call(ctx, PSO3_Nj_SetMatrix_803879A8, 0, g_u32(ctx, G_GAME_OVERLAY_VIEW_MTX));
            set_fpr(ctx, 30, g_f32(ctx, OVL_F32_ZERO));
            ctx->fpr[29] = ctx->fpr[30];
            /* step 2: for each point: transform to view space, track the depth range, and record anchors in front of the depth limit */
            for (;;) {
                const bool more = (count != 0);
                count--;
                ctx->gpr[28] = count;
                if (!more) break;
                ctx->gpr[27] = src; ctx->gpr[26] = dst;
                do {
                    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, dst, src);
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, g_u32(ctx, SMALL_DATA(OVL_SD_VIEW_MATRIX)), dst, sp + STK_OVL_WORLD);
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_OVL_WORLD, sp + STK_OVL_WORLD);
                    set_fpr(ctx, 1, g_f32(ctx, sp + STK_OVL_WORLD + 8));
                    if (ctx->fpr[1] > ctx->fpr[30]) ctx->fpr[30] = ctx->fpr[1];
                    if (ctx->fpr[1] < ctx->fpr[29]) ctx->fpr[29] = ctx->fpr[1];
                    g = g_u32(ctx, G_GAME_OVERLAY_FIG);
                    ctx->gpr[3] = g;
                    set_fpr(ctx, 3, g_f32(ctx, g + OVL_DEPTH_LIMIT));
                    if (!(ctx->fpr[1] < ctx->fpr[3])) break;
                    set_fpr(ctx, 0, g_f32(ctx, g + OVL_SCALE));
                    set_fpr(ctx, 2, g_f32(ctx, OVL_F32_EPSILON));
                    if (!(ctx->fpr[0] <= ctx->fpr[2])) break;                  /* fcmpo + cror lt,eq */
                    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[3]));
                    set_fpr(ctx, 0, g_f32(ctx, OVL_F32_ZERO));
                    write_f32(ctx, sp + STK_OVL_OFFSET + 8, ctx->fpr[3]);
                    fmadds_to_fpr(ctx, 1, 2, 1, 3);                                    /* fmadds f1 = f2*f1 + f3 */
                    write_f32(ctx, sp + STK_OVL_OFFSET, ctx->fpr[0]);
                    write_f32(ctx, sp + STK_OVL_OFFSET + 4, ctx->fpr[0]);
                    write_f32(ctx, sp + STK_OVL_WORLD + 8, ctx->fpr[1]);
                    ctx->gpr[3] = g;
                    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
                    guest_call(ctx, PSO3_Nj_InvertMatrix_8038706C, 0);
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_OVL_WORLD, sp + STK_OVL_LOCAL);
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_OVL_OFFSET, sp + STK_OVL_OFFSET);
                    guest_call(ctx, PSO3_Nj_SetMatrix_803879A8, 0, g_u32(ctx, SMALL_DATA(OVL_SD_VIEW_MATRIX)));
                    guest_call(ctx, PSO3_Nj_InvertMatrix_8038706C, 0);
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_OVL_LOCAL, dst);
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_OVL_OFFSET, sp + STK_OVL_OFFSET);
                    guest_call(ctx, PSO3_Nj_SetMatrix_803879A8, 0, g_u32(ctx, SMALL_DATA(OVL_SD_VIEW_MATRIX)));
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, dst, sp + STK_OVL_WORLD);
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_OVL_OFFSET, sp + STK_OVL_OFFSET);
                    guest_call(ctx, PSO3_Nj_SetMatrix_803879A8, 0, g_u32(ctx, G_GAME_OVERLAY_TRAIL_MTX));
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_OVL_WORLD, sp + STK_OVL_WORLD);
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_OVL_OFFSET, sp + STK_OVL_OFFSET);
                    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_OVL_WORLD, sp + STK_OVL_OFFSET);
                    g = g_u32(ctx, G_GAME_OVERLAY_FIG);
                    ctx->gpr[3] = g;
                    if (g_s32(ctx, g + OVL_ANCHOR_N) < 4) {
                        set_fpr(ctx, 31, g_f32(ctx, OVL_F32_MIN_DIST));
                        u32 k = 0, off = 0;                                    /* r25, r29 */
                        for (;;) {
                            const u32 g5 = g_u32(ctx, G_GAME_OVERLAY_FIG);
                            if (!((s32)k < g_s32(ctx, g5 + OVL_ANCHOR_N))) break;
                            ctx->gpr[25] = k; ctx->gpr[29] = off;
                            guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, g5 + (off + OVL_ANCHORS), sp + STK_OVL_WORLD);   /* PSO3_Nj_Vec3_Distance -> f1 */
                            if (ctx->fpr[1] < ctx->fpr[31]) { k = 0xFFFFFFFFu; break; }
                            k++; off += OVL_POINT_SIZE;
                        }
                        if ((s32)k >= 0) {
                            const u32 g6 = g_u32(ctx, G_GAME_OVERLAY_FIG);
                            const u32 n = g_u32(ctx, g6 + OVL_ANCHOR_N);
                            g_w32(ctx, g6 + OVL_ANCHOR_N, n + 1);
                            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, g6 + n * OVL_POINT_SIZE + OVL_ANCHORS, sp + STK_OVL_WORLD);
                        }
                    }
                    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
                } while (0);
                dst += OVL_POINT_SIZE;
                src += OVL_POINT_SIZE;
            }
            /* step 3: flush the new buffer, point the packet at it, and widen the overlay depth range */
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            const u32 n = g_u32(ctx, pkt + PKT_POINT_BYTES);
            guest_call(ctx, SDK_DCFlushRange, dstBase, n * OVL_POINT_SIZE);
            g_w32(ctx, pkt + PKT_POINTS, dstBase);
            g = g_u32(ctx, G_GAME_OVERLAY_FIG);
            ctx->gpr[3] = g;
            set_fpr(ctx, 1, g_f32(ctx, g + OVL_DEPTH_MAX));
            bool store = ctx->fpr[30] > ctx->fpr[1];
            if (!store) { set_fpr(ctx, 0, g_f32(ctx, OVL_F32_POS_BIG)); store = (ctx->fpr[0] == ctx->fpr[1]); }
            if (store) write_f32(ctx, g + OVL_DEPTH_MAX, ctx->fpr[30]);
            g = g_u32(ctx, G_GAME_OVERLAY_FIG);
            ctx->gpr[3] = g;
            set_fpr(ctx, 1, g_f32(ctx, g + OVL_DEPTH_MIN));
            store = ctx->fpr[29] < ctx->fpr[1];
            if (!store) { set_fpr(ctx, 0, g_f32(ctx, OVL_F32_NEG_BIG)); store = (ctx->fpr[0] == ctx->fpr[1]); }
            if (store) write_f32(ctx, g + OVL_DEPTH_MIN, ctx->fpr[29]);
        }
    }
    for (int i = 0; i < 3; i++) { ctx->fpr[29 + i] = oldf[i]; ctx->ps1[29 + i] = oldp[i]; }
    for (int i = 0; i < 7; i++) ctx->gpr[25 + i] = old[i];
    port_frame_leave(ctx, 0x80);
}

/** 80211FE0 PSO3_CardFigure_ComputeOverlayTransform (168 instructions). Transforms each figure vertex through the matrix stack, tracks min/max y and records distinct points. */
void port_CardFigure_ComputeOverlayTransform(CPUState* ctx) {
    const u32 arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    G4_SAVE(24)
    G4_FSAVE(29)
    const u32 sp = port_frame_enter(ctx, 0x70);
    u32 r3, r4, r5;
    /* step 1: unpack the figure data (vertex runs and a 2-bit mode) and start a view-space matrix */
    G4_R(26) = arg5;
    r5 = g_u32(ctx, arg6);
    G4_R(29) = g_u32(ctx, arg4);
    G4_R(28) = g_u32(ctx, G4_R(26));
    G4_R(25) = (r5 >> 14) & 3;
    r3 = g_u32(ctx, G_GAME_OVERLAY_FIG);
    G4_R(27) = r5 & 0x3FFF;
    g_w32(ctx, r3 + OVL_BUILD_FLAG, 1);
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4, r3);
    r4 = g_u32(ctx, G_GAME_OVERLAY_VIEW_MTX);
    guest_call(ctx, PSO3_Nj_SetMatrix_803879A8, 0, r4);
    G4_LFS(30, OVL_F32_ZERO);
    G4_R(31) = G4_R(25) << 1;
    ctx->fpr[29] = ctx->fpr[30];
    /* step 2: for each vertex run: copy to the overlay skin buffer, transform, track depth, record anchors */
    do {
        const s32 count = g_s16(ctx, G4_R(29));
        G4_R(29) += 2;
        G4_R(30) = (u32)count;
        if (count < 0) G4_R(30) = (u32)(-count);
        do {
            u32 off = (u32)g_s16(ctx, G4_R(29)) << 5;
            r3 = g_u32(ctx, G_FIGURE_SKIN_OVERLAY_AT) + off;
            r4 = G4_R(28) + off;
            guest_call(ctx, PSO3_Struct20_CopyWords, r3, r4);
            off = (u32)g_s16(ctx, G4_R(29)) << 5;
            r4 = g_u32(ctx, G_FIGURE_SKIN_OVERLAY_AT) + off;
            guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, r4, sp + STK_OVL_LOCAL);
            G4_LFS(1, sp + STK_OVL_LOCAL + 4);
            if (ctx->fpr[1] > ctx->fpr[30]) ctx->fpr[30] = ctx->fpr[1];
            if (ctx->fpr[1] < ctx->fpr[29]) ctx->fpr[29] = ctx->fpr[1];
            r3 = g_u32(ctx, G_GAME_OVERLAY_FIG);
            G4_LFS(3, r3 + OVL_DEPTH_LIMIT);
            if (ctx->fpr[1] < ctx->fpr[3]) {
                G4_LFS(0, r3 + OVL_SCALE);
                G4_LFS(2, OVL_F32_EPSILON);
                if (ctx->fpr[0] < ctx->fpr[2] || ctx->fpr[0] == ctx->fpr[2]) {
                    G4_FSUB(1, 1, 3);
                    G4_LFS(0, OVL_F32_ZERO);
                    G4_STFS(3, sp + STK_OVL_OFFSET + 4);
                    a85_g4_fma(ctx, 1, 2, 1, 3, 0, 0);
                    G4_STFS(0, sp + STK_OVL_OFFSET);
                    G4_STFS(0, sp + STK_OVL_OFFSET + 8);
                    G4_STFS(1, sp + STK_OVL_LOCAL + 4);
                    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4, r3);
                    guest_call(ctx, PSO3_Nj_InvertMatrix_8038706C, 0);
                    off = (u32)g_s16(ctx, G4_R(29)) << 5;
                    r5 = g_u32(ctx, G_FIGURE_SKIN_OVERLAY_AT) + off;
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_OVL_LOCAL, r5);
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_OVL_OFFSET, sp + STK_OVL_OFFSET);
                    r4 = g_u32(ctx, G_GAME_OVERLAY_TRAIL_MTX);
                    guest_call(ctx, PSO3_Nj_SetMatrix_803879A8, 0, r4);
                    off = (u32)g_s16(ctx, G4_R(29)) << 5;
                    r4 = g_u32(ctx, G_FIGURE_SKIN_OVERLAY_AT) + off;
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, r4, sp + STK_OVL_LOCAL);
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_OVL_OFFSET, sp + STK_OVL_OFFSET);
                    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_OVL_LOCAL, sp + STK_OVL_OFFSET);
                    r3 = g_u32(ctx, G_GAME_OVERLAY_FIG);
                    if ((s32)g_u32(ctx, r3 + OVL_ANCHOR_N) < 4) {
                        G4_LFS(31, OVL_F32_MIN_DIST);
                        G4_R(24) = 0;
                        G4_R(25) = 0;
                        for (;;) {
                            r5 = g_u32(ctx, G_GAME_OVERLAY_FIG);
                            if (!((s32)G4_R(24) < (s32)g_u32(ctx, r5 + OVL_ANCHOR_N))) break;
                            guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, r5 + (G4_R(25) + OVL_ANCHORS), sp + STK_OVL_LOCAL);
                            if (ctx->fpr[1] < ctx->fpr[31]) { G4_R(24) = 0xFFFFFFFFu; break; }
                            G4_R(24)++;
                            G4_R(25) += OVL_POINT_SIZE;
                        }
                        if ((s32)G4_R(24) >= 0) {
                            const u32 r6 = g_u32(ctx, G_GAME_OVERLAY_FIG);
                            r5 = g_u32(ctx, r6 + OVL_ANCHOR_N);
                            g_w32(ctx, r6 + OVL_ANCHOR_N, r5 + 1);
                            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, r6 + (r5 * OVL_POINT_SIZE + OVL_ANCHORS), sp + STK_OVL_LOCAL);
                        }
                        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
                    } else {
                        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
                    }
                }
            }
            G4_R(30)--;
            G4_R(29) += 6;
            G4_R(29) += G4_R(31);
        } while (G4_R(30) != 0);
        G4_R(27)--;
    } while (G4_R(27) != 0);
    /* step 3: publish the skin buffer and widen the overlay depth range */
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    g_w32(ctx, G4_R(26), g_u32(ctx, G_FIGURE_SKIN_OVERLAY_AT));
    r3 = g_u32(ctx, G_GAME_OVERLAY_FIG);
    G4_LFS(1, r3 + OVL_DEPTH_MAX);
    if (ctx->fpr[30] > ctx->fpr[1]) {
        G4_STFS(30, r3 + OVL_DEPTH_MAX);
    } else {
        G4_LFS(0, OVL_F32_POS_BIG);
        if (ctx->fpr[0] == ctx->fpr[1]) G4_STFS(30, r3 + OVL_DEPTH_MAX);
    }
    r3 = g_u32(ctx, G_GAME_OVERLAY_FIG);
    G4_LFS(1, r3 + OVL_DEPTH_MIN);
    if (ctx->fpr[29] < ctx->fpr[1]) {
        G4_STFS(29, r3 + OVL_DEPTH_MIN);
    } else {
        G4_LFS(0, OVL_F32_NEG_BIG);
        if (ctx->fpr[0] == ctx->fpr[1]) G4_STFS(29, r3 + OVL_DEPTH_MIN);
    }
    ctx->gpr[3] = r3;
    G4_FREST(29)
    G4_REST(24)
    port_frame_leave(ctx, 0x70);
}

/** 8021455C PSO3_TCAeFrmBigCard_SubThunkS7 (2 instructions). Adjusts this by -0xD8 and tail-calls FindCardToShow. */
void port_TCAeFrmBigCard_SubThunkS7(CPUState* ctx) {
    /* adjust this by the base-class offset (-0xD8) and forward the call */
    guest_call(ctx, PSO3_TCAeFrmBigCard_FindCardToShow, ctx->gpr[3] - 0xD8u);
}

/* Action pool record (type 5/6 = attack/effect, 1 = state replace) and the local slot-state copy. */
enum {
    APOOL_TYPE       = 0x000,   /* record: s32 type */
    APOOL_OWNER      = 0x004,   /* record: s8 owner */
    APOOL_SLOT_A     = 0x00C,   /* record: s16 first slot id */
    APOOL_OTHER      = 0x050,   /* record: s8 compared against the owner; also the nested state copied for type 1 */
    APOOL_SLOT_B     = 0x058,   /* record: s16 second slot id */
    APOOL_AMOUNT     = 0x066,   /* record: u8 amount */
    APOOL_STATUS     = 0x150,   /* record: s8 status code (sign = remove) */
    APOOL_FLAGS      = 0x154,   /* record: u32 flags (0x43 counted, 0x40 = A, 1 = B, 0xA0 selects the stat, 4 = status) */
    APOOL_VALUE_A    = 0x158,   /* record: u8 value applying to slot A */
    APOOL_VALUE_B    = 0x159,   /* record: u8 value applying to slot B */
    STK_POOL_PTR     = 0x08,    /* stack: the pool pointer */
    STK_SLOTSTATE    = 0x0C,    /* stack: local slot-state copy */
    STK_SLOTSTATE_ID = 0x14,    /* stack: slot-state slot id (s16, -1 = empty) */
    STK_SLOTSTATE_STAT0 = 0x28,  /* stack: slot-state stat byte 0 (reduced by matching records) */
    STK_SLOTSTATE_STAT1 = 0x29,  /* stack: slot-state stat byte 1 */
    STK_SLOTSTATE_STAT2 = 0x2A,  /* stack: slot-state stat byte 2 */
    STK_SLOTSTATE_STAT4 = 0x2C,  /* stack: slot-state stat byte compared with byte 0 */
    STK_SLOTSTATE_FLAGS = 0x30, /* stack: slot-state flags */
    STK_SLOTSTATE_STATUS = 0x34, /* stack: slot-state status bit mask */
    STK_OUT_FLAG    = 0xA8,     /* stack argument: -> out flag */
};

/** 80216A70 PSO3_CardSlotState_CopyChecked (219 instructions). Walks the action pool records of a battle, folding the matching ones into a local slot-state copy (stats, flags, status masks); on success copies it out and fills the optional out counters. Returns 1 when something matched, else 0. */
void port_CardSlotState_CopyChecked(CPUState* ctx) {
    const u32 pool = ctx->gpr[3], srcState = ctx->gpr[4];
    const u32 outState = ctx->gpr[5], outCnt29 = ctx->gpr[6], outCnt28 = ctx->gpr[7];
    const u32 outCnt25 = ctx->gpr[8], outFlags26 = ctx->gpr[9], outVal24 = ctx->gpr[10];
    u32 old[18];
    for (int i = 0; i < 18; i++) old[i] = ctx->gpr[14 + i];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    const u32 outFlag30 = g_u32(ctx, sp + STK_OUT_FLAG);                                /* stack argument (r14) */
    g_w32(ctx, sp + STK_POOL_PTR, pool);
    u32 r30 = 1;
    ctx->gpr[30] = r30;
    guest_call(ctx, PSO3_CardSlotState_Copy_801EDB50, sp + STK_SLOTSTATE, srcState);
    u32 ret;
    if (g_s16(ctx, sp + STK_SLOTSTATE_ID) == -1) {
        ret = 0;
    } else {
        u32 r29 = 0, r28 = 0, r27 = 0, r26 = 0, r25 = 0, r24 = 0, r23 = 0, r22 = 0;
        /* walk the pool records: fold each matching one into the local slot state and the counters */
        for (;;) {
            const u32 rec = guest_call(ctx, PSO3_ActionPool_GetRecord_802175C8, g_u32(ctx, sp + STK_POOL_PTR), r27);
            ctx->gpr[31] = rec;
            if (rec == 0) break;
            const s32 type = g_s32(ctx, rec + APOOL_TYPE);
            r27++;
            ctx->gpr[27] = r27;
            if (type == 5 || type == 6) {
                if (type == 6) r23 = 1;
                const s32 id = g_s16(ctx, sp + STK_SLOTSTATE_ID);
                if (g_s16(ctx, rec + APOOL_SLOT_A) == id) {
                    const u32 v = g_u8(ctx, rec + APOOL_VALUE_A);
                    if ((s32)(s8)v != 0) {
                        r24 = (u32)(s32)(s8)v;
                        r22 = 1;
                        if (r24 != 0) r30 = 0;
                    }
                }
                if (g_s16(ctx, rec + APOOL_SLOT_B) == id) {
                    const u32 v = g_u8(ctx, rec + APOOL_VALUE_B);
                    if ((s32)(s8)v != 0) {
                        if ((s32)(s8)g_u8(ctx, rec + APOOL_OWNER) != (s32)(s8)g_u8(ctx, rec + APOOL_OTHER)) {
                            r24 = (u32)(s32)(s8)v;
                            if (r24 != 0) r30 = 0;
                        }
                    }
                    const u32 flags = g_u32(ctx, rec + APOOL_FLAGS);
                    r22 = 1;
                    r26 |= flags;
                    if (flags & 0x43u) {
                        if (flags & 0x40u) {
                            r28++;
                        } else {
                            r29++;
                            if (flags & 1u) r25++;
                        }
                        const u32 m = flags & 0xA0u;
                        if (m == 0 || m == 0x20u) {
                            const u32 d = g_u8(ctx, rec + APOOL_AMOUNT);
                            g_w8(ctx, sp + STK_SLOTSTATE_STAT0, g_u8(ctx, sp + STK_SLOTSTATE_STAT0) - d);
                            if ((s32)(s8)d != 0) r30 = 0;
                        }
                        if ((g_u32(ctx, rec + APOOL_FLAGS) & 0xA0u) == 0xA0u) {
                            const u32 d = g_u8(ctx, rec + APOOL_AMOUNT);
                            g_w8(ctx, sp + STK_SLOTSTATE_STAT2, g_u8(ctx, sp + STK_SLOTSTATE_STAT2) - d);
                            if ((s32)(s8)d != 0) r30 = 0;
                        }
                        if ((g_u32(ctx, rec + APOOL_FLAGS) & 0xA0u) == 0x80u) {
                            const u32 d = g_u8(ctx, rec + APOOL_AMOUNT);
                            g_w8(ctx, sp + STK_SLOTSTATE_STAT1, g_u8(ctx, sp + STK_SLOTSTATE_STAT1) - d);
                            if ((s32)(s8)d != 0) r30 = 0;
                        }
                    }
                    if (g_u32(ctx, rec + APOOL_FLAGS) & 0x4u) {
                        const s32 code = (s32)(s8)g_u8(ctx, rec + APOOL_STATUS);
                        ctx->gpr[21] = (u32)code;
                        if (code == 0x7E) {
                            g_w32(ctx, sp + STK_SLOTSTATE_FLAGS, g_u32(ctx, sp + STK_SLOTSTATE_FLAGS) | 2);
                            r30 = 0;
                        } else {
                            if (guest_call(ctx, PSO3_Card_HasBlockingCondition, (u32)code) != 0) r30 = 0;
                            if (code < 0) {
                                if (-code != 9) {
                                    const u32 mask = guest_call(ctx, PSO3_Table_OrMasksById, (u32)(-code));
                                    g_w32(ctx, sp + STK_SLOTSTATE_STATUS, g_u32(ctx, sp + STK_SLOTSTATE_STATUS) & ~mask);
                                }
                            } else if (code != 9) {
                                const u32 mask = guest_call(ctx, PSO3_Table_OrMasksById, (u32)code);
                                g_w32(ctx, sp + STK_SLOTSTATE_STATUS, g_u32(ctx, sp + STK_SLOTSTATE_STATUS) | mask);
                                for (u32 b = 0; b < 32; b++)
                                    if (mask & (1u << b)) g_w8(ctx, sp + STK_SLOTSTATE + 0x2C + b, g_u8(ctx, rec + APOOL_AMOUNT));
                            }
                        }
                    }
                }
            } else if (type == 1) {
                if (g_s16(ctx, rec + APOOL_SLOT_B) == g_s16(ctx, sp + STK_SLOTSTATE_ID)) {
                    r22 = 1;
                    guest_call(ctx, PSO3_CardSlotState_Copy_801EDB50, sp + 0x0C, rec + APOOL_OTHER);
                    r30 = 0;
                }
            }
            ctx->gpr[30] = r30;
            if (r23 == 0) break;
            r23 = 0;
        }
        const u32 b28 = g_u8(ctx, sp + STK_SLOTSTATE_STAT0), b2c = g_u8(ctx, sp + STK_SLOTSTATE_STAT4);
        if ((s32)(s8)b28 > (s32)(s8)b2c && (s32)(s8)b2c > 0) g_w8(ctx, sp + 0x2C, b28);
        if (outFlag30 != 0) g_w32(ctx, outFlag30, r30);
        if (outVal24 != 0) g_w32(ctx, outVal24, r24);
        if (r22 == 0 || outState == 0) {
            ret = 0;
        } else {
            guest_call(ctx, PSO3_CardSlotState_Copy_801EDB50, outState, sp + 0x0C);
            if (outCnt29 != 0) g_w32(ctx, outCnt29, r29);
            if (outCnt25 != 0) g_w32(ctx, outCnt25, r25);
            if (outCnt28 != 0) g_w32(ctx, outCnt28, r28);
            if (outFlags26 != 0) g_w32(ctx, outFlags26, r26);
            ret = 1;
        }
    }
    ctx->gpr[3] = ret;
    for (int i = 0; i < 18; i++) ctx->gpr[14 + i] = old[i];
    port_frame_leave(ctx, 0xA0);
}

/* CardDraw: shared layout of the draw object ("self"), its slot records and the stack workspace of the
 * glyph-sprite drawers (DrawSpriteSlot A/C, DrawCardSpriteSimple, DrawCardWithGlyphAlt/Alt2). */
enum {
    DREC_ENTRY_TABLE = 0x04,   /* self: -> array of slot records */
    CDRAW_SLOT_STRIDE = 0x3C,  /* bytes per slot record */
    CDRAW_SLOT_W     = 0x08,   /* slot record: f32 width */
    CDRAW_SLOT_H     = 0x0C,   /* slot record: f32 height */
    CDRAW_Z          = 0x0C,   /* self: f32 depth (copied into the sprite z) */
    DREC_FLAGS      = 0x10,   /* self: u16 flags (bit 4 tags glyphs with 0x08000000) */
    STK_CD_ARGS      = 0x08,   /* stack: DrawCardSprite extra args: [0] -> state, [1] = 1, [2] = 0 (0x08, 0x0C, 0x10) */
    STK_CD_GLYPH_H   = 0x18,   /* stack: glyph size output, second value */
    STK_CD_GLYPH_W   = 0x1C,   /* stack: glyph size output, first value (also the pen advance) */
    STK_CD_X         = 0x20,   /* stack: sprite cursor x */
    STK_CD_Y         = 0x24,   /* stack: sprite cursor y */
    STK_CD_Z         = 0x28,   /* stack: sprite cursor z */
    STK_CD_STATE     = 0x2C,   /* stack: draw-state block (Vec4i_Zero / EndState) */
    STK_CD_GLYPHS    = 0x40,   /* stack: glyph id list (u32 each) */
    CDRAW_MAX_DIGITS = 0x3C,   /* at most 60 digits / signs */
    CDRAW_MAX_CHARS  = 0x78,   /* at most 120 characters of text */
    CDRAW_GLYPH_FLAG = 0x08000000,  /* glyph id flag set when DREC_FLAGS bit 4 is on */
};
#define CDRAW_F32_ZERO  (GUEST_R2 - 0x4210)   /* f32 0.0 */
#define CDRAW_F32_HALF  (GUEST_R2 - 0x420C)   /* f32 0.5: centring factor */
#define CDRAW_F32_ONE   (GUEST_R2 - 0x4208)   /* f32 1.0: sprite scale / scale-fit limit */
#define CDRAW_F32_255   (GUEST_R2 - 0x4204)   /* f32 255.0: tint component to byte */
#define CDRAW_F32_NONE  (GUEST_R2 - 0x41F0)   /* f32 0.0: glyph size for invalid glyphs */
#define CDRAW_F32_GAP   (GUEST_R2 - 0x41F4)   /* f32 2.0: gap between glyphs */
#define CDRAW_F32_LINE  (GUEST_R2 - 0x41EC)   /* f32 1.3: line factor / sprite scale */

/** 80221D6C PSO3_CardDraw_DrawSpriteSlotA (196 instructions). Draws a signed number as card-glyph sprites (up to 60 digits) centred on a card slot, scaled to fit. */
void port_CardDraw_DrawSpriteSlotA(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4], packed = ctx->gpr[5];
    u32 old[32];
    for (unsigned r = 23; r <= 31; r++) old[r] = ctx->gpr[r];
    const double oldf30 = ctx->fpr[30], oldp30 = ctx->ps1[30], oldf31 = ctx->fpr[31], oldp31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x1B0);
    const u32 rec = slot * CDRAW_SLOT_STRIDE;
    const s32 value = (s16)(packed & 0xFFFF);
    const u32 glyphBase = (packed >> 16) & 0xFFF;
    const u32 palette = packed >> 28;
    const u32 buf = sp + STK_CD_GLYPHS;
    /* step 1: slot record, then unpack the packed argument: value (low 16 bits, signed), glyph base, palette */
    ctx->gpr[27] = self; ctx->gpr[31] = rec; ctx->gpr[30] = glyphBase; ctx->gpr[29] = palette;
    const u32 first = g_u32(ctx, self + DREC_ENTRY_TABLE) + rec;
    const double zero = g_f32(ctx, CDRAW_F32_ZERO);
    write_f32(ctx, sp + STK_CD_Y, zero);
    write_f32(ctx, sp + STK_CD_X, (float)(g_f32(ctx, CDRAW_F32_HALF) * g_f32(ctx, first + CDRAW_SLOT_W)));
    write_f32(ctx, sp + STK_CD_Z, g_f32(ctx, self + CDRAW_Z));
    if ((s32)glyphBase > 0x300) {
        ctx->gpr[3] = first;
        set_fpr(ctx, 1, zero);
        goto done;
    }
    {
        /* step 2: split the number into digit glyphs (least significant first, then a minus glyph) and sum the widths */
        double f30 = zero, f31 = zero;
        s32 r24 = value, r23, count = 0;
        for (;;) {
            s32 digit;
            if (r24 < 0) { r24 = -r24; digit = r24 - (r24 / 10) * 10; r24 = r24 / 10; r23 = 0xB; }
            else { r23 = 0xA; digit = r24 - (r24 / 10) * 10; r24 = r24 / 10; }
            const u32 glyph = glyphBase + (u32)digit;
            g_w32(ctx, buf + (u32)count * 4, glyph);
            count++;
            guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, 0xE, glyph, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
            const double w = g_f32(ctx, sp + STK_CD_GLYPH_W), h = g_f32(ctx, sp + STK_CD_GLYPH_H);
            set_fpr(ctx, 0, w); set_fpr(ctx, 1, h);
            f31 = (float)(f31 + w);
            if (h > f30) f30 = h;
            if (r24 != 0 && count < CDRAW_MAX_DIGITS) continue;
            break;
        }
        if (r23 >= 0) {
            const u32 glyph = (u32)r23 + glyphBase;
            g_w32(ctx, buf + (u32)count * 4, glyph);
            count++;
            guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, 0xE, glyph, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
            const double w = g_f32(ctx, sp + STK_CD_GLYPH_W), h = g_f32(ctx, sp + STK_CD_GLYPH_H);
            set_fpr(ctx, 0, w); set_fpr(ctx, 1, h);
            f31 = (float)(f31 + w);
            if (h > f30) f30 = h;
        }
        /* step 3: centre on the slot and shrink to fit when wider than the slot */
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_CD_X));
        set_fpr(ctx, 2, g_f32(ctx, sp + STK_CD_Y));
        set_fpr(ctx, 3, g_f32(ctx, CDRAW_F32_ZERO));
        guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
        {
            const u32 rec2 = g_u32(ctx, self + DREC_ENTRY_TABLE) + rec;
            const double one = g_f32(ctx, CDRAW_F32_ONE);
            double f1 = (float)(g_f32(ctx, rec2 + CDRAW_SLOT_W) / f31);
            double f2 = (float)(g_f32(ctx, rec2 + CDRAW_SLOT_H) / f30);
            if (f1 < one || f2 < one) {
                if (f1 > one) f1 = one;
                if (f2 > one) f2 = one;
                set_fpr(ctx, 1, f1); set_fpr(ctx, 2, f2);
                set_fpr(ctx, 3, g_f32(ctx, CDRAW_F32_ONE));
                guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);
            }
        }
        {
            const double f1 = (float)(g_f32(ctx, CDRAW_F32_HALF) * -f31);
            write_f32(ctx, sp + STK_CD_Y, g_f32(ctx, CDRAW_F32_ZERO));
            write_f32(ctx, sp + STK_CD_X, f1);
            set_fpr(ctx, 1, f1);
            guest_call(ctx, PSO3_Vec4i_Zero_802212EC, sp + STK_CD_STATE);
        }
        {
            /* step 4: tint = four self components * 255 packed into a colour word, modulated with the palette */
            const double f4 = g_f32(ctx, CDRAW_F32_255);
            const double c1 = (float)(f4 * g_f32(ctx, self + DREC_COLOR_A)), c0 = (float)(f4 * g_f32(ctx, self + DREC_COLOR_B));
            const double c2 = (float)(f4 * g_f32(ctx, self + DREC_COLOR_C)), c3 = (float)(f4 * g_f32(ctx, self + DREC_COLOR_D));
            const u32 a = a85_g5_ctiw(ctx, 1, c1, sp + 0x150);
            const u32 b = a85_g5_ctiw(ctx, 0, c0, sp + 0x158);
            const u32 c = a85_g5_ctiw(ctx, 2, c2, sp + 0x148);
            const u32 d = a85_g5_ctiw(ctx, 1, c3, sp + 0x140);
            const u32 color = (a << 24) | (b << 16) | (c << 8) | d;
            const u32 tinted = guest_call(ctx, PSO3_Color_Modulate_Thunk_80224EDC, palette, color);
            ctx->gpr[24] = tinted;
            const double z = g_f32(ctx, CDRAW_F32_ZERO);
            set_fpr(ctx, 31, z);
            /* step 5: draw the glyph sprites from the last digit to the first, advancing the cursor */
            for (s32 i = count - 1; i >= 0; i--) {
                const u32 glyph = g_u32(ctx, buf + (u32)i * 4);
                write_f32(ctx, sp + STK_CD_GLYPH_W, z);
                if ((s32)glyph >= 0) {
                    const double one = g_f32(ctx, CDRAW_F32_ONE);
                    g_w32(ctx, sp + 8, sp + STK_CD_STATE);
                    g_w32(ctx, sp + 0xC, 1);
                    g_w32(ctx, sp + 0x10, 0);
                    set_fpr(ctx, 1, one); set_fpr(ctx, 2, one);
                    guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + STK_CD_X, tinted, 0xE, glyph, 1, 1, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
                }
                const double x = g_f32(ctx, sp + STK_CD_X), adv = g_f32(ctx, sp + STK_CD_GLYPH_W);
                set_fpr(ctx, 1, x); set_fpr(ctx, 0, adv);
                write_f32(ctx, sp + STK_CD_X, (float)(x + adv));
            }
        }
        guest_call(ctx, PSO3_CardDraw_EndState_802219F8, sp + STK_CD_STATE);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    }
done:
    ctx->fpr[30] = oldf30; ctx->ps1[30] = oldp30; ctx->fpr[31] = oldf31; ctx->ps1[31] = oldp31;
    for (unsigned r = 23; r <= 31; r++) ctx->gpr[r] = old[r];
    port_frame_leave(ctx, 0x1B0);
}

/** 8022238C PSO3_CardDraw_DrawSpriteSlotC (196 instructions). Draws a number (digits plus optional minus sign) as card glyph sprites, centred and scaled to fit. */
void port_CardDraw_DrawSpriteSlotC(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    G4_SAVE(23)
    G4_FSAVE(30)
    const u32 sp = port_frame_enter(ctx, 0x1B0);
    u32 r3, r4, r5;
    s32 r0;
    /* step 1: slot record and the packed argument (value, glyph base, palette); same drawing as DrawSpriteSlotA */
    G4_R(31) = arg4 * CDRAW_SLOT_STRIDE;
    G4_R(27) = self;
    r3 = g_u32(ctx, self + DREC_ENTRY_TABLE);
    r0 = (s16)(arg5 & 0xFFFF);
    G4_LFS(2, CDRAW_F32_HALF);
    G4_R(30) = (arg5 >> 16) & 0xFFF;
    r3 += G4_R(31);
    G4_LFS(1, CDRAW_F32_ZERO);
    G4_LFS(0, r3 + CDRAW_SLOT_W);
    G4_R(29) = arg5 >> 28;
    G4_FMUL(0, 2, 0);
    G4_STFS(1, sp + STK_CD_Y);
    G4_STFS(0, sp + STK_CD_X);
    G4_LFS(0, self + CDRAW_Z);
    G4_STFS(0, sp + STK_CD_Z);
    if ((s32)G4_R(30) > 0x300) {
        ctx->gpr[3] = r3;
        goto done;
    }
    /* step 2: split the number into digit glyphs, summing widths (f31) and tracking the tallest (f30) */
    ctx->fpr[30] = ctx->fpr[1];
    G4_R(24) = (u32)r0;
    ctx->fpr[31] = ctx->fpr[1];
    G4_R(25) = sp + STK_CD_GLYPHS;
    G4_R(28) = 0;
    G4_R(26) = 0;
    G4_R(23) = 0xFFFFFFFFu;
    for (;;) {
        u32 digit;
        if ((s32)G4_R(24) < 0) {
            G4_R(24) = (u32)(-(s32)G4_R(24));
            G4_R(23) = 0xB;
        }
        digit = (u32)((s32)G4_R(24) % 10);
        G4_R(24) = (u32)((s32)G4_R(24) / 10);
        ctx->gpr[0] = digit;
        r4 = G4_R(30) + digit;
        g_w32(ctx, G4_R(25) + G4_R(26), r4);
        G4_R(28)++;
        G4_R(26) += 4;
        guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, 0xC, r4, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
        G4_LFS(0, sp + STK_CD_GLYPH_W);
        G4_LFS(1, sp + STK_CD_GLYPH_H);
        G4_FADD(31, 31, 0);
        if (ctx->fpr[1] > ctx->fpr[30]) ctx->fpr[30] = ctx->fpr[1];
        if (G4_R(24) == 0) break;
        if (!((s32)G4_R(28) < CDRAW_MAX_DIGITS)) break;
    }
    if ((s32)G4_R(23) >= 0) {
        r0 = (s32)(G4_R(28) << 2);
        r4 = G4_R(23) + G4_R(30);
        g_w32(ctx, sp + STK_CD_GLYPHS + (u32)r0, r4);
        G4_R(28)++;
        guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, 0xC, r4, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
        G4_LFS(0, sp + STK_CD_GLYPH_W);
        G4_LFS(1, sp + STK_CD_GLYPH_H);
        G4_FADD(31, 31, 0);
        if (ctx->fpr[1] > ctx->fpr[30]) ctx->fpr[30] = ctx->fpr[1];
    }
    /* step 3: centre on the slot and shrink to fit */
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    G4_LFS(1, sp + STK_CD_X);
    G4_LFS(2, sp + STK_CD_Y);
    G4_LFS(3, CDRAW_F32_ZERO);
    guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
    r3 = g_u32(ctx, G4_R(27) + DREC_ENTRY_TABLE) + G4_R(31);
    G4_LFS(0, CDRAW_F32_ONE);
    G4_LFS(1, r3 + CDRAW_SLOT_W);
    G4_LFS(2, r3 + CDRAW_SLOT_H);
    G4_FDIV(1, 1, 31);
    G4_FDIV(2, 2, 30);
    if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[2] < ctx->fpr[0]) {
        G4_LFS(0, CDRAW_F32_ONE);
        if (ctx->fpr[1] > ctx->fpr[0]) ctx->fpr[1] = ctx->fpr[0];
        G4_LFS(0, CDRAW_F32_ONE);
        if (ctx->fpr[2] > ctx->fpr[0]) ctx->fpr[2] = ctx->fpr[0];
        G4_LFS(3, CDRAW_F32_ONE);
        guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);
    }
    ctx->fpr[1] = -ctx->fpr[31];
    G4_LFS(2, CDRAW_F32_HALF);
    G4_LFS(0, CDRAW_F32_ZERO);
    G4_FMUL(1, 2, 1);
    G4_STFS(0, sp + STK_CD_Y);
    G4_STFS(1, sp + STK_CD_X);
    guest_call(ctx, PSO3_Vec4i_Zero_802212EC, sp + STK_CD_STATE);
    /* step 4: pack the four tint components (x 255) into a colour word and modulate with the palette */
    G4_LFS(4, CDRAW_F32_255);
    G4_LFS(1, G4_R(27) + DREC_COLOR_A);
    G4_LFS(0, G4_R(27) + DREC_COLOR_B);
    G4_LFS(2, G4_R(27) + DREC_COLOR_C);
    G4_FMUL(1, 4, 1);
    G4_FMUL(0, 4, 0);
    G4_LFS(3, G4_R(27) + DREC_COLOR_D);
    G4_FMUL(2, 4, 2);
    G4_FMUL(3, 4, 3);
    a85_g4_ctiwz(ctx, 1, 1);
    a85_g4_ctiwz(ctx, 0, 0);
    a85_g4_ctiwz(ctx, 2, 2);
    a85_g4_stfd(ctx, sp + 0x150, 1);
    a85_g4_ctiwz(ctx, 1, 3);
    a85_g4_stfd(ctx, sp + 0x158, 0);
    r4 = g_u32(ctx, sp + 0x154);
    a85_g4_stfd(ctx, sp + 0x148, 2);
    r0 = (s32)g_u32(ctx, sp + 0x15C);
    r4 <<= 24;
    a85_g4_stfd(ctx, sp + 0x140, 1);
    r5 = g_u32(ctx, sp + 0x14C);
    r0 = (s32)((u32)r0 << 16);
    r0 = (s32)(r4 | (u32)r0);
    r4 = r5 << 8;
    r0 = (s32)(r4 | (u32)r0);
    r4 = g_u32(ctx, sp + 0x144) | (u32)r0;
    r3 = guest_call(ctx, PSO3_Color_Modulate_Thunk_80224EDC, G4_R(29), r4);
    /* step 5: draw the glyph sprites from the last to the first */
    G4_R(23) = G4_R(28) - 1;
    G4_LFS(31, CDRAW_F32_ZERO);
    G4_R(24) = r3;
    G4_R(26) = sp + STK_CD_GLYPHS;
    G4_R(27) = G4_R(23) << 2;
    while ((s32)G4_R(23) >= 0) {
        const u32 glyph = g_u32(ctx, G4_R(26) + G4_R(27));
        G4_STFS(31, sp + STK_CD_GLYPH_W);
        if ((s32)glyph >= 0) {
            g_w32(ctx, sp + 8, sp + STK_CD_STATE);
            G4_LFS(1, CDRAW_F32_ONE);
            g_w32(ctx, sp + 0xC, 1);
            ctx->fpr[2] = ctx->fpr[1];
            g_w32(ctx, sp + 0x10, 0);
            guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + STK_CD_X, G4_R(24), 0xC, glyph, 1, 1, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
        }
        G4_LFS(1, sp + STK_CD_X);
        G4_R(23)--;
        G4_LFS(0, sp + STK_CD_GLYPH_W);
        G4_R(27) -= 4;
        G4_FADD(0, 1, 0);
        G4_STFS(0, sp + STK_CD_X);
    }
    guest_call(ctx, PSO3_CardDraw_EndState_802219F8, sp + STK_CD_STATE);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
done:
    G4_FREST(30)
    G4_REST(23)
    port_frame_leave(ctx, 0x1B0);
}

/** 8022269C PSO3_CardDraw_DrawCardSpriteSimple (161 instructions). Draws a signed number (digit glyph sprites) for a card, centred on the card's width. */
void port_CardDraw_DrawCardSpriteSimple(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4], arg = ctx->gpr[5];
    u32 sv[8];
    for (int i = 0; i < 8; i++) sv[i] = ctx->gpr[24 + i];
    const double sv30 = ctx->fpr[30], sv30b = ctx->ps1[30], sv31 = ctx->fpr[31], sv31b = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x1A0);
    port_save_fpr(ctx, sp + 0x190, 31);
    port_save_fpr(ctx, sp + 0x180, 30);
    /* step 1: slot record and the packed argument (value, glyph base, palette) */
    ctx->gpr[28] = self;
    const s32 value = (s32)(s16)(arg & 0xFFFF);
    const u32 card = g_u32(ctx, self + DREC_ENTRY_TABLE) + idx * CDRAW_SLOT_STRIDE;
    ctx->gpr[3] = card;
    set_fpr(ctx, 2, a85_g1_c(ctx, -0x420C));
    set_fpr(ctx, 1, a85_g1_c(ctx, -0x4210));
    const u32 r31 = (arg >> 16) & 0xFFF;
    const u32 r30 = arg >> 28;
    ctx->gpr[31] = r31;
    ctx->gpr[30] = r30;
    set_fpr(ctx, 0, (float)(ctx->fpr[2] * g_f32(ctx, card + CDRAW_SLOT_W)));
    write_f32(ctx, sp + STK_CD_Y, ctx->fpr[1]);
    write_f32(ctx, sp + STK_CD_X, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, self + CDRAW_Z));
    write_f32(ctx, sp + STK_CD_Z, ctx->fpr[0]);
    if (r31 <= 0x300) {
        ctx->fpr[30] = ctx->fpr[1];
        ctx->fpr[31] = ctx->fpr[1];
        /* step 2: split the number into digit glyphs (60 at most) and sum their widths */
        s32 r25 = value;
        u32 n = 0, off = 0;
        s32 r24 = -1;
        do {
            u32 digit;
            if (r25 < 0) {
                r25 = -r25;
                digit = (u32)(r25 - (r25 / 10) * 10);
                r24 = 0xB;
                r25 = r25 / 10;
            } else {
                digit = (u32)(r25 - (r25 / 10) * 10);
                r25 = r25 / 10;
            }
            const u32 glyph = r31 + digit;
            g_w32(ctx, sp + STK_CD_GLYPHS + off, glyph);
            n++;
            off += 4;
            guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, 0xC, glyph, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CD_GLYPH_W));
            set_fpr(ctx, 1, g_f32(ctx, sp + STK_CD_GLYPH_H));
            set_fpr(ctx, 31, (float)(ctx->fpr[31] + ctx->fpr[0]));
            if (ctx->fpr[1] > ctx->fpr[30]) ctx->fpr[30] = ctx->fpr[1];
        } while (r25 != 0 && (s32)n < CDRAW_MAX_DIGITS);
        if (r24 >= 0) {
            const u32 glyph = (u32)r24 + r31;
            g_w32(ctx, sp + STK_CD_GLYPHS + n * 4, glyph);
            n++;
            guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, 0xC, glyph, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CD_GLYPH_W));
            set_fpr(ctx, 31, (float)(ctx->fpr[31] + ctx->fpr[0]));
        }
        /* step 3: start x = x - 0.5 * total width (centred), then tint and draw */
        guest_call(ctx, PSO3_Vec4i_Zero_802212EC, sp + STK_CD_STATE);
        set_fpr(ctx, 1, a85_g1_c(ctx, -0x420C));
        set_fpr(ctx, 0, g_f32(ctx, sp + STK_CD_X));
        {
            double v;
            if (ppc_fma(ctx, ctx->fpr[1], ctx->fpr[31], ctx->fpr[0], true, true, true, &v)) set_fpr(ctx, 0, v);
        }
        write_f32(ctx, sp + STK_CD_X, ctx->fpr[0]);
        const u32 color = a85_g1_pack(ctx, sp, self, a85_g1_c(ctx, -0x4204));
        const u32 r25c = guest_call(ctx, PSO3_Color_Modulate_Thunk_80224EDC, r30, color);
        ctx->gpr[25] = r25c;
        set_fpr(ctx, 31, a85_g1_c(ctx, -0x4210));
        /* step 4: draw the glyph sprites from the last to the first */
        for (s32 i = (s32)n - 1; i >= 0; i--) {
            const u32 glyph = g_u32(ctx, sp + STK_CD_GLYPHS + (u32)i * 4);
            write_f32(ctx, sp + STK_CD_GLYPH_W, ctx->fpr[31]);
            if ((s32)glyph >= 0) {
                set_fpr(ctx, 1, a85_g1_c(ctx, -0x4208));
                g_w32(ctx, sp + 8, sp + STK_CD_STATE);
                ctx->fpr[2] = ctx->fpr[1];
                g_w32(ctx, sp + 0xC, 1);
                g_w32(ctx, sp + 0x10, 0);
                guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + STK_CD_X, r25c, 0xC, glyph, 1, 1, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
            }
            set_fpr(ctx, 1, g_f32(ctx, sp + STK_CD_X));
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_CD_GLYPH_W));
            write_f32(ctx, sp + STK_CD_X, (float)(ctx->fpr[1] + ctx->fpr[0]));
        }
        guest_call(ctx, PSO3_CardDraw_EndState_802219F8, sp + STK_CD_STATE);
    }
    a85_g1_rf(ctx, 31, sv31, sv31b);
    a85_g1_rf(ctx, 30, sv30, sv30b);
    for (int i = 0; i < 8; i++) ctx->gpr[24 + i] = sv[i];
    port_frame_leave(ctx, 0x1A0);
}

/** 80223D80 PSO3_CardDraw_DrawCardWithGlyphAlt (177 instructions). Converts a Shift-JIS string to glyph ids (at most 0x78), measures the widest glyph, then draws each glyph sprite left to right. */
void port_CardDraw_DrawCardWithGlyphAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4], text = ctx->gpr[5];
    u32 oldr[6];
    for (unsigned i = 0; i < 6; i++) oldr[i] = ctx->gpr[26 + i];
    const double old_f30 = ctx->fpr[30], old_ps30 = ctx->ps1[30], old_f31 = ctx->fpr[31], old_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x2A0);
    u32 rec = g_u32(ctx, self + DREC_ENTRY_TABLE) + index * CDRAW_SLOT_STRIDE;
    s32 count = 0;                                   /* r31 */
    u32 str = text, woff = 0, lead = 0;              /* r28, r29, r27 */
    const float c0 = g_f32(ctx, CDRAW_F32_ZERO);
    const float c2 = g_f32(ctx, CDRAW_F32_HALF);
    float f1 = g_f32(ctx, rec + CDRAW_SLOT_H);
    double maxw = c0;                                /* f31 */
    const double base30 = (float)((double)c2 * (double)f1);   /* f30 */
    write_f32(ctx, sp + STK_CD_X, c0);
    write_f32(ctx, sp + STK_CD_Y, c0);
    write_f32(ctx, sp + STK_CD_Z, g_f32(ctx, self + CDRAW_Z));
    /* step 1: Shift-JIS text -> glyph ids (lead byte 0x81-0x9F / 0xE0-0xEF starts a two-byte code), widest glyph measured */
    for (;;) {
        const u32 ch = g_u8(ctx, str);
        if (ch == 0 || count >= CDRAW_MAX_CHARS) break;
        u32 code;
        if ((lead & 0xFF) != 0) {
            code = ((lead << 8) & 0xFF00u) + ch;
            lead = 0;
        } else if ((ch >= 0x81 && ch <= 0x9F) || (ch >= 0xE0 && ch <= 0xEF)) {
            lead = ch;
            str++;
            continue;
        } else {
            code = ch;
        }
        const float z = g_f32(ctx, CDRAW_F32_NONE);
        write_f32(ctx, sp + STK_CD_GLYPH_W, z);
        write_f32(ctx, sp + STK_CD_GLYPH_H, z);
        const u32 glyph = guest_call(ctx, PSO3_CardFont_CharToGlyph, code);      /* CardFont_CharToGlyph */
        g_w32(ctx, sp + STK_CD_GLYPHS + woff, glyph);
        woff += 4;
        count++;
        if ((s32)glyph >= 0) guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, 0xE, glyph, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);   /* CardGlyph_GetSize */
        const double w = g_f32(ctx, sp + STK_CD_GLYPH_H);
        if (w > maxw) maxw = w;
        str++;
    }
    /* step 2: place the sprite origin from the widest glyph. */
    /* sprite origin: x = 0, y = f30 - k * (c2 * maxw) (fnmsubs) */
    double f0 = (float)((double)c2 * maxw);
    const double kf = g_f32(ctx, CDRAW_F32_LINE);
    const float zero = g_f32(ctx, CDRAW_F32_ZERO);
    const double scale = g_f32(ctx, CDRAW_F32_255);       /* f4 */
    write_f32(ctx, sp + STK_CD_X, zero);
    {
        double y;
        if (!ppc_fma(ctx, kf, f0, base30, true, true, true, &y)) y = (float)(-(kf * f0 - base30));
        write_f32(ctx, sp + STK_CD_Y, y);
    }
    f1 = g_f32(ctx, self + DREC_COLOR_A);
    f0 = g_f32(ctx, self + DREC_COLOR_B);
    double f2 = g_f32(ctx, self + DREC_COLOR_C);
    f1 = (float)(scale * f1);
    f0 = (float)(scale * f0);
    double f3 = g_f32(ctx, self + DREC_COLOR_D);
    f2 = (float)(scale * f2);
    f3 = (float)(scale * f3);
    /* step 3: pack the four self tint components (x 255) into a colour word */
    double regv, junk;
    const u32 c14 = a85_g2_ctiwz(ctx, f1, sp + 0x250, &junk);
    const u32 c18 = a85_g2_ctiwz(ctx, f0, sp + 0x258, &junk);
    const u32 c1c = a85_g2_ctiwz(ctx, f2, sp + 0x248, &junk);
    const u32 c20 = a85_g2_ctiwz(ctx, f3, sp + 0x240, &regv);
    ctx->fpr[1] = regv;
    const u32 color = (c14 << 24) | (c18 << 16) | (c1c << 8) | c20;    /* r26 */
    ctx->gpr[26] = color;
    guest_call(ctx, PSO3_Vec4i_Zero_802212EC, sp + STK_CD_STATE);                    /* Vec4i_Zero */
    const float step_y = g_f32(ctx, CDRAW_F32_ZERO);        /* f30 */
    const float gap = g_f32(ctx, CDRAW_F32_GAP);           /* f31 */
    /* step 4: draw each glyph sprite left to right (glyphs tagged when the flag bit is set), advance by width + gap */
    u32 goff = 0;
    for (s32 k = 0; k < count; k++, goff += 4) {
        write_f32(ctx, sp + STK_CD_GLYPH_W, step_y);
        const u32 glyph = g_u32(ctx, sp + STK_CD_GLYPHS + goff);
        u32 flagged = glyph;
        if (g_u16(ctx, self + DREC_FLAGS) & 4) flagged = glyph | CDRAW_GLYPH_FLAG;
        if ((s32)glyph >= 0) {
            g_w32(ctx, sp + 8, sp + STK_CD_STATE);
            g_w32(ctx, sp + 0xC, 1);
            g_w32(ctx, sp + 0x10, 0);
            const float cf = g_f32(ctx, CDRAW_F32_LINE);
            set_fpr(ctx, 1, cf); set_fpr(ctx, 2, cf);
            guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + STK_CD_X, color, 0xE, flagged, 1, 1, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);   /* TCardModTex_DrawCardSprite */
        } else {
            const float z = g_f32(ctx, CDRAW_F32_NONE);
            write_f32(ctx, sp + STK_CD_GLYPH_W, z);
            write_f32(ctx, sp + STK_CD_GLYPH_H, z);
        }
        const float adv = g_f32(ctx, sp + STK_CD_GLYPH_W);
        const float x = g_f32(ctx, sp + STK_CD_X);
        set_fpr(ctx, 1, x);
        const float t = (float)((double)gap + (double)adv);
        write_f32(ctx, sp + STK_CD_X, (float)((double)x + (double)t));
    }
    guest_call(ctx, PSO3_CardDraw_EndState_802219F8, sp + STK_CD_STATE);                    /* CardDraw_EndState */
    a85_g2_restf(ctx, 31, old_f31, old_ps31);
    a85_g2_restf(ctx, 30, old_f30, old_ps30);
    for (unsigned i = 0; i < 6; i++) ctx->gpr[26 + i] = oldr[i];
    port_frame_leave(ctx, 0x2A0);
}

/** 80224044 PSO3_CardDraw_DrawCardWithGlyphAlt2 (158 instructions). Converts a Shift-JIS string (up to 120 glyphs) to card glyphs and draws them in a row as tinted sprites. */
void port_CardDraw_DrawCardWithGlyphAlt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], text = ctx->gpr[5];
    u32 old[32];
    for (unsigned r = 26; r <= 31; r++) old[r] = ctx->gpr[r];
    const double oldf31 = ctx->fpr[31], oldp31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x290);
    const u32 buf = sp + STK_CD_GLYPHS;
    const double zero = g_f32(ctx, CDRAW_F32_ZERO);
    double f31 = zero;
    u32 p = text, lead = 0;
    s32 count = 0;
    ctx->gpr[30] = self; ctx->gpr[28] = text;
    write_f32(ctx, sp + STK_CD_X, zero);
    write_f32(ctx, sp + STK_CD_Y, zero);
    write_f32(ctx, sp + STK_CD_Z, g_f32(ctx, self + CDRAW_Z));
    /* step 1: Shift-JIS text -> glyph ids (two-byte lead bytes combine with the next byte), tallest glyph kept */
    for (;;) {
        const u32 ch = g_u8(ctx, p);
        if (ch == 0 || count >= CDRAW_MAX_CHARS) break;
        int emit = 0;
        u32 code = ch;
        if ((lead & 0xFF) != 0) {
            code = ((lead << 8) & 0xFF00u) + ch;
            lead = 0;
            emit = 1;
        } else if ((ch >= 0x81 && ch <= 0x9F) || (ch >= 0xE0 && ch <= 0xEF)) {
            lead = ch;
        } else {
            emit = 1;
        }
        if (emit) {
            const double k = g_f32(ctx, CDRAW_F32_NONE);
            write_f32(ctx, sp + STK_CD_GLYPH_W, k);
            write_f32(ctx, sp + STK_CD_GLYPH_H, k);
            const u32 glyph = guest_call(ctx, PSO3_CardFont_SjisToGlyph, code);
            g_w32(ctx, buf + (u32)count * 4, glyph);
            count++;
            if ((s32)glyph >= 0) guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, 0xE, glyph, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
            const double h = g_f32(ctx, sp + STK_CD_GLYPH_H);
            set_fpr(ctx, 0, h);
            if (h > f31) f31 = h;
        }
        p++;
    }
    /* step 2: pack the four self tint components (x 255) into a colour word */
    u32 color;
    {
        const double f4 = g_f32(ctx, CDRAW_F32_255);
        const double c1 = (float)(f4 * g_f32(ctx, self + DREC_COLOR_A)), c0 = (float)(f4 * g_f32(ctx, self + DREC_COLOR_B));
        const double c2 = (float)(f4 * g_f32(ctx, self + DREC_COLOR_C)), c3 = (float)(f4 * g_f32(ctx, self + DREC_COLOR_D));
        const u32 a = a85_g5_ctiw(ctx, 1, c1, sp + 0x250);
        const u32 b = a85_g5_ctiw(ctx, 0, c0, sp + 0x258);
        const u32 c = a85_g5_ctiw(ctx, 2, c2, sp + 0x248);
        const u32 d = a85_g5_ctiw(ctx, 1, c3, sp + 0x240);
        color = (a << 24) | (b << 16) | (c << 8) | d;
        ctx->gpr[26] = color;
    }
    guest_call(ctx, PSO3_Vec4i_Zero_802212EC, sp + STK_CD_STATE);
    /* step 3: draw the glyph sprites left to right (tagged when the flag bit is set) */
    {
        const double z = g_f32(ctx, CDRAW_F32_ZERO);
        set_fpr(ctx, 31, z);
        u32 off = 0;
        for (s32 i = 0; i < count; i++, off += 4) {
            write_f32(ctx, sp + STK_CD_GLYPH_W, z);
            const u32 glyph = g_u32(ctx, buf + off);
            u32 tagged = glyph;
            if (g_u16(ctx, self + DREC_FLAGS) & 4) tagged = glyph | CDRAW_GLYPH_FLAG;
            if ((s32)glyph >= 0) {
                const double one = g_f32(ctx, CDRAW_F32_ONE);
                g_w32(ctx, sp + 8, sp + STK_CD_STATE);
                g_w32(ctx, sp + 0xC, 1);
                g_w32(ctx, sp + 0x10, 0);
                set_fpr(ctx, 1, one); set_fpr(ctx, 2, one);
                guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + STK_CD_X, color, 0xE, tagged, 1, 1, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
            } else {
                const double k = g_f32(ctx, CDRAW_F32_NONE);
                write_f32(ctx, sp + STK_CD_GLYPH_W, k);
                write_f32(ctx, sp + STK_CD_GLYPH_H, k);
            }
            const double x = g_f32(ctx, sp + STK_CD_X), adv = g_f32(ctx, sp + STK_CD_GLYPH_W);
            set_fpr(ctx, 1, x); set_fpr(ctx, 0, adv);
            write_f32(ctx, sp + STK_CD_X, (float)(x + adv));
        }
    }
    guest_call(ctx, PSO3_CardDraw_EndState_802219F8, sp + STK_CD_STATE);
    ctx->fpr[31] = oldf31; ctx->ps1[31] = oldp31;
    for (unsigned r = 26; r <= 31; r++) ctx->gpr[r] = old[r];
    port_frame_leave(ctx, 0x290);
}

/** 80230438 PSO3_AreaRef_SetArea_Thunk (13 instructions). SetArea(0x804A9F20, 1, 0), then sets the 5EC8 global to one. */
void port_AreaRef_SetArea_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* SetArea(area ref, 1, 0), then set the global at 5EC8 to one */
    guest_call(ctx, PSO3_AreaRef_SetArea, G_AREA_REF, 1, 0);
    guest_call(ctx, PSO3_Global_Set5ec8One);
    port_frame_leave(ctx, 0x10);
}

/** 8023FB58 PSO3_Card_GetRecordByIdResolved (9 instructions). Resolves the effective card id, then returns its table record. */
void port_Card_GetRecordByIdResolved(CPUState* ctx) {
    const u32 id = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* resolve the effective card id (e.g. a transformed card), then fetch its table record; r3 stays the record */
    guest_call(ctx, PSO3_Card_ResolveEffectiveCardId_8023FB7C, id);
    guest_call(ctx, PSO3_CardTable_GetRecordById_8023D5C8);
    port_frame_leave(ctx, 0x10);
}

/* StageComp FlashLight object ("self"). */
enum {
    FLASH_INDEX     = 0x04,   /* u32 light index (also seeds the random re-rolls) */
    FLASH_TIMER     = 0x10,   /* u32 animation counter, advanced by (index << 9) + global step each update */
    FLASH_OFF_X     = 0x1C,   /* f32 x offset, tested with FLASH_OFF_Z against the range */
    FLASH_OFF_Z     = 0x24,   /* f32 z offset */
    FLASH_REF_BRIGHT = 0x14,  /* f32 reference brightness of the light, eased towards FLASH_REF_BRIGHT_GOAL */
    FLASH_REF_BRIGHT_GOAL = 0x18,  /* f32 brightness the light is easing towards */
    FLASH_DRIFT     = 0x34,   /* f32 drift speed taken off FLASH_OFF_X / FLASH_OFF_Z each update, eased towards FLASH_DRIFT_GOAL */
    FLASH_DRIFT_GOAL = 0x38,  /* f32 drift speed the light is easing towards */
    FLASH_SPOT_CUTOFF = 0x40, /* f32 spot cut-off angle, eased towards FLASH_SPOT_CUTOFF_GOAL */
    FLASH_SPOT_CUTOFF_GOAL = 0x44,  /* f32 cut-off angle the light is easing towards */
    FLASH_STATE     = 0x3C,   /* u32 0 = out of range, 1 = in range (toggled by the range test) */
    FLASH_SD_LIT_COUNT = -0x4340,   /* small data: s32 number of lights currently in range */
    FLASH_SD_STEP   = -0x6C90,      /* small data: u32 counter step added to the timer */
};
#define FLASH_RANGE_SQ     (GUEST_R2 - 0x3F28)   /* f32 11520.0: squared range that switches the light on */
#define FLASH_F32_ZERO     (GUEST_R2 - 0x3F14)   /* f32 0.0 */
#define FLASH_F32_EPSILON  (GUEST_R2 - 0x3F10)   /* f32 0.01: blend factor of the smoothing step */
#define FLASH_RESET_SQ     (GUEST_R2 - 0x3F0C)   /* f32 14400.0: squared range beyond which the light is re-randomised */
#define FLASH_RESET_VEC_A  G_FLASH_RESET_VEC_A           /* constant vector copied into the offsets on re-randomise */
#define FLASH_RESET_VEC_B  G_FLASH_RESET_VEC_B           /* constant vector copied into the light colour record */
#define FLASH_LIGHT_COLOR  G_FLASH_LIGHT_COLOR           /* global light colour record (f32 triplet) */
#define FLASH_F64_BIAS     G_FLASH_F64_BIAS           /* f64 blend constant */

/** 80255B90 PSO3_StageComp_FlashLight_Update (281 instructions). Updates the flashlight position/intensity, toggling its state with a random re-roll when it leaves or enters range. */
void port_StageComp_FlashLight_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    u32 r3, r0, rnd;
    /* step 1: advance the animation counter */
    ctx->gpr[31] = self;
    r0 = g_u32(ctx, self + FLASH_INDEX);
    r3 = g_u32(ctx, SMALL_DATA(FLASH_SD_STEP));
    r0 = (r0 << 9) + g_u32(ctx, self + FLASH_TIMER);
    g_w32(ctx, self + FLASH_TIMER, r3 + r0);
    /* step 2: range test on the squared x/z offset: entering range lights the light (state 1) and re-rolls its random parameters, leaving range switches it off (state 0) */
    if (g_u32(ctx, self + FLASH_STATE) == 0) {
        G4_LFS(0, self + FLASH_OFF_X);
        G4_LFS(1, self + FLASH_OFF_Z);
        G4_FMUL(2, 0, 0);
        G4_LFS(0, FLASH_RANGE_SQ);
        G4_FMUL(1, 1, 1);
        G4_FADD(1, 2, 1);
        if (ctx->fpr[1] < ctx->fpr[0]) {
            g_w32(ctx, self + FLASH_STATE, 1);
            r3 = g_u32(ctx, SMALL_DATA(FLASH_SD_LIT_COUNT));
            g_w32(ctx, SMALL_DATA(FLASH_SD_LIT_COUNT), r3 + 1);
            ctx->gpr[30] = g_u32(ctx, self + FLASH_INDEX) + 1;
            rnd = guest_call(ctx, SDK_rand);
            G4_LFS(1, GUEST_R2 - 0x3F18);
            ctx->fpr[5] = read_f64(ctx, G_BIAS_8041AF50 /* lis -0x7fbe; lfd -0x50b0 */);
            a85_g4_i2d(ctx, 0, sp + 8, rnd);
            G4_FSUB(2, 0, 5);
            G4_LFS(0, GUEST_R2 - 0x3F1C);
            G4_LFS(4, GUEST_R2 - 0x3F20);
            a85_g4_fma(ctx, 2, 1, 2, 0, 1, 1);
            a85_g4_i2d(ctx, 1, sp + 0x10, ctx->gpr[30]);
            G4_LFS(0, GUEST_R2 - 0x3F24);
            G4_FMUL(3, 4, 2);
            G4_FSUB(2, 1, 5);
            a85_g4_i2d(ctx, 1, sp + 0x18, ctx->gpr[30]);
            a85_g4_fma(ctx, 2, 4, 2, 3, 0, 0);
            G4_FSUB(1, 1, 5);
            G4_FMUL(1, 1, 2);
            G4_FMUL(0, 0, 1);
            G4_STFS(0, self + FLASH_DRIFT_GOAL);
            G4_STFS(4, self + FLASH_REF_BRIGHT_GOAL);
            r3 = 0x80420000u /* lis -0x7fbe */;
        }
    } else {
        G4_LFS(0, self + FLASH_OFF_X);
        G4_LFS(1, self + FLASH_OFF_Z);
        G4_FMUL(2, 0, 0);
        G4_LFS(0, FLASH_RANGE_SQ);
        G4_FMUL(1, 1, 1);
        G4_FADD(1, 2, 1);
        if (ctx->fpr[1] > ctx->fpr[0]) {
            g_w32(ctx, self + FLASH_STATE, 0);
            r3 = g_u32(ctx, SMALL_DATA(FLASH_SD_LIT_COUNT));
            g_w32(ctx, SMALL_DATA(FLASH_SD_LIT_COUNT), r3 - 1);
            rnd = guest_call(ctx, SDK_rand);
            a85_g4_i2d(ctx, 0, sp + 0x18, rnd);
            r3 = g_u32(ctx, self + FLASH_INDEX);
            ctx->fpr[4] = read_f64(ctx, G_BIAS_8041AF50 /* lis -0x7fbe; addi -0x50b0 */);
            r0 = r3 + 1;
            G4_LFS(1, GUEST_R2 - 0x3F18);
            G4_FSUB(2, 0, 4);
            G4_LFS(0, GUEST_R2 - 0x3F1C);
            G4_LFS(3, GUEST_R2 - 0x3F20);
            a85_g4_fma(ctx, 2, 1, 2, 0, 1, 1);
            G4_LFS(0, FLASH_F32_ZERO);
            a85_g4_i2d(ctx, 1, sp + 0x10, r0);
            G4_FMUL(2, 3, 2);
            G4_FSUB(1, 1, 4);
            a85_g4_fma(ctx, 1, 3, 1, 2, 0, 0);
            G4_STFS(1, self + FLASH_DRIFT_GOAL);
            G4_STFS(0, self + FLASH_REF_BRIGHT_GOAL);
        }
    }
    /* step 3: common tail: ease the colour/intensity fields towards their targets; far outside range re-randomise everything (r3 here: the last value the original left in r3) */
    G4_LFS(2, self + FLASH_OFF_X);
    G4_LFS(0, self + FLASH_DRIFT);
    G4_LFS(1, FLASH_F32_EPSILON);
    G4_FSUB(0, 2, 0);
    G4_STFS(0, self + FLASH_OFF_X);
    G4_LFS(2, self + FLASH_OFF_Z);
    G4_LFS(0, self + FLASH_DRIFT);
    G4_FSUB(0, 2, 0);
    G4_STFS(0, self + FLASH_OFF_Z);
    G4_LFS(2, self + FLASH_DRIFT);
    G4_LFS(0, self + FLASH_DRIFT_GOAL);
    G4_FSUB(0, 0, 2);
    a85_g4_fma(ctx, 0, 1, 0, 2, 0, 0);
    G4_STFS(0, self + FLASH_DRIFT);
    G4_LFS(2, self + FLASH_SPOT_CUTOFF);
    G4_LFS(0, self + FLASH_SPOT_CUTOFF_GOAL);
    G4_FSUB(0, 0, 2);
    a85_g4_fma(ctx, 0, 1, 0, 2, 0, 0);
    G4_STFS(0, self + FLASH_SPOT_CUTOFF);
    G4_LFS(2, self + FLASH_REF_BRIGHT);
    G4_LFS(0, self + FLASH_REF_BRIGHT_GOAL);
    G4_FSUB(0, 0, 2);
    a85_g4_fma(ctx, 0, 1, 0, 2, 0, 0);
    G4_STFS(0, self + FLASH_REF_BRIGHT);
    G4_LFS(0, self + FLASH_REF_BRIGHT);
    if (ctx->fpr[0] < ctx->fpr[1]) {
        G4_LFS(2, self + FLASH_OFF_X);
        G4_LFS(0, FLASH_F32_ZERO);
        if (ctx->fpr[2] < ctx->fpr[0]) {
            G4_LFS(1, self + FLASH_OFF_Z);
            if (ctx->fpr[1] < ctx->fpr[0]) {
                G4_FMUL(1, 1, 1);
                G4_LFS(0, FLASH_RESET_SQ);
                a85_g4_fma(ctx, 1, 2, 2, 1, 0, 0);
                if (ctx->fpr[1] > ctx->fpr[0]) {
                    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + FLASH_OFF_X, FLASH_RESET_VEC_A);
                    rnd = guest_call(ctx, SDK_rand);
                    a85_g4_i2d(ctx, 0, sp + 0x18, rnd);
                    ctx->fpr[1] = read_f64(ctx, G_BIAS_8041AF50 /* lis -0x7fbe; lfd -0x50b0 */);
                    G4_LFS(3, GUEST_R2 - 0x3F18);
                    G4_LFS(2, GUEST_R2 - 0x3F08);
                    G4_FSUB(4, 0, 1);
                    G4_LFS(1, GUEST_R2 - 0x3F1C);
                    G4_LFS(0, self + FLASH_OFF_X);
                    G4_FMUL(3, 3, 4);
                    G4_FMUL(2, 2, 3);
                    a85_g4_fma(ctx, 0, 1, 2, 0, 0, 0);
                    G4_STFS(0, self + FLASH_OFF_X);
                    rnd = guest_call(ctx, SDK_rand);
                    a85_g4_i2d(ctx, 0, sp + 0x10, rnd);
                    ctx->fpr[1] = read_f64(ctx, G_BIAS_8041AF50 /* lis -0x7fbe; lfd -0x50b0 */);
                    G4_LFS(4, GUEST_R2 - 0x3F18);
                    G4_LFS(3, GUEST_R2 - 0x3F08);
                    G4_FSUB(5, 0, 1);
                    G4_LFS(2, GUEST_R2 - 0x3F1C);
                    G4_LFS(1, self + FLASH_OFF_Z);
                    G4_LFS(0, GUEST_R2 - 0x3F04);
                    G4_FMUL(4, 4, 5);
                    G4_FMUL(3, 3, 4);
                    a85_g4_fma(ctx, 1, 2, 3, 1, 0, 0);
                    G4_STFS(1, self + FLASH_OFF_Z);
                    G4_STFS(0, self + FLASH_REF_BRIGHT_GOAL);
                    G4_STFS(0, self + FLASH_REF_BRIGHT);
                    rnd = guest_call(ctx, SDK_rand);
                    a85_g4_i2d(ctx, 0, sp + 8, rnd);
                    ctx->fpr[4] = read_f64(ctx, G_BIAS_8041AF50 /* lis -0x7fbe; addi -0x50b0 */);
                    r0 = g_u32(ctx, self + FLASH_INDEX) + 1;
                    G4_LFS(1, GUEST_R2 - 0x3F18);
                    G4_FSUB(3, 0, 4);
                    G4_LFS(0, GUEST_R2 - 0x3F1C);
                    G4_LFS(2, GUEST_R2 - 0x3F20);
                    a85_g4_fma(ctx, 1, 1, 3, 0, 1, 1);
                    a85_g4_i2d(ctx, 0, sp + 0x20, r0);
                    G4_FMUL(1, 2, 1);
                    G4_FSUB(0, 0, 4);
                    a85_g4_fma(ctx, 0, 2, 0, 1, 0, 0);
                    G4_STFS(0, self + FLASH_DRIFT_GOAL);
                    G4_STFS(0, self + FLASH_DRIFT);
                    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, FLASH_LIGHT_COLOR, FLASH_RESET_VEC_B);
                    rnd = guest_call(ctx, SDK_rand);
                    a85_g4_i2d(ctx, 0, sp + 0x28, rnd);
                    G4_LFS(3, GUEST_R2 - 0x3F18);
                    ctx->fpr[1] = read_f64(ctx, G_BIAS_8041AF50 /* lis -0x7fbe; addi -0x50b0 */);
                    G4_LFS(2, GUEST_R2 - 0x3F20);
                    G4_FSUB(4, 0, 1);
                    ctx->fpr[1] = read_f64(ctx, FLASH_F64_BIAS);
                    G4_LFS(0, FLASH_LIGHT_COLOR);
                    G4_FMUL(3, 3, 4);
                    G4_FMUL(2, 2, 3);
                    a85_g4_fmadd(ctx, 0, 1, 2, 0);
                    set_fpr(ctx, 0, (float)ctx->fpr[0]);
                    G4_STFS(0, FLASH_LIGHT_COLOR);
                    rnd = guest_call(ctx, SDK_rand);
                    a85_g4_i2d(ctx, 0, sp + 0x30, rnd);
                    ctx->fpr[1] = read_f64(ctx, G_BIAS_8041AF50 /* lis -0x7fbe; addi -0x50b0 */);
                    G4_LFS(3, GUEST_R2 - 0x3F18);
                    G4_FSUB(4, 0, 1);
                    G4_LFS(2, GUEST_R2 - 0x3F20);
                    ctx->fpr[1] = read_f64(ctx, FLASH_F64_BIAS);
                    G4_LFS(0, FLASH_LIGHT_COLOR + 8);
                    G4_FMUL(3, 3, 4);
                    G4_FMUL(2, 2, 3);
                    a85_g4_fmadd(ctx, 0, 1, 2, 0);
                    set_fpr(ctx, 0, (float)ctx->fpr[0]);
                    G4_STFS(0, FLASH_LIGHT_COLOR + 8);
                    rnd = guest_call(ctx, SDK_rand);
                    a85_g4_i2d(ctx, 0, sp + 0x38, rnd);
                    ctx->fpr[4] = read_f64(ctx, G_BIAS_8041AF50 /* lis -0x7fbe; lfd -0x50b0 */);
                    r0 = 5u - g_u32(ctx, self + FLASH_INDEX);
                    G4_LFS(1, GUEST_R2 - 0x3F18);
                    G4_FSUB(3, 0, 4);
                    G4_LFS(0, GUEST_R2 - 0x3F1C);
                    G4_LFS(2, GUEST_R2 - 0x3EFC);
                    a85_g4_fma(ctx, 3, 1, 3, 0, 1, 1);
                    a85_g4_i2d(ctx, 0, sp + 0x40, r0);
                    G4_LFS(1, GUEST_R2 - 0x3F00);
                    G4_FMUL(2, 2, 3);
                    G4_FSUB(0, 0, 4);
                    a85_g4_fma(ctx, 0, 1, 0, 2, 0, 0);
                    G4_STFS(0, self + FLASH_SPOT_CUTOFF_GOAL);
                    r3 = 0x80420000u /* lis -0x7fbe */;
                }
            }
        }
    }
    ctx->gpr[3] = r3;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/* TCardAssistServer fields (named in readability round 3). */
enum {
    TCARDASSIST_CARD_ID = 0x10,   /* u32 stored card id, resolved by GetEffectiveCardId */
};

/** 8026B8A4 PSO3_TCardAssistServer_GetEffectiveCardId (9 instructions). Returns PSO3_Card_ResolveEffectiveCardId(this->field_10). */
void port_TCardAssistServer_GetEffectiveCardId(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the stored card id is at +0x10; the result of the resolve stays in r3 */
    guest_call(ctx, PSO3_Card_ResolveEffectiveCardId_8023FB7C, g_u32(ctx, self + TCARDASSIST_CARD_ID));
    port_frame_leave(ctx, 0x10);
}

/* TCardRulerServer fields (named in readability round 3). */
enum {
    CARDRULER_CARD_ID = 0x10,   /* u32 stored card id passed to Card_ResolveEffectiveCardId */
};

/** 802729A0 PSO3_TCardRulerServer_GetEffectiveCardId (9 instructions). Resolves the effective card id of the card id stored at +0x10. */
void port_TCardRulerServer_GetEffectiveCardId(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* the stored card id is at +0x10; the result of the resolve stays in r3 */
    guest_call(ctx, PSO3_Card_ResolveEffectiveCardId_8023FB7C, g_u32(ctx, self + CARDRULER_CARD_ID));
    port_frame_leave(ctx, 0x10);
}

/* Card ability-check objects (Card_CanMove / Card_CanAct): offsets read through the battle context ("self"), a card record and an ability entry. */
enum {
    CDK_PLAYER_ENTRY   = 0x2C,   /* battle ctx: u32[player] (index << 2) -> that player's card entry */
    CDK_ASSIST_LIST    = 0x74,   /* battle ctx: -> the assist list (self + 0x74) */
    CDK_ENTRY_FLAGS    = 0x04,   /* ability entry: u32 flags, 0x80 = blocked */
    CDK_ENTRY_OBJECT   = 0x1C,   /* player entry: -> the card object (its +8 flags 0x80 = blocked) */
    CDK_OBJECT_FLAGS   = 0x08,   /* card object: u32 flags */
    CDK_OBJECT_MOVE    = 0x02,   /* card object: s8 base move points */
    CDK_ENTRY_TABLE    = 0x70,   /* player entry: ability entries, stride 0x10 */
    CDK_ENTRY_STRIDE   = 0x10,
    CDK_RECORD_KIND    = 0x44,   /* card record: s8 kind (3 = multi-entry card, 4 = always can act) */
    CDK_RECORD_SPECIES = 0x96,   /* card record: s16 species (0x15 = ability-0x47 override) */
    CDK_RECORD_ACT_BYTE = 0x8F,  /* card record: s8, 0 allows acting */
    CDK_NO_CARD        = -1,     /* s16 card/player id meaning none */
};

/** 80273CE8 PSO3_Card_CanMove (182 instructions). Returns whether the card of the given player can move: checks liveness, abilities and remaining move points. */
void port_Card_CanMove(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    G4_SAVE(23)
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 r3, r5, record;
    (void)sp;
    G4_R(23) = arg4;
    G4_R(26) = arg3;
    G4_R(27) = arg5;
    G4_R(28) = arg6;
    if ((s16)G4_R(23) == CDK_NO_CARD) { ctx->gpr[3] = 0; goto done; }
    r3 = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, G4_R(27));
    if ((s16)r3 != (s16)G4_R(23)) { ctx->gpr[3] = 0; goto done; }
    r3 = guest_call(ctx, PSO3_Card_GetLiveState, G4_R(26), G4_R(27));
    if (r3 == 0) { ctx->gpr[3] = 0; goto done; }
    G4_R(31) = (u32)(s32)(s16)G4_R(23) << 2;
    r5 = G4_R(26) + G4_R(31);
    G4_R(29) = 0;
    G4_R(30) = g_u32(ctx, r5 + CDK_PLAYER_ENTRY);
    record = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, G4_R(26), G4_R(27), r5);
    if (record == 0) { ctx->gpr[3] = 0; goto done; }
    if (g_s16(ctx, G4_R(30)) == (s32)(s16)G4_R(27)) {
        G4_R(29) = G4_R(30);
        if ((s8)g_u8(ctx, record + CDK_RECORD_KIND) == 0) {
            G4_R(23) = 7;
            G4_R(25) = CDK_ENTRY_TABLE;
            do {
                G4_R(24) = G4_R(30) + G4_R(25);
                if (g_s16(ctx, G4_R(24)) != -1 && guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, G4_R(26), G4_R(24)) != 0) {
                    G4_R(24) = (u32)g_s16(ctx, G4_R(24));
                    if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, G4_R(26), G4_R(24), 0xA, 0, 0, 0) != 0) { ctx->gpr[3] = 0; goto done; }
                    if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, G4_R(26), G4_R(24), 5, 0, 0, 0) != 0) { ctx->gpr[3] = 0; goto done; }
                }
                G4_R(23)++;
                G4_R(25) += CDK_ENTRY_STRIDE;
            } while ((s32)G4_R(23) < 0xF);
        }
    } else if (g_u8(ctx, record + CDK_RECORD_KIND) == 3) {
        u32 off = CDK_ENTRY_TABLE;
        for (int i = 0; i < 8; i++) {
            const u32 entry = G4_R(30) + off;
            if ((s32)(s16)G4_R(27) == g_s16(ctx, entry)) G4_R(29) = entry;
            off += CDK_ENTRY_STRIDE;
        }
    }
    if (G4_R(29) == 0) { ctx->gpr[3] = 0; goto done; }
    if (guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, G4_R(26), G4_R(29)) == 0) { ctx->gpr[3] = 0; goto done; }
    if (g_u32(ctx, G4_R(29) + CDK_ENTRY_FLAGS) & 0x80) { ctx->gpr[3] = 0; goto done; }
    G4_R(24) = G4_R(26) + G4_R(31);
    if (g_u32(ctx, g_u32(ctx, G4_R(24) + CDK_ENTRY_OBJECT) + CDK_OBJECT_FLAGS) & 0x80) { ctx->gpr[3] = 0; goto done; }
    if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, G4_R(26), G4_R(27), 6, 0, 0, 0) != 0 ||
        guest_call(ctx, PSO3_Card_QueryAbility_802789D8, G4_R(26), G4_R(27), 0xA, 0, 0, 0) != 0 ||
        guest_call(ctx, PSO3_Card_QueryAbility_802789D8, G4_R(26), G4_R(27), 0x1C, 0, 0, 0) != 0 ||
        guest_call(ctx, PSO3_Card_QueryAbility_802789D8, G4_R(26), G4_R(27), 5, 0, 0, 0) != 0) { ctx->gpr[3] = 0; goto done; }
    r5 = g_u32(ctx, G4_R(24) + CDK_ENTRY_OBJECT);
    G4_R(23) = (u32)(s32)(s8)g_u8(ctx, r5 + CDK_OBJECT_MOVE);
    r3 = guest_call(ctx, PSO3_Card_GetMovePoints_8027469C, G4_R(26), G4_R(27), r5);
    if (!((s32)r3 > 0)) { ctx->gpr[3] = 0; goto done; }
    if (G4_R(28) != 0) { ctx->gpr[3] = 1; goto done; }
    if ((s32)G4_R(23) > (s32)r3) G4_R(23) = r3;
    ctx->gpr[3] = (s32)G4_R(23) > 0 ? 1 : 0;
done:
    G4_REST(23)
    port_frame_leave(ctx, 0x30);
}

/** 80276584 PSO3_Card_CanAct (182 instructions). Whether a card (handle in r4) may act: needs a live record/entry, none of the blocking abilities (6, 0xA, 0xB, 0x1C) on itself or its linked card, and either an ability-0x47 override, an assist effect 0x17, or a record byte at +0x8F equal to 0. */
void port_Card_CanAct(CPUState* ctx) {
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4];
    u32 old[5];
    for (int i = 0; i < 5; i++) old[i] = ctx->gpr[27 + i];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = handle;
    u32 ret;
    do {
        if ((s32)(s16)handle == CDK_NO_CARD) { ret = 0; break; }
        if (guest_call(ctx, PSO3_Record_CheckMismatch, self, handle) == 0) { ret = 0; break; }
        const u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, self, handle);
        ctx->gpr[29] = rec;
        if (rec == 0) { ret = 0; break; }
        const s32 kind = (s32)(s8)g_u8(ctx, rec + CDK_RECORD_KIND);
        if (kind == 4) { ret = 1; break; }
        if (kind < 0 || kind > 4) { ret = 0; break; }
        const u32 player = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, handle);
        ctx->gpr[28] = player;
        const u32 entry = guest_call(ctx, PSO3_BattleCtx_FindCardEntry, self, handle);
        if ((s32)(s16)player == CDK_NO_CARD || entry == 0) { ret = 0; break; }
        if (guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, self, entry) == 0) { ret = 0; break; }
        static const u32 blockers[4] = { 6, 0x0A, 0x0B, 0x1C };
        bool blocked = false;
        for (int i = 0; i < 4 && !blocked; i++)
            if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, handle, blockers[i], 0, 0, 0) != 0) blocked = true;
        if (blocked) { ret = 0; break; }
        if (g_u8(ctx, rec + CDK_RECORD_KIND) == 2) {
            const u32 link = g_u32(ctx, self + (u32)((s32)(s16)player << 2) + CDK_PLAYER_ENTRY);
            const u32 linkId = (u32)g_s16(ctx, link);
            ctx->gpr[27] = linkId;
            if (link == 0 || (s32)linkId == CDK_NO_CARD) { ret = 0; break; }
            for (int i = 0; i < 4 && !blocked; i++)
                if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, linkId, blockers[i], 0, 0, 0) != 0) blocked = true;
            if (blocked) { ret = 0; break; }
        }
        if (g_s16(ctx, rec + CDK_RECORD_SPECIES) == 0x15) {
            if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, handle, 0x47, 0, 0, 0) != 0) { ret = 1; break; }
        }
        const u32 assist = guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, self + CDK_ASSIST_LIST), player);
        ctx->gpr[31] = assist;
        bool found = false;
        for (u32 i = 0; (s32)i < (s32)assist; i++) {
            ctx->gpr[27] = i;
            if (guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, self + CDK_ASSIST_LIST), i) == 0x17) { found = true; break; }
        }
        if (found) { ret = 1; break; }
        ret = ((s32)(s8)g_u8(ctx, rec + CDK_RECORD_ACT_BYTE) == 0) ? 1 : 0;
    } while (0);
    ctx->gpr[3] = ret;
    for (int i = 0; i < 5; i++) ctx->gpr[27 + i] = old[i];
    port_frame_leave(ctx, 0x20);
}

/* StageComp TowerProp: prop object ("self"), light record ("out") and tower globals. */
enum {
    TOWER_LEVEL     = 0x14,   /* prop: f32 height/blend level (not below 0) */
    TOWER_TIME      = 0x1C,   /* prop: u32 animation time */
    LIGHT_DIR       = 0x0C,   /* light record: f32[3] direction */
    LIGHT_SET_A     = 0x24,   /* light record: 4 f32 colour values (0x24..0x30) */
    LIGHT_SET_B     = 0x34,   /* light record: 4 f32 colour values (0x34..0x40) */
    STK_LIGHT_VEC   = 0x08,   /* stack: direction vector being rotated / blended */
    TOWER_SD_LIGHT_MTX = -0x59F0,   /* small data: -> tower light object (matrix at +0x1C); 0 = none */
    TOWER_SD_BASE   = -0x6B60,      /* small data: f32 3204.5 band height unit */
    TOWER_SD_COUNT  = -0x6B5C,      /* small data: s32 number of bands (7) */
    TOWER_LIGHT_MTX = 0x1C,         /* tower light object: matrix (see TOWER_SD_LIGHT_MTX) */
    TOWER_TAB_ORIGIN = 0xBC,        /* part table: f32[3] translation of the whole tower */
    TOWER_TAB_COLUMNS = 0x7C,       /* part table: 8 s8 part indices of the rotating columns */
    TOWER_TAB_BANDS = 0xC8,         /* part table: the three scrolling band entries */
    TOWER_BAND_STRIDE = 0x0C,       /* bytes per band entry */
    TOWER_BAND_MOTION = 0x01,       /* band entry: s8 motion index (negative = none); +0 is the s8 part index */
    TOWER_BAND_HEIGHT = 0x08,       /* band entry: f32 height up to which the band is drawn */
    TOWER_CP_ZERO   = -0x3C48,      /* r2 pool: f32 0.0 */
    TOWER_CP_2      = -0x3C30,      /* r2 pool: f32 2.0 */
    TOWER_CP_50     = -0x3C2C,      /* r2 pool: f32 50.0 */
    TOWER_CP_1_5    = -0x3C28,      /* r2 pool: f32 1.5 */
    TOWER_CP_HALF   = -0x3C24,      /* r2 pool: f32 0.5 */
};
#define TOWER_F32_ONE    (GUEST_R2 - 0x3C50)   /* f32 1.0 */
#define TOWER_F32_NEG1   (GUEST_R2 - 0x3C4C)   /* f32 -1.0 */
#define TOWER_F32_ZERO   (GUEST_R2 - 0x3C48)   /* f32 0.0 */
#define TOWER_F32_100    (GUEST_R2 - 0x3C44)   /* f32 100.0 */
#define TOWER_F32_0_3    (GUEST_R2 - 0x3C40)   /* f32 0.3 */
#define TOWER_F32_0_7    (GUEST_R2 - 0x3C3C)   /* f32 0.7 */
#define TOWER_F32_0_1    (GUEST_R2 - 0x3C38)   /* f32 0.1: minimum squared direction length */
#define TOWER_F32_2      (GUEST_R2 - 0x3C30)   /* f32 2.0 */
#define TOWER_F32_50     (GUEST_R2 - 0x3C2C)   /* f32 50.0 */
#define TOWER_F32_1_5    (GUEST_R2 - 0x3C28)   /* f32 1.5 */
#define TOWER_F32_HALF   (GUEST_R2 - 0x3C24)   /* f32 0.5 */
#define TOWER_F64_BIAS_S G_TOWER_F64_BIAS_S           /* f64 0x4330000080000000: signed int -> double bias */
#define TOWER_F64_BIAS_U G_TOWER_F64_BIAS_U           /* f64 0x4330000000000000: unsigned int -> double bias */
#define TOWER_PART_TABLE G_TOWER_PART_TABLE           /* band / column part table */

/** 8027F89C PSO3_StageComp_TowerProp_AdjustLightParams (234 instructions). Rotates the tower light direction into the prop's frame and, from the prop's angle, scales and blends the light colour/direction record at arg4 (clamped to 1.0). */
void port_StageComp_TowerProp_AdjustLightParams(CPUState* ctx) {
    const u32 self = ctx->gpr[3], out = ctx->gpr[4], flag = ctx->gpr[5];
    u32 old[32];
    for (unsigned r = 29; r <= 31; r++) old[r] = ctx->gpr[r];
    const double oldf30 = ctx->fpr[30], oldp30 = ctx->ps1[30], oldf31 = ctx->fpr[31], oldp31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[29] = self; ctx->gpr[30] = out; ctx->gpr[31] = flag;
    /* step 1: nothing to do without the tower light object */
    if (g_u32(ctx, SMALL_DATA(TOWER_SD_LIGHT_MTX)) == 0) goto done;
    /* step 2: take the base light direction (1, -1, 0) and rotate it into the prop frame (light matrix, then prop yaw) */
    write_f32(ctx, sp + STK_LIGHT_VEC, g_f32(ctx, TOWER_F32_ONE));
    write_f32(ctx, sp + STK_LIGHT_VEC + 4, g_f32(ctx, TOWER_F32_NEG1));
    write_f32(ctx, sp + STK_LIGHT_VEC + 8, g_f32(ctx, TOWER_F32_ZERO));
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_SetMatrix_803879A8, 0, g_u32(ctx, SMALL_DATA(TOWER_SD_LIGHT_MTX)) + TOWER_LIGHT_MTX);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + TOWER_YAW));
    guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, sp + STK_LIGHT_VEC, sp + STK_LIGHT_VEC);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_LIGHT_VEC);
    /* step 3: store the direction, then scale the two colour sets down while the level is below the band threshold (min 0.3) */
    {
        g_w32(ctx, sp + 0x18, 0x43300000u);
        write_f32(ctx, out + LIGHT_DIR, g_f32(ctx, sp + STK_LIGHT_VEC));
        const double f1c = g_f32(ctx, TOWER_F32_100);
        write_f32(ctx, out + LIGHT_DIR + 4, g_f32(ctx, sp + STK_LIGHT_VEC + 4));
        double f5 = g_f32(ctx, TOWER_F32_ONE);
        write_f32(ctx, out + LIGHT_DIR + 8, g_f32(ctx, sp + STK_LIGHT_VEC + 8));
        const u32 w = g_u32(ctx, SMALL_DATA(TOWER_SD_COUNT));
        const double f3 = g_f32(ctx, SMALL_DATA(TOWER_SD_BASE));
        const double f4 = g_f32(ctx, self + TOWER_LEVEL);
        g_w32(ctx, sp + 0x1C, w ^ 0x80000000u);
        double f0 = (float)(read_f64(ctx, sp + 0x18) - read_f64(ctx, TOWER_F64_BIAS_S));
        const double f2 = (float)(f3 * f0);
        f0 = (float)(f2 - f3);
        f0 = (float)(f0 - f1c);
        double f1reg = f1c;
        if (f4 < f0) {
            f1reg = (float)(f2 - f1c);
            const double lim = g_f32(ctx, TOWER_F32_0_3);
            f5 = (float)(f4 / f1reg);
            if (f5 < lim) f5 = lim;
            static const u32 offs[8] = { 0x34, 0x38, 0x3C, 0x40, 0x24, 0x28, 0x2C, 0x30 };
            for (int i = 0; i < 8; i++) write_f32(ctx, out + offs[i], (float)(g_f32(ctx, out + offs[i]) * f5));
        }
        if (flag == 0) {
            ctx->gpr[3] = 0x80420000u; /* lis -0x7fbe */
            set_fpr(ctx, 1, f1reg);
            goto done;
        }
        /* step 4: with the flag set, blend the stored direction with the prop-frame direction (weights 0.7 / 0.3) */
        {
            double fa = g_f32(ctx, TOWER_F32_0_3);
            const double fb = g_f32(ctx, TOWER_F32_ZERO);
            const double f2b = (float)(f5 - fa);
            fa = g_f32(ctx, TOWER_F32_0_7);
            const double fc = g_f32(ctx, TOWER_F32_ONE);
            const u32 mtx = g_u32(ctx, SMALL_DATA(TOWER_SD_LIGHT_MTX));
            const double q = (float)(f2b / fa);
            write_f32(ctx, sp + STK_LIGHT_VEC, fb);
            write_f32(ctx, sp + STK_LIGHT_VEC + 4, fc);
            write_f32(ctx, sp + STK_LIGHT_VEC + 8, fb);
            set_fpr(ctx, 31, (float)(fc - q));
            set_fpr(ctx, 30, (float)(fc - ctx->fpr[31]));
            guest_call(ctx, PSO3_Nj_CalcVector_80387438, mtx + TOWER_LIGHT_MTX, sp + STK_LIGHT_VEC, sp + STK_LIGHT_VEC);
        }
    }
    guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_LIGHT_VEC);
    set_fpr(ctx, 0, g_f32(ctx, sp + STK_LIGHT_VEC));
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_LIGHT_VEC + 4));
    set_fpr(ctx, 2, (float)(ctx->fpr[0] * ctx->fpr[31]));
    set_fpr(ctx, 3, g_f32(ctx, out + LIGHT_DIR));
    set_fpr(ctx, 0, g_f32(ctx, sp + STK_LIGHT_VEC + 8));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[31]));
    fmadds_to_fpr(ctx, 2, 3, 30, 2);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[31]));
    write_f32(ctx, sp + STK_LIGHT_VEC, ctx->fpr[2]);
    set_fpr(ctx, 2, g_f32(ctx, out + LIGHT_DIR + 4));
    fmadds_to_fpr(ctx, 1, 2, 30, 1);
    write_f32(ctx, sp + STK_LIGHT_VEC + 4, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, out + LIGHT_DIR + 8));
    fmadds_to_fpr(ctx, 0, 1, 30, 0);
    write_f32(ctx, sp + STK_LIGHT_VEC + 8, ctx->fpr[0]);
    guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, sp + STK_LIGHT_VEC);
    if (!(ctx->fpr[1] > g_f32(ctx, TOWER_F32_0_1))) goto done;
    guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_LIGHT_VEC);
    for (u32 off = LIGHT_SET_A; off <= LIGHT_SET_A + 0xC; off += 4) a85_g5_light_add(ctx, out, off, -0x6B44);
    for (u32 off = LIGHT_SET_A; off <= LIGHT_SET_A + 0xC; off += 4) a85_g5_light_clamp(ctx, out, off);
    for (u32 off = LIGHT_SET_B; off <= LIGHT_SET_B + 0xC; off += 4) a85_g5_light_add(ctx, out, off, -0x6B40);
    for (u32 off = LIGHT_SET_B; off <= LIGHT_SET_B + 0xC; off += 4) a85_g5_light_clamp(ctx, out, off);
    write_f32(ctx, out + LIGHT_DIR, g_f32(ctx, sp + STK_LIGHT_VEC));
    write_f32(ctx, out + LIGHT_DIR + 4, g_f32(ctx, sp + STK_LIGHT_VEC + 4));
    write_f32(ctx, out + LIGHT_DIR + 8, g_f32(ctx, sp + STK_LIGHT_VEC + 8));
done:
    ctx->fpr[30] = oldf30; ctx->ps1[30] = oldp30; ctx->fpr[31] = oldf31; ctx->ps1[31] = oldp31;
    for (unsigned r = 29; r <= 31; r++) ctx->gpr[r] = old[r];
    port_frame_leave(ctx, 0x50);
}

/** 8027FDB0 PSO3_StageComp_TowerProp_Render (540 instructions). Draws the tower prop: scrolling bands, the 3 rotating columns, the 3 side towers and the optional extra part. */
void port_StageComp_TowerProp_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 sv[9];
    for (int i = 0; i < 9; i++) sv[i] = ctx->gpr[23 + i];
    double sfa[4], sfb[4];
    for (int i = 0; i < 4; i++) { sfa[i] = ctx->fpr[28 + i]; sfb[i] = ctx->ps1[28 + i]; }
    const u32 sp = port_frame_enter(ctx, 0xB0);
    port_save_fpr(ctx, sp + 0xA0, 31);
    port_save_fpr(ctx, sp + 0x90, 30);
    port_save_fpr(ctx, sp + 0x80, 29);
    port_save_fpr(ctx, sp + 0x70, 28);
    /* step 1: level (min 0) -> scroll position; split into whole band steps (r31) and remainder (r25) */
    ctx->gpr[30] = self;
    u32 r27 = TOWER_PART_TABLE;
    ctx->gpr[27] = r27;
    set_fpr(ctx, 29, g_f32(ctx, self + TOWER_LEVEL));
    set_fpr(ctx, 0, a85_g1_c(ctx, TOWER_CP_ZERO));
    if (ctx->fpr[29] < ctx->fpr[0]) ctx->fpr[29] = ctx->fpr[0];
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + 8, r27 + TOWER_TAB_ORIGIN);
    set_fpr(ctx, 0, a85_g1_sd(ctx, TOWER_SD_BASE));
    a85_g1_ctiw(ctx, 1, 29);
    a85_g1_ctiw(ctx, 0, 0);
    a85_g1_stfd(ctx, sp + 0x38, 1);
    a85_g1_stfd(ctx, sp + 0x40, 0);
    const u32 dv = g_u32(ctx, sp + 0x3C), ds = g_u32(ctx, sp + 0x44);
    const u32 r31 = (u32)port_div((s32)dv, (s32)ds);
    const u32 r25 = dv - r31 * ds;
    ctx->gpr[31] = r31;
    ctx->gpr[25] = r25;
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_Translate_80388288, sp + 8);
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    /* step 2: the three scrolling bands (fog off), each animated by the prop time */
    u32 r26 = 0;
    for (u32 off = 0; r26 < 3; ) {
        ctx->gpr[26] = r26;
        set_fpr(ctx, 0, a85_g1_sd(ctx, -0x6B54));
        set_fpr(ctx, 1, a85_g1_sd(ctx, -0x6B58));
        set_fpr(ctx, 31, (float)(ctx->fpr[0] * ctx->fpr[29]));
        if (ctx->fpr[31] > ctx->fpr[1]) ctx->fpr[31] = ctx->fpr[1];
        guest_call(ctx, PSO3_NjStateSave_Ctor_8022199C, sp + 0x14);
        const u32 r28 = r27 + TOWER_TAB_BANDS + off;
        ctx->gpr[28] = r28;
        const u32 base = g_u32(ctx, SMALL_DATA(TOWER_SD_MODELS));
        const s32 b0 = g_s8(ctx, r28);
        const s32 b1 = g_s8(ctx, r28 + TOWER_BAND_MOTION);
        const u32 r29 = g_u32(ctx, g_u32(ctx, base + STAGECOMP_PROPS) + ((u32)b0 << 4) + SEPROP_OBJ);
        ctx->gpr[29] = r29;
        u32 r23;
        if (b1 >= 0) {
            r23 = guest_call(ctx, PSO3_BinModel_GetMotion, base, (u32)b1);
            const u32 r5 = g_u32(ctx, self + TOWER_TIME), r4 = g_u32(ctx, r23 + 4);
            g_w32(ctx, sp + 0x40, 0x43300000u);
            const u32 q = r4 ? r5 / r4 : 0;
            const u32 rem = r5 - q * r4;
            ctx->fpr[1] = read_f64(ctx, TOWER_F64_BIAS_U);   /* lis -0x7fbe; lfd -0x2520 */
            g_w32(ctx, sp + 0x44, rem);
            ctx->fpr[0] = read_f64(ctx, sp + 0x40);
            set_fpr(ctx, 30, (float)(ctx->fpr[0] - ctx->fpr[1]));
        } else {
            set_fpr(ctx, 30, a85_g1_c(ctx, TOWER_CP_ZERO));
            r23 = 0;
        }
        ctx->gpr[23] = r23;
        const u32 aux = guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, SMALL_DATA(TOWER_SD_MODELS)), (u32)g_s8(ctx, r28));
        set_fpr(ctx, 0, g_f32(ctx, r28 + TOWER_BAND_HEIGHT));
        if (ctx->fpr[0] < ctx->fpr[29]) {
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, aux);
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
            set_fpr(ctx, 0, g_f32(ctx, r29 + NJNODE_POS + 4));
            set_fpr(ctx, 1, g_f32(ctx, r29 + NJNODE_POS));
            set_fpr(ctx, 2, (float)(ctx->fpr[0] - ctx->fpr[31]));
            set_fpr(ctx, 3, g_f32(ctx, r29 + NJNODE_POS + 8));
            guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
            guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + TOWER_YAW));
            set_fpr(ctx, 1, g_f32(ctx, r29 + NJNODE_POS));
            set_fpr(ctx, 2, g_f32(ctx, r29 + NJNODE_POS + 4));
            set_fpr(ctx, 0, g_f32(ctx, r29 + NJNODE_POS + 8));
            ctx->fpr[1] = -ctx->fpr[1];
            ctx->fpr[2] = -ctx->fpr[2];
            ctx->fpr[3] = -ctx->fpr[0];
            guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
            if (r23) {
                ctx->fpr[1] = ctx->fpr[30];
                guest_call(ctx, PSO3_Nj_DrawMotion_8038AFF0, r29, r23);
            } else {
                guest_call(ctx, PSO3_Nj_DrawObject_80389B50, r29);
            }
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        }
        guest_call(ctx, PSO3_NjStateSave_Dtor_80221934, sp + 0x14, 0xFFFFFFFFu);
        r26++;
        off += TOWER_BAND_STRIDE;
    }
    /* step 3: one band segment per count (spaced by the band unit) that lies inside the visible window */
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    {
        const u32 aux = guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, SMALL_DATA(TOWER_SD_MODELS)), 6);
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, aux);
    }
    ctx->fpr[31] = -ctx->fpr[29];
    set_fpr(ctx, 29, a85_g1_c(ctx, TOWER_CP_2));
    r26 = 0;
    ctx->fpr[30] = read_f64(ctx, TOWER_F64_BIAS_S);   /* lis -0x7fbe; lfd -0x2528 */
    ctx->gpr[24] = 0x43300000u;
    for (s32 i = 0; i < g_s32(ctx, SMALL_DATA(TOWER_SD_COUNT)); i++) {
        r26 = (u32)i;
        ctx->gpr[26] = r26;
        set_fpr(ctx, 2, a85_g1_sd(ctx, TOWER_SD_BASE));
        g_w32(ctx, sp + 0x44, r26 ^ 0x80000000u);
        set_fpr(ctx, 0, (float)(ctx->fpr[29] * ctx->fpr[2]));
        g_w32(ctx, sp + 0x40, 0x43300000u);
        ctx->fpr[1] = read_f64(ctx, sp + 0x40);
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[30]));
        fmadds_to_fpr(ctx, 28, 2, 1, 31);
        if (ctx->fpr[28] < ctx->fpr[0]) {
            ctx->fpr[0] = -ctx->fpr[2];
            if (ctx->fpr[28] > ctx->fpr[0]) {
                const u32 r23 = g_u32(ctx, g_u32(ctx, g_u32(ctx, SMALL_DATA(TOWER_SD_MODELS)) + STAGECOMP_PROPS) + 6 * SEPROP_STRIDE + SEPROP_OBJ);
                ctx->gpr[23] = r23;
                guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
                set_fpr(ctx, 0, a85_g1_c(ctx, TOWER_CP_50));
                set_fpr(ctx, 1, a85_g1_c(ctx, TOWER_CP_ZERO));
                set_fpr(ctx, 2, (float)(ctx->fpr[28] - ctx->fpr[0]));
                set_fpr(ctx, 0, a85_g1_sd(ctx, TOWER_SD_BASE));
                ctx->fpr[3] = ctx->fpr[1];
                set_fpr(ctx, 2, (float)(ctx->fpr[2] - ctx->fpr[0]));
                guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
                guest_call(ctx, PSO3_Nj_Translate_80388288, r23 + 8);
                guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + TOWER_YAW));
                guest_call(ctx, PSO3_Nj_DrawModel_80389BF0, g_u32(ctx, r23 + 4));
                guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            }
        }
        r26 = (u32)i + 1;
    }
    /* step 4: the three rotating columns: part chosen from the table by (step + i) & 7, two copies above and below */
    r26 = (u32)(-(s32)r25);
    ctx->gpr[26] = r26;
    set_fpr(ctx, 31, a85_g1_c(ctx, TOWER_CP_1_5));
    r27 += 0x7C;
    ctx->gpr[27] = r27;
    ctx->fpr[30] = read_f64(ctx, TOWER_F64_BIAS_S);
    const u32 r29 = r26 ^ 0x80000000u;
    ctx->gpr[29] = r29;
    set_fpr(ctx, 29, a85_g1_c(ctx, TOWER_CP_HALF));
    ctx->gpr[28] = 0x43300000u;
    for (u32 i = 0; (s32)i < 3; i++) {
        ctx->gpr[25] = i;
        const u32 base0 = g_u32(ctx, SMALL_DATA(TOWER_SD_MODELS));
        const u32 sel = (r31 + i) & 7;
        const u32 tbl = g_u32(ctx, base0 + STAGECOMP_PROPS);
        const s32 r24 = g_s8(ctx, r27 + sel);
        ctx->gpr[24] = (u32)r24;
        u32 r23 = g_u32(ctx, tbl + 7 * SEPROP_STRIDE + SEPROP_OBJ);
        ctx->gpr[23] = r23;
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        g_w32(ctx, sp + 0x44, i ^ 0x80000000u);
        set_fpr(ctx, 1, a85_g1_c(ctx, TOWER_CP_ZERO));
        set_fpr(ctx, 4, a85_g1_sd(ctx, TOWER_SD_BASE));
        ctx->fpr[3] = ctx->fpr[1];
        g_w32(ctx, sp + 0x40, 0x43300000u);
        ctx->fpr[0] = read_f64(ctx, sp + 0x40);
        g_w32(ctx, sp + 0x3C, r29);
        set_fpr(ctx, 2, (float)(ctx->fpr[0] - ctx->fpr[30]));
        g_w32(ctx, sp + 0x38, 0x43300000u);
        ctx->fpr[0] = read_f64(ctx, sp + 0x38);
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[30]));
        fmadds_to_fpr(ctx, 0, 2, 4, 0);
        {
            double v;
            if (ppc_fma(ctx, ctx->fpr[31], ctx->fpr[4], ctx->fpr[0], true, true, true, &v)) set_fpr(ctx, 2, v);
        }
        guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        {
            const u32 aux = guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, SMALL_DATA(TOWER_SD_MODELS)), 7);
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, aux);
        }
        guest_call(ctx, PSO3_Nj_Translate_80388288, r23 + 8);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + TOWER_YAW));
        a85_g1_drawopt(ctx, r23);
        set_fpr(ctx, 1, a85_g1_c(ctx, TOWER_CP_ZERO));
        set_fpr(ctx, 0, a85_g1_sd(ctx, TOWER_SD_BASE));
        ctx->fpr[3] = ctx->fpr[1];
        set_fpr(ctx, 2, (float)(ctx->fpr[29] * ctx->fpr[0]));
        guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
        a85_g1_drawopt(ctx, r23);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        {
            const u32 base1 = g_u32(ctx, SMALL_DATA(TOWER_SD_MODELS));
            const u32 t1 = g_u32(ctx, base1 + STAGECOMP_PROPS);
            r23 = g_u32(ctx, t1 + ((u32)r24 << 4) + 8);
            ctx->gpr[23] = r23;
            const u32 aux = guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, base1, (u32)r24);
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, aux);
        }
        guest_call(ctx, PSO3_Nj_Translate_80388288, r23 + 8);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + TOWER_YAW));
        a85_g1_drawopt(ctx, r23);
        if (r24 == 5) {
            set_fpr(ctx, 1, a85_g1_c(ctx, TOWER_CP_ZERO));
            set_fpr(ctx, 2, a85_g1_c(ctx, TOWER_CP_HALF));
            set_fpr(ctx, 0, a85_g1_sd(ctx, TOWER_SD_BASE));
            ctx->fpr[3] = ctx->fpr[1];
            set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[0]));
            guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
            a85_g1_drawopt(ctx, r23);
        }
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    }
    /* step 5: the three side towers, each drawn twice (second copy shifted by 1.5 band units) from the six tower parts */
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    const u32 r31b = r26 ^ 0x80000000u;
    ctx->gpr[31] = r31b;
    set_fpr(ctx, 29, a85_g1_c(ctx, TOWER_CP_1_5));
    set_fpr(ctx, 31, a85_g1_c(ctx, TOWER_CP_HALF));
    ctx->gpr[29] = 0x43300000u;
    ctx->fpr[30] = read_f64(ctx, TOWER_F64_BIAS_S);
    for (u32 j = 0; (s32)j < 3; j++) {
        ctx->gpr[26] = j;
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        g_w32(ctx, sp + 0x44, j ^ 0x80000000u);
        set_fpr(ctx, 1, a85_g1_c(ctx, TOWER_CP_ZERO));
        set_fpr(ctx, 4, a85_g1_sd(ctx, TOWER_SD_BASE));
        ctx->fpr[3] = ctx->fpr[1];
        g_w32(ctx, sp + 0x40, 0x43300000u);
        ctx->fpr[0] = read_f64(ctx, sp + 0x40);
        g_w32(ctx, sp + 0x3C, r31b);
        set_fpr(ctx, 2, (float)(ctx->fpr[0] - ctx->fpr[30]));
        g_w32(ctx, sp + 0x38, 0x43300000u);
        ctx->fpr[0] = read_f64(ctx, sp + 0x38);
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[30]));
        fmadds_to_fpr(ctx, 0, 2, 4, 0);
        {
            double v;
            if (ppc_fma(ctx, ctx->fpr[29], ctx->fpr[4], ctx->fpr[0], true, true, true, &v)) set_fpr(ctx, 2, v);
        }
        guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
        static const u32 order[6] = { 8, 9, 0xA, 0, 1, 2 };
        for (int k = 0; k < 6; k++) a85_g1_tp(ctx, self, order[k]);
        set_fpr(ctx, 1, a85_g1_c(ctx, TOWER_CP_ZERO));
        set_fpr(ctx, 0, a85_g1_sd(ctx, TOWER_SD_BASE));
        ctx->fpr[3] = ctx->fpr[1];
        set_fpr(ctx, 2, (float)(ctx->fpr[31] * ctx->fpr[0]));
        guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
        for (int k = 0; k < 6; k++) a85_g1_tp(ctx, self, order[k]);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    }
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    /* step 6: optional extra part (part 3) when the draw-mode flag 2 is set */
    if (g_u32(ctx, G_NJ_DRAW_MODE) & 2) a85_g1_tp(ctx, self, 3);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    a85_g1_rf(ctx, 31, sfa[3], sfb[3]);
    a85_g1_rf(ctx, 30, sfa[2], sfb[2]);
    a85_g1_rf(ctx, 29, sfa[1], sfb[1]);
    a85_g1_rf(ctx, 28, sfa[0], sfb[0]);
    for (int i = 0; i < 9; i++) ctx->gpr[23 + i] = sv[i];
    port_frame_leave(ctx, 0xB0);
}

/* Deck record layout checked by Deck_CheckRecordAndName. */
enum {
    DECK_BYTE_08     = 0x08,   /* s8, must be 0 or 1 */
    DECK_BYTE_09     = 0x09,   /* s8, must be 1, 2, 4 or 5 */
    DECK_MODE        = 0x0C,   /* s8 deck mode 0..2 (0 and 1: no card ids allowed; 2: ids are looked up) */
    DECK_BYTE_0D     = 0x0D,   /* s8, 0..2 */
    DECK_BYTE_0E     = 0x0E,   /* s8, 0..4 */
    DECK_BYTE_0F     = 0x0F,   /* s8, 0..4 */
    DECK_NAME_A      = 0x10,   /* char[]: name, at most 0x10 characters */
    DECK_NAME_B      = 0x24,   /* char[]: second name, at most 0x18 characters */
    DECK_BYTE_3D     = 0x3D,   /* s8, 0, 1 or -1 */
    DECK_BYTE_3E     = 0x3E,   /* s8, 0..3 */
    DECK_BYTE_3F     = 0x3F,   /* s8 (the range test never rejects) */
    DECK_WORD_40     = 0x40,   /* s16, not negative */
    DECK_WORD_42     = 0x42,   /* s16, not negative */
    DECK_CARD_IDS    = 0x44,   /* s16[0x1F] card ids */
    DECK_FLAGS       = 0x84,   /* u32 flags, bit 31 set = invalid deck */
    DECK_CARD_COUNT  = 0x1F,
    CARDREC_KIND     = 0x44,   /* card table record: s8 kind (the first card must be 0 or 1) */
};

/** 8028B2B4 PSO3_Deck_CheckRecordAndName (159 instructions). Validates every field of a deck record (kinds, name lengths, ranges, the 0x1F card ids); returns 1 when valid, else 0. */
void port_Deck_CheckRecordAndName(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    u32 res = 0;
    s32 v;
    /* step 1: range-check the small header fields and both name lengths; any failure leaves the result 0 */
    v = g_s8(ctx, self + DECK_BYTE_08);
    if (v != 0 && v != 1) goto done;
    v = g_s8(ctx, self + DECK_BYTE_09);
    if (v != 1 && v != 2 && v != 4 && v != 5) goto done;
    v = g_s8(ctx, self + DECK_MODE);
    if (v != 0 && v != 1 && v != 2) goto done;
    v = g_s8(ctx, self + DECK_BYTE_0D);
    if (v != 0 && v != 1 && v != 2) goto done;
    v = g_s8(ctx, self + DECK_BYTE_0E);
    if (v < 0 || v > 4) goto done;
    v = g_s8(ctx, self + DECK_BYTE_0F);
    if (v < 0 || v > 4) goto done;
    if (guest_call(ctx, SDK_strlen, self + DECK_NAME_A) > 0x10) goto done;
    v = g_s8(ctx, self + DECK_BYTE_3D);
    if (v != 0 && v != 1 && v != -1) goto done;
    if (guest_call(ctx, SDK_strlen, self + DECK_NAME_B) > 0x18) goto done;
    v = g_s8(ctx, self + DECK_BYTE_3E);
    if (v < 0 || v > 3) goto done;
    v = g_s8(ctx, self + DECK_BYTE_3F);
    if (v < 0 && v > 0x19) goto done;     /* original: bge ok, else ble 0x19 ok - never rejects */
    if (g_s16(ctx, self + DECK_WORD_42) < 0) goto done;
    if (g_s16(ctx, self + DECK_WORD_40) < 0) goto done;
    /* step 2: the 0x1F card ids: modes 0 and 1 allow none; otherwise each id must exist in the card table (an empty id is fine when flag 4404 is set) */
    {
        u32 off = 0;
        for (s32 i = 0; i < DECK_CARD_COUNT; i++, off += 2) {
            const s32 kind = g_s8(ctx, self + DECK_MODE);
            if (kind == 0 || kind == 1) {
                if (g_s16(ctx, self + DECK_CARD_IDS + off) != 0) goto done;
            } else {
                int skip = 0;
                if (guest_call(ctx, PSO3_Battle_IsFlag4404Set, g_u8(ctx, self + DECK_MODE)) != 0 && g_s16(ctx, self + DECK_CARD_IDS + off) == 0) skip = 1;
                if (!skip) {
                    const u32 rec = guest_call(ctx, PSO3_CardTable_GetRecordById_8023D5C8, (u32)g_s16(ctx, self + DECK_CARD_IDS + off));
                    if (rec == 0) goto done;
                    if (i == 0) {
                        const s32 b = g_s8(ctx, rec + CARDREC_KIND);
                        if (b != 0 && b != 1) goto done;
                    }
                }
            }
        }
        /* step 3: valid only when bit 31 of the flags is clear */
        res = (g_u32(ctx, self + DECK_FLAGS) >> 31) ^ 1;
    }
done:
    ctx->gpr[3] = res;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80292EFC PSO3_Field20_IsZeroViaThunk3 (9 instructions). Passes the word at +0x20 to Field20_IsZeroViaThunk. */
void port_Field20_IsZeroViaThunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* forward the word at +0x20; the callee result stays in r3 */
    guest_call(ctx, PSO3_Field20_IsZeroViaThunk, g_u32(ctx, self + 0x20));
    port_frame_leave(ctx, 0x10);
}

/* TCAeLayPreDice (pre-dice layout): panel fields. */
enum {
    PREDICE_X0     = 0x40,   /* f32 panel x */
    PREDICE_Y0     = 0x44,   /* f32 panel y (written twice, see PREDICE_Y1) */
    PREDICE_X1     = 0x5C,   /* f32 copy of PREDICE_X0 */
    PREDICE_Y1     = 0x60,   /* f32 copy of PREDICE_Y0 */
    PREDICE_SLOT   = 0xD8,   /* u32 slot of the player among its team (0-based) */
    PREDICE_STEP   = 0xDC,   /* u32 division factor between the two counts (at least 1) */
    PREDICE_SCALE  = 0xE0,   /* f32 panel scale */
};

/** 802AB810 PSO3_TCAeLayPreDice_LayoutPanelForPlayer (154 instructions). Lays out the dice panel for a player: slot among same-team players, scale and offsets. */
void port_TCAeLayPreDice_LayoutPanelForPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    G4_SAVE(23)
    const u32 sp = port_frame_enter(ctx, 0x40);
    u32 r3;
    /* step 1: team of the player (r29), then the player's slot (r31) among the players of the same team */
    G4_R(23) = arg4;
    G4_R(30) = self;
    G4_R(27) = (u32)(s32)(s8)g_u8(ctx, G_LIVE_TCARD_DEMO_RECORD + 0x114);
    G4_R(28) = (u32)((s32)(s8)g_u8(ctx, G_LIVE_TCARD_DEMO_RECORD + 0x110)) - G4_R(27);
    r3 = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, G4_R(23));
    if (r3 != 0) G4_R(29) = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, r3, 0xFFFFFFFFu);
    else G4_R(29) = 0;
    G4_R(25) = 0;
    G4_R(31) = 0xFFFFFFFFu;
    G4_R(26) = 0;
    do {
        G4_R(24) = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, G4_R(26));
        if (G4_R(24) != 0) {
            r3 = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, G4_R(24), 0xFFFFFFFFu);
            if ((s32)r3 != -1) {
                r3 = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, G4_R(24), 0xFFFFFFFFu);
                if ((s32)r3 == (s32)G4_R(29)) {
                    if ((s32)G4_R(26) == (s32)G4_R(23) && (s32)G4_R(31) < 0) G4_R(31) = G4_R(25);
                    G4_R(25)++;
                }
            }
        }
        G4_R(26)++;
    } while ((s32)G4_R(26) < 4);
    if ((s32)G4_R(31) < 0) G4_R(31) = 0;
    /* step 2: panel scale/offsets depend on the team (0 or 1) and the slot parity; the second half clamps against the slot and mirrors */
    if (G4_R(29) == 0) {
        if ((s32)G4_R(28) > (s32)G4_R(27)) g_w32(ctx, self + PREDICE_STEP, (u32)port_div((s32)G4_R(28), (s32)G4_R(27)));
        else g_w32(ctx, self + PREDICE_STEP, 1);
        G4_LFS(5, GUEST_R2 - 0x3934);
        ctx->fpr[4] = read_f64(ctx, G_GAME_PREDICE_MAGIC /* lis -0x7fbe; lfd -0xb80 */);
        a85_g4_i2d(ctx, 0, sp + 8, G4_R(27));
        G4_FSUB(3, 0, 4);
        G4_LFS(2, GUEST_R2 - 0x3940);
        G4_LFS(0, GUEST_R2 - 0x393C);
        a85_g4_i2d(ctx, 1, sp + 0x10, G4_R(31));
        G4_FMUL(3, 5, 3);
        G4_LFS(5, GUEST_R2 - 0x3938);
        G4_FSUB(1, 1, 4);
        a85_g4_fma(ctx, 0, 2, 1, 0, 0, 0);
        a85_g4_fma(ctx, 0, 5, 3, 0, 1, 1);
        G4_STFS(0, self + PREDICE_Y0);
        G4_STFS(0, self + PREDICE_Y1);
    } else {
        if ((s32)G4_R(27) > (s32)G4_R(28)) g_w32(ctx, self + PREDICE_STEP, (u32)port_div((s32)G4_R(27), (s32)G4_R(28)));
        else g_w32(ctx, self + PREDICE_STEP, 1);
        G4_LFS(5, GUEST_R2 - 0x3934);
        ctx->fpr[4] = read_f64(ctx, G_GAME_PREDICE_MAGIC /* lis -0x7fbe; lfd -0xb80 */);
        a85_g4_i2d(ctx, 0, sp + 0x10, G4_R(28));
        G4_FSUB(3, 0, 4);
        G4_LFS(2, GUEST_R2 - 0x3940);
        a85_g4_i2d(ctx, 1, sp + 8, G4_R(31));
        G4_LFS(0, GUEST_R2 - 0x3930);
        G4_FMUL(3, 5, 3);
        G4_LFS(5, GUEST_R2 - 0x3938);
        G4_FSUB(1, 1, 4);
        a85_g4_fma(ctx, 0, 2, 1, 0, 0, 0);
        a85_g4_fma(ctx, 0, 5, 3, 0, 1, 1);
        G4_STFS(0, self + PREDICE_Y0);
        G4_STFS(0, self + PREDICE_Y1);
    }
    g_w32(ctx, self + PREDICE_SLOT, G4_R(31));
    if (G4_R(31) & 1) {
        G4_LFS(1, GUEST_R2 - 0x394C);
        G4_LFS(0, self + PREDICE_SCALE);
        G4_LFS(2, GUEST_R2 - 0x392C);
        G4_FSUB(0, 1, 0);
        G4_FMUL(0, 2, 0);
        G4_STFS(0, self + PREDICE_X0);
        G4_STFS(0, self + PREDICE_X1);
    } else {
        G4_LFS(1, GUEST_R2 - 0x394C);
        G4_LFS(0, self + PREDICE_SCALE);
        G4_LFS(2, GUEST_R2 - 0x392C);
        G4_FSUB(0, 1, 0);
        ctx->fpr[0] = -ctx->fpr[0];
        G4_FMUL(0, 2, 0);
        G4_STFS(0, self + PREDICE_X0);
        G4_STFS(0, self + PREDICE_X1);
    }
    G4_LFS(3, self + PREDICE_Y1);
    G4_LFS(0, GUEST_R2 - 0x3928);
    if (ctx->fpr[3] > ctx->fpr[0]) {
        G4_LFS(1, GUEST_R2 - 0x394C);
        G4_LFS(0, self + PREDICE_SCALE);
        G4_LFS(2, GUEST_R2 - 0x3924);
        G4_FSUB(0, 1, 0);
        a85_g4_fma(ctx, 0, 2, 0, 3, 0, 0);
        G4_STFS(0, self + PREDICE_Y1);
    } else {
        G4_LFS(1, GUEST_R2 - 0x394C);
        G4_LFS(0, self + PREDICE_SCALE);
        G4_LFS(2, GUEST_R2 - 0x3924);
        G4_FSUB(0, 1, 0);
        a85_g4_fma(ctx, 0, 2, 0, 3, 1, 1);
        G4_STFS(0, self + PREDICE_Y1);
    }
    G4_LFS(0, self + PREDICE_Y1);
    G4_STFS(0, self + PREDICE_Y0);
    ctx->gpr[3] = 0x43300000u /* lis 0x4330 */;
    G4_REST(23)
    port_frame_leave(ctx, 0x40);
}

/** 802BC290 PSO3_TMapListLoader_IsDownloadDone_Thunk2 (11 instructions). Returns 1 when IsDownloadDone_Thunk returns nonzero, else 0. */
void port_TMapListLoader_IsDownloadDone_Thunk2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* normalise the thunk result to 0 / 1 */
    const u32 r = guest_call(ctx, PSO3_TMapListLoader_IsDownloadDone_Thunk);
    ctx->gpr[0] = r != 0;
    ctx->gpr[3] = r != 0;
    port_frame_leave(ctx, 0x10);
}

/** 802C6674 PSO3_TCardDemo_RecordBattleStateThunk (10 instructions). Registers the rule-menu players, records the battle state, then sends the battle-kind 1D packet. */
void port_TCardDemo_RecordBattleStateThunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* step 1: register the rule-menu players, step 2: record the battle state, step 3: tell the network */
    guest_call(ctx, PSO3_RuleMenu_RegisterPlayers);
    guest_call(ctx, PSO3_TCardDemo_RecordBattleState);
    guest_call(ctx, PSO3_Net_SendBattleKind1D_Thunk);
    port_frame_leave(ctx, 0x10);
}

/* TCFigureEffectRBoss: object fields set by the constructor and the noise constants of the height grid. */
enum {
    RBOSS_VTABLE     = 0x18,   /* u32 vtable pointer of the figure-effect class */
    RBOSS_COUNTER    = 0x1C,   /* u32: 0, or span - 1 when the span argument is negative */
    RBOSS_SPAN       = 0x20,   /* s32 |span argument| */
    RBOSS_START      = 0x24,   /* s32 start argument, limited to RBOSS_SPAN */
    RBOSS_DIRECTION  = 0x28,   /* s32 +1, or -1 when the span argument is negative */
    RBOSS_ARG_7      = 0x2C,   /* u32 constructor argument 7 */
    RBOSS_GRID_DIM   = 0x30,   /* s32 grid side length (100) */
    RBOSS_GRID_CELLS = 0x34,   /* s32 number of grid cells (10000) */
    RBOSS_GRID       = 0x38,   /* -> u16 grid[GRID_CELLS] (NULL when the allocation failed) */
    RBOSS_ARG_8      = 0x3C,   /* u32 constructor argument 8 */
    RBOSS_ONE        = 0x40,   /* u32 set to 1 */
    RBOSS_SD_VTABLE  = -0x6944,   /* small data: word stored at +0 */
    RBOSS_SD_COUNT   = -0x4000,   /* small data: s32 instance counter */
    RBOSS_SD_AMP_RAND = -0x6940,  /* small data: f32 0.05, amplitude of the random pass */
    RBOSS_SD_AMP_SIN  = -0x693C,  /* small data: f32 0.3, amplitude of the sine pass */
    RBOSS_SD_AMP_ABS  = -0x6938,  /* small data: f32 0.3, amplitude of the |sine| pass */
    RBOSS_GRID_SIZE_DEFAULT = 0x64,    /* grid side length */
    RBOSS_GRID_CELLS_DEFAULT = 0x2710, /* 100 * 100 */
};
#define RBOSS_F32_1_32768 (GUEST_R2 - 0x3548u)   /* f32 1/32768: scales a signed 16-bit value */
#define RBOSS_F32_65533   (GUEST_R2 - 0x3510u)   /* f32 65533.0 */
#define RBOSS_F32_TO_ANGLE (GUEST_R2 - 0x3544u)  /* f32 182.044...: angle units (65536) per degree */
#define RBOSS_F32_180     (GUEST_R2 - 0x3514u)   /* f32 180.0 */
#define RBOSS_F32_ONE     (GUEST_R2 - 0x3554u)   /* f32 1.0 */
#define RBOSS_F32_TWO     (GUEST_R2 - 0x3528u)   /* f32 2.0 */

/** 802CE828 PSO3_TCFigureEffectRBoss_Ctor (353 instructions). Builds the object, allocates a 100x100 u16 grid and fills it with a running index, then perturbs it in three noise passes (random, sine-shaped, |sine|-shaped) and normalises it to the range 0..10000. */
void port_TCFigureEffectRBoss_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8];
    u32 oldr[6];
    for (unsigned i = 0; i < 6; i++) oldr[i] = ctx->gpr[26 + i];
    double oldf[8], oldp[8];
    for (unsigned i = 0; i < 8; i++) { oldf[i] = ctx->fpr[24 + i]; oldp[i] = ctx->ps1[24 + i]; }
    const u32 sp = port_frame_enter(ctx, 0xD0);
    /* step 1: base object, vtable and the scalar fields from the arguments (a negative span runs the other way) */
    ctx->gpr[30] = self; ctx->gpr[29] = a5; ctx->gpr[28] = a6; ctx->gpr[27] = a7; ctx->gpr[26] = a8;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);                    /* TObject_Ctor */
    g_w32(ctx, self + RBOSS_VTABLE, VTABLE_TCFigureEffectRBoss);
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(RBOSS_SD_VTABLE)));
    g_w32(ctx, self + RBOSS_ARG_8, a8);
    g_w32(ctx, self + RBOSS_ONE, 1);
    g_w32(ctx, SMALL_DATA(RBOSS_SD_COUNT), g_u32(ctx, SMALL_DATA(RBOSS_SD_COUNT)) + 1);
    g_w32(ctx, self + RBOSS_COUNTER, 0);
    g_w32(ctx, self + RBOSS_DIRECTION, 1);
    g_w32(ctx, self + RBOSS_ARG_7, a7);
    u32 span = a6;                                               /* r5 */
    if ((s32)a6 < 0) {
        span = 0u - a6;
        g_w32(ctx, self + RBOSS_DIRECTION, 0xFFFFFFFFu);
        g_w32(ctx, self + RBOSS_COUNTER, span - 1);
    }
    g_w32(ctx, self + RBOSS_SPAN, span);
    g_w32(ctx, self + RBOSS_START, a5);
    {
        const s32 lo = g_s32(ctx, self + RBOSS_START), hi = g_s32(ctx, self + RBOSS_SPAN);
        if (lo > hi) g_w32(ctx, self + RBOSS_START, (u32)hi);
    }
    /* step 2: allocate the 100x100 u16 grid (two bytes per cell); give up when out of memory */
    g_w32(ctx, self + RBOSS_GRID_DIM, RBOSS_GRID_SIZE_DEFAULT);
    g_w32(ctx, self + RBOSS_GRID_CELLS, RBOSS_GRID_CELLS_DEFAULT);
    g_w32(ctx, self + RBOSS_GRID, guest_call(ctx, PSO3_OperatorNew_800A5494, g_u32(ctx, self + RBOSS_GRID_CELLS) << 1));   /* OperatorNew */
    if (g_u32(ctx, self + RBOSS_GRID) == 0) {
        ctx->gpr[3] = self;
        goto out;
    }
    {
        const u32 BIAS = G_BIAS_80422708;   /* f64 0x4330000080000000: signed int -> double */
        const u32 magic = 0x43300000u;
        g_w32(ctx, sp + 8, magic);
        g_w32(ctx, sp + 0xC, g_u32(ctx, self + RBOSS_GRID_CELLS) ^ 0x80000000u);
        ctx->fpr[1] = read_f64(ctx, BIAS);
        const float f27 = (float)(read_f64(ctx, sp + 8) - read_f64(ctx, BIAS));
        ctx->fpr[27] = f27; ctx->ps1[27] = f27;

        /* pass 1: ascending index */
        {
            u32 idx = 0, off = 0;
            for (s32 i = 0; i < g_s32(ctx, self + RBOSS_GRID_DIM); i++)
                for (s32 j = 0; j < g_s32(ctx, self + RBOSS_GRID_DIM); ) {
                    const u32 buf = g_u32(ctx, self + RBOSS_GRID);
                    j++;
                    g_w16(ctx, buf + off, idx);
                    idx++; off += 2;
                }
        }
        /* pass 2: random */
        {
            const float f26 = g_f32(ctx, RBOSS_F32_1_32768), f25 = g_f32(ctx, RBOSS_F32_65533);
            const double f28 = read_f64(ctx, BIAS);
            u32 off = 0;
            for (s32 i = 0; i < g_s32(ctx, self + RBOSS_GRID_DIM); i++)
                for (s32 j = 0; j < g_s32(ctx, self + RBOSS_GRID_DIM); ) {
                    const float f29 = (float)((double)g_f32(ctx, SMALL_DATA(RBOSS_SD_AMP_RAND)) * (double)f27);
                    const u32 rnd = guest_call(ctx, SDK_rand);
                    double junk;
                    g_w32(ctx, sp + 0xC, rnd ^ 0x80000000u);
                    j++;
                    const u32 buf = g_u32(ctx, self + RBOSS_GRID);
                    g_w32(ctx, sp + 8, magic);
                    const u32 half = g_u16(ctx, buf + off);
                    const u32 r4 = a85_g2_ctiwz(ctx, f29, sp + 0x18, &junk);
                    float v = (float)(read_f64(ctx, sp + 8) - f28);
                    const u32 r5 = r4 + 1;
                    v = (float)((double)f26 * (double)v);
                    v = (float)((double)f25 * (double)v);
                    const u32 r6 = a85_g2_ctiwz(ctx, v, sp + 0x10, &junk);
                    const u32 rem = r6 - (u32)port_div((s32)r6, (s32)r5) * r5;
                    g_w16(ctx, buf + off, half + rem);
                    off += 2;
                }
        }
        /* pass 3: sine-shaped */
        {
            const double f28 = read_f64(ctx, BIAS);
            const float f30 = g_f32(ctx, RBOSS_F32_TO_ANGLE), f29 = g_f32(ctx, RBOSS_F32_180), f31 = g_f32(ctx, RBOSS_F32_ONE);
            const float f26 = g_f32(ctx, RBOSS_F32_1_32768), f25 = g_f32(ctx, RBOSS_F32_65533);
            u32 off = 0;
            for (s32 i = 0; i < g_s32(ctx, self + RBOSS_GRID_DIM); i++)
                for (s32 j = 0; ; ) {
                    const u32 cnt = g_u32(ctx, self + RBOSS_GRID_DIM);
                    if (!(j < (s32)cnt)) break;
                    double junk;
                    g_w32(ctx, sp + 0x1C, (u32)j ^ 0x80000000u);
                    g_w32(ctx, sp + 0x18, magic);
                    float a = (float)(read_f64(ctx, sp + 0x18) - f28);
                    g_w32(ctx, sp + 0x14, cnt ^ 0x80000000u);
                    g_w32(ctx, sp + 0x10, magic);
                    float b = (float)(read_f64(ctx, sp + 0x10) - f28);
                    b = (float)((double)a / (double)b);
                    b = (float)((double)f29 * (double)b);
                    b = (float)((double)f30 * (double)b);
                    a85_g2_ctiwz(ctx, b, sp + 8, &junk);
                    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, sp + 0xC));            /* Nj_Sin -> f1 */
                    float t = g_f32(ctx, SMALL_DATA(RBOSS_SD_AMP_SIN));
                    const float s1 = (float)((double)f31 - ctx->fpr[1]);
                    t = (float)((double)f27 * (double)t);
                    const float f24 = (float)((double)t * (double)s1);
                    const u32 rnd = guest_call(ctx, SDK_rand);
                    g_w32(ctx, sp + 0x24, rnd ^ 0x80000000u);
                    j++;
                    const u32 buf = g_u32(ctx, self + RBOSS_GRID);
                    g_w32(ctx, sp + 0x20, magic);
                    const u32 half = g_u16(ctx, buf + off);
                    const u32 r4 = a85_g2_ctiwz(ctx, f24, sp + 0x30, &junk);
                    float v = (float)(read_f64(ctx, sp + 0x20) - f28);
                    const u32 r5 = r4 + 1;
                    v = (float)((double)f26 * (double)v);
                    v = (float)((double)f25 * (double)v);
                    const u32 r6 = a85_g2_ctiwz(ctx, v, sp + 0x28, &junk);
                    const u32 rem = r6 - (u32)port_div((s32)r6, (s32)r5) * r5;
                    g_w16(ctx, buf + off, half + rem);
                    off += 2;
                }
        }
        /* pass 4: |sine|-shaped */
        {
            const float f28 = g_f32(ctx, RBOSS_F32_TO_ANGLE), f29 = g_f32(ctx, RBOSS_F32_TWO), f30 = g_f32(ctx, RBOSS_F32_180);
            const double f31 = read_f64(ctx, BIAS);
            const float f25 = g_f32(ctx, RBOSS_F32_1_32768), f26 = g_f32(ctx, RBOSS_F32_65533);
            u32 off = 0;
            for (s32 i = 0; i < g_s32(ctx, self + RBOSS_GRID_DIM); i++) {
                const u32 xi = (u32)i ^ 0x80000000u;
                for (s32 j = 0; ; ) {
                    const u32 cnt = g_u32(ctx, self + RBOSS_GRID_DIM);
                    if (!(j < (s32)cnt)) break;
                    double junk;
                    g_w32(ctx, sp + 0x34, xi);
                    g_w32(ctx, sp + 0x30, magic);
                    float a = (float)(read_f64(ctx, sp + 0x30) - f31);
                    g_w32(ctx, sp + 0x2C, cnt ^ 0x80000000u);
                    g_w32(ctx, sp + 0x28, magic);
                    float b = (float)(read_f64(ctx, sp + 0x28) - f31);
                    b = (float)((double)a / (double)b);
                    b = (float)((double)f30 * (double)b);
                    b = (float)((double)f29 * (double)b);
                    b = (float)((double)f28 * (double)b);
                    a85_g2_ctiwz(ctx, b, sp + 0x20, &junk);
                    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, sp + 0x24));           /* Nj_Sin */
                    guest_call(ctx, PSO3_fabsf_80013FE8);                                  /* fabsf */
                    float t = g_f32(ctx, SMALL_DATA(RBOSS_SD_AMP_ABS));
                    t = (float)((double)f27 * (double)t);
                    const float f24 = (float)((double)t * ctx->fpr[1]);
                    const u32 rnd = guest_call(ctx, SDK_rand);
                    g_w32(ctx, sp + 0x1C, rnd ^ 0x80000000u);
                    j++;
                    const u32 buf = g_u32(ctx, self + RBOSS_GRID);
                    g_w32(ctx, sp + 0x18, magic);
                    const u32 half = g_u16(ctx, buf + off);
                    const u32 r4 = a85_g2_ctiwz(ctx, f24, sp + 8, &junk);
                    float v = (float)(read_f64(ctx, sp + 0x18) - f31);
                    const u32 r5 = r4 + 1;
                    v = (float)((double)f25 * (double)v);
                    v = (float)((double)f26 * (double)v);
                    const u32 r6 = a85_g2_ctiwz(ctx, v, sp + 0x10, &junk);
                    const u32 rem = r6 - (u32)port_div((s32)r6, (s32)r5) * r5;
                    g_w16(ctx, buf + off, half + rem);
                    off += 2;
                }
            }
        }
        /* pass 5: find min / max, then normalise to 0..f27 (10000) */
        {
            const s32 count = g_s32(ctx, self + RBOSS_GRID_DIM);           /* r5 */
            u32 base = g_u32(ctx, self + RBOSS_GRID);
            u32 off = 0;
            u32 mx = g_u16(ctx, base), mn = mx;                  /* r7, r9 */
            for (s32 i = 0; i < count; i++) {
                const s32 n = g_s32(ctx, self + RBOSS_GRID_DIM);
                for (s32 k = 0; k < n; k++) {
                    const u32 b = g_u32(ctx, self + RBOSS_GRID);
                    const u32 v = g_u16(ctx, b + off);
                    if ((s32)v > (s32)mx) mx = v;
                    if ((s32)v < (s32)mn) mn = v;
                    off += 2;
                }
            }
            const u32 r4x = ((mx - mn) + 1) ^ 0x80000000u;
            const double f2 = read_f64(ctx, BIAS);
            off = 0;
            for (s32 i = 0; i < g_s32(ctx, self + RBOSS_GRID_DIM); i++)
                for (s32 j = 0; j < g_s32(ctx, self + RBOSS_GRID_DIM); ) {
                    const u32 b = g_u32(ctx, self + RBOSS_GRID);
                    double junk;
                    j++;
                    g_w32(ctx, sp + 0x30, magic);
                    const u32 val = g_u16(ctx, b + off);
                    g_w32(ctx, sp + 0x2C, r4x);
                    const u32 d = (val - mn) ^ 0x80000000u;
                    g_w32(ctx, sp + 0x28, magic);
                    g_w32(ctx, sp + 0x34, d);
                    float f0 = (float)(read_f64(ctx, sp + 0x28) - f2);
                    const float f1 = (float)(read_f64(ctx, sp + 0x30) - f2);
                    set_fpr(ctx, 1, f1);
                    f0 = (float)((double)f1 / (double)f0);
                    f0 = (float)((double)f0 * (double)f27);
                    const u32 r0 = a85_g2_ctiwz(ctx, f0, sp + 0x20, &junk);
                    g_w16(ctx, b + off, r0);
                    off += 2;
                }
        }
        ctx->gpr[3] = self;
    }
out:
    for (unsigned i = 7; i > 0; i--) a85_g2_restf(ctx, 24 + i, oldf[i], oldp[i]);
    a85_g2_restf(ctx, 24, oldf[0], oldp[0]);
    for (unsigned i = 0; i < 6; i++) ctx->gpr[26 + i] = oldr[i];
    port_frame_leave(ctx, 0xD0);
}

/* DeckEdit card callback: glyph table of the digit sprites and constants. */
#define DECKEDIT_DIGIT_GLYPHS G_DECKEDIT_DIGIT_GLYPHS   /* u32[12]: glyph ids of digits 0..9 (0xD0..0xD9), then plus 0xCF and minus 0xCE */
#define DECKEDIT_F32_ZERO     (GUEST_R2 - 0x3558)   /* f32 0.0 */
#define DECKEDIT_F32_HALF     (GUEST_R2 - 0x355C)   /* f32 0.5: centring factor */
#define DECKEDIT_F32_ONE      (GUEST_R2 - 0x3554)   /* f32 1.0: scale-fit limit */

/** 802D01A4 PSO3_DeckEdit_DrawCardCallback (191 instructions). Draws a card's signed number glyphs (plus/minus sign first) scaled to fit, in the deck editor. */
void port_DeckEdit_DrawCardCallback(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4], arg = ctx->gpr[5];
    u32 sv[8];
    for (int i = 0; i < 8; i++) sv[i] = ctx->gpr[24 + i];
    const double sv30 = ctx->fpr[30], sv30b = ctx->ps1[30], sv31 = ctx->fpr[31], sv31b = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x1A0);
    port_save_fpr(ctx, sp + 0x190, 31);
    port_save_fpr(ctx, sp + 0x180, 30);
    const u32 r31 = idx * CDRAW_SLOT_STRIDE;
    ctx->gpr[31] = r31;
    set_fpr(ctx, 0, a85_g1_c(ctx, -0x3558));
    ctx->gpr[28] = self;
    ctx->gpr[3] = G_CARDRULER_HI;   /* lis -0x7fb8 */
    set_fpr(ctx, 2, a85_g1_c(ctx, -0x355C));
    const u32 card = g_u32(ctx, self + DREC_ENTRY_TABLE) + r31;
    ctx->gpr[4] = card;
    ctx->fpr[30] = ctx->fpr[0];
    set_fpr(ctx, 1, g_f32(ctx, card + CDRAW_SLOT_W));
    ctx->fpr[31] = ctx->fpr[0];
    /* step 1: the signed value (low 16 bits of arg) -> digit glyphs from the glyph table, least significant first, sign last */
    s32 r24 = (s32)(s16)arg;
    const u32 r25 = DECKEDIT_DIGIT_GLYPHS;
    ctx->gpr[25] = r25;
    set_fpr(ctx, 1, (float)(ctx->fpr[2] * ctx->fpr[1]));
    write_f32(ctx, sp + STK_CD_Y, ctx->fpr[0]);
    write_f32(ctx, sp + STK_CD_X, ctx->fpr[1]);
    u32 n = 0, off = 0;
    set_fpr(ctx, 0, g_f32(ctx, self + CDRAW_Z));
    write_f32(ctx, sp + STK_CD_Z, ctx->fpr[0]);
    s32 r30;
    do {
        u32 digit;
        if (r24 < 0) {
            const s32 r4 = -r24;
            const s32 q = r4 / 10;
            r30 = 0xB;
            r24 = -q;
            digit = (u32)(r4 - q * 10);
        } else {
            r30 = 0xA;
            digit = (u32)(r24 - (r24 / 10) * 10);
            r24 = r24 / 10;
        }
        const u32 glyph = g_u32(ctx, r25 + digit * 4);
        n++;
        g_w32(ctx, sp + STK_CD_GLYPHS + off, glyph);
        off += 4;
        guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, 0xC, glyph, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
        set_fpr(ctx, 0, g_f32(ctx, sp + STK_CD_GLYPH_W));
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_CD_GLYPH_H));
        set_fpr(ctx, 31, (float)(ctx->fpr[31] + ctx->fpr[0]));
        if (ctx->fpr[1] > ctx->fpr[30]) ctx->fpr[30] = ctx->fpr[1];
    } while (r24 != 0 && (s32)n < CDRAW_MAX_DIGITS);
    if (r30 >= 0) {
        const u32 glyph = g_u32(ctx, DECKEDIT_DIGIT_GLYPHS + ((u32)r30 << 2));
        g_w32(ctx, sp + STK_CD_GLYPHS + n * 4, glyph);
        n++;
        guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, 0xC, glyph, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
        set_fpr(ctx, 0, g_f32(ctx, sp + STK_CD_GLYPH_W));
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_CD_GLYPH_H));
        set_fpr(ctx, 31, (float)(ctx->fpr[31] + ctx->fpr[0]));
        if (ctx->fpr[1] > ctx->fpr[30]) ctx->fpr[30] = ctx->fpr[1];
    }
    /* step 2: centre on the card and shrink to fit, then draw the glyph sprites */
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_CD_X));
    set_fpr(ctx, 2, g_f32(ctx, sp + STK_CD_Y));
    set_fpr(ctx, 3, a85_g1_c(ctx, -0x3558));
    guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
    set_fpr(ctx, 0, a85_g1_c(ctx, -0x3554));
    const u32 card2 = g_u32(ctx, self + DREC_ENTRY_TABLE) + r31;
    set_fpr(ctx, 1, g_f32(ctx, card2 + CDRAW_SLOT_W));
    set_fpr(ctx, 2, g_f32(ctx, card2 + CDRAW_SLOT_H));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] / ctx->fpr[31]));
    set_fpr(ctx, 2, (float)(ctx->fpr[2] / ctx->fpr[30]));
    if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[2] < ctx->fpr[0]) {
        set_fpr(ctx, 0, a85_g1_c(ctx, -0x3554));
        if (ctx->fpr[1] > ctx->fpr[0]) ctx->fpr[1] = ctx->fpr[0];
        set_fpr(ctx, 0, a85_g1_c(ctx, -0x3554));
        if (ctx->fpr[2] > ctx->fpr[0]) ctx->fpr[2] = ctx->fpr[0];
        set_fpr(ctx, 3, a85_g1_c(ctx, -0x3554));
        guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);
    }
    ctx->fpr[1] = -ctx->fpr[31];
    set_fpr(ctx, 2, a85_g1_c(ctx, -0x355C));
    set_fpr(ctx, 0, a85_g1_c(ctx, -0x3558));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] * ctx->fpr[1]));
    write_f32(ctx, sp + STK_CD_Y, ctx->fpr[0]);
    write_f32(ctx, sp + STK_CD_X, ctx->fpr[1]);
    guest_call(ctx, PSO3_Vec4i_Zero_802212EC, sp + STK_CD_STATE);
    const u32 color = a85_g1_pack(ctx, sp, self, a85_g1_c(ctx, -0x351C));
    set_fpr(ctx, 31, a85_g1_c(ctx, -0x3558));
    ctx->gpr[25] = color;
    for (s32 i = (s32)n - 1; i >= 0; i--) {
        const u32 glyph = g_u32(ctx, sp + STK_CD_GLYPHS + (u32)i * 4);
        write_f32(ctx, sp + STK_CD_GLYPH_W, ctx->fpr[31]);
        if ((s32)glyph >= 0) {
            set_fpr(ctx, 1, a85_g1_c(ctx, -0x3554));
            g_w32(ctx, sp + 8, sp + STK_CD_STATE);
            ctx->fpr[2] = ctx->fpr[1];
            g_w32(ctx, sp + 0xC, 1);
            g_w32(ctx, sp + 0x10, 0);
            guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + STK_CD_X, color, 0xC, glyph, 1, 1, sp + STK_CD_GLYPH_W, sp + STK_CD_GLYPH_H);
        }
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_CD_X));
        set_fpr(ctx, 0, g_f32(ctx, sp + STK_CD_GLYPH_W));
        write_f32(ctx, sp + STK_CD_X, (float)(ctx->fpr[1] + ctx->fpr[0]));
    }
    guest_call(ctx, PSO3_CardDraw_EndState_802219F8, sp + STK_CD_STATE);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    a85_g1_rf(ctx, 31, sv31, sv31b);
    a85_g1_rf(ctx, 30, sv30, sv30b);
    for (int i = 0; i < 8; i++) ctx->gpr[24 + i] = sv[i];
    port_frame_leave(ctx, 0x1A0);
}

/** 802E0E30 PSO3_TCFigureDBoss_OnBattleEvent (8 instructions). Forwards to PSO3_CFigure_OnBattleEvent. */
void port_TCFigureDBoss_OnBattleEvent(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5], d = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* forward all four arguments to the base figure handler */
    guest_call(ctx, PSO3_CFigure_OnBattleEvent, a, b, c, d);
    port_frame_leave(ctx, 0x10);
}

/* TCamCard PreAttack camera path: object fields, the path table and stack points. */
enum {
    CAMPRE_KIND      = 0x1C,   /* s32 phase: 0, 1 or 2 selects the two path end points */
    CAMPRE_TARGET    = 0x20,   /* -> camera object to move (0 = none) */
    CAMPRE_CARD_A    = 0x24,   /* s16 first card id (0x29B / 0x29E select special path tables) */
    CAMPRE_CARD_B    = 0x26,   /* s16 second card id */
    CAMPRE_POINT_A   = 0x28,   /* f32[3] first card position */
    CAMPRE_POINT_B   = 0x34,   /* f32[3] second card position */
    CAMPRE_POINT_C   = 0x40,   /* f32[3] centre position (phase 2) */
    CAMPRE_PATH_STRIDE = 0x18, /* path table: two f32[3] points per entry (start, end) */
    CAMPRE_PATH_SET_STRIDE = 0x48,  /* path table: bytes per set of three phases */
    CAMPRE_PATH_SET_29B = 0x48,     /* path table: offset of the set used when a card id is 0x29B */
    CAMPRE_PATH_SET_29E = 0x90,     /* path table: offset of the set used when a card id is 0x29E */
    CAMPRE_MOVE_FRAMES = 0xA,       /* frames of the camera move */
    STK_CAMPRE_FROM  = 0x50,   /* stack: path start point */
    STK_CAMPRE_TO    = 0x44,   /* stack: path end point */
    STK_CAMPRE_DELTA = 0x20,   /* stack: end minus start */
    STK_CAMPRE_TAB_B = 0x08,   /* stack: table end point */
    STK_CAMPRE_TAB_A = 0x14,   /* stack: table start point */
    STK_CAMPRE_OUT_A = 0x38,   /* stack: rotated start point (camera move argument) */
    STK_CAMPRE_OUT_B = 0x2C,   /* stack: rotated end point */
    STK_CAMPRE_ANGLES = 0x60,  /* stack: the two yaw angle conversions (0x60, 0x68) */
};
#define CAMPRE_F32_HALF   (GUEST_R2 - 0x31D0)   /* f32 0.5: midpoint */
#define CAMPRE_F64_ANGLE  G_CAMPRE_F64_ANGLE           /* f64 10430.38: angle units (65536) per radian */
#define CAMPRE_PATH_TABLE G_CAMPRE_PATH_TABLE           /* camera path table (three sets of three start/end pairs) */

/** 802E72AC PSO3_TCamCard_PreAttack_ComputeCameraPath (182 instructions). Picks the two path end points by phase, turns their offset into yaw angles, rotates two point tables and sets the camera move target. */
void port_TCamCard_PreAttack_ComputeCameraPath(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 sv[4];
    for (int i = 0; i < 4; i++) sv[i] = ctx->gpr[28 + i];
    const u32 sp = port_frame_enter(ctx, 0x80);
    ctx->gpr[28] = self;
    ctx->gpr[3] = G_CARDRULER_HI;   /* lis -0x7fb8 */
    const u32 tab = CAMPRE_PATH_TABLE;
    ctx->gpr[31] = tab;
    /* step 1: by phase, pick the path start (sp+0x50) and end (sp+0x44): the two card positions, or for phase 2 the centre and the scaled sums */
    const s32 kind = (s32)g_u32(ctx, self + CAMPRE_KIND);
    if (kind == 1) {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_CAMPRE_FROM, self + CAMPRE_POINT_B);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_CAMPRE_TO, self + CAMPRE_POINT_A);
    } else if (kind == 0) {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_CAMPRE_FROM, self + CAMPRE_POINT_A);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_CAMPRE_TO, self + CAMPRE_POINT_B);
    } else if (kind == 2) {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_CAMPRE_FROM, self + CAMPRE_POINT_C);
        set_fpr(ctx, 1, g_f32(ctx, self + CAMPRE_POINT_A));
        set_fpr(ctx, 0, g_f32(ctx, self + CAMPRE_POINT_B));
        set_fpr(ctx, 2, a85_g1_c(ctx, -0x31D0));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        set_fpr(ctx, 0, (float)(ctx->fpr[2] * ctx->fpr[0]));
        write_f32(ctx, sp + STK_CAMPRE_TO, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, self + CAMPRE_POINT_A + 4));
        set_fpr(ctx, 0, g_f32(ctx, self + CAMPRE_POINT_B + 4));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        set_fpr(ctx, 0, (float)(ctx->fpr[2] * ctx->fpr[0]));
        write_f32(ctx, sp + STK_CAMPRE_TO + 4, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, self + CAMPRE_POINT_A + 8));
        set_fpr(ctx, 0, g_f32(ctx, self + CAMPRE_POINT_B + 8));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        set_fpr(ctx, 0, (float)(ctx->fpr[2] * ctx->fpr[0]));
        write_f32(ctx, sp + STK_CAMPRE_TO + 8, ctx->fpr[0]);
    } else {
        for (int i = 0; i < 4; i++) ctx->gpr[28 + i] = sv[i];
        ctx->gpr[3] = G_CARDRULER_HI;
        port_frame_leave(ctx, 0x80);
        return;
    }
    {
        const u32 r6 = g_u32(ctx, sp + STK_CAMPRE_TO), r5 = g_u32(ctx, sp + STK_CAMPRE_TO + 4), r0 = g_u32(ctx, sp + STK_CAMPRE_TO + 8);
        g_w32(ctx, sp + STK_CAMPRE_DELTA, r6);
        g_w32(ctx, sp + STK_CAMPRE_DELTA + 4, r5);
        g_w32(ctx, sp + STK_CAMPRE_DELTA + 8, r0);
    }
    /* step 2: turn the start->end offset into two yaw angles (atan2f in angle units); zero angles when the offset is in the open range */
    guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, sp + STK_CAMPRE_DELTA, sp + STK_CAMPRE_FROM);
    u32 r30, r29;
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_CAMPRE_DELTA));
    int inRange = guest_call(ctx, PSO3_Float_InOpenRange) != 0;
    if (inRange) {
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_CAMPRE_DELTA + 8));
        inRange = guest_call(ctx, PSO3_Float_InOpenRange) != 0;
    }
    if (inRange) {
        r30 = 0;
        r29 = 0;
    } else {
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_CAMPRE_DELTA));
        set_fpr(ctx, 2, g_f32(ctx, sp + STK_CAMPRE_DELTA + 8));
        guest_call(ctx, PSO3_atan2f_8001594C);
        ctx->gpr[3] = 0x80430000u;   /* lis -0x7fbd */
        set_fpr(ctx, 0, g_f32(ctx, sp + STK_CAMPRE_DELTA + 8));
        ctx->fpr[4] = read_f64(ctx, CAMPRE_F64_ANGLE);
        ctx->fpr[2] = -ctx->fpr[0];
        set_fpr(ctx, 3, g_f32(ctx, sp + STK_CAMPRE_DELTA));
        ctx->fpr[0] = ctx->fpr[4] * ctx->fpr[1];
        ctx->fpr[1] = -ctx->fpr[3];
        a85_g1_ctiw(ctx, 0, 0);
        a85_g1_stfd(ctx, sp + STK_CAMPRE_ANGLES, 0);
        r30 = g_u32(ctx, sp + STK_CAMPRE_ANGLES + 4);
        ctx->gpr[30] = r30;
        guest_call(ctx, PSO3_atan2f_8001594C);
        ctx->gpr[3] = 0x80430000u;
        ctx->fpr[0] = read_f64(ctx, CAMPRE_F64_ANGLE);
        ctx->fpr[0] = ctx->fpr[0] * ctx->fpr[1];
        a85_g1_ctiw(ctx, 0, 0);
        a85_g1_stfd(ctx, sp + STK_CAMPRE_ANGLES + 8, 0);
        r29 = g_u32(ctx, sp + STK_CAMPRE_ANGLES + 0xC);
    }
    ctx->gpr[30] = r30;
    ctx->gpr[29] = r29;
    /* step 3: choose the path table set from the card ids (0x29E: set 2, 0x29B: set 1, else set 0) and copy its start/end points for this phase */
    {
        const s32 a = g_s16(ctx, self + CAMPRE_CARD_A);
        const u32 idx = g_u32(ctx, self + CAMPRE_KIND);
        u32 base;
        if (a == 0x29E) {
            base = tab + CAMPRE_PATH_SET_29E;
        } else {
            const s32 b = g_s16(ctx, self + CAMPRE_CARD_B);
            ctx->gpr[3] = (u32)b;
            if (b == 0x29E) base = tab + CAMPRE_PATH_SET_29E;
            else if (a == 0x29B || b == 0x29B) base = tab + CAMPRE_PATH_SET_29B;
            else base = tab;
        }
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_CAMPRE_TAB_A, base + idx * CAMPRE_PATH_STRIDE);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_CAMPRE_TAB_B, base + (g_u32(ctx, self + CAMPRE_KIND) * CAMPRE_PATH_STRIDE + 0xC));
    }
    /* step 4: rotate the table points about the start / end point by the yaw angles */
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);
    guest_call(ctx, PSO3_Nj_Translate_80388288, sp + STK_CAMPRE_FROM);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, r30);
    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_CAMPRE_TAB_A, sp + STK_CAMPRE_OUT_A);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);
    guest_call(ctx, PSO3_Nj_Translate_80388288, sp + STK_CAMPRE_TO);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, r29);
    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_CAMPRE_TAB_B, sp + STK_CAMPRE_OUT_B);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    {
        /* step 5: start the camera move of the target object (10 frames) */
        const u32 target = g_u32(ctx, self + CAMPRE_TARGET);
        ctx->gpr[3] = target;
        if (target) guest_call(ctx, PSO3_CamCard_SetMoveTarget, target, sp + STK_CAMPRE_OUT_A, sp + STK_CAMPRE_OUT_B, 0, CAMPRE_MOVE_FRAMES);
    }
    for (int i = 0; i < 4; i++) ctx->gpr[28 + i] = sv[i];
    port_frame_leave(ctx, 0x80);
}

/* CardInfo ability scroll list: slot records (CDRAW_ layout), card ability entries and layout constants. */
enum {
    INFO_SELF_SCROLL  = 0x08,   /* self: f32 scroll position / list extent parameter */
    CARDREC_ABILITIES = 0xC7,   /* card record: first ability entry (stride 0x20, at most 3) */
    ABIL_STRIDE       = 0x20,
    ABIL_USED         = 0x01,   /* ability entry: u8, 0 ends the list */
    ABIL_KIND         = 0x11,   /* ability entry: s8 kind tested against the list filter */
    ABIL_VALUE        = 0x1F,   /* ability entry: u8 ability text id (0 = none) */
    ABIL_MAX_PER_CARD = 3,
    ABIL_TEXT_COUNT   = 0x178,  /* text ids from here use the fallback string 0xFC */
    ABIL_TEXT_FALLBACK = 0xFC,
    ABIL_TEXT_TABLE   = 0x2D,   /* text table holding the ability strings */
    STK_ABIL_RECT     = 0x08,   /* stack: scissor rect copy / string pointer */
    STK_ABIL_SCOPE    = 0x18,   /* stack: scissor scope object */
    STK_ABIL_DRAW     = 0x2C,   /* stack: draw parameters of one row */
    STK_ABIL_COLOR    = 0x40,   /* stack: row colour */
    STK_ABIL_IDS      = 0x8C,   /* stack: collected ability text ids (u32 each) */
};
#define INFO_F32_ZERO     (GUEST_R2 - 0x2FC0)   /* f32 0.0 */
#define INFO_F32_20       (GUEST_R2 - 0x2FC4)   /* f32 20.0: extra height of the list box */
#define INFO_F32_HALF     (GUEST_R2 - 0x2FBC)   /* f32 0.5: row height factor */
#define INFO_F32_28       (GUEST_R2 - 0x2FB8)   /* f32 28.0: row height */
#define INFO_F32_0_1      (GUEST_R2 - 0x2FB4)   /* f32 0.1 */
#define INFO_F32_0_9      (GUEST_R2 - 0x2FB0)   /* f32 0.9 */
#define INFO_F32_NEG28    (GUEST_R2 - 0x2FAC)   /* f32 -28.0: rows above this are off the top */
#define INFO_F32_NEG1     (GUEST_R2 - 0x2FA8)   /* f32 -1.0 */
#define INFO_F32_ONE      (GUEST_R2 - 0x2FC8)   /* f32 1.0 */
#define INFO_F32_0_83     (GUEST_R2 - 0x2FA4)   /* f32 0.83: maximum row alpha */
#define INFO_SCISSOR_RECT G_INFO_SCISSOR_RECT           /* 16-byte scissor rectangle template */
#define INFO_EMPTY_TEXT   G_INFO_EMPTY_TEXT           /* empty string used when an ability has no text */
#define INFO_F64_BIAS     G_INFO_F64_BIAS           /* f64 0x4330000080000000: signed int -> double */

/** 802F99A0 PSO3_CardInfo_DrawAbilityScrollList (231 instructions). Collects the abilities of the listed cards and draws them as a vertically scrolling list inside a scissor scope. */
void port_CardInfo_DrawAbilityScrollList(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    G4_SAVE(21)
    G4_FSAVE(27)
    const u32 sp = port_frame_enter(ctx, 0x2D0);
    u32 r3, r4, r5, r8, w0, w1, w2, w3;
    G4_R(27) = self;
    G4_R(21) = arg4;
    G4_R(31) = arg5;
    G4_R(28) = arg6;
    G4_R(30) = guest_call(ctx, PSO3_Table_GetGlobalEntry, 0);
    if (G4_R(30) == 0) { ctx->gpr[3] = 0; goto done; }
    if (G4_R(31) == 0) { ctx->gpr[3] = G4_R(30); goto done; }
    /* step 1: box height from the slot record; open the scissor scope that clips the list to the box */
    r5 = g_u32(ctx, G4_R(27) + DREC_ENTRY_TABLE) + G4_R(21) * CDRAW_SLOT_STRIDE;
    G4_LFS(1, INFO_F32_ZERO);
    G4_LFS(4, INFO_F32_20);
    r8 = INFO_SCISSOR_RECT;
    G4_LFS(0, r5 + CDRAW_SLOT_H);
    ctx->fpr[2] = ctx->fpr[1];
    G4_LFS(3, r5 + CDRAW_SLOT_W);
    G4_FADD(31, 4, 0);
    w0 = g_u32(ctx, r8);
    w1 = g_u32(ctx, r8 + 4);
    w2 = g_u32(ctx, r8 + 8);
    w3 = g_u32(ctx, r8 + 0xC);
    ctx->fpr[4] = ctx->fpr[31];
    g_w32(ctx, sp + 8, w0);
    g_w32(ctx, sp + 0xC, w1);
    g_w32(ctx, sp + 0x10, w2);
    g_w32(ctx, sp + 0x14, w3);
    guest_call(ctx, PSO3_ScissorScope_Ctor_80221718, sp + STK_ABIL_SCOPE, 1, 1, w2, w1, r8);
    /* step 2: collect up to three ability text ids per listed card (those whose kind is in the filter) */
    G4_R(24) = sp + STK_ABIL_IDS;
    G4_R(29) = 0;
    G4_R(26) = 0;
    while ((s32)g_s16(ctx, G4_R(31)) != -1) {
        r3 = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, (u32)g_s16(ctx, G4_R(31)));
        G4_R(23) = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, r3, 0xFFFFFFFFu);
        G4_R(22) = 0;
        G4_R(25) = 0;
        while (G4_R(23) != 0 && (s32)G4_R(22) < ABIL_MAX_PER_CARD) {
            G4_R(21) = G4_R(23) + (G4_R(25) + CARDREC_ABILITIES);
            if (g_u8(ctx, G4_R(21) + ABIL_USED) == 0) break;
            r3 = (u32)(s32)(s8)g_u8(ctx, G4_R(21) + ABIL_KIND);
            if (guest_call(ctx, PSO3_List_ContainsValue, r3, G4_R(28)) != 0) {
                const u32 value = g_u8(ctx, G4_R(21) + ABIL_VALUE);
                if (value != 0) {
                    g_w32(ctx, G4_R(24) + G4_R(26), value);
                    G4_R(29)++;
                    G4_R(26) += 4;
                }
            }
            G4_R(22)++;
            G4_R(25) += ABIL_STRIDE;
        }
        G4_R(31) += 2;
    }
    /* step 3: list height (count x row height) and the start offset from the scroll position */
    G4_LFS(0, INFO_F32_HALF);
    ctx->fpr[1] = read_f64(ctx, INFO_F64_BIAS);
    G4_FMUL(3, 0, 31);
    G4_LFS(2, INFO_F32_28);
    a85_g4_i2d(ctx, 0, sp + 0x240, G4_R(29));
    G4_FSUB(0, 0, 1);
    G4_LFS(1, INFO_F32_ZERO);
    a85_g4_fma(ctx, 0, 2, 0, 3, 0, 0);
    G4_FSUB(4, 0, 31);
    if (ctx->fpr[4] > ctx->fpr[1]) {
        G4_LFS(2, G4_R(27) + INFO_SELF_SCROLL);
        G4_LFS(0, INFO_F32_0_1);
        if (ctx->fpr[2] < ctx->fpr[0]) {
            ctx->fpr[0] = ctx->fpr[1];
        } else {
            G4_FSUB(1, 2, 0);
            G4_LFS(0, INFO_F32_0_9);
            G4_FDIV(0, 1, 0);
        }
        ctx->fpr[0] = -ctx->fpr[0];
        G4_FMUL(28, 0, 4);
    } else {
        ctx->fpr[28] = ctx->fpr[1];
    }
    G4_FADD(28, 28, 3);
    /* step 4: draw each visible row (between the top and bottom limits) as a text layout element with a fade near the edges */
    G4_LFS(29, INFO_F32_NEG28);
    G4_LFS(30, INFO_F32_28);
    G4_R(31) = sp + STK_ABIL_COLOR;
    G4_R(28) = 0;
    G4_R(26) = 0;
    while ((s32)G4_R(28) < (s32)G4_R(29)) {
        if ((ctx->fpr[28] > ctx->fpr[29] || ctx->fpr[28] == ctx->fpr[29])) {
            G4_FSUB(0, 31, 28);
            if (ctx->fpr[0] > ctx->fpr[29]) {
                const u32 id = g_u32(ctx, sp + STK_ABIL_IDS + G4_R(26));
                if ((s32)id < ABIL_TEXT_COUNT) r3 = guest_call(ctx, PSO3_Text_GetString_8008DBDC, ABIL_TEXT_TABLE, id);
                else r3 = guest_call(ctx, PSO3_Text_GetString_8008DBDC, ABIL_TEXT_TABLE, ABIL_TEXT_FALLBACK);
                if (r3 != 0) {
                    g_w32(ctx, sp + 8, r3);
                    guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, G4_R(30), 0x116, sp + 8);
                } else {
                    guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, G4_R(30), 0x116, INFO_EMPTY_TEXT);
                }
                G4_LFS(3, G4_R(27) + INFO_SELF_SCROLL);
                ctx->fpr[2] = read_f64(ctx, INFO_F64_BIAS);
                a85_g4_i2d(ctx, 0, sp + 0x240, G4_R(28));
                G4_FSUB(1, 0, 2);
                a85_g4_i2d(ctx, 0, sp + 0x248, G4_R(29));
                G4_FSUB(0, 0, 2);
                G4_FDIV(2, 1, 0);
                if (ctx->fpr[2] < ctx->fpr[3] || ctx->fpr[2] == ctx->fpr[3]) {
                    G4_LFS(0, INFO_F32_ONE);
                    G4_FSUB(1, 3, 2);
                    G4_FSUB(0, 0, 2);
                    G4_FDIV(27, 1, 0);
                } else {
                    G4_LFS(27, INFO_F32_NEG1);
                }
                G4_LFS(0, INFO_F32_ZERO);
                if (ctx->fpr[27] > ctx->fpr[0] || ctx->fpr[27] == ctx->fpr[0]) {
                    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
                    G4_LFS(1, INFO_F32_ZERO);
                    ctx->fpr[2] = ctx->fpr[28];
                    ctx->fpr[3] = ctx->fpr[1];
                    guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
                    guest_call(ctx, PSO3_TAeLayer_GetDrawParams_8024F300, G4_R(30), sp + STK_ABIL_DRAW);
                    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, G4_R(31), G4_R(27) + 0x14);
                    G4_LFS(0, INFO_F32_0_83);
                    if (ctx->fpr[27] > ctx->fpr[0]) ctx->fpr[27] = ctx->fpr[0];
                    G4_STFS(27, sp + 0x34);
                    guest_call(ctx, PSO3_Object_ProcessSub84_8024ED28, G4_R(30));
                    guest_call(ctx, PSO3_Nj_SetTexList_80388E20);
                    r3 = guest_call(ctx, PSO3_TCAeFrm_Get8_8024ED20, G4_R(30));
                    guest_call(ctx, PSO3_AeTimeline_DrawNode_80250564, sp + STK_ABIL_DRAW, (u32)(s32)(s16)r3);
                    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
                }
            }
        }
        G4_FADD(28, 28, 30);
        G4_R(28)++;
        G4_R(26) += 4;
    }
    /* step 5: reset the animation channels and close the scissor scope */
    guest_call(ctx, PSO3_AeAnim_ResetChannelFrames_8024EEAC, G4_R(30));
    guest_call(ctx, PSO3_ScissorScope_Dtor_802216B4, sp + STK_ABIL_SCOPE, 0xFFFFFFFFu);
done:
    G4_FREST(27)
    G4_REST(21)
    port_frame_leave(ctx, 0x2D0);
}

/* TCamCardAutoElliLink: object fields and the movement-pattern tables. */
enum {
    ELLI_MODE        = 0x1C,   /* u32 mode (4..7 from the record type and flags, or 0..3) */
    ELLI_ZERO_20     = 0x20,   /* u32, cleared */
    ELLI_ARG         = 0x24,   /* u32 constructor argument 5 */
    ELLI_MINUS_ONE   = 0x28,   /* s32, starts at -1 */
    ELLI_ZERO_2C     = 0x2C,   /* u32, cleared */
    ELLI_DELAY       = 0x30,   /* u32, cleared (0xA for type 0xE) */
    ELLI_RECORD      = 0x34,   /* 0x58-byte copy of the record argument */
    ELLI_REC_SIDE    = 0x5C,   /* inside the copy: s32 side (1 or other) */
    ELLI_PATTERN     = 0x8C,   /* -> chosen movement pattern (0x48 bytes) */
    ELLI_NO_PATTERN  = 0x90,   /* u32, 1 when no pattern applies */
    ELLI_REC_TYPE_RANDOM = 5,  /* record type: random angle by mode */
    ELLI_REC_TYPE_TABLE  = 0xD,/* record type: pattern from the table by record index */
    ELLI_REC_TYPE_PICK   = 0xE,/* record type: random pattern, never the one used last time */
    ELLI_REC_INDEX   = 0x04,   /* record: s32 pattern index (0..7) */
    ELLI_REC_FLAGS   = 0x54,   /* record: u32 flags (bit 0 and 1 choose the mode / table) */
    ELLI_REC_RANGE   = 0x38,   /* record: f32 distance (> 80.0 selects mode 5) */
    ELLI_PATTERN_SIZE = 0x48,
    ELLI_TAB_VTABLE  = 0x1608, /* table offset: vtable */
    ELLI_TAB_FIXED   = 0x1188, /* table offset: patterns for type 0xD */
    ELLI_TAB_RAND_A  = 0x1530, /* table offset: patterns for type 0xE, first set, flag 1 */
    ELLI_TAB_RAND_B  = 0x13C8, /* table offset: patterns for type 0xE, first set */
    ELLI_TAB_RAND_C  = 0x1578, /* table offset: patterns for type 0xE, repeat-avoiding set, flag 1 */
    ELLI_TAB_RAND_D  = 0x14A0, /* table offset: patterns for type 0xE, repeat-avoiding set */
    ELLI_SD_COUNT    = -0x3AC4,/* small data: s32 how many type-0xE objects were built (0..2) */
    ELLI_SD_LAST     = -0x3AC8,/* small data: last chosen pattern index */
    ELLI_SD_VTABLE   = -0x6560,/* small data: word stored at +0 */
};
#define ELLI_TABLE         G_CAMCARD_MOVER_CONFIGS           /* movement pattern tables */
#define ELLI_F32_RANGE     (GUEST_R2 - 0x2CFCu)  /* f32 80.0 */
#define ELLI_F32_1_32768   (GUEST_R2 - 0x2D00u)  /* f32 1/32768 */
#define ELLI_F32_ONE       (GUEST_R2 - 0x2CF8u)  /* f32 1.0: scale of the two-pattern set */
#define ELLI_F32_THREE     (GUEST_R2 - 0x2CF4u)  /* f32 3.0: scale of the three-pattern set */
#define ELLI_F64_BIAS      G_INT_TO_DOUBLE_BIAS_8042CFD0           /* f64 0x4330000080000000: signed int -> double */

/* TCamCardAutoElliLink fields (named in readability round 3). */
enum {
    ELLI_VTABLE = 0x18,   /* u32 vtable pointer (table + ELLI_TAB_VTABLE) */
};

/** 80307A20 PSO3_TCamCardAutoElliLink_Ctor (199 instructions). Builds the object, copies the 0x58 record, then by record type 5 / 0xD / 0xE picks a mode (+0x1C) and a table pointer (+0x8C); other types set +0x90 = 1. */
void port_TCamCardAutoElliLink_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], a5 = ctx->gpr[5], rec = ctx->gpr[6];
    u32 oldr[5];
    for (unsigned i = 0; i < 5; i++) oldr[i] = ctx->gpr[27 + i];
    const double old_f30 = ctx->fpr[30], old_ps30 = ctx->ps1[30], old_f31 = ctx->fpr[31], old_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    const u32 tab = ELLI_TABLE;
    const u32 magic = 0x43300000u;
    /* step 1: base object, vtable and the default field values, then copy the 0x58-byte record */
    ctx->gpr[29] = self; ctx->gpr[27] = a5; ctx->gpr[30] = rec; ctx->gpr[31] = tab;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);                    /* TObject_Ctor */
    g_w32(ctx, self + ELLI_VTABLE, tab + ELLI_TAB_VTABLE);
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(ELLI_SD_VTABLE)));
    g_w32(ctx, self + ELLI_MODE, 0);
    g_w32(ctx, self + ELLI_NO_PATTERN, 0);
    g_w32(ctx, self + ELLI_ARG, a5);
    g_w32(ctx, self + ELLI_ZERO_20, 0);
    g_w32(ctx, self + ELLI_MINUS_ONE, 0xFFFFFFFFu);
    g_w32(ctx, self + ELLI_ZERO_2C, 0);
    g_w32(ctx, self + ELLI_DELAY, 0);
    guest_call(ctx, PSO3_Struct58_Copy, self + ELLI_RECORD, rec);              /* Struct58_Copy */
    /* step 2: pick the mode and movement pattern from the record type (5: mode by flags and range, random angle; 0xD: table pattern; 0xE: random pattern) */
    const s32 type = g_s32(ctx, rec);
    if (type == ELLI_REC_TYPE_RANDOM) {
        const u32 flags = g_u32(ctx, rec + ELLI_REC_FLAGS);
        if (flags & 1) {
            g_w32(ctx, self + ELLI_MODE, 4);
        } else {
            set_fpr(ctx, 1, g_f32(ctx, rec + ELLI_REC_RANGE));
            if (ctx->fpr[1] > (double)g_f32(ctx, ELLI_F32_RANGE)) {
                g_w32(ctx, self + ELLI_MODE, 5);
            } else if (flags & 2) {
                g_w32(ctx, self + ELLI_MODE, g_s32(ctx, self + ELLI_REC_SIDE) == 1 ? 2 : 3);
            } else {
                g_w32(ctx, self + ELLI_MODE, g_u32(ctx, self + ELLI_REC_SIDE) != 1);
            }
        }
        const u32 kind = g_u32(ctx, self + ELLI_MODE);
        g_w32(ctx, self + ELLI_PATTERN, guest_call(ctx, PSO3_TCamCardAutoElliLink_RandomAngleForKind, self, kind));   /* RandomAngleForKind */
    } else if (type == ELLI_REC_TYPE_TABLE) {
        g_w32(ctx, self + ELLI_MODE, 6);
        s32 n = g_s32(ctx, rec + ELLI_REC_INDEX);
        if (n < 0 || n >= 8) n = 0;
        g_w32(ctx, self + ELLI_PATTERN, tab + ELLI_TAB_FIXED + (u32)n * ELLI_PATTERN_SIZE);
    } else if (type == ELLI_REC_TYPE_PICK) {
        g_w32(ctx, self + ELLI_MODE, 7);
        const double bias = read_f64(ctx, ELLI_F64_BIAS);
        if (g_s32(ctx, SMALL_DATA(ELLI_SD_COUNT)) == 0) {
            if (g_u32(ctx, rec + ELLI_REC_FLAGS) & 1) {
                const u32 rnd = guest_call(ctx, SDK_rand);
                g_w32(ctx, sp + 8, magic);
                g_w32(ctx, sp + 0xC, rnd ^ 0x80000000u);
                float f1 = g_f32(ctx, ELLI_F32_1_32768);
                float f2 = (float)(read_f64(ctx, sp + 8) - bias);
                float f0 = g_f32(ctx, ELLI_F32_ONE);
                f1 = (float)((double)f1 * (double)f2);
                set_fpr(ctx, 1, f1);
                f0 = (float)((double)f0 * (double)f1);
                double junk;
                const u32 r3 = a85_g2_ctiwz(ctx, f0, sp + 0x10, &junk);
                g_w32(ctx, self + ELLI_PATTERN, tab + ELLI_TAB_RAND_A + r3 * ELLI_PATTERN_SIZE);
            } else {
                const u32 rnd = guest_call(ctx, SDK_rand);
                g_w32(ctx, sp + 0x10, magic);
                g_w32(ctx, sp + 0x14, rnd ^ 0x80000000u);
                float f1 = g_f32(ctx, ELLI_F32_1_32768);
                float f2 = (float)(read_f64(ctx, sp + 0x10) - bias);
                float f0 = g_f32(ctx, ELLI_F32_THREE);
                f1 = (float)((double)f1 * (double)f2);
                set_fpr(ctx, 1, f1);
                f0 = (float)((double)f0 * (double)f1);
                double junk;
                const u32 r3 = a85_g2_ctiwz(ctx, f0, sp + 8, &junk);
                g_w32(ctx, self + ELLI_PATTERN, tab + ELLI_TAB_RAND_B + r3 * ELLI_PATTERN_SIZE);
            }
        } else {
            const u32 xr28 = 2u ^ 0x80000000u;
            const float f31 = g_f32(ctx, ELLI_F32_1_32768);
            u32 r3;
            ctx->gpr[27] = magic; ctx->gpr[28] = xr28;
            for (;;) {
                const u32 rnd = guest_call(ctx, SDK_rand);
                g_w32(ctx, sp + 0x10, magic);
                const u32 prev = g_u32(ctx, SMALL_DATA(ELLI_SD_LAST));
                g_w32(ctx, sp + 0x14, rnd ^ 0x80000000u);
                float f1 = (float)(read_f64(ctx, sp + 0x10) - bias);
                g_w32(ctx, sp + 0xC, xr28);
                g_w32(ctx, sp + 8, magic);
                float f0 = (float)(read_f64(ctx, sp + 8) - bias);   /* lfd f0; fsubs f0,f0,f30 (round once, after the subtract) */
                f1 = (float)((double)f31 * (double)f1);
                set_fpr(ctx, 1, f1);
                f0 = (float)((double)f0 * (double)f1);
                double junk;
                r3 = a85_g2_ctiwz(ctx, f0, sp + 0x18, &junk);
                if (r3 != prev) break;
            }
            g_w32(ctx, SMALL_DATA(ELLI_SD_LAST), r3);
            if (g_u32(ctx, rec + ELLI_REC_FLAGS) & 1) g_w32(ctx, self + ELLI_PATTERN, tab + ELLI_TAB_RAND_C + r3 * ELLI_PATTERN_SIZE);
            else g_w32(ctx, self + ELLI_PATTERN, tab + ELLI_TAB_RAND_D + r3 * ELLI_PATTERN_SIZE);
        }
        g_w32(ctx, self + ELLI_DELAY, 0xA);
        const u32 n = g_u32(ctx, SMALL_DATA(ELLI_SD_COUNT)) + 1;
        g_w32(ctx, SMALL_DATA(ELLI_SD_COUNT), n);
        if ((s32)n >= 3) g_w32(ctx, SMALL_DATA(ELLI_SD_COUNT), 0);
    } else {
        g_w32(ctx, self + ELLI_NO_PATTERN, 1);
    }
    ctx->gpr[3] = self;
    a85_g2_restf(ctx, 31, old_f31, old_ps31);
    a85_g2_restf(ctx, 30, old_f30, old_ps30);
    for (unsigned i = 0; i < 5; i++) ctx->gpr[27 + i] = oldr[i];
    port_frame_leave(ctx, 0x60);
}

/* TCameraCardMover: mover fields and the camera-path parameter object it reads ("params"). */
enum {
    MOVER_PARAMS     = 0x1C,   /* -> path parameter object */
    MOVER_INTERVAL   = 0x20,   /* f32 frames between steps */
    MOVER_GROUND     = 0x24,   /* f32 ground height, raised by the ground probe */
    MOVER_RADIUS     = 0x28,   /* f32 orbit radius */
    MOVER_YAW        = 0x2C,   /* f32 yaw in degrees */
    MOVER_BASE       = 0x30,   /* f32[3] base position of the orbit */
    MOVER_PROGRESS   = 0x3C,   /* f32 progress / angle in degrees */
    MOVER_T          = 0x40,   /* f32 blend factor between MOVER_FROM and MOVER_TO */
    MOVER_TARGET_IDX = 0x44,   /* u32 index of the camera object to drive */
    MOVER_T_MAX      = 0x84,   /* f32 maximum blend factor */
    MOVER_FRAMES     = 0x88,   /* u32 frame counter */
    MOVER_HEIGHT     = 0x8C,   /* f32 height offset added to the camera position */
    MOVER_DONE       = 0x90,   /* s32 1 = finished */
    MPARAM_ORBIT_Y   = 0x00,   /* params: f32 camera y offset stored into the orbit point */
    MPARAM_STEP      = 0x08,   /* params: f32 progress step per update (sign = direction) */
    MPARAM_SCALE     = 0x0C,   /* params: f32 radius scale */
    MPARAM_START     = 0x10,   /* params: f32 progress start */
    MPARAM_END       = 0x14,   /* params: f32 progress end */
    MPARAM_PITCH     = 0x18,   /* params: f32 pitch degrees */
    MPARAM_YAW       = 0x1C,   /* params: f32 yaw degrees */
    MPARAM_ROLL      = 0x20,   /* params: f32 roll degrees */
    MPARAM_FIXED_T   = 0x44,   /* params: u32 nonzero = blend by progress, else use MOVER_T */
    MPARAM_T_STEP    = 0x48,   /* params: f32 blend factor step per update */
    MPARAM_HEIGHT_STEP = 0x4C, /* params: f32 height offset step per update */
    MPARAM_RADIUS_STEP = 0x50, /* params: f32 radius step per update */
    MOVER_MOVE_FRAMES = 0xA,   /* frames of the camera move */
    STK_MOVER_EYE     = 0x2C,  /* stack: camera position */
    STK_MOVER_LOOK    = 0x20,  /* stack: look-at point */
    STK_MOVER_ORBIT   = 0x38,  /* stack: orbit point before the transform */
};
#define MOVER_F32_DEG_TO_ANGLE (GUEST_R2 - 0x2CE4)   /* f32 182.044: angle units (65536) per degree */
#define MOVER_F32_ZERO         (GUEST_R2 - 0x2CE0)   /* f32 0.0 */
#define MOVER_F32_ONE          (GUEST_R2 - 0x2CDC)   /* f32 1.0: minimum height above the ground */
#define MOVER_F32_PROBE_UP     (GUEST_R2 - 0x2CD8)   /* f32 50.0 */
#define MOVER_F32_PROBE_DOWN   (GUEST_R2 - 0x2CD4)   /* f32 -50.0 */
#define MOVER_F64_BIAS         G_DBL_I2F_MAGIC_C           /* f64 0x4330000080000000: signed int -> double */

/** 80308170 PSO3_TCameraCardMover_Update (259 instructions). Steps the card-camera mover: computes the target position (lerped by progress), transforms it by the mover's angles, clamps height against a ground probe, sends it to the camera and advances progress / sets the done flag. */
void port_TCameraCardMover_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const double oldf31 = ctx->fpr[31], oldp31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x80);
    ctx->gpr[31] = self;
    /* step 1: nothing to do once finished */
    if (g_s32(ctx, self + MOVER_DONE) == 1) goto done;
    {
        const double k = g_f32(ctx, MOVER_F32_DEG_TO_ANGLE);
        u32 ang = a85_g5_ctiw(ctx, 0, (float)(k * g_f32(ctx, self + MOVER_PROGRESS)), sp + 0x48);
        guest_call(ctx, PSO3_Nj_Sin_80384780, ang);
        const double s = ctx->fpr[1];
        /* step 2: orbit point from sin/cos of the progress angle, and the look-at point blended between FROM and TO */
        u32 cam = g_u32(ctx, self + MOVER_PARAMS);
        {
            const double f3 = g_f32(ctx, self + MOVER_RADIUS), f0 = g_f32(ctx, cam + MPARAM_SCALE);
            write_f32(ctx, sp + STK_MOVER_ORBIT, (float)((float)(f3 * f0) * s));
            write_f32(ctx, sp + 0x3C, g_f32(ctx, cam + MPARAM_ORBIT_Y));
        }
        ang = a85_g5_ctiw(ctx, 0, (float)(k * g_f32(ctx, self + MOVER_PROGRESS)), sp + 0x50);
        guest_call(ctx, PSO3_Nj_Cos_8038479C, ang);
        write_f32(ctx, sp + 0x40, (float)(g_f32(ctx, self + MOVER_RADIUS) * ctx->fpr[1]));
        cam = g_u32(ctx, self + MOVER_PARAMS);
        if (g_u32(ctx, cam + MPARAM_FIXED_T) == 0) {
            const double f2 = g_f32(ctx, self + MOVER_T_MAX), lim = g_f32(ctx, MOVER_F32_ZERO);
            if (f2 > lim) a85_g5_lerp(ctx, self, sp + STK_MOVER_LOOK, (float)(g_f32(ctx, self + MOVER_T) / f2));
            else guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_MOVER_LOOK, self + MOVER_FROM);
        } else {
            set_fpr(ctx, 1, (float)(g_f32(ctx, self + MOVER_PROGRESS) - g_f32(ctx, cam + MPARAM_START)));
            guest_call(ctx, PSO3_fabsf_80013FE8);
            const double f31 = ctx->fpr[1];
            ctx->fpr[31] = f31;
            cam = g_u32(ctx, self + MOVER_PARAMS);
            set_fpr(ctx, 1, (float)(g_f32(ctx, cam + MPARAM_END) - g_f32(ctx, cam + MPARAM_START)));
            guest_call(ctx, PSO3_fabsf_80013FE8);
            const double den = ctx->fpr[1];
            if (den > g_f32(ctx, MOVER_F32_ZERO)) a85_g5_lerp(ctx, self, sp + STK_MOVER_LOOK, (float)(f31 / den));
            else guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_MOVER_LOOK, self + MOVER_FROM);
        }
        /* step 3: transform the orbit point by the base position and the yaw / pitch / roll angles */
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);
        guest_call(ctx, PSO3_Nj_Translate_80388288, self + MOVER_BASE);
        set_fpr(ctx, 1, k);
        ang = a85_g5_ctiw(ctx, 0, (float)(k * g_f32(ctx, self + MOVER_YAW)), sp + 0x50);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, ang);
        cam = g_u32(ctx, self + MOVER_PARAMS);
        ang = a85_g5_ctiw(ctx, 0, (float)(k * g_f32(ctx, cam + MPARAM_YAW)), sp + 0x48);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, ang);
        cam = g_u32(ctx, self + MOVER_PARAMS);
        ang = a85_g5_ctiw(ctx, 0, (float)(k * g_f32(ctx, cam + MPARAM_ROLL)), sp + 0x58);
        guest_call(ctx, PSO3_Nj_RotateZ_80387920, 0, ang);
        cam = g_u32(ctx, self + MOVER_PARAMS);
        ang = a85_g5_ctiw(ctx, 0, (float)(k * g_f32(ctx, cam + MPARAM_PITCH)), sp + 0x60);
        guest_call(ctx, PSO3_Nj_RotateX_80387D2C, 0, ang);
        guest_call(ctx, PSO3_Nj_CalcPointCur_80387F0C, sp + STK_MOVER_ORBIT, sp + STK_MOVER_EYE);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        write_f32(ctx, sp + 0x30, (float)(g_f32(ctx, sp + 0x30) + g_f32(ctx, self + MOVER_HEIGHT)));
        /* step 4: ground probe (50 above / below the eye): never go below the ground height + 1.0 */
        const u32 copied = guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + 8, sp + STK_MOVER_EYE);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + 0x14, copied);
        write_f32(ctx, sp + 0x18, g_f32(ctx, MOVER_F32_PROBE_UP));
        write_f32(ctx, sp + 0xC, g_f32(ctx, MOVER_F32_PROBE_DOWN));
        set_fpr(ctx, 1, g_f32(ctx, MOVER_F32_PROBE_UP));
        const u32 probe = guest_call(ctx, PSO3_csnVector, sp + 0x14, sp + 8, 0xFFFFFFFFu);
        if (probe != 0) {
            const u32 pp = g_u32(ctx, probe + 4);
            const double ground = g_f32(ctx, pp + 4);
            if (ground > g_f32(ctx, self + MOVER_GROUND)) write_f32(ctx, self + MOVER_GROUND, ground);
            const double floorY = (float)(g_f32(ctx, MOVER_F32_ONE) + ground);
            const double y = (float)(g_f32(ctx, sp + 0x30) + g_f32(ctx, self + MOVER_GROUND));
            write_f32(ctx, sp + 0x30, y);
            if (y < floorY) write_f32(ctx, sp + 0x30, floorY);
        }
        {
            /* step 5: send eye and look-at to the camera object chosen by the target index */
            const u32 target = g_u32(ctx, G_CAM_OBJ_TABLE + g_u32(ctx, self + MOVER_TARGET_IDX) * 4 + 0x2C);
            if (target != 0) guest_call(ctx, PSO3_CamCard_SetMoveTarget, target, sp + STK_MOVER_EYE, sp + STK_MOVER_LOOK, 0, MOVER_MOVE_FRAMES);
        }
        /* step 6: finish when the progress passes the end in the stepping direction */
        cam = g_u32(ctx, self + MOVER_PARAMS);
        ctx->gpr[3] = cam;
        {
            const double f2 = g_f32(ctx, cam + MPARAM_STEP), lim = g_f32(ctx, MOVER_F32_ZERO);
            int finish = 0;
            if (f2 > lim) {
                set_fpr(ctx, 1, g_f32(ctx, self + MOVER_PROGRESS));
                if (ctx->fpr[1] > g_f32(ctx, cam + MPARAM_END)) finish = 1;
            }
            if (!finish && f2 < lim) {
                set_fpr(ctx, 1, g_f32(ctx, self + MOVER_PROGRESS));
                if (ctx->fpr[1] < g_f32(ctx, cam + MPARAM_END)) finish = 1;
            }
            if (finish) {
                g_w32(ctx, self + MOVER_DONE, 1);
                goto done;
            }
        }
        /* step 7: every INTERVAL frames advance the progress, blend factor, radius and height offset */
        {
            const u32 counter = g_u32(ctx, self + MOVER_FRAMES);
            g_w32(ctx, sp + 0x60, 0x43300000u);
            ctx->gpr[3] = 0x80430000u; /* lis -0x7fbd */
            g_w32(ctx, sp + 0x64, counter ^ 0x80000000u);
            const double magic = read_f64(ctx, MOVER_F64_BIAS);
            const double raw = read_f64(ctx, sp + 0x60);
            g_w32(ctx, self + MOVER_FRAMES, counter + 1);
            const double elapsed = (float)(raw - magic);
            set_fpr(ctx, 1, elapsed);
            if (!(elapsed > g_f32(ctx, self + MOVER_INTERVAL))) goto done;
        }
        cam = g_u32(ctx, self + MOVER_PARAMS);
        write_f32(ctx, self + MOVER_PROGRESS, (float)(g_f32(ctx, self + MOVER_PROGRESS) + g_f32(ctx, cam + MPARAM_STEP)));
        cam = g_u32(ctx, self + MOVER_PARAMS);
        {
            const double f1 = g_f32(ctx, self + MOVER_T), f0 = (float)(f1 + g_f32(ctx, cam + MPARAM_T_STEP));
            const double f2 = g_f32(ctx, self + MOVER_T_MAX);
            if (f0 < f2) write_f32(ctx, self + MOVER_T, f0);
            else write_f32(ctx, self + MOVER_T, f2);
        }
        cam = g_u32(ctx, self + MOVER_PARAMS);
        write_f32(ctx, self + MOVER_RADIUS, (float)(g_f32(ctx, self + MOVER_RADIUS) + g_f32(ctx, cam + MPARAM_RADIUS_STEP)));
        cam = g_u32(ctx, self + MOVER_PARAMS);
        {
            const double f1 = g_f32(ctx, self + MOVER_HEIGHT);
            set_fpr(ctx, 1, f1);
            write_f32(ctx, self + MOVER_HEIGHT, (float)(f1 + g_f32(ctx, cam + MPARAM_HEIGHT_STEP)));
        }
        ctx->gpr[3] = cam;
    }
done:
    ctx->fpr[31] = oldf31; ctx->ps1[31] = oldp31;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x80);
}
