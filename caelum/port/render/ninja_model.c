/* ninja_model.c - Sega's Ninja library, drawing a model: its meshes in two passes, the matrices
 * loaded into the GPU, and the model batch an object tree is drawn through (rendering ports,
see port.h for the rules of a port, layout.h for the addresses).
 *
 * A Ninja model (as the GC build lays it out): +0 the vertex-array list (port_Nj_SetVertexArrays),
 * +8 / +0x10 the opaque meshes and their count (u16), +0xC / +0x12 the translucent meshes and their
 * count. A mesh is 16 bytes: its material (ApplyMeshMaterial reads it) and at +8 / +0xC the display
 * list and its size. ApplyMeshMaterial (still recompiled) sets the GPU state for the mesh and may
 * mark it "skip" in NJ_DRAW_FLAGS.
 *
 * The model batch (NJ_MODEL_BATCH = {models, count, callback}): while an object tree is walked,
 * DrawObjectNodeCB queues each node's model with the matrix it was transformed by; the flush then
 * draws them, model i with GPU matrix slot 3*i. Memory goes through mem_read32/mem_write32. */
#include "port.h"
#include "layout.h"

/* the draw flags while a mesh pass runs */
enum {
    DRAW_OPAQUE = 1, DRAW_TRANSLUCENT = 2,
    DRAW_SKIP = 4,          /* set by ApplyMeshMaterial: this mesh is not drawn ... */
    DRAW_ALL = 8,           /* ... unless every mesh must be drawn (render mode bits 1 and 2) */
};

/* offsets in a Ninja model */
enum {
    NJMODEL_VERTEX_ARRAYS = 0x00,       /* -> the vertex-array list */
    NJMODEL_OPAQUE_MESHES = 0x08,       /* -> the opaque mesh array */
    NJMODEL_TRANSLUCENT_MESHES = 0x0C,  /* -> the translucent mesh array */
    NJMODEL_OPAQUE_COUNT = 0x10,        /* u16 */
    NJMODEL_TRANSLUCENT_COUNT = 0x12,   /* u16 */
};

/* a mesh: 16 bytes */
enum {
    NJMESH_SIZE = 0x10,
    NJMESH_DISPLAY_LIST = 0x08,         /* -> the GX display list */
    NJMESH_DISPLAY_LIST_SIZE = 0x0C,    /* its size in bytes */
};

/* offsets in a Ninja object node (NJS_OBJECT) */
enum {
    NJOBJ_FLAGS = 0x00,
    NJOBJ_MODEL = 0x04,
    NJOBJ_POSITION = 0x08,
    NJOBJ_ANGLES = 0x14,
    NJOBJ_SCALE = 0x20,
    NJOBJ_CHILD = 0x2C,
    NJOBJ_SIBLING = 0x30,
    NJOBJ_QUAT_W = 0x34,                /* the quaternion's w in this build */
};

/* NJOBJ_FLAGS bits */
enum {
    NJOBJ_UNIT_ALL = 7,                 /* UNIT_POS | UNIT_ANG | UNIT_SCL: no transform to push */
    NJOBJ_UNIT_POS = 1, NJOBJ_UNIT_ANG = 2, NJOBJ_UNIT_SCL = 4,
    NJOBJ_HIDE = 0x08,                  /* the callback does not get the model */
    NJOBJ_BREAK = 0x10,                 /* the child is not walked */
    NJOBJ_ZXY = 0x20,                   /* angles applied in ZXY order */
    NJOBJ_QUATERNION = 0x400,           /* rotation is the quaternion at NJOBJ_ANGLES */
    NJOBJ_SAVE_MATRIX = 0x800,          /* save the current matrix to NJ_TREE_MATRIX */
    NJOBJ_USE_SAVED_MATRIX = 0x1000,    /* rotation comes from NJ_TREE_MATRIX */
};

