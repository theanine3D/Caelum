/* Ninja env-map shape / motion walks and texture loading: the readers behind the Caelum Modkit's model
 * and texture handling (tools/caelum_modkit/ninja_reader.py, textures.py). Step 2 of
 * pso_ep3_caelum_modkit_port_scope.md. Read against the PAL instructions and the Ghidra decompilation;
 * compared with the original PPC code by tools/check_modkit_ninja.py. */
#include "port.h"

/* Guest memory through the recompiler's accessors, as the original code reaches it (an unmapped
 * address reads 0 / is ignored there; the g_* helpers would wrap it onto RAM). */
#define g_u32(c, a) mem_read32((c), (a))
#define g_s32(c, a) ((s32)mem_read32((c), (a)))
#define g_s16(c, a) ((s32)(int16_t)mem_read16((c), (a)))
#define g_u16(c, a) ((u32)mem_read16((c), (a)))
#define g_u8(c, a) ((u32)mem_read8((c), (a)))
#define g_w32(c, a, v) mem_write32((c), (a), (u32)(v))
#define g_w16(c, a, v) mem_write16((c), (a), (u16)(v))
#define g_w8(c, a, v) mem_write8((c), (a), (u8)(v))



enum {
    SHAPE_STATE = -0x3108,     /* u32: the current 0x24-byte shape state (80394878 picks it) */
    SHAPE_OUT = -0x31A8,       /* u32: where the blended vertex chunks are written */
    MOTION_HOOK = -0x3110,     /* u32: fn(node) called per node of the env-map tree, or 0 */
    DRAW_TABLE = -0x6270       /* u32: the drawer table; +0xC = draw a model */
};
/* the 0x24-byte shape state (SHAPE_STATE points at one) */
enum {
    SHAPEST_STRIDE = 4,        /* u32: per-node stride of the position / normal lists (count * 4) */
    SHAPEST_STRIDE2 = 8,       /* u32: per-node advance of +0 (count * 8) */
    SHAPEST_POS_CURSOR = 0xC,  /* u32 -> the current node's shape motion list */
    SHAPEST_NRM_CURSOR = 0x10, /* u32 -> the matching key list */
    SHAPEST_FRAME = 0x14,      /* f32: animation frame */
    SHAPEST_KEYS = 0x18,       /* u32: the shape motion's second word */
    SHAPEST_INDEX = 0x1C,      /* u32: index of the next entry in the cursor lists */
    SHAPEST_FLAGS = 0x20       /* u32: 0x10 positions, 0x20 normals */
};
/* object tree node */
enum { NJ_OBJ_MODEL = 4, NJ_OBJ_CHILD = 0x2C, NJ_OBJ_SIBLING = 0x30 };
/* the drawer table behind DRAW_TABLE: +0xC = draw a model */
enum { DRAWTAB_MODEL = 0xC };
/* shape motion {shape lists, keys, u16 flags, u16 count} */
enum { SHAPEMOT_KEYS = 4, SHAPEMOT_FLAGS = 8, SHAPEMOT_COUNT = 0xA };
/* texture list {entries, count} and its entry (as in render/z_texlist.c); a card texture slot (render/cardhud.c) */
enum { TEXLIST_COUNT = 4, TEXENTRY_ATTRIBUTES = 8, TEXSLOT_STATE = 0x24 };
/* stack slots of port_Nj_EnvMapShapeBlend: motion-at-frame outputs (key node from / to, weight) */
enum { STK_POS_FROM = 0x18, STK_POS_TO = 0x14, STK_POS_W = 0x1C, STK_NRM_FROM = 0xC, STK_NRM_TO = 8, STK_NRM_W = 0x10 };
/* stack slot of port_Nj_EnvMapShapeTree: the vertex chunks the shape state picked */
enum { STK_DRAW_VERTS = 8 };
static const u32 K_PushMatrix = PSO3_Nj_PushMatrix_803881B4, K_PopMatrix = PSO3_Nj_PopMatrix_80388200, K_Transform = 0x8038611Cu,
    K_MotionAt = 0x80385ECCu, K_CalcPoint = PSO3_Nj_CalcPoint_80386F90, K_SetMotion = 0x80385FE0u, K_DrawMotionTree = 0x8038B29Cu;

static u32 frame(CPUState* ctx, u32 size, u32 first, u32 offset) {
    u32 sp = port_frame_enter(ctx, size);
    for (u32 r = first; r < 32; r++) g_w32(ctx, sp + offset + (r - first) * 4, ctx->gpr[r]);
    return sp;
}
static f32 rd_f32(CPUState* ctx, u32 a) { union { u32 u; f32 f; } x; x.u = g_u32(ctx, a); return x.f; }
static void wr_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x; x.f = v; g_w32(ctx, a, x.u); }
/* stfd only (no psq_st): the f31 save of 803941AC */
static void save_double(CPUState* ctx, u32 at, u32 r) {
    union { f64 d; u64 u; } d = { ctx->fpr[r] };
    g_w32(ctx, at, (u32)(d.u >> 32));
    g_w32(ctx, at + 4, (u32)d.u);
}
static void no_float_args(CPUState* ctx) { ctx->cr &= ~(0x80000000u >> 6); }
/* the epilogue's psq_l of a register port_save_fpr saved: the second lane comes back from its single-
 * precision copy (denormals stored as 0), the first from the stfd copy, so only ps1 changes */
