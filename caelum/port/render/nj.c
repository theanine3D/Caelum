/* nj.c - render: 26 port(s), split out of hand_rnda.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* ---- small data (r13) and a few fixed objects ---- */
#include <stdlib.h>

#include <stdio.h>

static const u32 K_TexListHolder = G_GX_FB_TEXLIST;

static const u32 K_NjStackBase   = G_NJ_ENVMAP_MATRIX;

    /* the shadow light's position (3 floats) */
static const u32 K_MotionVec         = G_MOTION_VEC;

    /* a zero Vec3 used when no per-node table is given */
static const u32 K_MotionRotBlock    = G_MOTION_ROT_BLOCK;

    /* two Vec3 (+0 / +0xC) for TransformPointWithMotionRotInterp */
static const u32 K_MotionRotWord     = G_MOTION_ROT_WORD;

static const u32 K_Nj_Sin            = PSO3_Nj_Sin_80384780;

static const u32 K_Nj_Cos            = PSO3_Nj_Cos_8038479C;

static const u32 K_Nj_PushMatrix     = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix      = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Nj_InvertMatrix   = PSO3_Nj_InvertMatrix_8038706C;

static const u32 K_Nj_GetMatrix      = PSO3_Nj_GetMatrix_80386FE8;

static const u32 K_Nj_SetTexList     = PSO3_Nj_SetTexList_80388E20;

static const u32 K_Nj_SetSpriteTexAndColor = PSO3_Nj_SetSpriteTexAndColor_8038D904;

static const u32 K_Nj_Begin2D        = PSO3_Nj_Begin2D_8038D610;

static const u32 K_Nj_End2D          = PSO3_Nj_End2D_8038D650;

static const u32 K_Nj_DrawSpriteQuad = PSO3_Nj_DrawSpriteQuad_8038D670;

static const u32 K_Nj_LoadTexNum     = PSO3_Nj_LoadTexNum_80390FF8;

    /* (r3) -> word at r13-0x3198 */
static const u32 K_Nj_ReleaseTexture = PSO3_Nj_ReleaseTexture_803887F4;

static const u32 K_Nj_CalcPoint      = PSO3_Nj_CalcPoint_80386F90;

static const u32 K_Object_Clear18    = PSO3_Object_Clear18;

static const u32 K_Object_Set18OneB  = PSO3_Object_Set18OneB;

static const u32 K_Object_TestFloat0B = PSO3_Object_TestFloat0B;

static const u32 K_Vec3_Copy         = PSO3_Vec3_Copy_8000EF4C;

static const u32 K_Vec3_NormalizeXZ  = PSO3_Vec3_NormalizeXZ;

static const u32 K_Nj_ApplyNodeTransform = 0x8038611Cu;

    /* (node): translate / rotate / scale by the node's fields */
static const u32 K_Nj_SetNodeScaleStep = 0x80385FE0u;

      /* (r3, f1) */
static const u32 K_OperatorNew_Thunk3 = PSO3_OperatorNew_Thunk3;

       /* (obj, tree): obj+0 = node count, obj+4 = array of 0x1C-byte records */
static const u32 K_Nj_PushMatrixFrom = PSO3_Nj_PushMatrixFrom_80387E78;

static const u32 K_SceneGraph_ComputeNodeWorldPositions = PSO3_SceneGraph_ComputeNodeWorldPositions;

static const u32 K_TransformPointWithMotionRotInterp = PSO3_Nj_TransformPointWithMotionRotInterp;

static const u32 K_CalcPointAndNormalizeXZ = PSO3_Nj_CalcPointAndNormalizeXZ;

static const u32 K_TransformPointByCurrentMatrix = PSO3_Nj_TransformPointByCurrentMatrix;