#define NJ_RENDER_ENV_MAP 0x100000u     /* NJ_RENDER_MODE bit: environment mapping */
#define NJ_RENDER_CACHE_BIT 0x80000u    /* NJ_RENDER_MODE bit the GX state cache tracks */
#define NJ_ENV_TEXMTX_ID 0x2A           /* GX texture matrix id used for environment mapping */
#define NJ_BATCH_MAX 10                 /* models per batch before a flush */
#define NJ_TEXMTX_SIZE 0x30             /* one 3x4 f32 matrix */

/* stack slots (matrices) in port_Nj_LoadMatricesToGX */
enum { STK_LM_INV = 0x08, STK_LM_TRANS = 0x38, STK_LM_SCALE = 0x68 };
/* stack slots (matrices) in port_Nj_QueueModel */
enum { STK_QM_SCALE = 0x08, STK_QM_TRANS = 0x38, STK_QM_INV = 0x68 };

/* constant-pool offsets (GUEST_R2 - x) of the env-map scale / translate factors */
enum {
    LM_POOL_SCALE_XY = 0x1FE8,  /* f32 -0.5 */
    LM_POOL_SCALE_Z = 0x1FEC,   /* f32 0.0 */
    LM_POOL_TRANS_XY = 0x1FE4,  /* f32 0.5 */
    LM_POOL_TRANS_Z = 0x1FF0,   /* f32 1.0 */
    QM_POOL_SCALE_XY = 0x2000,  /* f32 -0.5 */
    QM_POOL_SCALE_Z = 0x1FFC,   /* f32 0.0 */
    QM_POOL_TRANS_XY = 0x1FF8,  /* f32 0.5 */
    QM_POOL_TRANS_Z = 0x1FF4,   /* f32 1.0 */
};

/* one pass over a mesh list; r3 tracks what the original leaves in r3 (its return value) */
/* rc / rm: the callee-saved registers the original keeps the count / mesh pointer in during this pass
 * (the callees save them into their frames: those stack words must match) */
static u32 mesh_pass(CPUState* ctx, u32 mesh, s32 count, u32 r3, u32 rc, u32 rm) {
    for (; count > 0; count--, mesh += NJMESH_SIZE) {
        ctx->gpr[rc] = (u32)count; ctx->gpr[rm] = mesh;
        mem_write32(ctx, NJ_DRAW_FLAGS, mem_read32(ctx, NJ_DRAW_FLAGS) & ~(u32)DRAW_SKIP);
        r3 = guest_call(ctx, PSO3_Nj_ApplyMeshMaterial, mesh);
        const u32 fl = mem_read32(ctx, NJ_DRAW_FLAGS);
        if ((fl & DRAW_ALL) || !(fl & DRAW_SKIP))
            r3 = guest_call(ctx, PSO3_GXCallDisplayList, mem_read32(ctx, mesh + NJMESH_DISPLAY_LIST), mem_read32(ctx, mesh + NJMESH_DISPLAY_LIST_SIZE));
    }
    return r3;
}

/* the flags a pass starts with: DRAW_ALL when the draw mode has both bit 1 and bit 2 */
static void reset_flags(CPUState* ctx, u32 mode) {
    mem_write32(ctx, NJ_DRAW_FLAGS, 0);
    if ((mode & 1) && (mode & 2)) mem_write32(ctx, NJ_DRAW_FLAGS, DRAW_ALL);
}

/* PSO3_Nj_DrawModelMeshes(model) (original: 0x8038ABBC): the opaque pass (draw mode bit 1), then -
 * unless the fog is in use (NJ_FOG_FLAGS bit 2) - the translucent pass (draw mode bit 1 or 2) */
