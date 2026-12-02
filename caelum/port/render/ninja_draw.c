/* ninja_draw.c - Sega's Ninja library, the top of the draw path: models, objects, vertex arrays and
 * the 2D sprite quad (rendering ports; see port.h for the rules of a port, layout.h for
 * the addresses). The mesh/material code below them (DrawModelMeshes, ApplyMeshMaterial,
 * LoadMatricesToGX, ...) is still the recompiled original, reached with guest_call.
 *
 * Memory goes through the recompiler's accessors (mem_read32/mem_write32): Ninja's state can live
 * in the locked-cache scratchpad, which port.h's g_* helpers do not see. Float rules as in
 * gxquad.c: single-precision instructions are done in double and rounded once. */
#include "port.h"
#include "layout.h"

static const u32 GX_FIFO = 0xCC008000u;   /* the GX write-gather pipe */

/* Ninja object node (the tree DrawObject / DrawMotion walk): word offsets */
enum {
    NJNODE_FLAGS   = 0x00,   /* bit 8 = HIDE (no model), 0x10 = no children, ... */
    NJNODE_MODEL   = 0x04,   /* u32 -> the node's model, or 0 */
    NJNODE_POSITION = 0x08, NJNODE_ANGLES = 0x14, NJNODE_SCALE = 0x20, NJNODE_QUAT_W = 0x34,
    NJNODE_CHILD   = 0x2C,   /* u32 -> first child node, or 0 */
    NJNODE_SIBLING = 0x30    /* u32 -> next sibling node, or 0 */
};
/* the draw context (NJ_DRAW_CONTEXT points at it) */
enum { CMO_FN_ROT = 0x28 };   /* NJ_CMOTION: the rotation interpolation handler */
enum { DRAWCTX_MODEL_CB = 0x0C };   /* u32 -> the callback that draws a model */
/* the env-map vertex record {out, vertices, count} the transforms take in r3 */
enum { ENVREC_OUT = 0x00, ENVREC_VERTS = 0x04, ENVREC_COUNT = 0x08 };
/* the 2D sprite rect {x0, y0, x1, y1, u0, v0, u1, v1}: f32 offsets */
enum { RECT_X0 = 0x00, RECT_Y0 = 0x04, RECT_X1 = 0x08, RECT_Y1 = 0x0C,
       RECT_U0 = 0x10, RECT_V0 = 0x14, RECT_U1 = 0x18, RECT_V1 = 0x1C };
/* vertex-array list entry (16 bytes) */
enum { VARR_ATTR = 0x00, VARR_STRIDE = 0x01, VARR_DATA = 0x08, VARR_ENTRY_SIZE = 0x10 };
/* the env-map weighted vertex (0x1C bytes): after position + normal (6 floats) */
enum { ENVVERT_COLOR = 0x18 };   /* the colour float (in) / u32 (out) of the env-map vertex */
enum { WVERT_NORMAL = 0x0C, WVERT_WEIGHT = 0x18, WVERT_INDEX = 0x1A };
#define GX_Q_DEPTH_K   (GUEST_R2 - 0x1F98)   /* f32 -1.0: the sprite projection constant k */

static f32 f32_at(CPUState* ctx, u32 a) { union { u32 u; f32 f; } x = { mem_read32(ctx, a) }; return x.f; }
static u32 f32_bits(f32 v) { union { f32 f; u32 u; } x = { v }; return x.u; }
static f32 fmuls(f32 a, f32 b) { return (f32)((f64)a * (f64)b); }
static f32 fdivs(f32 a, f32 b) { return (f32)((f64)a / (f64)b); }

/* the original's register saves: stfd + psq_st of an FPR (a denormal half stores as 0) */
static void save_fpr(CPUState* ctx, u32 at, u32 r) {
    union { f64 d; u64 u; } d = { ctx->fpr[r] };
    mem_write32(ctx, at, (u32)(d.u >> 32));
    mem_write32(ctx, at + 4, (u32)d.u);
    for (u32 lane = 0; lane < 2; lane++) {
        u32 b = f32_bits((f32)(lane ? ctx->ps1[r] : ctx->fpr[r]));
        if ((b & 0x7F800000u) == 0 && (b & 0x007FFFFFu) != 0) b = 0;
        mem_write32(ctx, at + 8 + 4 * lane, b);
    }
}

/* PSO3_Nj_DrawSpriteQuad(rect, f1 depth) (original: 0x8038D670): a screen-space quad. rect =
 * {x0, y0, x1, y1, u0, v0, u1, v1} floats; with q = k / depth (k at r2-0x1F98) every coordinate is
 * scaled by q and the vertex z is q itself - the projection the 2D layer uses. Vertex colour = the
 * Ninja sprite colour (NJ_SPRITE_COLOUR). Corners in the order (x0,y0) (x0,y1) (x1,y1) (x1,y0). */