/* ---- field offsets of the Ninja objects used below, and frame slots ---- */
enum {
    /* NjNode (a model tree node): a sibling chain with children */
    NJNODE_FLAGS         = 0x00,   /* u32 flags */
    NJNODE_MODEL         = 0x04,   /* -> model (0 = none) */
    NJNODE_POS           = 0x08,   /* f32[3] translation */
    NJNODE_ROT           = 0x14,   /* rotation angles (XYZ) */
    NJNODE_CHILD         = 0x2C,   /* -> first child node */
    NJNODE_SIBLING       = 0x30,   /* -> next node of the chain */
    NJNODE_FLAG_NO_MODEL = 0x08,   /* flag: the node draws / records no model */
    NJNODE_FLAG_NO_CHILD = 0x10,   /* flag: the walk does not descend into the children */
    /* NjModel */
    NJMODEL_CENTER       = 0x08,   /* f32[3] bounding sphere centre */
    NJMODEL_RADIUS       = 0x14,   /* f32 bounding sphere radius */
    /* the draw context: its model callback */
    NJDRAWCTX_MODEL_CB   = 0x0C,
    /* the 0x1C-byte point records of a node tree object (tree + 4 = array) */
    NJTREE_RECORDS       = 0x04,
    NJTREE_VTABLE        = 0x0C,
    NJTREE_COUNT_RESET   = 0x08,
    NJREC_NODE_MODEL     = 0x00,   /* the node's model pointer */
    NJREC_POINT          = 0x04,   /* f32[3] node origin in world space */
    NJREC_DIR_XZ         = 0x10,   /* f32[3] the same point normalised in XZ */
    NJREC_SIZE           = 0x1C,
    /* the motion draw object (DrawMotionWithBlendA) */
    MOTDRAW_FLAGS        = 0xB0,
    MOTDRAW_SCALE        = 0xC0,
    MOTDRAW_BLEND_MOTION = 0xE4,
    MOTDRAW_MOTION       = 0xF8,
    MOTDRAW_TREE         = 0x34,
    /* a saved Ninja state record (NjStateSave) */
    NJSAVE_CONTROL3D     = 0x00,
    NJSAVE_ATTR_AND      = 0x04,
    NJSAVE_ATTR_OR       = 0x08,
    NJSAVE_MATERIAL      = 0x0C,
    NJSAVE_DRAW_MODE     = 0x1C,
    NJSAVE_LEVEL         = 0x20,
    /* an effect object (Nj_Sin_Thunk) */
    FXOBJ_POS_X          = 0x68,
    FXOBJ_POS_Y          = 0x6C,
    FXOBJ_POS_Z          = 0x70,
    FXOBJ_COUNTDOWN      = 0x1C0,
    FXOBJ_AMPLITUDE      = 0x1C4,
    /* frame slots */
    STK_NRM_INVERSE      = 0x08,   /* nrm_walk: the inverse of the current matrix */
    STK_NRM_INVTRANS     = 0x38,   /* nrm_walk: its transpose (the normal matrix) */
    STK_NRM_SAVED_R31    = 0x6C,
    STK_SPRITE_QUAD      = 0x08,   /* DrawSpriteQuadWithTex: the 8 floats of the quad */
    STK_LOCAL_POINT      = 0x08,   /* CalcPoint_Thunk2: the transformed point */
    STK_LOCAL_POINT_Z    = 0x10,
    STK_REACH_POINT      = 0x08,   /* MaxReach: the transformed bounding centre */

    /* r13 small-data words of TransformPointByCurrentMatrix (see its comment) */
    SDA_MOTPT_DST_CURSOR  = -0x5C98,
    SDA_MOTPT_LIMIT       = -0x5C94,
    SDA_MOTPT_COUNTER     = -0x5C90,
    SDA_MOTPT_INDEX_TABLE = -0x5C8C,
    SDA_MOTPT_SRC_TABLE   = -0x5C88
};

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

       /* lfs fD, -off(r2) */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

       /* a single result / argument */
static f64 fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static f64 fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }

static f64 fmadds(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}

static f64 fmsubs(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m - b */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, true, false, &r)) r = (f64)(f32)(a * m - b);
    return r;
}