void port_Nj_DrawModelMeshes(CPUState* ctx) {
    const u32 model = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + 0x14 + (r - 29) * 4, ctx->gpr[r]);
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[31] = model;                    /* or r31, r3, r3 (2026-11-19: callee frames save it) */
    u32 r3 = guest_call(ctx, NJ_FN_CACHE_SYNC, model);
    if (mem_read32(ctx, model + NJMODEL_VERTEX_ARRAYS)) r3 = guest_call(ctx, PSO3_Nj_SetVertexArrays, mem_read32(ctx, model + NJMODEL_VERTEX_ARRAYS));
    u32 mode = mem_read32(ctx, NJ_DRAW_MODE);
    reset_flags(ctx, mode);
    if (mode & 1) {
        mem_write32(ctx, NJ_DRAW_FLAGS, mem_read32(ctx, NJ_DRAW_FLAGS) | DRAW_OPAQUE);
        r3 = mesh_pass(ctx, mem_read32(ctx, model + NJMODEL_OPAQUE_MESHES), (s32)mem_read16(ctx, model + NJMODEL_OPAQUE_COUNT), r3, 29, 30);
        ctx->gpr[29] = 0; ctx->gpr[30] = mem_read32(ctx, model + NJMODEL_OPAQUE_MESHES) + NJMESH_SIZE * (u32)mem_read16(ctx, model + NJMODEL_OPAQUE_COUNT);
    }
    if (!(mem_read32(ctx, NJ_FOG_FLAGS) & 2)) {
        mode = mem_read32(ctx, NJ_DRAW_MODE);
        reset_flags(ctx, mode);
        if ((mode & 2) || (mode & 1)) {
            mem_write32(ctx, NJ_DRAW_FLAGS, mem_read32(ctx, NJ_DRAW_FLAGS) | DRAW_TRANSLUCENT);
            mesh_pass(ctx, mem_read32(ctx, model + NJMODEL_TRANSLUCENT_MESHES), (s32)mem_read16(ctx, model + NJMODEL_TRANSLUCENT_COUNT), r3, 30, 31);
        }
        r3 = 0;
    }
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r3;
}

/* PSO3_Nj_LoadMatricesToGX(slot) (original: 0x8038AEC8): the current matrix as the GPU's position
 * and normal matrix of that slot; with render-mode bit 0x100000 (environment mapping) also texture
 * matrix 0x2A = translate(c, c, d) x scale(a, a, b) x transpose(inverse(current)) - the normals
 * turned into texture coordinates (constants at r2-0x1FE4/-0x1FE8/-0x1FEC/-0x1FF0) */
void port_Nj_LoadMatricesToGX(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0xA0);
    mem_write32(ctx, f + 0x9C, ctx->gpr[31]);
    guest_call(ctx, PSO3_GXLoadPosMtxImm, mem_read32(ctx, NJ_CURRENT), slot);
    guest_call(ctx, PSO3_GXLoadNrmMtxImm, mem_read32(ctx, NJ_CURRENT), slot);
    if (mem_read32(ctx, NJ_RENDER_MODE) & NJ_RENDER_ENV_MAP) {
        const u32 inv = f + STK_LM_INV, trans = f + STK_LM_TRANS, scale = f + STK_LM_SCALE;
        const f64 a = (f64)g_f32(ctx, GUEST_R2 - LM_POOL_SCALE_XY), b = (f64)g_f32(ctx, GUEST_R2 - LM_POOL_SCALE_Z);
        const f64 c = (f64)g_f32(ctx, GUEST_R2 - LM_POOL_TRANS_XY), d = (f64)g_f32(ctx, GUEST_R2 - LM_POOL_TRANS_Z);
        ctx->fpr[1] = a; ctx->ps1[1] = a; ctx->fpr[2] = a; ctx->fpr[3] = b; ctx->ps1[3] = b;  /* lfs, fmr, lfs */
        guest_call(ctx, PSO3_MTXScale, scale);
        ctx->fpr[1] = c; ctx->ps1[1] = c; ctx->fpr[2] = c; ctx->fpr[3] = d; ctx->ps1[3] = d;
        guest_call(ctx, PSO3_MTXTrans, trans);
        /* a singular current matrix (an object scaled to 0): MTXInverse returns 0 and writes
         * nothing, so the original goes on with the frame's stack leftovers - which no port can
         * reproduce (dd5 frames 19355-19391). Counted, so a run shows when it happened. */
        if (!guest_call(ctx, PSO3_MTXInverse, mem_read32(ctx, NJ_CURRENT), inv))
            port_branch("Nj: env map of a singular matrix (stack leftovers)");
        guest_call(ctx, PSO3_MTXTranspose, inv, inv);
        guest_call(ctx, PSO3_MTXConcat, scale, inv, inv);
        guest_call(ctx, PSO3_MTXConcat, trans, inv, inv);
        guest_call(ctx, PSO3_GXLoadTexMtxImm, inv, NJ_ENV_TEXMTX_ID, 0);
    }
    port_frame_leave(ctx, 0xA0);
}