static void restore_ps1(CPUState* ctx, u32 at, u32 r) {
    ctx->ps1[r] = (f64)rd_f32(ctx, at + 0xC);
}

/** 80394100 PSO3_Nj_SetMotionCallback (leaf): the per-node hook of the env-map motion tree. */
void port_Nj_SetMotionCallback(CPUState* ctx) { g_w32(ctx, SMALL_DATA(MOTION_HOOK), ctx->gpr[3]); }

/** 80394890 (leaf, unnamed): the output buffer the shape blend writes (set at GameInit). */
void port_Nj_EnvMapShapeSetOutput(CPUState* ctx) { g_w32(ctx, SMALL_DATA(SHAPE_OUT), ctx->gpr[3]); }

/** 80394878 (leaf, unnamed): select shape state r3 (0x24-byte records at 0x8053DAC0). */
void port_Nj_EnvMapShapeSelectState(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    g_w32(ctx, SMALL_DATA(SHAPE_STATE), G_NJ_ENVMAP_SHAPE_STATES + index * 0x24);
}

/** 80394798 (leaf, unnamed): r3 vertex count; the state's per-node strides: +4 = count * 4,
 * +8 = count * 8, cursors +0xC = +0 and +0x10 = +0 + count * 4, +0x1C = 0. */
void port_Nj_EnvMapShapeStrides(CPUState* ctx) {
    const u32 stride = ctx->gpr[3] << 2;
    g_w32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)) + SHAPEST_STRIDE, stride);
    g_w32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)) + SHAPEST_STRIDE2, stride + stride);
    const u32 st = g_u32(ctx, SMALL_DATA(SHAPE_STATE));
    const u32 base = g_u32(ctx, st);
    g_w32(ctx, st + SHAPEST_POS_CURSOR, base);
    g_w32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)) + SHAPEST_NRM_CURSOR, base + g_u32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)) + SHAPEST_STRIDE));
    g_w32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)) + SHAPEST_INDEX, 0);
}

/** 803947DC (leaf, unnamed): advance the state to the next node: +0 += +8, cursors reset. */
void port_Nj_EnvMapShapeNextNode(CPUState* ctx) {
    u32 st = g_u32(ctx, SMALL_DATA(SHAPE_STATE));
    const u32 base = g_u32(ctx, st) + g_u32(ctx, st + SHAPEST_STRIDE2);
    g_w32(ctx, st, base);
    g_w32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)) + SHAPEST_POS_CURSOR, base);
    st = g_u32(ctx, SMALL_DATA(SHAPE_STATE));
    g_w32(ctx, st + SHAPEST_NRM_CURSOR, base + g_u32(ctx, st + SHAPEST_STRIDE));
    g_w32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)) + SHAPEST_INDEX, 0);
}

/** 80394818 (unnamed): r3 shape motion {shape lists, ?, u16 flags, u16 count}, f1 frame: set up the
 * current state (+0, +0x18, +0x14 frame, +0x20 flags) and its strides for the count (bits 0x40 / 0x80
 * of the count dropped). */
void port_Nj_EnvMapShapeSetup(CPUState* ctx) {
    const u32 shape = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)), g_u32(ctx, shape));
    g_w32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)) + SHAPEST_KEYS, g_u32(ctx, shape + SHAPEMOT_KEYS));
    wr_f32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)) + SHAPEST_FRAME, (f32)ctx->fpr[1]);
    g_w32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)) + SHAPEST_INDEX, 0);
    g_w32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)) + SHAPEST_FLAGS, g_u16(ctx, shape + SHAPEMOT_FLAGS));
    guest_call(ctx, 0x80394798u, g_u16(ctx, shape + SHAPEMOT_COUNT) & 0xFFFFFF3Fu);
    port_frame_leave(ctx, 0x10);
}

/** 8039442C (unnamed): blend a model's vertex chunks between two shape keys. r3 / r5 the shape motions
 * of positions / normals (or 0), r4 / r6 their keys, r7 the model's vertex chunks, r8 receives the
 * output buffer (-0x31A8), f1 the frame. For each motion, 80385ECC finds the two key frames around the
 * frame and the weight w; a component is then from * (1 - w) + to * w (single precision, in that
 * order). Chunk types 0x22-0x2C carry positions (all), normals (0x29-0x2C) and one extra word
 * (0x23 / 0x2A colour, 0x24 / 0x2B / 0x2C the other), which are copied; other types are copied as
 * headers only. Ends with the 0xFF chunk. */