/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word (lwz at+4) */
static u32 ctiwz(CPUState* c, f64 v, u32 at) {
    union { f64 d; u64 u; } o; o.d = v;
    u64 r = o.u;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("rnda: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

static void lfs1(CPUState* ctx, u32 a) { const f64 v = (f64)g_f32(ctx, a); ctx->fpr[1] = v; ctx->ps1[1] = v; }

/* open a 0x10 frame saving r31 at +0xC; r31 = v while the callees run */
static u32 frame31(CPUState* ctx, u32 v) {
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = v;
    return s31;
}

static void leave31(CPUState* ctx, u32 s31) { ctx->gpr[31] = s31; port_frame_leave(ctx, 0x10); }

/* PSO3_Nj_LoadInvTransposeNrmMtxA / B(node) (originals: 0x800FB758 blended - Nj_Motion_NodeBlend,
 * 0x800FB870 single - the motion node transform): a tree walk like Ninja's motion draw, but each
 * drawn node also loads its normal matrix itself: GXLoadPosMtxImm(current, 0), MTXInverse +
 * MTXTranspose of it into the frame, GXLoadNrmMtxImm(that, 0), then the draw context's model
 * callback. NJ_MOTION_NODE_HOOK(node) if set; flag 8 = no model; children +0x2C, siblings +0x30. */
static void nrm_walk(CPUState* ctx, u32 node, u32 xform, u32 self) {
    const u32 f = port_frame_enter(ctx, 0x70);
    mem_write32(ctx, f + STK_NRM_SAVED_R31, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    do {
        /* per node: push the matrix, apply the node's transform, run the optional hook */
        ctx->gpr[31] = node;
        guest_call(ctx, PSO3_Nj_PushMatrix);
        guest_call(ctx, xform, node);
        const u32 hook = rd(ctx, NJ_MOTION_NODE_HOOK);
        ctx->gpr[12] = hook;
        if (hook) guest_call(ctx, hook, node);
        ctx->gpr[0] = rd(ctx, node + NJNODE_MODEL);
        /* a node with a model that is not flagged "no model": load position + normal matrices, draw it */
        if (ctx->gpr[0] && !(rd(ctx, node + NJNODE_FLAGS) & NJNODE_FLAG_NO_MODEL)) {
            guest_call(ctx, PSO3_GXLoadPosMtxImm, rd(ctx, NJ_CURRENT), 0);
            guest_call(ctx, PSO3_MTXInverse, rd(ctx, NJ_CURRENT), f + STK_NRM_INVERSE);
            guest_call(ctx, PSO3_MTXTranspose, f + STK_NRM_INVERSE, f + STK_NRM_INVTRANS);
            guest_call(ctx, PSO3_GXLoadNrmMtxImm, f + STK_NRM_INVTRANS, 0);
            const u32 dc = rd(ctx, NJ_DRAW_CONTEXT);
            ctx->gpr[12] = rd(ctx, dc + NJDRAWCTX_MODEL_CB);
            guest_call(ctx, ctx->gpr[12], rd(ctx, node + NJNODE_MODEL), dc);
        }
        /* children first (recursion through `self`), then pop and go to the next sibling */
        const u32 child = rd(ctx, node + NJNODE_CHILD);
        ctx->gpr[3] = child;
        if (child) guest_call(ctx, self, child);
        guest_call(ctx, PSO3_Nj_PopMatrix);
        node = rd(ctx, node + NJNODE_SIBLING);
    } while (node);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x70);
}

/* PSO3_Nj_SetupInvTransposeNrmMtxA / B_Thunk(tree, motion, f1 frame) (originals: 0x800FB708 with
 * Nj_Motion_SetupBlend, 0x800FB820 with Nj_Motion_Setup): the motion set up, the draw context's
 * model callback = Nj_DrawModelMeshes, Nj_DrawBegin, the walker above on the tree, Nj_DrawEnd */
static void nrm_draw(CPUState* ctx, u32 setup, u32 walk) {
    const u32 tree = ctx->gpr[3], motion = ctx->gpr[4];
    const u32 s31 = frame31(ctx, tree);
    /* set the motion up, install the model callback in the draw context, then walk the tree between begin / end */
    guest_call(ctx, setup, motion);
    ctx->gpr[4] = 0x80390000u;                                          /* lis r4, its @ha */
    ctx->gpr[3] = rd(ctx, NJ_DRAW_CONTEXT);
    ctx->gpr[0] = PSO3_Nj_DrawModelMeshes;
    mem_write32(ctx, ctx->gpr[3] + NJDRAWCTX_MODEL_CB, PSO3_Nj_DrawModelMeshes);
    guest_call(ctx, NJ_FN_DRAW_BEGIN);
    guest_call(ctx, walk, tree);
    guest_call(ctx, NJ_FN_DRAW_END);
    leave31(ctx, s31);
}

/* ---- full-screen overlays, the flipped sprite quad, the scissor from a
 * rectangle, the RGBA colour strip, the frame copy, the Ninja state record ---- */

static f32 pool(CPUState* ctx, u32 off) { return g_f32(ctx, GUEST_R2 - off); }

static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

static f32 fa(f64 a, f64 b) { return (f32)(a + b); }

/* PSO3_Nj_DrawSpriteQuadWithTex() (original: 0x80030FD0, 35 ins): the frame-copy texture drawn as a
 * 2D sprite: Nj_SetTexList(r13-0x4FD0), sprite texture 0 with colour -1, 2D on, a quad of 8 floats
 * {192, 315, 256 + 192, 19 + 315, 0, 0.926, 1, 1} at half scale 0.5, 2D off. Draws (GX FIFO). */
void port_Nj_DrawSpriteQuadWithTex(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, G_GAME_WINICON_TEXLIST));
    guest_call(ctx, K_Nj_SetSpriteTexAndColor, 0, (u32)-1);
    guest_call(ctx, K_Nj_Begin2D, 1);
    /* the quad's floats come from the constant pool (r2-0x7B48 f32 192.0 ... r2-0x7B2C f32 0.5 = the scale) */
    const f64 f7 = pl(ctx, 0x7B48), f6 = pl(ctx, 0x7B44);
    f64 f2 = pl(ctx, 0x7B40);
    const f64 f0 = pl(ctx, 0x7B30), f1a = pl(ctx, 0x7B3C);
    const f64 f5 = fadds(f2, f7);
    const f64 f3 = pl(ctx, 0x7B38);
    const f64 f4 = fadds(f1a, f6);
    f2 = pl(ctx, 0x7B34);
    stfs(ctx, sp + STK_SPRITE_QUAD, f7);
    const f64 f1 = pl(ctx, 0x7B2C);
    stfs(ctx, sp + 0xC, f6); stfs(ctx, sp + 0x10, f5); stfs(ctx, sp + 0x14, f4); stfs(ctx, sp + 0x18, f3);
    stfs(ctx, sp + 0x1C, f2); stfs(ctx, sp + 0x20, f0); stfs(ctx, sp + 0x24, f0);
    setf(ctx, 1, f1);
    guest_call(ctx, K_Nj_DrawSpriteQuad, sp + STK_SPRITE_QUAD);
    ctx->gpr[3] = guest_call(ctx, K_Nj_End2D);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Nj_SetTexListAndLoadTexNum3() (original: 0x8003263C, 15 ins): Nj_SetTexList(the frame-copy
 * texture list); Nj_LoadTexNum(0, 0, 0, 0). */
void port_Nj_SetTexListAndLoadTexNum3(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, K_Nj_SetTexList, K_TexListHolder);
    ctx->gpr[3] = guest_call(ctx, K_Nj_LoadTexNum, 0, 0, 0, 0);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_ReleaseTexture_Thunk7() (original: 0x800327D0, 13 ins): when the frame-copy texture list's
 * word +8 is set, Nj_ReleaseTexture(K_TexListHolder). Returns that call's r3 (or the holder address). */
void port_Nj_ReleaseTexture_Thunk7(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = K_TexListHolder;
    if (g_u32(ctx, g_u32(ctx, K_TexListHolder) + 8) != 0)
        ctx->gpr[3] = guest_call(ctx, K_Nj_ReleaseTexture, K_TexListHolder);
    port_frame_leave(ctx, 0x10);
}

/* =====================================================================================
 *  Ninja trig helpers, matrix
 * ===================================================================================== */

/* PSO3_Nj_Sin_Thunk(obj) (original: 0x8001FE40, 49 ins): an effect's countdown at obj +0x1C0: when
 * non-zero it is decremented; obj +0x68 = 0; obj +0x6C = obj[0x1C4] * (float)count * Nj_Sin(trunc(
 * 182.04 * (count * 0x28)))  (count = the decremented value); +0x70 = 0. */
void port_Nj_Sin_Thunk(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 cnt = g_u32(ctx, obj + FXOBJ_COUNTDOWN);
    if (cnt != 0) {
        g_w32(ctx, obj + FXOBJ_COUNTDOWN, cnt - 1);
        const u32 r0 = g_u32(ctx, obj + FXOBJ_COUNTDOWN);
        /* the int -> float conversions the recompiler does through the 0x43300000 magic double */
        g_w32(ctx, sp + 0x10, 0x43300000u);
        g_w32(ctx, sp + 0xC, r0);
        g_w32(ctx, sp + 8, 0x43300000u);
        g_w32(ctx, sp + 0x14, (r0 * 0x28u) ^ 0x80000000u);
        const f64 f2 = pl(ctx, 0x7DFC);                      /* f32 182.04: Ninja angle units per degree */
        const f64 f5 = lfs(ctx, obj + FXOBJ_AMPLITUDE);
        f64 f0 = (f64)(f32)(f64)(s32)(r0 * 0x28u);           /* fsubs(double at 0x10, 2^52+2^31) */
        stfs(ctx, obj + FXOBJ_POS_X, pl(ctx, 0x7E40));       /* pool r2-0x7E40 = f32 0.0 */
        const f64 f1u = (f64)(f32)(f64)r0;                   /* fsubs(double at 8, 2^52) */
        f0 = fmuls(f2, f0);
        const f64 f31 = fmuls(f5, f1u);
        const u32 ang = ctiwz(ctx, f0, sp + 0x18);
        guest_call(ctx, K_Nj_Sin, ang);
        const f64 r = fmuls(f31, ctx->fpr[1]);
        const f64 z = pl(ctx, 0x7E40);
        stfs(ctx, obj + FXOBJ_POS_Y, r);
        stfs(ctx, obj + FXOBJ_POS_Z, z);
        setf(ctx, 1, r);
    }
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Nj_SinCosA(a, b, ang) (original: 0x8002C304, 29 ins): rotates the (x, z) pair a[0], a[2]
 * by ang (Ninja units): b[2] = cos * a[2] - sin * a[0]... exactly: b[8] = fmsubs(cos, a.z, sin * a.x),
 * b[0] = fmadds(sin, a.z, cos * a.x) (b may alias a; both inputs are read first). */
void port_Nj_SinCosA(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], ang = ctx->gpr[5];
    port_frame_enter(ctx, 0x30);
    guest_call(ctx, K_Nj_Cos, ang);
    const f64 f31 = ctx->fpr[1];
    guest_call(ctx, K_Nj_Sin, ang);
    const f64 sn = ctx->fpr[1];
    const f64 f0 = lfs(ctx, a), f3 = lfs(ctx, a + 8);
    f64 f2 = fmuls(sn, f0);
    const f64 f0b = fmuls(f31, f0);
    f2 = fmsubs(ctx, f31, f3, f2);
    const f64 f0c = fmadds(ctx, sn, f3, f0b);
    stfs(ctx, b + 8, f2);
    stfs(ctx, b, f0c);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Nj_SinCosB(a, b, ang) (original: 0x8002C378, 29 ins): like SinCosA on the pair a[0], b[0]:
 * b[0] = fmsubs(cos, b[0], sin * a[0]), a[0] = fmadds(sin, b[0], cos * a[0]). */
void port_Nj_SinCosB(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], ang = ctx->gpr[5];
    port_frame_enter(ctx, 0x30);
    guest_call(ctx, K_Nj_Cos, ang);
    const f64 f31 = ctx->fpr[1];
    guest_call(ctx, K_Nj_Sin, ang);
    const f64 sn = ctx->fpr[1];
    const f64 f0 = lfs(ctx, a), f3 = lfs(ctx, b);
    f64 f2 = fmuls(sn, f0);
    const f64 f0b = fmuls(f31, f0);
    f2 = fmsubs(ctx, f31, f3, f2);
    const f64 f0c = fmadds(ctx, sn, f3, f0b);
    stfs(ctx, b, f2);
    stfs(ctx, a, f0c);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Nj_InvertAndGetMatrix(_, out) (original: 0x8002C440, 16 ins): Nj_PushMatrix; Nj_InvertMatrix(0)
 * (the current matrix); Nj_GetMatrix(out); Nj_PopMatrix - out = the inverse of the current matrix. */
void port_Nj_InvertAndGetMatrix(CPUState* ctx) {
    const u32 out = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_InvertMatrix, 0);
    guest_call(ctx, K_Nj_GetMatrix, out);
    ctx->gpr[3] = guest_call(ctx, K_Nj_PopMatrix);
    port_frame_leave(ctx, 0x10);
}

/* =====================================================================================
 *  Scene-graph point helpers
 * ===================================================================================== */

/* PSO3_Nj_CalcPointAndNormalizeXZ(tree, node, idx) (original: 0x8003B9AC, 45 ins; recursive): walks the
 * node chain (node +0x30 = next, +0x2C = first child, flags +0): per node Nj_PushMatrix, apply the
 * node's transform (0x8038611C), then unless flag bit 8 (0x08): the 0x1C-byte record idx of tree[+4]
 * gets: its +4 = the current matrix applied to itself (CalcPoint(0, p, p) at +4), +0x10 = a copy
 * normalised in XZ, +0 = node[4]; idx++. Unless flag bit 0x10: recurse into the child (idx = the
 * result). Nj_PopMatrix. Returns the next free record index. Recursion depth = tree depth. */
void port_Nj_CalcPointAndNormalizeXZ(CPUState* ctx) {
    const u32 tree = ctx->gpr[3];
    u32 node = ctx->gpr[4];
    u32 idx = ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    do {
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_ApplyNodeTransform, node);
        const u32 node_flags = g_u32(ctx, node + NJNODE_FLAGS);
        /* fill the next record: world point, its XZ-normalised copy, the node's model */
        if ((node_flags & NJNODE_FLAG_NO_MODEL) == 0) {
            const u32 rec = g_u32(ctx, tree + NJTREE_RECORDS) + idx * NJREC_SIZE;
            guest_call(ctx, K_Nj_CalcPoint, 0, rec + NJREC_POINT, rec + NJREC_POINT);
            guest_call(ctx, K_Vec3_Copy, rec + NJREC_DIR_XZ, rec + NJREC_POINT);
            guest_call(ctx, K_Vec3_NormalizeXZ, rec + NJREC_DIR_XZ);
            g_w32(ctx, rec + NJREC_NODE_MODEL, g_u32(ctx, node + NJNODE_MODEL));
            idx++;
        }
        /* descend into the children (idx carries through), then on to the next sibling */
        if ((node_flags & NJNODE_FLAG_NO_CHILD) == 0) idx = guest_call(ctx, K_CalcPointAndNormalizeXZ, tree, g_u32(ctx, node + NJNODE_CHILD), idx);
        guest_call(ctx, K_Nj_PopMatrix);
        node = g_u32(ctx, node + NJNODE_SIBLING);
    } while (node != 0);
    ctx->gpr[3] = idx;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Nj_PushMatrixFromAndPop(obj, node, x, f1) (original: 0x8003BC20, 33 ins): obj +0xC = 0x80436B58,
 * +8 = 0; OperatorNew_Thunk3(obj, node) builds its record array; Nj_SetNodeScaleStep(x, f1);
 * Nj_PushMatrixFrom(0x8053D340); CalcPointAndNormalizeXZ(obj, node, 0); Nj_PopMatrix. Returns obj. */
void port_Nj_PushMatrixFromAndPop(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], node = ctx->gpr[4], x = ctx->gpr[5];
    const f64 f31 = ctx->fpr[1];
    port_frame_enter(ctx, 0x20);
    g_w32(ctx, obj + NJTREE_VTABLE, G_VTABLE_TMATRIXHOLDER);
    g_w32(ctx, obj + NJTREE_COUNT_RESET, 0);
    guest_call(ctx, K_OperatorNew_Thunk3, obj, node);
    setf(ctx, 1, f31);
    guest_call(ctx, K_Nj_SetNodeScaleStep, x);
    guest_call(ctx, K_Nj_PushMatrixFrom, K_NjStackBase);
    guest_call(ctx, K_CalcPointAndNormalizeXZ, obj, node, 0);
    guest_call(ctx, K_Nj_PopMatrix);
    ctx->gpr[3] = obj;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Nj_PushMatrixFromAndPop2(obj, node) (original: 0x8003BCA4, 26 ins): obj +0xC = 0x80436B58;
 * OperatorNew_Thunk3(obj, node); Nj_PushMatrixFrom(0x8053D340); SceneGraph_ComputeNodeWorldPositions(
 * obj, node, 0); Nj_PopMatrix; obj +8 = 0. Returns obj. */
void port_Nj_PushMatrixFromAndPop2(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], node = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, obj + NJTREE_VTABLE, G_VTABLE_TMATRIXHOLDER);
    guest_call(ctx, K_OperatorNew_Thunk3, obj, node);
    guest_call(ctx, K_Nj_PushMatrixFrom, K_NjStackBase);
    guest_call(ctx, K_SceneGraph_ComputeNodeWorldPositions, obj, node, 0);
    guest_call(ctx, K_Nj_PopMatrix);
    g_w32(ctx, obj + NJTREE_COUNT_RESET, 0);
    ctx->gpr[3] = obj;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_CalcPoint_Thunk2(obj, src) (original: 0x8003D770, 25 ins): Nj_CalcPoint(0, src, &local);
 * when -local.z (frame +0x10) < pool r2-0x7958 (28.0) Object_Clear18(obj) else Object_Set18OneB(obj);
 * returns Object_TestFloat0B(obj). The comparison treats NaN as not-less. */