/* PSO3_Nj_BeginModelBatch(callback) (original: 0x8038992C): an empty batch drawn by callback */
void port_Nj_BeginModelBatch(CPUState* ctx) {
    mem_write32(ctx, NJ_MODEL_BATCH, NJ_BATCH_MODELS);
    mem_write32(ctx, NJ_MODEL_BATCH + 4, 0);
    mem_write32(ctx, NJ_MODEL_BATCH + 8, ctx->gpr[3]);
}

/* PSO3_Nj_FlushModelBatch(count) (original: 0x80389AA4): draw the queued models - model i with
 * GPU matrix slot 3*i (and, with environment mapping, its texture matrix from NJ_BATCH_TEXMTX) -
 * through the batch callback, then back to slot 0. The count is not reset here. */
void port_Nj_FlushModelBatch(CPUState* ctx) {
    const u32 n = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 saved[6];
    for (u32 r = 26; r <= 31; r++) {
        saved[r - 26] = ctx->gpr[r];
        mem_write32(ctx, f + 8 + (r - 26) * 4, ctx->gpr[r]);   /* _savegpr_26 */
    }
    /* 2026-11-20 (sweep 5, cards 430/440): the original's callee-saved registers during its calls - r26 = n,
     * r27 = i, r28 = 4i, r29 = the texture matrix, r30 = 3i, r31 = the batch; callees save them into their
     * frames and later draws read those stack words. r12 = the callback (mtctr r12). */
    ctx->gpr[26] = n; ctx->gpr[31] = NJ_MODEL_BATCH;
    u32 i = 0;
    for (; i < n; i++) {
        ctx->gpr[27] = i; ctx->gpr[28] = 4 * i; ctx->gpr[29] = NJ_BATCH_TEXMTX + NJ_TEXMTX_SIZE * i; ctx->gpr[30] = 3 * i;
        guest_call(ctx, PSO3_GXSetCurrentMtx, 3 * i);
        if (mem_read32(ctx, NJ_RENDER_MODE) & NJ_RENDER_ENV_MAP)
            guest_call(ctx, PSO3_GXLoadTexMtxImm, NJ_BATCH_TEXMTX + NJ_TEXMTX_SIZE * i, NJ_ENV_TEXMTX_ID, 0);
        const u32 model = mem_read32(ctx, mem_read32(ctx, NJ_MODEL_BATCH) + 4 * i);
        ctx->gpr[12] = mem_read32(ctx, NJ_MODEL_BATCH + 8);
        guest_call(ctx, ctx->gpr[12], model);
    }
    ctx->gpr[27] = i; ctx->gpr[28] = 4 * i; ctx->gpr[29] = NJ_BATCH_TEXMTX + NJ_TEXMTX_SIZE * i; ctx->gpr[30] = 3 * i;
    const u32 r3 = guest_call(ctx, PSO3_GXSetCurrentMtx, 0);
    for (u32 r = 26; r <= 31; r++) ctx->gpr[r] = saved[r - 26];
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r3;
}

/* (original: 0x80389A70, unnamed) flush the batch if anything is queued */
void port_Nj_FlushBatchIfAny(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    const u32 n = mem_read32(ctx, NJ_MODEL_BATCH + 4);
    ctx->gpr[3] = n ? guest_call(ctx, PSO3_Nj_FlushModelBatch, n) : 0;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_DrawObjectNodeCB(model) (original: 0x80389BC8): queue the node's model with the current
 * matrix; 1 = go on walking the tree */
void port_Nj_DrawObjectNodeCB(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_Nj_QueueModel, ctx->gpr[3], mem_read32(ctx, NJ_CURRENT));
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = 1;
}