void port_Nj_EnvMapShapeBlend(CPUState* ctx) {
    const u32 pos_motion = ctx->gpr[3], pos_key = ctx->gpr[4], nrm_motion = ctx->gpr[5], nrm_key = ctx->gpr[6];
    const u32 vertices = ctx->gpr[7], out = ctx->gpr[8];
    const f64 at_frame = ctx->fpr[1];
    const u32 sp = frame(ctx, 0x80, 23, 0x2C);
    port_save_fpr(ctx, sp + 0x70, 31);
    port_save_fpr(ctx, sp + 0x60, 30);
    port_save_fpr(ctx, sp + 0x50, 29);
    const f32 one = rd_f32(ctx, G_F32_ONE_5500);
    u32 pos_from = 0, pos_to = 0, nrm_from = 0, nrm_to = 0;
    f32 pos_keep = 0, nrm_keep = 0;
    if (pos_motion) {
        ctx->fpr[1] = at_frame;
        guest_call(ctx, K_MotionAt, pos_motion, 8, pos_key, sp + STK_POS_FROM, sp + STK_POS_TO, sp + STK_POS_W);
        pos_keep = one - rd_f32(ctx, sp + STK_POS_W);
        pos_from = g_u32(ctx, g_u32(ctx, sp + STK_POS_FROM) + 4);
        pos_to = g_u32(ctx, g_u32(ctx, sp + STK_POS_TO) + 4);
    }
    if (nrm_motion) {
        ctx->fpr[1] = at_frame;
        guest_call(ctx, K_MotionAt, nrm_motion, 8, nrm_key, sp + STK_NRM_FROM, sp + STK_NRM_TO, sp + STK_NRM_W);
        nrm_keep = one - rd_f32(ctx, sp + STK_NRM_W);
        nrm_from = g_u32(ctx, g_u32(ctx, sp + STK_NRM_FROM) + 4);
        nrm_to = g_u32(ctx, g_u32(ctx, sp + STK_NRM_TO) + 4);
    }
    u32 src = vertices, dst = g_u32(ctx, SMALL_DATA(SHAPE_OUT));
    g_w32(ctx, out, dst);
    for (;;) {
        const u32 head = g_u32(ctx, src), type = head & 0xFF;
        if (type == 0xFF) { g_w32(ctx, dst, head); break; }
        const u32 words = head >> 16, count = g_u32(ctx, src + 4) >> 16;
        /* the jump table at 0x80494900, types 0x22..0x2C */
        static const u8 kinds[11][4] = {{1,0,0,0},{1,0,1,0},{1,0,0,1},{0,0,0,0},{0,0,0,0},{0,0,0,0},{0,0,0,0},
                                        {1,1,0,0},{1,1,1,0},{1,1,0,1},{1,1,0,1}};
        const u8* k = type - 0x22u <= 10u ? kinds[type - 0x22] : kinds[3];
        g_w32(ctx, dst, head);
        g_w32(ctx, dst + 4, g_u32(ctx, src + 4));
        u32 p = src + 8;
        dst += 8;
        for (s32 n = (s32)count; n > 0; n--) {
            for (int part = 0; part < 2; part++) {
                if (!k[part]) continue;
                const u32 motion = part ? nrm_motion : pos_motion;
                u32* from = part ? &nrm_from : &pos_from;
                u32* to = part ? &nrm_to : &pos_to;
                const f32 keep = part ? nrm_keep : pos_keep;
                const u32 weight_at = part ? sp + STK_NRM_W : sp + STK_POS_W;
                if (motion) {
                    for (u32 c = 0; c < 3; c++) {
                        volatile f32 a = rd_f32(ctx, *from + c * 4) * keep;
                        volatile f32 b = rd_f32(ctx, *to + c * 4) * rd_f32(ctx, weight_at);
                        wr_f32(ctx, dst + c * 4, a + b);
                    }
                    *from += 0xC;
                    *to += 0xC;
                } else {
                    for (u32 c = 0; c < 3; c++) g_w32(ctx, dst + c * 4, g_u32(ctx, p + c * 4));
                }
                dst += 0xC;
                p += 0xC;
            }
            for (int extra = 2; extra < 4; extra++) {
                if (!k[extra]) continue;
                g_w32(ctx, dst, g_u32(ctx, p));
                p += 4;
                dst += 4;
            }
        }
        src += (words + 1) * 4;
    }
    restore_ps1(ctx, sp + 0x70, 31);
    restore_ps1(ctx, sp + 0x60, 30);
    restore_ps1(ctx, sp + 0x50, 29);
    port_frame_leave(ctx, 0x80);
}