void port_Nj_CalcPoint_Thunk2(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], src = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_Nj_CalcPoint, 0, src, sp + STK_LOCAL_POINT);
    const f64 f1 = -lfs(ctx, sp + STK_LOCAL_POINT_Z);
    const f64 f0 = pl(ctx, 0x7958);                                     /* f32 28.0: the distance limit */
    if (f1 < f0) guest_call(ctx, K_Object_Clear18, obj);
    else guest_call(ctx, K_Object_Set18OneB, obj);
    ctx->gpr[3] = guest_call(ctx, K_Object_TestFloat0B, obj);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Nj_TransformPointByCurrentMatrix(this, node, k) (original: 0x8003E410, 60 ins; recursive): the
 * scene-graph walk of CalcPointAndNormalizeXZ driven by a per-node index table: node chain via +0x30
 * (children +0x2C, flags +0): Nj_PushMatrix, apply the node's transform, then while `k` equals the
 * entry [r13-0x5C8C][counter r13-0x5C90]: Nj_CalcPoint(0, src, dst) with src = the table r13-0x5C88 entry
 * `counter` (12 bytes) or the zero vector 0x80497810 when that table is 0, dst = the cursor r13-0x5C98;
 * cursor += 12, counter++. Then k++ and, unless flag bit 0x10, recurse into the child; PopMatrix; next
 * node while counter < r13-0x5C94. Returns k. */