/* (original: 0x8038AD5C, unnamed) begin a model draw: the fog off while meshes draw (if in use),
 * Ninja's GX state cache emptied (NJ_GX_CACHE: words +8..+0x30 = 0, +0x34..+0x5C = -1, +0 = 0,
 * +4 = -1, +0x6C = the render mode, +0x7C = 0) */
void port_Nj_DrawBegin(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    if (mem_read32(ctx, NJ_FOG_FLAGS) & 2) {
        guest_call(ctx, PSO3_Nj_FogSetEnabled0);
        guest_call(ctx, PSO3_Nj_FogApply);
    }
    for (u32 k = 0; k < 11; k++) {
        mem_write32(ctx, NJ_GX_CACHE + 8 + 4 * k, 0);
        mem_write32(ctx, NJ_GX_CACHE + 0x34 + 4 * k, 0xFFFFFFFFu);
    }
    mem_write32(ctx, NJ_GX_CACHE, 0);
    mem_write32(ctx, NJ_GX_CACHE + 4, 0xFFFFFFFFu);
    mem_write32(ctx, NJ_GX_CACHE + 0x6C, mem_read32(ctx, NJ_RENDER_MODE));
    mem_write32(ctx, NJ_GX_CACHE + 0x7C, 0);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = NJ_GX_CACHE;
}

/* (original: 0x8038AE50, unnamed) end a model draw: the fog back on (if in use); unless render
 * mode bit 1 is set, Z compare before texturing and a normal Z mode again, the alpha compare
 * reference back to 0, then the after-draw hook */
void port_Nj_DrawEnd(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    if (mem_read32(ctx, NJ_FOG_FLAGS) & 2) {
        guest_call(ctx, PSO3_Nj_FogSetEnabled1);
        guest_call(ctx, PSO3_Nj_FogApply);
    }
    if (!(mem_read32(ctx, NJ_RENDER_MODE) & 1)) {
        guest_call(ctx, PSO3_GXSetZCompLoc, 1);
        guest_call(ctx, PSO3_GXSetZMode, 1, 1, 1);
        guest_call(ctx, NJ_FN_SET_ALPHA_REF, 0);
        const u32 hook = mem_read32(ctx, NJ_AFTER_DRAW_HOOK);
        if (hook) guest_call(ctx, hook);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_QueueModel(model, matrix) (original: 0x80389950): the model joins the batch as entry n =
 * the batch count: the matrix goes to GPU position/normal slot 3n (and, with environment mapping
 * (render mode 0x100000), texture matrix n of NJ_BATCH_TEXMTX = translate(c, c, d) x scale(a, a, b)
 * x transpose(inverse(current)), constants at r2-0x2000/-0x1FFC/-0x1FF8/-0x1FF4); a full batch (10)
 * is flushed and emptied. Returns the old count, or the flush's result. */
void port_Nj_QueueModel(CPUState* ctx) {
    const u32 model = ctx->gpr[3], mtx = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0xB0);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + 0xA4 + (r - 29) * 4, ctx->gpr[r]);
    guest_call(ctx, PSO3_GXLoadPosMtxImm, mtx, mem_read32(ctx, NJ_MODEL_BATCH + 4) * 3);
    guest_call(ctx, PSO3_GXLoadNrmMtxImm, mtx, mem_read32(ctx, NJ_MODEL_BATCH + 4) * 3);
    if (mem_read32(ctx, NJ_RENDER_MODE) & NJ_RENDER_ENV_MAP) {
        const u32 scale = f + STK_QM_SCALE, trans = f + STK_QM_TRANS, inv = f + STK_QM_INV;
        const f64 a = (f64)g_f32(ctx, GUEST_R2 - QM_POOL_SCALE_XY), b = (f64)g_f32(ctx, GUEST_R2 - QM_POOL_SCALE_Z);
        const f64 c = (f64)g_f32(ctx, GUEST_R2 - QM_POOL_TRANS_XY), d = (f64)g_f32(ctx, GUEST_R2 - QM_POOL_TRANS_Z);
        ctx->fpr[1] = a; ctx->ps1[1] = a; ctx->fpr[2] = a; ctx->fpr[3] = b; ctx->ps1[3] = b;  /* lfs, fmr, lfs */
        guest_call(ctx, PSO3_MTXScale, scale);
        ctx->fpr[1] = c; ctx->ps1[1] = c; ctx->fpr[2] = c; ctx->fpr[3] = d; ctx->ps1[3] = d;
        guest_call(ctx, PSO3_MTXTrans, trans);
        /* a singular current matrix (an object scaled to 0): MTXInverse returns 0 and writes
         * nothing, so the original goes on with the frame's stack leftovers - which no port can
         * reproduce (dd5 frames 19355-19391). Counted, so a run shows when it happened. */
        if (!guest_call(ctx, PSO3_MTXInverse, mem_read32(ctx, NJ_CURRENT), inv))
            port_branch("Nj: env map of a singular matrix (stack leftovers)");
        guest_call(ctx, PSO3_MTXTranspose, inv, inv);
        guest_call(ctx, PSO3_MTXConcat, scale, inv, inv);
        guest_call(ctx, PSO3_MTXConcat, trans, inv, NJ_BATCH_TEXMTX + mem_read32(ctx, NJ_MODEL_BATCH + 4) * NJ_TEXMTX_SIZE);
    }
    const u32 n = mem_read32(ctx, NJ_MODEL_BATCH + 4);
    mem_write32(ctx, mem_read32(ctx, NJ_MODEL_BATCH) + 4 * n, model);
    mem_write32(ctx, NJ_MODEL_BATCH + 4, n + 1);
    ctx->gpr[3] = n;
    if (n + 1 == NJ_BATCH_MAX) {
        guest_call(ctx, PSO3_Nj_FlushModelBatch, NJ_BATCH_MAX);
        mem_write32(ctx, NJ_MODEL_BATCH + 4, 0);
    }
    port_frame_leave(ctx, 0xB0);
}