/** 80394334 (unnamed): r3 model {vertex chunks, ..}, r4 receives the vertex chunks to draw. With
 * no vertices: 0. When the current state has a position (flag 0x10) and / or normal (0x20) shape
 * motion for this node (state +0xC / +0x10 lists at index +0x1C, which advances), blend them
 * (8039442C) at the state's frame (+0x14); otherwise the model's own chunks. */
void port_Nj_EnvMapShapeSelect(CPUState* ctx) {
    const u32 model = ctx->gpr[3], out = ctx->gpr[4];
    u32 pos_key = ctx->gpr[4], nrm_key = ctx->gpr[6];
    port_frame_enter(ctx, 0x10);
    if (!g_u32(ctx, model)) {
        g_w32(ctx, out, 0);
        port_frame_leave(ctx, 0x10);
        return;
    }
    u32 pos_motion = 0, nrm_motion = 0;
    u32 st = g_u32(ctx, SMALL_DATA(SHAPE_STATE));
    if (g_u32(ctx, st + SHAPEST_FLAGS) & 0x10) {
        const u32 at = g_u32(ctx, st + SHAPEST_INDEX) << 2;
        pos_motion = g_u32(ctx, g_u32(ctx, st + SHAPEST_POS_CURSOR) + at);
        if (pos_motion) pos_key = g_u32(ctx, g_u32(ctx, st + SHAPEST_NRM_CURSOR) + at);
        g_w32(ctx, st + SHAPEST_INDEX, g_u32(ctx, st + SHAPEST_INDEX) + 1);
    }
    st = g_u32(ctx, SMALL_DATA(SHAPE_STATE));
    if (g_u32(ctx, st + SHAPEST_FLAGS) & 0x20) {
        const u32 at = g_u32(ctx, st + SHAPEST_INDEX) << 2;
        nrm_motion = g_u32(ctx, g_u32(ctx, st + SHAPEST_POS_CURSOR) + at);
        if (nrm_motion) nrm_key = g_u32(ctx, g_u32(ctx, st + SHAPEST_NRM_CURSOR) + at);
        g_w32(ctx, st + SHAPEST_INDEX, g_u32(ctx, st + SHAPEST_INDEX) + 1);
    }
    if (pos_motion || nrm_motion) {
        ctx->fpr[1] = (f64)rd_f32(ctx, g_u32(ctx, SMALL_DATA(SHAPE_STATE)) + SHAPEST_FRAME);
        guest_call(ctx, 0x8039442Cu, pos_motion, pos_key, nrm_motion, nrm_key, g_u32(ctx, model), out);
    } else {
        g_w32(ctx, out, g_u32(ctx, model));
    }
    port_frame_leave(ctx, 0x10);
}

/** 80394898 (unnamed): r3 model, r4 out: pick its vertex chunks (80394334), then advance the state to
 * the next node (803947DC). */
void port_Nj_EnvMapShapeSelectAndAdvance(CPUState* ctx) {
    const u32 model = ctx->gpr[3], out = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, 0x80394334u, model, out);
    guest_call(ctx, 0x803947DCu);
    port_frame_leave(ctx, 0x10);
}

/** 80394240 (unnamed): draw an object tree with shape motion. Per node: push, transform; a node
 * without flag 0x80 draws its model (unless HIDE 8) with the vertex chunks the shape state picks,
 * swapped in for the draw and restored, or advances the state when it has no drawn model; a node
 * with 0x80 draws its model unchanged. Then its child, pop, its sibling. */
void port_Nj_EnvMapShapeTree(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    const u32 sp = frame(ctx, 0x20, 28, 0x10);
    const u32 table = g_u32(ctx, SMALL_DATA(DRAW_TABLE));
    do {
        guest_call(ctx, K_PushMatrix);
        guest_call(ctx, K_Transform, node);
        const u32 flags = g_u32(ctx, node);
        if (!(flags & 0x80)) {
            const u32 model = g_u32(ctx, node + NJ_OBJ_MODEL);
            if (model && !(flags & 8)) {
                guest_call(ctx, 0x80394898u, model, sp + STK_DRAW_VERTS);
                const u32 saved = g_u32(ctx, model);
                g_w32(ctx, model, g_u32(ctx, sp + STK_DRAW_VERTS));
                guest_call(ctx, g_u32(ctx, table + DRAWTAB_MODEL), model);
                g_w32(ctx, model, saved);
            } else {
                guest_call(ctx, 0x803947DCu);
            }
        } else if (g_u32(ctx, node + NJ_OBJ_MODEL) && !(flags & 8)) {
            guest_call(ctx, g_u32(ctx, table + DRAWTAB_MODEL), g_u32(ctx, node + NJ_OBJ_MODEL));
        }
        if (g_u32(ctx, node + NJ_OBJ_CHILD)) guest_call(ctx, 0x80394240u, g_u32(ctx, node + NJ_OBJ_CHILD));
        guest_call(ctx, K_PopMatrix);
        node = g_u32(ctx, node + NJ_OBJ_SIBLING);
    } while (node);
    port_frame_leave(ctx, 0x20);
}