void port_Nj_TransformPointByCurrentMatrix(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 node = ctx->gpr[4];
    s32 k = (s32)ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    do {
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_ApplyNodeTransform, node);
        const u32 node_flags = g_u32(ctx, node + NJNODE_FLAGS);
        /* every table entry that matches this node's index k gets its point transformed */
        for (;;) {
            const u32 idx = g_u32(ctx, SMALL_DATA(SDA_MOTPT_COUNTER));
            const u32 tbl = g_u32(ctx, SMALL_DATA(SDA_MOTPT_INDEX_TABLE));
            if (k != (s32)g_u32(ctx, tbl + (idx << 2))) break;
            const u32 src_tbl = g_u32(ctx, SMALL_DATA(SDA_MOTPT_SRC_TABLE));
            if (src_tbl == 0) {
                guest_call(ctx, K_Nj_CalcPoint, 0, K_MotionVec, g_u32(ctx, SMALL_DATA(SDA_MOTPT_DST_CURSOR)));
            } else {
                guest_call(ctx, K_Nj_CalcPoint, 0, src_tbl + idx * 0xC, g_u32(ctx, SMALL_DATA(SDA_MOTPT_DST_CURSOR)));
            }
            const u32 cur = g_u32(ctx, SMALL_DATA(SDA_MOTPT_DST_CURSOR)) + 0xC;
            const u32 cnt = g_u32(ctx, SMALL_DATA(SDA_MOTPT_COUNTER)) + 1;
            g_w32(ctx, SMALL_DATA(SDA_MOTPT_DST_CURSOR), cur);
            g_w32(ctx, SMALL_DATA(SDA_MOTPT_COUNTER), cnt);
        }
        k++;
        if ((node_flags & NJNODE_FLAG_NO_CHILD) == 0) k = (s32)guest_call(ctx, K_TransformPointByCurrentMatrix, self, g_u32(ctx, node + NJNODE_CHILD), (u32)k);
        guest_call(ctx, K_Nj_PopMatrix);
        node = g_u32(ctx, node + NJNODE_SIBLING);
    } while (node != 0 && (s32)g_u32(ctx, SMALL_DATA(SDA_MOTPT_COUNTER)) < (s32)g_u32(ctx, SMALL_DATA(SDA_MOTPT_LIMIT)));
    ctx->gpr[3] = (u32)k;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Nj_TransformPointWithMotionRotInterp_Thunk(a, b, c, d, e, f) (original: 0x8003E500, 34 ins): the
 * globals 0x80497834 / 0x80497838 = d; Vec3_Copy(0x8049781C, e); Vec3_Copy(0x80497828, f); then
 * TransformPointWithMotionRotInterp(a, b, c, 0x80497834, 0x8049781C). Returns its result. */