/* (original: 0x8038AB78, unnamed: NJ_FN_CACHE_SYNC) when render-mode bit 0x80000 changed since the
 * GX state cache last saw it: the cache takes the new mode and forgets entries (+0x3C |= 0x000F00F3,
 * +0x58 and +0x5C = -1) so they are sent again. Returns NJ_GX_CACHE. */
void port_Nj_CacheSync(CPUState* ctx) {
    const u32 rm = mem_read32(ctx, NJ_RENDER_MODE);
    ctx->gpr[3] = NJ_GX_CACHE;
    if (!((mem_read32(ctx, NJ_GX_CACHE + 0x6C) ^ rm) & NJ_RENDER_CACHE_BIT)) return;
    mem_write32(ctx, NJ_GX_CACHE + 0x6C, rm);
    mem_write32(ctx, NJ_GX_CACHE + 0x3C, mem_read32(ctx, NJ_GX_CACHE + 0x3C) | 0x000F00F3u);
    mem_write32(ctx, NJ_GX_CACHE + 0x58, 0xFFFFFFFFu);
    mem_write32(ctx, NJ_GX_CACHE + 0x5C, 0xFFFFFFFFu);
}

/* (original: 0x80389C40, unnamed: NJ_FN_MAT_LOOKUP) (kind, value): the GX state cache keeps the last
 * value per kind (+8 + 4 kind) and a "send again" word (+0x34 + 4 kind). Returns non-zero when the
 * value must be sent - it changed, or the cache was told to forget it - and records it. */
void port_Nj_MatLookup(CPUState* ctx) {
    const u32 kind = ctx->gpr[3], value = ctx->gpr[4];
    const u32 last = NJ_GX_CACHE + 8 + 4 * kind, again = NJ_GX_CACHE + 0x34 + 4 * kind;
    ctx->gpr[3] = (value ^ mem_read32(ctx, last)) | mem_read32(ctx, again);
    mem_write32(ctx, last, value);
    mem_write32(ctx, again, 0);
}

/* (original: 0x8038B0F0, unnamed: NJ_FN_SET_ROTATION) the current matrix's 3x3 part = that of
 * matrix m (lfs/stfs: the bits as they are; f0 is left holding the last one) */