/** 803941AC NJ_FN_ENVMAP_WALK3 (unnamed): r3 object, r4 motion, r5 shape motion (or 0), f1 frame,
 * r6 stored at drawer table +0xC (the model drawer). Set the motion (80385FE0); without a shape
 * motion draw the motion tree (Nj_DrawMotionTree), else select shape state 0, set it up for the shape
 * at the frame and draw the tree with shapes (80394240). */
void port_NJ_FN_ENVMAP_WALK3(CPUState* ctx) {
    const u32 object = ctx->gpr[3], motion = ctx->gpr[4], shape = ctx->gpr[5], drawer = ctx->gpr[6];
    const f64 at_frame = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x20);
    save_double(ctx, sp + 0x18, 31);
    for (u32 r = 28; r < 32; r++) g_w32(ctx, sp + 8 + (r - 28) * 4, ctx->gpr[r]);
    const u32 table = g_u32(ctx, SMALL_DATA(DRAW_TABLE));
    guest_call(ctx, K_SetMotion, motion);
    g_w32(ctx, table + DRAWTAB_MODEL, drawer);
    if (!shape) {
        guest_call(ctx, K_DrawMotionTree, object);
    } else {
        guest_call(ctx, 0x80394878u, 0);
        ctx->fpr[1] = at_frame;
        guest_call(ctx, 0x80394818u, shape);
        guest_call(ctx, 0x80394240u, object);
    }
    port_frame_leave(ctx, 0x20);
}

/** 80394068 NJ_FN_ENVMAP_OBJECT_TREE (unnamed): r3 object: per node push, transform, the motion hook
 * (-0x3110) if set, draw the model through the drawer table unless HIDE (8), the child, pop, the
 * sibling. */
void port_NJ_FN_ENVMAP_OBJECT_TREE(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC);
    do {
        guest_call(ctx, K_PushMatrix);
        guest_call(ctx, K_Transform, node);
        const u32 hook = g_u32(ctx, SMALL_DATA(MOTION_HOOK));
        if (hook) guest_call(ctx, hook, node);
        if (g_u32(ctx, node + NJ_OBJ_MODEL) && !(g_u32(ctx, node) & 8))
            guest_call(ctx, g_u32(ctx, g_u32(ctx, SMALL_DATA(DRAW_TABLE)) + DRAWTAB_MODEL), g_u32(ctx, node + NJ_OBJ_MODEL));
        if (g_u32(ctx, node + NJ_OBJ_CHILD)) guest_call(ctx, 0x80394068u, g_u32(ctx, node + NJ_OBJ_CHILD));
        guest_call(ctx, K_PopMatrix);
        node = g_u32(ctx, node + NJ_OBJ_SIBLING);
    } while (node);
    port_frame_leave(ctx, 0x10);
}

/* NJEnvVertex fields (named in readability round 3). */
enum {
    NJVTX_COLOR = 0x18,   /* u32 ARGB colour of the 32-byte buffer vertex */
    NJVTX_NORMAL_X = 0xC,   /* f32 normal x (constant 0) */
    NJVTX_NORMAL_Y = 0x10,   /* f32 normal y (constant 1) */
    NJVTX_NORMAL_Z = 0x14,   /* f32 normal z (constant 0) */
};

/* NJSrcVertex fields (named in readability round 3). */
enum {
    NJSRCVTX_COLOR = 0xC,   /* u32 ARGB colour of the 16-byte source vertex */
};

/** 80394108 NJ_FN_ENVMAP_SHAPE (unnamed): r3 record {out, source, count}: 0x23 vertex chunks. Each
 * 16-byte source vertex {position, u32 ARGB} goes through Nj_CalcPoint (80386F90) into a 32-byte
 * buffer vertex, its colour kept at +0x18 and the constant normal (0, 1, 0) at +0xC. */
void port_NJ_FN_ENVMAP_SHAPE(CPUState* ctx) {
    const u32 record = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    port_save_fpr(ctx, sp + 0x30, 31);
    port_save_fpr(ctx, sp + 0x20, 30);
    for (u32 r = 29; r < 32; r++) g_w32(ctx, sp + 0x14 + (r - 29) * 4, ctx->gpr[r]);
    s32 count = g_s32(ctx, record + 8);
    u32 src = g_u32(ctx, record + 4), dst = g_u32(ctx, record);
    const u32 zero = g_u32(ctx, G_U32_00000000_54F8), one = g_u32(ctx, G_U32_3F800000);
    while (count-- > 0) {
        guest_call(ctx, K_CalcPoint, 0, src, dst);
        g_w32(ctx, dst + NJVTX_COLOR, g_u32(ctx, src + NJSRCVTX_COLOR));
        src += 0x10;
        g_w32(ctx, dst + NJVTX_NORMAL_X, zero);
        g_w32(ctx, dst + NJVTX_NORMAL_Y, one);
        g_w32(ctx, dst + NJVTX_NORMAL_Z, zero);
        dst += 0x20;
    }
    restore_ps1(ctx, sp + 0x30, 31);
    restore_ps1(ctx, sp + 0x20, 30);
    port_frame_leave(ctx, 0x40);
}