void port_Nj_DrawSpriteQuad(CPUState* ctx) {
    /* r3 = rect, f1 = depth; q = k / depth scales every coordinate and becomes the vertex z */
    const u32 rect = ctx->gpr[3];
    const f32 depth = (f32)ctx->fpr[1];
    const u32 f = port_frame_enter(ctx, 0x60);
    for (u32 r = 27; r <= 31; r++) save_fpr(ctx, f + 0x10 + (r - 27) * 0x10, r);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    mem_write32(ctx, f + 8, ctx->gpr[30]);
    const u32 colour = mem_read32(ctx, NJ_SPRITE_COLOUR);
    const f32 q = fdivs(g_f32(ctx, GX_Q_DEPTH_K), depth);
    const f32 x0 = fmuls(f32_at(ctx, rect + RECT_X0), q), x1 = fmuls(f32_at(ctx, rect + RECT_X1), q);
    const f32 y0 = fmuls(f32_at(ctx, rect + RECT_Y0), q), y1 = fmuls(f32_at(ctx, rect + RECT_Y1), q);
    /* emit the four vertices through the GX FIFO: x, y, z = q, colour, u, v */
    guest_call(ctx, PSO3_GXBegin, 0x80, 4, 4);          /* quads, vertex format 4, 4 vertices */
    const f32 xs[4] = {x0, x0, x1, x1}, ys[4] = {y0, y1, y1, y0};
    const u32 us[4] = {RECT_U0, RECT_U0, RECT_U1, RECT_U1}, vs[4] = {RECT_V0, RECT_V1, RECT_V1, RECT_V0};
    for (u32 i = 0; i < 4; i++) {
        mem_write32(ctx, GX_FIFO, f32_bits(xs[i]));
        mem_write32(ctx, GX_FIFO, f32_bits(ys[i]));
        mem_write32(ctx, GX_FIFO, f32_bits(q));
        mem_write32(ctx, GX_FIFO, colour);
        mem_write32(ctx, GX_FIFO, mem_read32(ctx, rect + us[i]));     /* lfs + stfs: the bits as they are */
        mem_write32(ctx, GX_FIFO, mem_read32(ctx, rect + vs[i]));
    }
    port_frame_leave(ctx, 0x60);
}

/* PSO3_Nj_DrawModel(model) (original: 0x80389BF0): load the current matrices into the GPU, begin a
 * model draw (fog off, the GX state cache reset), draw the model's meshes, end it (fog and Z mode
 * back, the after-draw hook) */
void port_Nj_DrawModel(CPUState* ctx) {
    const u32 model = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = model;                    /* or r31, r3, r3: the callees save it into their frames (2026-11-19) */
    guest_call(ctx, PSO3_Nj_LoadMatricesToGX, 0);
    guest_call(ctx, NJ_FN_DRAW_BEGIN);
    guest_call(ctx, PSO3_Nj_DrawModelMeshes, model);
    ctx->gpr[3] = guest_call(ctx, NJ_FN_DRAW_END);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_DrawObject(object) (original: 0x80389B50): draw an object tree - TransformObjectTree walks
 * it with DrawObjectNodeCB, which batches each node's model for DrawModelMeshes (the batch
 * callback); the batch is flushed, then the optional after-draw hook (NJ_AFTER_DRAW_HOOK) runs and,
 * with fog flag 2 set, the fog is switched back on */
void port_Nj_DrawObject(CPUState* ctx) {
    const u32 object = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = object;   /* or r31, r3, r3: callees save it into their frames (2026-11-20, sweep 4 card 369) */
    guest_call(ctx, NJ_FN_DRAW_BEGIN);
    guest_call(ctx, PSO3_Nj_BeginModelBatch, PSO3_Nj_DrawModelMeshes);
    guest_call(ctx, PSO3_Nj_TransformObjectTree, object, PSO3_Nj_DrawObjectNodeCB);
    guest_call(ctx, NJ_FN_FLUSH_BATCH);
    const u32 hook = mem_read32(ctx, NJ_AFTER_DRAW_HOOK);
    if (hook) { ctx->gpr[12] = hook; guest_call(ctx, hook); }   /* mtctr r12 */
    if (mem_read32(ctx, NJ_FOG_FLAGS) & 2) {
        guest_call(ctx, PSO3_Nj_FogSetEnabled1);
        guest_call(ctx, PSO3_Nj_FogApply);
    }
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_SetVertexArrays(list) (original: 0x8038AAA0): point the GPU's vertex arrays at a model's
 * data. list = 16-byte entries {u8 attribute, u8 stride, .., u32 data at +8}, ended by attribute
 * 0xFF; the attribute indexes the GX attribute table at NJ_GX_ATTR_TABLE. With an array hook set
 * (NJ_ARRAY_HOOK) each entry is first copied to the frame and handed to the hook, which may change
 * it (the game uses this to redirect arrays). */
void port_Nj_SetVertexArrays(CPUState* ctx) {
    u32 e = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + 0x1C, ctx->gpr[31]);
    mem_write32(ctx, f + 0x18, ctx->gpr[30]);
    /* 2026-11-20 (sweep 5, card 379): the original's r30 = the entry cursor and r31 = the attribute table
     * during its calls (callees save them into their frames), r12 = the hook (mtctr r12). */
    const u32 s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[31] = NJ_GX_ATTR_TABLE;
    if (mem_read32(ctx, NJ_ARRAY_HOOK)) {
        const u32 copy = f + 8;
        for (; mem_read8(ctx, e + VARR_ATTR) != 0xFF; e += VARR_ENTRY_SIZE) {
            ctx->gpr[30] = e;
            for (u32 k = 0; k < 0x10; k += 4) mem_write32(ctx, copy + k, mem_read32(ctx, e + k));
            ctx->gpr[12] = mem_read32(ctx, NJ_ARRAY_HOOK);
            guest_call(ctx, ctx->gpr[12], copy);
            guest_call(ctx, PSO3_GXSetArray, mem_read32(ctx, NJ_GX_ATTR_TABLE + 4 * mem_read8(ctx, copy + VARR_ATTR)),
                       mem_read32(ctx, copy + VARR_DATA), mem_read8(ctx, copy + VARR_STRIDE));
        }
    } else {
        for (; mem_read8(ctx, e + VARR_ATTR) != 0xFF; e += VARR_ENTRY_SIZE) {
            ctx->gpr[30] = e;
            guest_call(ctx, PSO3_GXSetArray, mem_read32(ctx, NJ_GX_ATTR_TABLE + 4 * mem_read8(ctx, e + VARR_ATTR)),
                       mem_read32(ctx, e + VARR_DATA), mem_read8(ctx, e + VARR_STRIDE));
        }
    }
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Nj_ProjectToScreen(m, v, out) (original: 0x803873A0): out[0..1] = the screen x, y of point
 * v under m (0 = the current matrix), through GXGetProjectionv / GXGetViewportv / GXProject (all
 * in the frame: projection +0x2C, viewport +0x14, x/y/z +8/+0xC/+0x10) */
void port_Nj_ProjectToScreen(CPUState* ctx) {
    const u32 m = ctx->gpr[3], v = ctx->gpr[4], out = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x60);
    /* the projection, viewport and point go to GXProject; the screen x, y come back in the frame */
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + 0x54 + (r - 29) * 4, ctx->gpr[r]);
    guest_call(ctx, PSO3_GXGetProjectionv, f + 0x2C);
    guest_call(ctx, PSO3_GXGetViewportv, f + 0x14);
    for (u32 i = 0; i < 3; i++) {                                 /* lfs: both lanes */
        const f64 x = (f64)f32_at(ctx, v + 4 * i);
        ctx->fpr[1 + i] = x; ctx->ps1[1 + i] = x;
    }
    guest_call(ctx, PSO3_GXProject, m ? m : mem_read32(ctx, NJ_CURRENT), f + 0x2C, f + 0x14, f + 8, f + 0xC, f + 0x10);
    mem_write32(ctx, out, mem_read32(ctx, f + 8));                 /* lfs/stfs: the bits as they are */
    mem_write32(ctx, out + 4, mem_read32(ctx, f + 0xC));
    const f64 y = (f64)f32_at(ctx, f + 0xC);
    ctx->fpr[0] = y; ctx->ps1[0] = y;
    port_frame_leave(ctx, 0x60);
}