void port_Nj_TransformPointWithMotionRotInterp_Thunk(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5], d = ctx->gpr[6], e = ctx->gpr[7], f = ctx->gpr[8];
    port_frame_enter(ctx, 0x20);
    g_w32(ctx, K_MotionRotWord, d);
    g_w32(ctx, K_MotionRotWord + 4, d);
    guest_call(ctx, K_Vec3_Copy, K_MotionRotBlock, e);
    guest_call(ctx, K_Vec3_Copy, K_MotionRotBlock + 0xC, f);
    ctx->gpr[3] = guest_call(ctx, K_TransformPointWithMotionRotInterp, a, b, c, K_MotionRotWord, K_MotionRotBlock);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Nj_DrawMotionWithBlendA(obj) (original: 0x800A0784): as DrawSkinned, but drawn with the
 * normal-matrix walkers (the blended pair: Nj_SetupInvTransposeNrmMtxA_Thunk; the single motion:
 * Nj_SetupInvTransposeNrmMtxB_Thunk between Nj_SetMotionNodeHook(NJ_MOTION_NODE_HOOK) and (0)) */
void port_Nj_DrawMotionWithBlendA(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 s31 = frame31(ctx, obj);
    guest_call(ctx, PSO3_Nj_MotionRotAltInterpOn);
    guest_call(ctx, PSO3_Stub_Nop_EF);
    /* flag 4: the blended motion (embedded at +0xE4); else the single motion (pointer at +0xF8) */
    if (rd(ctx, obj + MOTDRAW_FLAGS) & 4) {
        lfs1(ctx, obj + MOTDRAW_SCALE);
        guest_call(ctx, PSO3_Nj_SetupInvTransposeNrmMtxA_Thunk, rd(ctx, obj + MOTDRAW_TREE), obj + MOTDRAW_BLEND_MOTION);
    } else {
        guest_call(ctx, NJ_FN_SET_MOTION_NODE_HOOK, rd(ctx, NJ_MOTION_NODE_HOOK));
        lfs1(ctx, obj + MOTDRAW_SCALE);
        guest_call(ctx, PSO3_Nj_SetupInvTransposeNrmMtxB_Thunk, rd(ctx, obj + MOTDRAW_TREE), rd(ctx, obj + MOTDRAW_MOTION));
        guest_call(ctx, NJ_FN_SET_MOTION_NODE_HOOK, 0);
    }
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    guest_call(ctx, PSO3_Stub_Nop_EG, rd(ctx, obj));
    guest_call(ctx, PSO3_Nj_MotionRotAltInterpOff);
    leave31(ctx, s31);
}