/* NJFloatColor fields (named in readability round 3). */
enum {
    NJFCOLOR_B = 0xC,   /* f32 blue of the {a, r, g, b} float colour */
};

/** 80386458 NJ_FN_FLOATS_TO_RGBA (leaf, unnamed): r3 {a, r, g, b} floats -> r4 RGBA8 through GQR1
 * set to 0x08040804 (u8, scale 8): a to +3, r g to +0 +1, b to +2. The recompiler's own quantized
 * stores, so rounding and clamping are the original's. */
void port_NJ_FN_FLOATS_TO_RGBA(CPUState* ctx) {
    const u32 src = ctx->gpr[3], dst = ctx->gpr[4];
    ctx->gpr[0] = 0x08040804u;
    ctx->gqr[1] = 0x08040804u;
    ctx->fpr[0] = ctx->ps1[0] = (f64)rd_f32(ctx, src);
    ppc_psq_store(ctx, 0, dst + 3, true, 1, false, 0x80386468u);
    ppc_psq_load(ctx, 0, src + 4, false, 0, false, 0x8038646Cu);
    ppc_psq_store(ctx, 0, dst, false, 1, false, 0x80386470u);
    ctx->fpr[0] = ctx->ps1[0] = (f64)rd_f32(ctx, src + NJFCOLOR_B);
    ppc_psq_store(ctx, 0, dst + 2, true, 1, false, 0x80386478u);
}

/** 80386480 NJ_FN_RGBA_TO_FLOATS (leaf, unnamed): the reverse of 80386458. */
void port_NJ_FN_RGBA_TO_FLOATS(CPUState* ctx) {
    const u32 src = ctx->gpr[3], dst = ctx->gpr[4];
    ctx->gpr[0] = 0x08040804u;
    ctx->gqr[1] = 0x08040804u;
    ppc_psq_load(ctx, 0, src + 3, true, 1, false, 0x8038648Cu);
    wr_f32(ctx, dst, (f32)ctx->fpr[0]);
    ppc_psq_load(ctx, 0, src, false, 1, false, 0x80386494u);
    ppc_psq_store(ctx, 0, dst + 4, false, 0, false, 0x80386498u);
    ppc_psq_load(ctx, 0, src + 2, true, 1, false, 0x8038649Cu);
    wr_f32(ctx, dst + NJFCOLOR_B, (f32)ctx->fpr[0]);
}

/** 80020C34 PSO3_Float_Round4: round f1 (8034CA38), then to single precision. */
void port_Float_Round4(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, 0x8034CA38u);
    ctx->fpr[1] = (f64)(f32)ctx->fpr[1];
    ctx->ps1[1] = ctx->fpr[1];                       /* frsp sets both lanes */
    port_frame_leave(ctx, 0x10);
}

/* ---- textures ---- */

/** 800FD174 PSO3_psoLoadTexturePvmFile (79 instructions). r3 file name, r4 texture list: add the
 * extension when the name has none (8008C574 / Filename_ReplaceExt with the r2-0x67F0 string), read
 * the file whole (the temporary buffer "TBinModel_NORMAL"-style key at 803EFB6C, or a SysAlloc2 block
 * when its sectors exceed 0x37000) and upload it as a GVM to the list (Gvr_UploadToGX). Returns the
 * upload's result, -1 when the file is missing or no memory; a failure is reported. */