/* PSO3_Nj_DrawMotionNode(node) (original: 0x8038B060): per node and its siblings - push, the
 * motion's transform for this node (unnamed 0x8038611C), the optional node hook
 * (NJ_MOTION_NODE_HOOK), the model queued with the current matrix unless HIDE (flag 8), the
 * child drawn, pop */
void port_Nj_DrawMotionNode(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    do {
        /* push, apply this node's motion transform, then hook, model, child, pop */
        guest_call(ctx, PSO3_Nj_PushMatrix);
        guest_call(ctx, NJ_FN_MOTION_NODE, node);
        const u32 hook = mem_read32(ctx, NJ_MOTION_NODE_HOOK);
        if (hook) guest_call(ctx, hook, node);
        const u32 model = mem_read32(ctx, node + NJNODE_MODEL);
        if (model && !(mem_read32(ctx, node + NJNODE_FLAGS) & 8))
            guest_call(ctx, PSO3_Nj_QueueModel, model, mem_read32(ctx, NJ_CURRENT));
        const u32 child = mem_read32(ctx, node + NJNODE_CHILD);
        if (child) guest_call(ctx, PSO3_Nj_DrawMotionNode, child);
        guest_call(ctx, PSO3_Nj_PopMatrix);
        node = mem_read32(ctx, node + NJNODE_SIBLING);
    } while (node);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_DrawMotion(object, motion) (original: 0x8038AFF0): the motion set up (unnamed
 * 0x80385FE0), the draw context's model callback (NJ_DRAW_CONTEXT -> +0xC) = DrawModelMeshes, a
 * model draw begun, a batch drawn by DrawModelMeshes, the object walked by DrawMotionNode, the
 * batch flushed, then the after-draw hook */
void port_Nj_DrawMotion(CPUState* ctx) {
    const u32 object = ctx->gpr[3], motion = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    guest_call(ctx, NJ_FN_MOTION_SETUP, motion);
    mem_write32(ctx, mem_read32(ctx, NJ_DRAW_CONTEXT) + DRAWCTX_MODEL_CB, PSO3_Nj_DrawModelMeshes);
    guest_call(ctx, NJ_FN_DRAW_BEGIN);
    guest_call(ctx, PSO3_Nj_BeginModelBatch, PSO3_Nj_DrawModelMeshes);
    guest_call(ctx, PSO3_Nj_DrawMotionNode, object);
    guest_call(ctx, NJ_FN_FLUSH_BATCH);
    const u32 hook = mem_read32(ctx, NJ_AFTER_DRAW_HOOK);
    if (hook) guest_call(ctx, hook);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_DrawMotionEnvMap(object, motion, f1 frame) (original: 0x80393F14): EnvMapBegin, the
 * object + motion walked at that frame (unnamed 0x80393FFC) with the env-map node callback,
 * EnvMapEnd. f31 is saved with stfd only (no paired-single half). */
void port_Nj_DrawMotionEnvMap(CPUState* ctx) {
    const u32 object = ctx->gpr[3], motion = ctx->gpr[4];
    const f64 frame = ctx->fpr[1];
    const u32 f = port_frame_enter(ctx, 0x20);
    union { f64 d; u64 u; } s = { ctx->fpr[31] };
    mem_write32(ctx, f + 0x18, (u32)(s.u >> 32));
    mem_write32(ctx, f + 0x1C, (u32)s.u);
    mem_write32(ctx, f + 0x14, ctx->gpr[31]);
    mem_write32(ctx, f + 0x10, ctx->gpr[30]);
    guest_call(ctx, PSO3_Nj_EnvMapBegin);
    ctx->fpr[1] = frame;                                          /* fmr f1, f31: ps0 only */
    guest_call(ctx, NJ_FN_ENVMAP_MOTION_WALK, object, motion, NJ_FN_ENVMAP_NODE_CB);
    guest_call(ctx, PSO3_Nj_EnvMapEnd);
    port_frame_leave(ctx, 0x20);
}

/* ---- the env-map vertex builder and its three transforms, the env-map
 * setters and the env-map motion draw (unnamed in Ghidra; names FLAGGED: inferred) ---- */
#include <math.h>

/* a paired-single register as the recompiler keeps it: two lanes, each a single held in an f64 */
typedef struct { f64 a, b; } ev_pair;
static f64 ev_ld(CPUState* ctx, u32 a) { return (f64)f32_at(ctx, a); }                  /* psq_l, GQR type 0 */
static ev_pair ev_ld2(CPUState* ctx, u32 a) { ev_pair p = { ev_ld(ctx, a), ev_ld(ctx, a + 4) }; return p; }
static ev_pair ev_ld1(CPUState* ctx, u32 a) { ev_pair p = { ev_ld(ctx, a), 1.0 }; return p; }   /* W = 1 */
/* ps_madds0 / ps_madds1 (c = the chosen lane of C) and ps_muls0 / ps_muls1 - the recompiler's own
 * expressions (single multiply, single add, each lane rounded to single) */
static ev_pair ev_madds(ev_pair a, f64 c, ev_pair b) {
    ev_pair r = { (f64)(f32)((f32)a.a * (f32)c + (f32)b.a), (f64)(f32)((f32)a.b * (f32)c + (f32)b.b) };
    return r;
}
static ev_pair ev_muls(ev_pair a, f64 c) {
    ev_pair r = { (f64)(f32)((f32)a.a * (f32)c), (f64)(f32)((f32)a.b * (f32)c) };
    return r;
}
static void ev_st(CPUState* ctx, u32 a, f64 v) {                                         /* psq_st, type 0 */
    u32 u = f32_bits((f32)v);
    if ((u & 0x7F800000u) == 0 && (u & 0x007FFFFFu) != 0) u = 0;                     /* a denormal stores as 0 */
    mem_write32(ctx, a, u);
}
static void ev_st2(CPUState* ctx, u32 a, ev_pair p) { ev_st(ctx, a, p.a); ev_st(ctx, a + 4, p.b); }
/* a leaf's frame: the back chain and the stfd saves of f(lo)..f(hi) from +8 - the words it leaves on the stack */
static void ev_leaf_frame(CPUState* ctx, u32 size, u32 lo, u32 hi) {
    const u32 sp = ctx->gpr[1], f = sp - size;
    mem_write32(ctx, f, sp);
    for (u32 r = lo; r <= hi; r++) {
        union { f64 d; u64 u; } v = { ctx->fpr[r] };
        mem_write32(ctx, f + 8 + (r - lo) * 8, (u32)(v.u >> 32));
        mem_write32(ctx, f + 8 + (r - lo) * 8 + 4, (u32)v.u);
    }
}
/* the column-major matrix the transforms read (pushed by Nj_PushColumnMajor): columns 0-2 and the
 * translation, each (x, y) + z with W = 1 */
typedef struct { ev_pair c0, c0z, c1, c1z, c2, c2z, t, tz; } ev_mtx;
static ev_mtx ev_matrix(CPUState* ctx, u32 m) {
    ev_mtx x = { ev_ld2(ctx, m), ev_ld1(ctx, m + 8), ev_ld2(ctx, m + 0xC), ev_ld1(ctx, m + 0x14),
                 ev_ld2(ctx, m + 0x18), ev_ld1(ctx, m + 0x20), ev_ld2(ctx, m + 0x24), ev_ld1(ctx, m + 0x2C) };
    return x;
}
/* one vertex: p = position (with the translation), n = normal, in the original's operation order */
static void ev_xform(const ev_mtx* m, const f64 v[6], ev_pair* p, ev_pair* pz, ev_pair* n, ev_pair* nz) {
    ev_pair f11 = ev_madds(m->c0, v[0], m->t), f12 = ev_madds(m->c0z, v[0], m->tz);
    ev_pair f13 = ev_muls(m->c0, v[3]), f14 = ev_muls(m->c0z, v[3]);
    f11 = ev_madds(m->c1, v[1], f11); f12 = ev_madds(m->c1z, v[1], f12);
    f13 = ev_madds(m->c1, v[4], f13); f14 = ev_madds(m->c1z, v[4], f14);
    *p = ev_madds(m->c2, v[2], f11); *pz = ev_madds(m->c2z, v[2], f12);
    *n = ev_madds(m->c2, v[5], f13); *nz = ev_madds(m->c2z, v[5], f14);
}
static bool ev_fallback(CPUState* ctx, u32 self, s32 count) {
    /* the paired-single path needs float quantisation (GQR0 = 0) and at least one vertex */
    if (ctx->gqr[0] == 0 && count > 0) return false;
    port_branch("Nj env-map transform: GQR0 not float or no vertices, original ran");
    guest_call_original(ctx, self, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
    return true;
}

/* Nj fields (named in readability round 3). */
enum {
    ENVOUT_NORMAL = 0xC,   /* vec3 (x,y stored as pair) transformed normal in 0x20-byte output vertex */
    ENVOUT_NORMAL_Z = 0x14,   /* f32 z of the transformed normal in the output vertex */
};

/* (original: 0x803925F8, paired singles) (record {+0 out, +4 vertices, +8 count}, column-major
 * matrix): each vertex {position, normal} (6 floats) to a 32-byte output vertex {position, normal,
 * 8 bytes left alone} - the position with the translation, the normal without. The original's
 * pipelined loop needs count >= 1 (0 runs 2^32 times: the original runs then). f14-f18 are saved
 * with stfd only: their second halves keep the last vertex's values. */
void port_Nj_EnvMapXformPN(CPUState* ctx) {
    const u32 rec = ctx->gpr[3], mtx = ctx->gpr[4];
    const s32 n = (s32)mem_read32(ctx, rec + ENVREC_COUNT);
    if (ev_fallback(ctx, NJ_FN_ENVMAP_XFORM_PN, n)) return;
    ev_leaf_frame(ctx, 0x40, 14, 18);
    const ev_mtx m = ev_matrix(ctx, mtx);
    u32 out = mem_read32(ctx, rec + ENVREC_OUT), src = mem_read32(ctx, rec + ENVREC_VERTS);
    ev_pair p = {0, 0}, pz = {0, 0}, nn = {0, 0}, nz = {0, 0}, f14 = {0, 0};
    for (s32 k = 0; k < n; k++, src += 0x18, out += 0x20) {
        f64 v[6];
        for (u32 i = 0; i < 6; i++) v[i] = ev_ld(ctx, src + 4 * i);
        ev_xform(&m, v, &p, &pz, &nn, &nz);
        f14 = ev_madds(m.c1z, v[4], ev_muls(m.c0z, v[3]));
        ev_st2(ctx, out, p); ev_st(ctx, out + 8, pz.a);
        ev_st2(ctx, out + ENVOUT_NORMAL, nn); ev_st(ctx, out + ENVOUT_NORMAL_Z, nz.a);
    }
    ctx->ps1[14] = f14.b; ctx->ps1[15] = p.b; ctx->ps1[16] = pz.b; ctx->ps1[17] = nn.b; ctx->ps1[18] = nz.b;
}

/* (original: 0x80392378, paired singles) (record {+0 out base, +4 vertices, +8 count}, column-major
 * matrix, accumulate): weighted vertices, 0x1C bytes each - position, normal, an s16 weight / 256
 * (GQR1 set to 0x08070807 for it, as the original leaves it) and a u16 output index. The output
 * vertex at base + index * 32 = weight x the transformed vertex, or += it with `accumulate`.
 * Second halves of f14-f23 as the original leaves them. */
void port_Nj_EnvMapXformWeighted(CPUState* ctx) {
    const u32 rec = ctx->gpr[3], mtx = ctx->gpr[4], acc = ctx->gpr[5];
    const s32 n = (s32)mem_read32(ctx, rec + ENVREC_COUNT);
    if (ev_fallback(ctx, NJ_FN_ENVMAP_XFORM_WEIGHTED, n)) return;
    ctx->gpr[0] = 0x08070807u;
    ctx->gqr[1] = 0x08070807u;
    ev_leaf_frame(ctx, 0x80, 14, 23);
    const ev_mtx m = ev_matrix(ctx, mtx);
    const u32 base = mem_read32(ctx, rec + ENVREC_OUT);
    u32 src = mem_read32(ctx, rec + ENVREC_VERTS);
    ev_pair p = {0, 0}, pz = {0, 0}, nn = {0, 0}, nz = {0, 0}, f20 = {0, 0}, f22 = {0, 0};
    for (s32 k = 0; k < n; k++, src += 0x1C) {
        f64 v[6];
        for (u32 i = 0; i < 6; i++) v[i] = ev_ld(ctx, src + 4 * i);
        const f64 w = (f64)(f32)ldexp((f64)(s16)mem_read16(ctx, src + WVERT_WEIGHT), -8);
        const u32 out = base + ((u32)mem_read16(ctx, src + WVERT_INDEX) << 5);
        ev_pair a, az, b, bz;
        ev_xform(&m, v, &a, &az, &b, &bz);
        if (!acc) {
            p = ev_muls(a, w); pz = ev_muls(az, w); nn = ev_muls(b, w); nz = ev_muls(bz, w);
        } else {
            f20 = ev_ld2(ctx, out); const ev_pair f21 = ev_ld1(ctx, out + 8);
            f22 = ev_ld2(ctx, out + ENVOUT_NORMAL); const ev_pair f23 = ev_ld1(ctx, out + ENVOUT_NORMAL_Z);
            p = ev_madds(a, w, f20); pz = ev_madds(az, w, f21); nn = ev_madds(b, w, f22); nz = ev_madds(bz, w, f23);
        }
        ev_st2(ctx, out, p); ev_st(ctx, out + 8, pz.a);
        ev_st2(ctx, out + ENVOUT_NORMAL, nn); ev_st(ctx, out + ENVOUT_NORMAL_Z, nz.a);
        /* f14 here ends as the normal's z pair (unlike 0x803925F8, it takes the last term too) */
        ctx->ps1[14] = bz.b;
    }
    ctx->ps1[15] = p.b; ctx->ps1[16] = pz.b; ctx->ps1[17] = nn.b; ctx->ps1[18] = nz.b;
    ctx->ps1[19] = 1.0;
    if (acc) { ctx->ps1[20] = f20.b; ctx->ps1[21] = 1.0; ctx->ps1[22] = f22.b; ctx->ps1[23] = 1.0; }
}

/* (original: 0x80392718) (record {+0 out, +4 vertices, +8 count}): each 0x1C-byte vertex {position,
 * normal, f32 colour} through the current matrix (Nj_CalcPointCur / Nj_CalcVectorCur) into a 32-byte
 * output vertex, its +0x18 = the colour float converted to u32 (__cvt_fp2unsigned) */
void port_Nj_EnvMapXformCalc(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[3];
    for (u32 r = 29; r <= 31; r++) { mem_write32(ctx, f + 0x14 + (r - 29) * 4, ctx->gpr[r]); s[r - 29] = ctx->gpr[r]; }
    s32 n = (s32)mem_read32(ctx, rec + ENVREC_COUNT);
    u32 src = mem_read32(ctx, rec + ENVREC_VERTS), dst = mem_read32(ctx, rec + ENVREC_OUT);
    ctx->gpr[29] = dst; ctx->gpr[30] = src;
    for (;;) {
        const s32 left = n--;
        ctx->gpr[31] = (u32)n;
        if (left <= 0) break;
        guest_call(ctx, PSO3_Nj_CalcPointCur, src, dst);
        guest_call(ctx, PSO3_Nj_CalcVectorCur, src + WVERT_NORMAL, dst + WVERT_NORMAL);
        const f64 c = ev_ld(ctx, src + ENVVERT_COLOR);
        ctx->fpr[1] = c; ctx->ps1[1] = c;
        src += 0x1C; ctx->gpr[30] = src;
        mem_write32(ctx, dst + ENVVERT_COLOR, guest_call(ctx, PSO3_cvt_fp2unsigned));
        dst += 0x20; ctx->gpr[29] = dst;
    }
    for (u32 r = 29; r <= 31; r++) ctx->gpr[r] = s[r - 29];
    port_frame_leave(ctx, 0x20);
}

/* NJ_FN_ENVMAP_VERTICES (original: 0x80393650) (vertex chunk data, buffer) -> the number of vertices:
 * the current matrix pushed in column-major order (Nj_PushColumnMajor), then each chunk (a word:
 * type in the low byte, flags in the next, size in words in the high half; then {count, first
 * index}) up to type 0xFF: 0x29 = plain vertices, 0x2C = weighted (non-zero flags, bit 0x80
 * ignored = added to what is there), 0x2A = through Nj_CalcPoint, 0x23 = a shape (unnamed 0x80394108, under the
 * matrix below: popped, NJ_ENVMAP_E0 = 1, pushed again); each gets {buffer + index * 32, the data,
 * count} and the current matrix. The pushed matrix is popped at the end. */
void port_Nj_EnvMapVertices(CPUState* ctx) {
    const u32 buf = ctx->gpr[4];
    u32 p = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[4];
    for (u32 r = 28; r <= 31; r++) { mem_write32(ctx, f + 0x20 + (r - 28) * 4, ctx->gpr[r]); s[r - 28] = ctx->gpr[r]; }
    u32 total = 0;
    ctx->gpr[29] = p; ctx->gpr[30] = buf; ctx->gpr[31] = 0;
    guest_call(ctx, NJ_FN_PUSH_COLUMN_MAJOR);
    for (;;) {
        const u32 head = mem_read32(ctx, p);
        if ((head & 0xFF) == 0xFF) break;
        const u32 words = head >> 16, w1 = mem_read32(ctx, p + 4);
        p += 8;
        ctx->gpr[28] = words; ctx->gpr[29] = p;
        const u32 count = w1 >> 16;
        mem_write32(ctx, f + 0x10, count);
        mem_write32(ctx, f + 0xC, p);
        mem_write32(ctx, f + 8, buf + ((w1 & 0xFFFF) << 5));
        total += count;
        ctx->gpr[31] = total;
        switch (head & 0xFF) {
        case 0x29: guest_call(ctx, NJ_FN_ENVMAP_XFORM_PN, f + 8, mem_read32(ctx, NJ_CURRENT)); break;
        case 0x2C: guest_call(ctx, NJ_FN_ENVMAP_XFORM_WEIGHTED, f + 8, mem_read32(ctx, NJ_CURRENT),
                              ((head & 0xFFFF & ~0x8000u) >> 8) & 0xFF); break;
        case 0x2A: guest_call(ctx, NJ_FN_ENVMAP_XFORM_CALC, f + 8, mem_read32(ctx, NJ_CURRENT)); break;
        case 0x23:
            guest_call(ctx, PSO3_Nj_PopMatrix);
            mem_write32(ctx, NJ_ENVMAP_E0, 1);
            guest_call(ctx, NJ_FN_ENVMAP_SHAPE, f + 8, mem_read32(ctx, NJ_CURRENT));
            guest_call(ctx, PSO3_Nj_PushMatrix);
            break;
        default: break;
        }
        p += (words - 1) * 4;
        ctx->gpr[29] = p;
    }
    guest_call(ctx, PSO3_Nj_PopMatrix);
    ctx->gpr[3] = total;
    for (u32 r = 28; r <= 31; r++) ctx->gpr[r] = s[r - 28];
    port_frame_leave(ctx, 0x30);
}

/* the env-map setters: (originals: 0x80392A10, 0x80392A1C) (n) - NJ_ENVMAP_STAGES / NJ_ENVMAP_TEXGENS
 * = n & 0xFF; (0x803931A4) NJ_ENVMAP_STRIP_HOOK; (0x80393D4C) (buffer, size) - the vertex buffer,
 * NJ_ENVMAP_SKIP = 0; (0x80393D60) / (0x80393D68) NJ_ENVMAP_SKIP = n / 0; (0x80393D74) its bits
 * 0x600 cleared; (0x80393D84) NJ_ENVMAP_END_HOOK */
void port_Nj_EnvMapSetStages(CPUState* ctx) { ctx->gpr[0] = ctx->gpr[3] & 0xFF; mem_write8(ctx, NJ_ENVMAP_STAGES, (u8)ctx->gpr[0]); }
void port_Nj_EnvMapSetTexGens(CPUState* ctx) { ctx->gpr[0] = ctx->gpr[3] & 0xFF; mem_write8(ctx, NJ_ENVMAP_TEXGENS, (u8)ctx->gpr[0]); }
void port_Nj_EnvMapSetStripHook(CPUState* ctx) { mem_write32(ctx, NJ_ENVMAP_STRIP_HOOK, ctx->gpr[3]); }
void port_Nj_EnvMapSetBuffer(CPUState* ctx) {
    mem_write32(ctx, NJ_ENVMAP_BUFFER, ctx->gpr[3]);
    mem_write32(ctx, NJ_ENVMAP_BUFFER_SIZE, ctx->gpr[4]);
    ctx->gpr[0] = 0;
    mem_write32(ctx, NJ_ENVMAP_SKIP, 0);
}
void port_Nj_EnvMapSetSkip(CPUState* ctx) { mem_write32(ctx, NJ_ENVMAP_SKIP, ctx->gpr[3]); }
void port_Nj_EnvMapClearSkip(CPUState* ctx) { ctx->gpr[0] = 0; mem_write32(ctx, NJ_ENVMAP_SKIP, 0); }
void port_Nj_EnvMapClearSkip600(CPUState* ctx) {
    ctx->gpr[0] = mem_read32(ctx, NJ_ENVMAP_SKIP) & ~0x600u;
    mem_write32(ctx, NJ_ENVMAP_SKIP, ctx->gpr[0]);
}
void port_Nj_EnvMapSetEndHook(CPUState* ctx) { mem_write32(ctx, NJ_ENVMAP_END_HOOK, ctx->gpr[3]); }

/* (original: 0x80393AA4) (model): EnvMapBegin, the env-map node callback on the model, EnvMapEnd */
void port_Nj_DrawModelEnvMap(CPUState* ctx) {
    const u32 model = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = model;
    guest_call(ctx, PSO3_Nj_EnvMapBegin);
    guest_call(ctx, PSO3_CHNK_MemoryAssert, model);
    guest_call(ctx, PSO3_Nj_EnvMapEnd);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x80393E1C) (node) - an object tree drawn with a blended motion: per sibling, push, the
 * node's blended motion transform (Nj_Motion_NodeBlend), the hook NJ_ENVMAP_MOTION_HOOK(node) if
 * set, the node's model (+4, unless flag 8) by the draw context's model callback, the children
 * (+0x2C), pop */
void port_Nj_EnvMapMotionTree(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    do {
        ctx->gpr[31] = node;
        guest_call(ctx, PSO3_Nj_PushMatrix);
        guest_call(ctx, NJ_FN_MOTION_NODE_BLEND, node);
        const u32 hook = mem_read32(ctx, NJ_ENVMAP_MOTION_HOOK);
        ctx->gpr[12] = hook;
        if (hook) guest_call(ctx, hook, node);
        const u32 model = mem_read32(ctx, node + NJNODE_MODEL);
        ctx->gpr[3] = model;
        if (model && !(mem_read32(ctx, node + NJNODE_FLAGS) & 8)) {
            const u32 dc = mem_read32(ctx, NJ_DRAW_CONTEXT);
            ctx->gpr[12] = mem_read32(ctx, dc + DRAWCTX_MODEL_CB);
            guest_call(ctx, ctx->gpr[12], model, dc);
        }
        const u32 child = mem_read32(ctx, node + NJNODE_CHILD);
        ctx->gpr[3] = child;
        if (child) guest_call(ctx, NJ_FN_ENVMAP_MOTION_TREE, child);
        guest_call(ctx, PSO3_Nj_PopMatrix);
        node = mem_read32(ctx, node + NJNODE_SIBLING);
    } while (node);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* the alternative rotation interpolation, when NJ_MOTION_ALT_INTERP is set: NJ_CMOTION +0x28 =
 * NJ_CMOTION_ROT_FNS[3] */
static void ev_alt_interp(CPUState* ctx) {
    ctx->gpr[0] = mem_read32(ctx, NJ_CMOTION_ROT_FNS + 3 * 4);
    ctx->gpr[3] = mem_read32(ctx, NJ_CMOTION);
    mem_write32(ctx, ctx->gpr[3] + CMO_FN_ROT, ctx->gpr[0]);
}

/* (original: 0x80393D8C) (object, motion pair, node callback, f1 frame): the two motions set up
 * for blending (Nj_Motion_SetupBlend), with the alternative interpolation in both camera-motion
 * contexts (Nj_CMotion_Select 1 and 0) when NJ_MOTION_ALT_INTERP; the callback as the draw
 * context's model callback; the tree drawn (0x80393E1C) */
void port_Nj_EnvMapMotionBlend(CPUState* ctx) {
    const u32 object = ctx->gpr[3], motion = ctx->gpr[4], cb = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[3];
    for (u32 r = 29; r <= 31; r++) { mem_write32(ctx, f + 0x14 + (r - 29) * 4, ctx->gpr[r]); s[r - 29] = ctx->gpr[r]; }
    ctx->gpr[29] = object; ctx->gpr[30] = cb;
    guest_call(ctx, NJ_FN_MOTION_SETUP_BLEND, motion);
    if (mem_read32(ctx, NJ_MOTION_ALT_INTERP)) {
        guest_call(ctx, NJ_FN_CMOTION_SELECT, 1);
        ctx->gpr[31] = NJ_CMOTION_ROT_FNS;
        ev_alt_interp(ctx);
        guest_call(ctx, NJ_FN_CMOTION_SELECT, 0);
        ev_alt_interp(ctx);
    }
    mem_write32(ctx, mem_read32(ctx, NJ_DRAW_CONTEXT) + DRAWCTX_MODEL_CB, cb);
    guest_call(ctx, NJ_FN_ENVMAP_MOTION_TREE, object);
    for (u32 r = 29; r <= 31; r++) ctx->gpr[r] = s[r - 29];
    port_frame_leave(ctx, 0x20);
}

/* NJ_FN_ENVMAP_MOTION_WALK (original: 0x80393FFC) (object, motion, node callback, f1 frame): the
 * motion set up (Nj_Motion_Setup), the callback as the draw context's model callback, the
 * alternative interpolation if NJ_MOTION_ALT_INTERP, the tree drawn (unnamed 0x80394068) */
void port_Nj_EnvMapMotionWalk(CPUState* ctx) {
    const u32 object = ctx->gpr[3], motion = ctx->gpr[4], cb = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]); mem_write32(ctx, f + 8, ctx->gpr[30]);
    const u32 s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[30] = object; ctx->gpr[31] = cb;
    guest_call(ctx, NJ_FN_MOTION_SETUP, motion);
    ctx->gpr[3] = mem_read32(ctx, NJ_DRAW_CONTEXT);
    mem_write32(ctx, ctx->gpr[3] + DRAWCTX_MODEL_CB, cb);
    ctx->gpr[0] = mem_read32(ctx, NJ_MOTION_ALT_INTERP);
    if (ctx->gpr[0]) { ctx->gpr[3] = NJ_CMOTION_ROT_FNS; ev_alt_interp(ctx); }
    guest_call(ctx, NJ_FN_ENVMAP_OBJECT_TREE, object);
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* (originals: 0x80393EB4 (object, motion pair, f1 frame) -> 0x80393D8C; 0x80393F74 (a, b, c, f1)
 * -> unnamed 0x803941AC): EnvMapBegin, the walk with the env-map node callback, EnvMapEnd. f31 (the
 * frame) is saved with stfd only. */
static void ev_draw_with(CPUState* ctx, u32 walk, u32 nargs) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    const f64 frame = ctx->fpr[1];
    const u32 f = port_frame_enter(ctx, 0x20);
    union { f64 d; u64 u; } sv = { ctx->fpr[31] };
    mem_write32(ctx, f + 0x18, (u32)(sv.u >> 32)); mem_write32(ctx, f + 0x1C, (u32)sv.u);
    const f64 s_f31 = ctx->fpr[31];
    u32 s[3];
    const u32 lo = nargs == 2 ? 30 : 29;
    for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, f + 0x10 - (nargs == 2 ? 0 : 4) + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; }
    if (nargs == 2) { ctx->gpr[30] = a; ctx->gpr[31] = b; }
    else { ctx->gpr[29] = a; ctx->gpr[30] = b; ctx->gpr[31] = c; }
    ctx->fpr[31] = frame;                                               /* fmr: ps0 only */
    guest_call(ctx, PSO3_Nj_EnvMapBegin);
    ctx->fpr[1] = frame;
    if (nargs == 2) guest_call(ctx, walk, a, b, NJ_FN_ENVMAP_NODE_CB);
    else guest_call(ctx, walk, a, b, c, NJ_FN_ENVMAP_NODE_CB);
    guest_call(ctx, PSO3_Nj_EnvMapEnd);
    ctx->fpr[31] = s_f31;
    for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo];
    port_frame_leave(ctx, 0x20);
}
void port_Nj_DrawMotionBlendEnvMap(CPUState* ctx) { ev_draw_with(ctx, NJ_FN_ENVMAP_MOTION_BLEND, 2); }
void port_Nj_DrawEnvMap3(CPUState* ctx) { ev_draw_with(ctx, NJ_FN_ENVMAP_WALK3, 3); }