/* PSO3_Nj_GetMatrix_Thunk() (original: 0x800A0558; the motion callback of DrawWithCallback): the
 * current matrix copied to GAME_MOTION_MTX_OUT, which moves on 0x30 */
void port_Nj_GetMatrix_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Nj_GetMatrix, rd(ctx, GAME_MOTION_MTX_OUT));
    ctx->gpr[3] = rd(ctx, GAME_MOTION_MTX_OUT);
    ctx->gpr[0] = ctx->gpr[3] + 0x30;
    mem_write32(ctx, GAME_MOTION_MTX_OUT, ctx->gpr[0]);
    port_frame_leave(ctx, 0x10);
}

void port_Nj_LoadInvTransposeNrmMtxA(CPUState* ctx) { nrm_walk(ctx, ctx->gpr[3], NJ_FN_MOTION_NODE_BLEND, PSO3_Nj_LoadInvTransposeNrmMtxA); }

void port_Nj_LoadInvTransposeNrmMtxB(CPUState* ctx) { nrm_walk(ctx, ctx->gpr[3], NJ_FN_MOTION_NODE, PSO3_Nj_LoadInvTransposeNrmMtxB); }

void port_Nj_SetupInvTransposeNrmMtxA_Thunk(CPUState* ctx) { nrm_draw(ctx, NJ_FN_MOTION_SETUP_BLEND, PSO3_Nj_LoadInvTransposeNrmMtxA); }

void port_Nj_SetupInvTransposeNrmMtxB_Thunk(CPUState* ctx) { nrm_draw(ctx, NJ_FN_MOTION_SETUP, PSO3_Nj_LoadInvTransposeNrmMtxB); }