void port_psoLoadTexturePvmFile(CPUState* ctx) {
    const u32 name = ctx->gpr[3], texlist = ctx->gpr[4];
    const u32 sp = frame(ctx, 0x60, 28, 0x50);
    const u32 ext = CONST_POOL(-0x67F0);
    s32 result;
    guest_call(ctx, PSO3_Frame_RunForever);
    guest_call(ctx, SDK_strncpy, sp + 8, name, 0x40);
    if (guest_call(ctx, PSO3_Str_CompareThunk2, sp + 8, ext)) guest_call(ctx, PSO3_Filename_ReplaceExt, 0, sp + 8, ext);
    const s32 size = (s32)guest_call(ctx, PSO3_File_GetSizeImpl, sp + 8);
    if (size <= 0) {
        no_float_args(ctx);
        guest_call(ctx, PSO3_Nop, G_STR_PSO_LOAD_TEXTURE_PVM_FILE_PCT_S_FILE, name);
        result = -1;
    } else {
        const s32 bytes = (s32)((u32)((size + 0x7FF) / 0x800) << 11);
        int allocated = 0;
        u32 buffer;
        if (bytes > 0x37000) {
            buffer = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, (u32)bytes);
            if (!buffer) { ctx->gpr[3] = 0xFFFFFFFFu; port_frame_leave(ctx, 0x60); return; }
            allocated = 1;
        } else {
            buffer = guest_call(ctx, PSO3_TmpBuf_Alloc, G_STR_LOAD_TEXTURE_PVM);
        }
        guest_call(ctx, PSO3_TGStream_gsSctLoadFile, sp + 8, buffer);
        result = (s32)guest_call(ctx, PSO3_Gvr_UploadToGX_8038C7E0, buffer, texlist);
        if (allocated) guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buffer);
        else guest_call(ctx, PSO3_TmpBuf_ReleaseByKey, G_STR_LOAD_TEXTURE_PVM);
        if (result < 0) { no_float_args(ctx); guest_call(ctx, PSO3_Nop, G_STR_PSO_LOAD_TEXTURE_PVM_FILE_PCT_S_LOAD, name); }
    }
    ctx->gpr[3] = (u32)result;
    port_frame_leave(ctx, 0x60);
}

/** 800493D0 PSO3_LoadPvmFileTls_Thunk2 / 802BDF94 PSO3_LoadPvmFileTls_Thunk: load one texture archive
 * (800FD360) into a global. */
void port_LoadPvmFileTls_Thunk2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_GAME_BORDER_TEXLIST, guest_call(ctx, PSO3_LoadPvmFileTls, G_STR_HA_U032_KAGE_GVM));
    port_frame_leave(ctx, 0x10);
}
void port_LoadPvmFileTls_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_EF_BOSS_GVM_TEXTURE, guest_call(ctx, PSO3_LoadPvmFileTls, G_STR_EF_BOSS_GVM));
    port_frame_leave(ctx, 0x10);
}

/** 802D1870 PSO3_Record_CopyVariable (leaf). r3 vertex chunk list, r4 destination, r5 its capacity in
 * words. Copies the first chunk's header and its count of 16-byte vertices, then the terminating word.
 * The original's checks are traps that never return: a chunk bigger than the capacity (size + 4 >
 * r5), or a terminator other than 0xFF. Kept as they are. */
void port_Record_CopyVariable(CPUState* ctx) {
    const u32 src = ctx->gpr[3], dst = ctx->gpr[4];
    const s32 capacity = (s32)ctx->gpr[5];
    const u32 head = g_u32(ctx, src);
    g_w32(ctx, dst, head);
    const u32 second = g_u32(ctx, src + 4);
    g_w32(ctx, dst + 4, second);
    if (capacity < (s32)((head >> 16) + 4)) for (;;) {}                /* the original's trap */
    u32 p = src + 8, q = dst + 8;
    for (u32 n = second >> 16; n; n--, p += 0x10, q += 0x10)
        for (u32 k = 0; k < 0x10; k += 4) g_w32(ctx, q + k, g_u32(ctx, p + k));
    const u32 end = g_u32(ctx, p);
    g_w32(ctx, q, end);
    if ((s32)end != 0xFF) for (;;) {}                                    /* the original's trap */
    ctx->gpr[3] = second >> 16;
}

/** 802D170C PSO3_Model_IteratePrimitives (89 instructions). r3 chunk model {vertex chunks, polygon
 * list}, r4 callback, r5 its argument. Copies the vertex chunk to the stack (0x100 words) and walks the
 * polygon list: a texture command (type 8) clears its flag bits 0x3000 in place and selects the
 * texture (low 13 bits of the next halfword); the strip chunk after it is walked strip by strip, and
 * every vertex calls back(texture, position, normal, &uv, &uv + 2, argument). Other chunks are
 * skipped (802D1940). Finally the model is drawn once (80393AA4) with the stack copy swapped in. */