/* NJ_FN_ENVMAP_WALK (original: 0x803921E0) (object, callback) - an object tree walked for the
 * env-map draw, as Nj_TransformObjectTree but with its own saved matrix (NJ_ENVMAP_TREE_MATRIX:
 * flag 0x800 saves the current one there, 0x1000 takes its 3x3 part back - Nj_SetCurrent3x3) and
 * the callback's result kept: with flag 0x100 the children are drawn only when the callback
 * returned 0. Flags 7 all set: no matrix of its own (no push / pop). */
void port_Nj_EnvMapWalk(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    const u32 cb = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[4];
    for (u32 r = 28; r <= 31; r++) { mem_write32(ctx, f + 0x10 + (r - 28) * 4, ctx->gpr[r]); s[r - 28] = ctx->gpr[r]; }
    ctx->gpr[29] = cb;
    do {
        ctx->gpr[28] = node;
        const u32 fl = mem_read32(ctx, node + NJNODE_FLAGS);
        ctx->gpr[31] = fl;
        ctx->gpr[30] = 0;
        if (fl & 0x800) guest_call(ctx, PSO3_Nj_GetMatrix, NJ_ENVMAP_TREE_MATRIX);
        const bool own = (fl & 7) != 7;
        if (own) {
            guest_call(ctx, PSO3_Nj_PushMatrix);
            if (!(fl & 1)) guest_call(ctx, PSO3_Nj_Translate, node + NJNODE_POSITION);
            if (!(fl & 2)) {
                if (fl & 0x1000) guest_call(ctx, NJ_FN_SET_CURRENT_3X3, NJ_ENVMAP_TREE_MATRIX);
                else if (fl & 0x400) {
                    const f64 w = ev_ld(ctx, node + NJNODE_QUAT_W);
                    ctx->fpr[1] = w; ctx->ps1[1] = w;                       /* lfs */
                    guest_call(ctx, NJ_FN_ROTATE_QUAT, node + NJNODE_ANGLES);
                } else guest_call(ctx, PSO3_Nj_RotateXYZ, node + NJNODE_ANGLES, fl & 0x20);
            }
            if (!(fl & 4)) guest_call(ctx, PSO3_Nj_ScaleV, node + NJNODE_SCALE);
        }
        if (!(fl & 8)) {
            ctx->gpr[12] = cb;
            ctx->gpr[30] = guest_call(ctx, cb, mem_read32(ctx, node + NJNODE_MODEL));
        }
        if (!(fl & 0x10) && (!(fl & 0x100) || ctx->gpr[30] == 0))
            guest_call(ctx, NJ_FN_ENVMAP_WALK, mem_read32(ctx, node + NJNODE_CHILD), cb);
        if (own) guest_call(ctx, PSO3_Nj_PopMatrix);
        node = mem_read32(ctx, node + NJNODE_SIBLING);
    } while (node);
    for (u32 r = 28; r <= 31; r++) ctx->gpr[r] = s[r - 28];
    port_frame_leave(ctx, 0x20);
}