/* PSO3_Nj_SetTexListIfNotNull(list) (original: 0x80149E50) -> 0, or Nj_SetTexList(list) and 1 */
void port_Nj_SetTexListIfNotNull(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (ctx->gpr[3]) { guest_call(ctx, PSO3_Nj_SetTexList); ctx->gpr[3] = 1; }
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_NjStateSave_Dtor(rec, flags) (original: 0x80221934): a saved Ninja state put back -
 * Nj_Control3D(+0), Nj_SetConstantAttr(+4, +8), Nj_SetConstantMaterial(+0xC), NJ_STATE_ED0C = +0x1C
 * - and the record freed (SysFree) when (s16)flags > 0. Returns rec. */
void port_NjStateSave_Dtor(CPUState* ctx) {
    const u32 rec = ctx->gpr[3], fl = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = rec; ctx->gpr[31] = fl;
    if (rec) {
        /* put the saved state back */
        guest_call(ctx, PSO3_Nj_Control3D, mem_read32(ctx, rec + NJSAVE_CONTROL3D));
        guest_call(ctx, PSO3_Nj_SetConstantAttr, mem_read32(ctx, rec + NJSAVE_ATTR_AND), mem_read32(ctx, rec + NJSAVE_ATTR_OR));
        guest_call(ctx, PSO3_Nj_SetConstantMaterial, rec + NJSAVE_MATERIAL);
        ctx->gpr[3] = mem_read32(ctx, rec + NJSAVE_DRAW_MODE);
        ctx->gpr[0] = (u32)(s32)(s16)fl;
        mem_write32(ctx, NJ_STATE_ED0C, ctx->gpr[3]);
        if ((s32)(s16)fl > 0) guest_call(ctx, PSO3_SysFree, rec);
    }
    ctx->gpr[3] = rec;
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* ---- a model tree's reach, the window icon sprite ---- */

/* PSO3_NjNode_MaxReach(node, reset) (original: 0x8020CA20) -> f1: how far the tree reaches from
 * the origin - under a pushed matrix (identity first with reset): the node's translate and XYZ
 * rotation, its model's bounding sphere centre (+8) through the matrix, |that| + the radius (+0x14);
 * the largest of that (when above the pool's minimum) and the children's reaches. f31 holds the
 * running value; fmr keeps its second half as the pool constant. */
void port_NjNode_MaxReach(CPUState* ctx) {
    const u32 node = ctx->gpr[3], reset = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, f + 0x20, 31);
    const f64 s31f = ctx->fpr[31];
    u32 s[2];
    stmw(ctx, f + 0x18, 30, s);
    const f32 floor = pool(ctx, 0x441C);
    set_both(ctx, 31, floor);
    ctx->gpr[30] = node; ctx->gpr[31] = reset;
    guest_call(ctx, PSO3_Nj_PushMatrix);
    if (reset) guest_call(ctx, PSO3_Nj_UnitMatrix, 0);
    if (node) {
        guest_call(ctx, PSO3_Nj_Translate, node + NJNODE_POS);
        guest_call(ctx, PSO3_Nj_RotateXYZ, node + NJNODE_ROT, 0);
        const u32 model = mem_read32(ctx, node + NJNODE_MODEL);
        if (model) {
            /* this node's reach = |centre through the matrix| + radius */
            guest_call(ctx, PSO3_Nj_CalcPoint, 0, model + NJMODEL_CENTER, f + STK_REACH_POINT);
            guest_call(ctx, PSO3_Nj_Vec3_Length, f + STK_REACH_POINT);
            const f32 r = fa(g_f32(ctx, mem_read32(ctx, node + NJNODE_MODEL) + NJMODEL_RADIUS), ctx->fpr[1]);
            set_both(ctx, 1, r);
            if ((f64)r > (f64)floor) ctx->fpr[31] = r;                  /* fmr: ps0 only */
        }
        /* the children's reaches (each under this node's matrix): keep the largest */
        for (u32 c = mem_read32(ctx, node + NJNODE_CHILD); c; c = mem_read32(ctx, c + NJNODE_SIBLING)) {
            ctx->gpr[31] = c;
            guest_call(ctx, PSO3_NjNode_MaxReach, c, 0);
            if (ctx->fpr[1] > ctx->fpr[31]) ctx->fpr[31] = ctx->fpr[1];
        }
        ctx->gpr[31] = 0;
    }
    guest_call(ctx, PSO3_Nj_PopMatrix);
    ctx->fpr[1] = ctx->fpr[31];                                         /* fmr: ps0 only */
    ctx->ps1[31] = g_f32(ctx, f + 0x2C); ctx->fpr[31] = s31f;
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Nj_SetupConstantMaterialWith3D(save) (original: 0x802217F0; FLAGGED: really the restore half
 * of the state save above): the level (+0x20) lowered and, on reaching 0, the recorded state put back
 * (Nj_Control3D, Nj_SetConstantAttr, Nj_SetConstantMaterial, NJ_DRAW_MODE) */
void port_Nj_SetupConstantMaterialWith3D(CPUState* ctx) {
    const u32 sv = ctx->gpr[3];
    const u32 s31 = frame31(ctx, sv);
    if ((s32)rd(ctx, sv + NJSAVE_LEVEL) > 0) {
        mem_write32(ctx, sv + NJSAVE_LEVEL, rd(ctx, sv + NJSAVE_LEVEL) - 1);
        if (rd(ctx, sv + NJSAVE_LEVEL) == 0) {
            guest_call(ctx, PSO3_Nj_Control3D, rd(ctx, sv + NJSAVE_CONTROL3D));
            guest_call(ctx, PSO3_Nj_SetConstantAttr, rd(ctx, sv + NJSAVE_ATTR_AND), rd(ctx, sv + NJSAVE_ATTR_OR));
            guest_call(ctx, PSO3_Nj_SetConstantMaterial, sv + NJSAVE_MATERIAL);
            mem_write32(ctx, NJ_DRAW_MODE, rd(ctx, sv + NJSAVE_DRAW_MODE));
        }
    }
    leave31(ctx, s31);
}

/* PSO3_Nj_SetTexNumAndFlag(...) (original: 0x80186B14): render-mode bit 1 set, then Nj_SetTexNum with
 * the arguments as given */
void port_Nj_SetTexNumAndFlag(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, NJ_RENDER_MODE) | 1);
    guest_call(ctx, PSO3_Nj_SetTexNum, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6]);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_ResetTexNumAndFlag(...) (original: 0x80186AE8): Nj_ResetTexNum, then render-mode bit 1 cleared */
void port_Nj_ResetTexNumAndFlag(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Nj_ResetTexNum, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6]);
    mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, NJ_RENDER_MODE) & ~1u);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_ApplyMaterialState(save) (original: 0x800DCBD8): the recorded state put back (Nj_Control3D,
 * Nj_SetConstantAttr, Nj_SetConstantMaterial) */
void port_Nj_ApplyMaterialState(CPUState* ctx) {
    const u32 sv = ctx->gpr[3];
    const u32 s31 = frame31(ctx, sv);
    guest_call(ctx, PSO3_Nj_Control3D, rd(ctx, sv + NJSAVE_CONTROL3D));
    guest_call(ctx, PSO3_Nj_SetConstantAttr, rd(ctx, sv + NJSAVE_ATTR_AND), rd(ctx, sv + NJSAVE_ATTR_OR));
    guest_call(ctx, PSO3_Nj_SetConstantMaterial, sv + NJSAVE_MATERIAL);
    leave31(ctx, s31);
}