void port_Model_IteratePrimitives(CPUState* ctx) {
    const u32 model = ctx->gpr[3], callback = ctx->gpr[4], argument = ctx->gpr[5];
    const u32 sp = frame(ctx, 0x430, 26, 0x418);
    const u32 copy = sp + 0xC, cursor = sp + 8;
    g_w32(ctx, cursor, g_u32(ctx, model + 4));
    guest_call(ctx, PSO3_Record_CopyVariable, g_u32(ctx, model), copy, 0x100);
    for (;;) {
        const u32 at = g_u32(ctx, cursor);
        const u32 type = (u32)g_s16(ctx, at) & 0xFF;
        if (type == 0xFF) break;
        if (type != 8) { guest_call(ctx, PSO3_ScriptStream_SkipValue, cursor); continue; }
        g_w16(ctx, at, (u32)g_s16(ctx, at) & 0xFFFFCFFFu);
        const u32 texture = (u32)g_s16(ctx, at + 2) & 0x1FFF;
        guest_call(ctx, PSO3_ScriptStream_SkipValue, cursor);
        u32 p = g_u32(ctx, cursor) + 4;
        g_w32(ctx, cursor, p);
        u32 strips = (u32)g_s16(ctx, p) & 0x1FFF;
        g_w32(ctx, cursor, p + 2);
        for (; strips & 0xFFFF; strips--) {
            s32 corners = g_s16(ctx, g_u32(ctx, cursor));
            if (corners < 0) corners = (s16)-corners;
            g_w32(ctx, cursor, g_u32(ctx, cursor) + 2);
            for (; (s16)corners != 0; corners--) {
                const u32 v = g_u32(ctx, cursor);
                const u32 uv = v + 2;
                g_w32(ctx, cursor, uv);
                const u32 index = (u32)g_s16(ctx, v) << 2;
                guest_call(ctx, callback, texture, copy + ((index + 2) << 2), copy + ((index + 5) << 2), uv, uv + 2, argument);
                g_w32(ctx, cursor, g_u32(ctx, cursor) + 4);
            }
        }
    }
    const u32 saved = g_u32(ctx, model);
    g_w32(ctx, model, copy);
    guest_call(ctx, 0x80393AA4u, model);
    g_w32(ctx, model, saved);
    port_frame_leave(ctx, 0x430);
}

/** 802CFA34 PSO3_Model_IteratePrimitivesWithTexList_Thunk: r3 model, r4 argument. With the card model
 * texture switch on (-0x400C set, bit 1 of -0x3214), 802CFA8C(-0x400C, model, argument); otherwise
 * 802D1A08(model, argument). */
void port_Model_IteratePrimitivesWithTexList_Thunk(CPUState* ctx) {
    const u32 model = ctx->gpr[3], argument = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    const u32 other = g_u32(ctx, G_NEWOBJ_FIRST_INSTANCE);
    if (other && (g_u32(ctx, G_NJ_DRAW_MODE) & 1)) guest_call(ctx, PSO3_Nj_GetMatrix_Thunk2, other, model, argument);
    else guest_call(ctx, PSO3_Model_IteratePrimitivesWithTexList, model, argument);
    port_frame_leave(ctx, 0x10);
}

/** 80227B6C PSO3_TCardModTex_GetTexList_Thunk: r3 card model texture object, r4 texture list
 * {list, count}. When it has a texture (80227EE0), the list holds exactly one entry and that entry has
 * no texture yet: give it the object's texture, reset +0x28 = -1 and +0x24 = 0, return 1; else 0. */
void port_TCardModTex_GetTexList_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], list = ctx->gpr[4];
    frame(ctx, 0x10, 30, 8);
    u32 result = 0;
    if (guest_call(ctx, PSO3_TCardModTex_GetLoadedTexList_80227EE0, self) && list && g_u32(ctx, list + TEXLIST_COUNT) == 1 && !g_u32(ctx, g_u32(ctx, list) + TEXENTRY_ATTRIBUTES)) {
        const u32 texture = g_u32(ctx, guest_call(ctx, PSO3_TCardModTex_GetLoadedTexList_80227EE0, self));
        g_w32(ctx, g_u32(ctx, list) + TEXENTRY_ATTRIBUTES, g_u32(ctx, texture + TEXENTRY_ATTRIBUTES));
        g_w32(ctx, self + 0x28, 0xFFFFFFFFu);
        g_w8(ctx, self + TEXSLOT_STATE, 0);
        result = 1;
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

/** 80315AB4 PSO3_EffSlot_DispatchAndSetTexList: r3 effect slot: its vtable +0x28 (with +0x10) gives a
 * texture record; when it does, set up its texture (8019620C with the u8s at +0x17 / +0x16 and +0x10),
 * the texture list -0x39A0 (80388E20) and texture +4 (80388E3C). */
void port_EffSlot_DispatchAndSetTexList(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC);
    const u32 record = guest_call(ctx, g_u32(ctx, g_u32(ctx, self + 0xC) + 0x28), self, g_u32(ctx, self + 0x10));
    if (record) {
        guest_call(ctx, PSO3_EffSlot_Dispatch, g_u8(ctx, record + 0x17), g_u32(ctx, record + 0x10), g_u8(ctx, record + 0x16), 0, 0, 0);
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_NJ_TEXLIST_D));
        guest_call(ctx, PSO3_Nj_SetTextureNum_80388E3C, g_u32(ctx, record + 4));
    }
    port_frame_leave(ctx, 0x10);
}

/** 802E4F38 PSO3_Object_ProcessTime2: run 802E4F90 on the object at -0x3CA0 when there is one. */
void port_Object_ProcessTime2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 object = g_u32(ctx, G_BLOCK_FILE_HANDLE);
    if (object) guest_call(ctx, PSO3_Object_ClearWhenSet, object);
    port_frame_leave(ctx, 0x10);
}