void port_Nj_SetRotation(CPUState* ctx) {
    const u32 m = ctx->gpr[3], cur = mem_read32(ctx, NJ_CURRENT);
    static const u32 at[9] = {0, 4, 8, 0x10, 0x14, 0x18, 0x20, 0x24, 0x28};
    u32 w = 0;
    for (u32 i = 0; i < 9; i++) { w = mem_read32(ctx, m + at[i]); mem_write32(ctx, cur + at[i], w); }
    union { u32 u; f32 f; } x = { w };
    ctx->fpr[0] = (f64)x.f; ctx->ps1[0] = (f64)x.f;
    ctx->gpr[4] = cur;
}

/* PSO3_Nj_TransformObjectTree(object, callback) (original: 0x8038B140): walk an object tree (Ninja
 * NJS_OBJECT: +0 flags, +4 model, +8 position, +0x14 angles, +0x20 scale, +0x2C child, +0x30 sibling,
 * +0x34 the quaternion's w in this build). Per node: flag 0x800 saves the current matrix to
 * NJ_TREE_MATRIX; unless all of UNIT_POS/ANG/SCL (1/2/4) are set the node's transform is pushed:
 * the position, then the rotation (flag 0x1000: NJ_TREE_MATRIX's; 0x400: the quaternion; else
 * the angles, ZXY order with 0x20), then the scale; the callback gets the model unless HIDE (8),
 * the child is walked unless BREAK (0x10), and the matrix popped. r3 is whatever the last call
 * left (guest_call leaves it there), as in the original. */
void port_Nj_TransformObjectTree(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    const u32 cb = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + 0x14 + (r - 29) * 4, ctx->gpr[r]);
    do {
        const u32 fl = mem_read32(ctx, node + NJOBJ_FLAGS);
        if (fl & NJOBJ_SAVE_MATRIX) guest_call(ctx, PSO3_Nj_GetMatrix, NJ_TREE_MATRIX);
        if ((fl & NJOBJ_UNIT_ALL) == NJOBJ_UNIT_ALL) {
            if (!(fl & NJOBJ_HIDE)) guest_call(ctx, cb, mem_read32(ctx, node + NJOBJ_MODEL));
            if (!(fl & NJOBJ_BREAK)) guest_call(ctx, PSO3_Nj_TransformObjectTree, mem_read32(ctx, node + NJOBJ_CHILD), cb);
        } else {
            guest_call(ctx, PSO3_Nj_PushMatrix);
            if (!(fl & NJOBJ_UNIT_POS)) guest_call(ctx, PSO3_Nj_Translate, node + NJOBJ_POSITION);
            if (!(fl & NJOBJ_UNIT_ANG)) {
                if (fl & NJOBJ_USE_SAVED_MATRIX) {
                    guest_call(ctx, NJ_FN_SET_ROTATION, NJ_TREE_MATRIX);
                } else if (fl & NJOBJ_QUATERNION) {
                    const f64 w = (f64)g_f32(ctx, node + NJOBJ_QUAT_W);
                    ctx->fpr[1] = w; ctx->ps1[1] = w;                   /* lfs */
                    guest_call(ctx, NJ_FN_ROTATE_QUAT, node + NJOBJ_ANGLES);
                } else {
                    guest_call(ctx, PSO3_Nj_RotateXYZ, node + NJOBJ_ANGLES, fl & NJOBJ_ZXY);
                }
            }
            if (!(fl & NJOBJ_UNIT_SCL)) guest_call(ctx, PSO3_Nj_ScaleV, node + NJOBJ_SCALE);
            if (!(fl & NJOBJ_HIDE)) guest_call(ctx, cb, mem_read32(ctx, node + NJOBJ_MODEL));
            if (!(fl & NJOBJ_BREAK)) guest_call(ctx, PSO3_Nj_TransformObjectTree, mem_read32(ctx, node + NJOBJ_CHILD), cb);
            guest_call(ctx, PSO3_Nj_PopMatrix);
        }
        node = mem_read32(ctx, node + NJOBJ_SIBLING);
    } while (node);
    port_frame_leave(ctx, 0x20);
}
