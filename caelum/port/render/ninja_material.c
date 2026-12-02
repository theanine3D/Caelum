/* ninja_material.c - Sega's Ninja library, a mesh's material: its material commands, then the
 * blend / depth / alpha-test state the mesh is drawn with (rendering port; see port.h
 * for the rules of a port, layout.h for the addresses).
 *
 * PSO3_Nj_ApplyMeshMaterial(mesh) (original: 0x8038A4F8). mesh +0 = a list of 8-byte material
 * commands {u8 kind, .., u32 argument at +4}, +4 = their count. Each command first goes through
 * NJ_FN_MAT_LOOKUP(kind, argument) (it compares with Ninja's GX state cache and returns what to
 * apply, 0 = nothing changed); a non-zero result is applied by the handler for that kind
 * (NJ_MAT_HANDLERS[kind](argument, result)).
 *
 * Then the GPU state. The words used (all FLAGGED where marked - named from their use here):
 *   render mode (NJ_RENDER_MODE) bits: 1 = the model is in the opaque list, 0x10 / 0x20 = compare
 *     the environment value (NJ_ENV_VALUE) with r2-0x1FF0 / r2-0x1FEC, 0x400 = always blend with
 *     depth writes off, 0x8000 = use the alternative blend word (NJ_ALT_BLEND) / a textured
 *     opaque pass, 0x800000 = depth test only (no blending), 0x1000000 = alpha test with the
 *     game's reference (NJ_ALPHA_REF);
 *   the GX cache (NJ_GX_CACHE) +0x7C = a material is set, +0x80 = its blend word (bits 14-15 the
 *     blend type, 11-13 source factor, 8-10 destination factor, 0-7 logic op), +0x84 = a texture
 *     is set, +0x88 = the texture number (low 13 bits) in the current texture list;
 *   a texture object (texture list entry +8 -> +0xC): +4 = its format (0xE = CMPR), +0x1C bit
 *     0x40000000 = it has alpha (FLAGGED).
 * A mesh that should be drawn in the OTHER pass is marked "skip" (draw flag 4) instead. */
#include "port.h"
#include "layout.h"
/* NjTexListCtx fields (named in readability round 3). */
enum {
    TLCTX_LIST_PTR = 0x20,   /* -> the texture list (12-byte entries) */
};

/* Texture fields (named in readability round 3). */
enum {
    TEX_GX_HEADER = 0xC,   /* -> GX texture header of a texture */
};


enum { DRAW_TRANSLUCENT = 2, DRAW_SKIP = 4, DRAW_ALL = 8 };

/* NJ_RENDER_MODE bits (see the file comment) */
enum {
    RM_OPAQUE_LIST = 1, RM_ENV_CMP_A = 0x10, RM_ENV_CMP_B = 0x20, RM_BLEND_NO_ZWRITE = 0x400,
    RM_ALT_BLEND = 0x8000, RM_ZTEST_ONLY = 0x800000, RM_ALPHA_TEST = 0x1000000
};
/* NJ_GX_CACHE field offsets */
enum { GXC_MATERIAL_SET = 0x7C, GXC_BLEND_WORD = 0x80, GXC_TEXTURE_SET = 0x84, GXC_TEXTURE_NO = 0x88 };
/* texture object fields */
enum { TEXOBJ_FORMAT = 4, TEXOBJ_FLAGS = 0x1C, TEX_FORMAT_CMPR = 0xE, TEX_HAS_ALPHA = 0x40000000 };
/* GX blend factors / compare functions used below */
enum { GX_BL_SRCALPHA = 4, GX_BL_INVSRCALPHA = 5, GX_LOGIC_SET = 0xF, GX_CMP_LEQUAL = 3, GX_CMP_LESS = 1, GX_CMP_ALWAYS = 7 };

static f32 f32_at(CPUState* ctx, u32 a) { union { u32 u; f32 f; } x = { mem_read32(ctx, a) }; return x.f; }

static u32 blend(CPUState* ctx, u32 type, u32 src, u32 dst, u32 op) {
    return guest_call(ctx, PSO3_GXSetBlendMode, type, src, dst, op);
}
static u32 zmode(CPUState* ctx, u32 compare_before_texture, u32 test, u32 func, u32 write) {
    guest_call(ctx, PSO3_GXSetZCompLoc, compare_before_texture);
    return guest_call(ctx, PSO3_GXSetZMode, test, func, write);
}

/* the texture object of the cached texture number */
static u32 texture_object(CPUState* ctx) {
    const u32 list = mem_read32(ctx, mem_read32(ctx, mem_read32(ctx, NJ_TEXLIST_PTR) + TLCTX_LIST_PTR));
    const u32 n = mem_read32(ctx, NJ_GX_CACHE + GXC_TEXTURE_NO) & 0x1FFFu;
    return mem_read32(ctx, mem_read32(ctx, list + n * 0xC + 8) + TEX_GX_HEADER);
}

/* a translucent-pass mesh met in the opaque pass (or the reverse, with mode_bit 2): mark it skip.
 * Returns 1 when marked; *r3 = what the original leaves in r3 then. */
static int defer(CPUState* ctx, int check_all, u32 mode_bit, u32* r3) {
    const u32 fl = mem_read32(ctx, NJ_DRAW_FLAGS);
    if (check_all && (fl & DRAW_ALL)) return 0;
    if (!(fl & DRAW_TRANSLUCENT)) return 0;
    const u32 m = mem_read32(ctx, NJ_DRAW_MODE) & mode_bit;
    if (!m) return 0;
    mem_write32(ctx, NJ_DRAW_FLAGS, fl | DRAW_SKIP);
    *r3 = (mode_bit == 1 && check_all) ? m : fl;
    return 1;
}

/* choose and set the GX blend / depth / alpha-test state for the mesh; returns what the original leaves in r3 */
static u32 apply_state(CPUState* ctx) {
    const u32 rm = mem_read32(ctx, NJ_RENDER_MODE);
    if (mem_read32(ctx, NJ_FOG_FLAGS) & 2)                     /* fog pass: no blending */
        return blend(ctx, 0, 0, 0, 0);
    if (rm & RM_ZTEST_ONLY)                                         /* depth test only */
        return zmode(ctx, 0, 1, GX_CMP_ALWAYS, 0);
    /* no texture: blend and depth from the cached material word */
    const u32 has_tex = mem_read32(ctx, NJ_GX_CACHE + GXC_TEXTURE_SET);
    if (!has_tex) {
        u32 v = mem_read32(ctx, NJ_GX_CACHE + GXC_BLEND_WORD);
        if (rm & RM_ALT_BLEND) v = mem_read32(ctx, NJ_ALT_BLEND);
        const u32 type = (v >> 14) & 3;
        blend(ctx, type, (v >> 11) & 7, (v >> 8) & 7, v & 0xFF);
        return type ? zmode(ctx, 0, 1, GX_CMP_LEQUAL, 0) : zmode(ctx, 0, 1, GX_CMP_LESS, 1);
    }
    /* textured: nothing to do without a material */
    if (!mem_read32(ctx, NJ_GX_CACHE + GXC_MATERIAL_SET)) return 0;
    const u32 v = mem_read32(ctx, NJ_GX_CACHE + GXC_BLEND_WORD);
    const u32 type = (v >> 14) & 3, src = (v >> 11) & 7, dst = (v >> 8) & 7, op = v & 0xFF;
    u32 r3 = 0;
    if (rm & RM_BLEND_NO_ZWRITE) {                                          /* blend, no depth writes */
        blend(ctx, type, src, dst, op);
        return zmode(ctx, 0, 1, GX_CMP_LEQUAL, 0);
    }
    if (rm & RM_OPAQUE_LIST) {
        if (rm & RM_ALT_BLEND) {
            int write_depth_off = 1;
            if (defer(ctx, 1, 1, &r3)) return r3;
            const f32 env = f32_at(ctx, NJ_ENV_VALUE);
            if ((rm & RM_ENV_CMP_A) && g_f32(ctx, GUEST_R2 - 0x1FF0) != env) write_depth_off = 0;
            if ((rm & RM_ENV_CMP_B) && g_f32(ctx, GUEST_R2 - 0x1FEC) != env) write_depth_off = 0;
            const u32 tex = texture_object(ctx);
            guest_call(ctx, PSO3_GXSetZCompLoc, 0);
            if (write_depth_off) {
                guest_call(ctx, PSO3_GXSetZMode, 1, GX_CMP_LEQUAL, 0);
                guest_call(ctx, NJ_FN_SET_ALPHA_REF, 0);
            } else if (mem_read32(ctx, tex + TEXOBJ_FORMAT) == TEX_FORMAT_CMPR) {
                zmode(ctx, 0, 1, GX_CMP_LEQUAL, 1);
                guest_call(ctx, NJ_FN_SET_ALPHA_REF, 0);
            } else {
                guest_call(ctx, PSO3_GXSetZMode, 1, GX_CMP_LEQUAL, 1);
            }
            return blend(ctx, type, src, dst, op);
        }
        if (defer(ctx, 0, 1, &r3)) return r3;
        return blend(ctx, type, src, dst, op);
    }
    if (type == 0) {                                            /* opaque material */
        const u32 tex = texture_object(ctx);
        if (mem_read32(ctx, tex + TEXOBJ_FORMAT) == TEX_FORMAT_CMPR && !(mem_read32(ctx, tex + TEXOBJ_FLAGS) & TEX_HAS_ALPHA)) {
            blend(ctx, 0, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LOGIC_SET);
            return zmode(ctx, 1, 1, GX_CMP_LESS, 1);
        }
        guest_call(ctx, PSO3_GXSetAlphaCompare, GX_CMP_ALWAYS, 0, 0, GX_CMP_ALWAYS, 0);
        blend(ctx, 1, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, 0);
        return zmode(ctx, 0, 1, GX_CMP_LEQUAL, 1);
    }
    /* a blending material */
    const u32 tex = texture_object(ctx);
    if (mem_read32(ctx, tex + TEXOBJ_FORMAT) == TEX_FORMAT_CMPR && src == GX_BL_SRCALPHA && dst == GX_BL_INVSRCALPHA && (mem_read32(ctx, tex + TEXOBJ_FLAGS) & TEX_HAS_ALPHA)) {
        if (defer(ctx, 1, 2, &r3)) return r3;
        blend(ctx, 0, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LOGIC_SET);
        zmode(ctx, 0, 1, GX_CMP_LEQUAL, 1);
        return guest_call(ctx, NJ_FN_SET_ALPHA_REF, mem_read32(ctx, NJ_ALPHA_REF) & 0xFF);
    }
    {   /* (the original's defer here leaves r3 = 0) */
        u32 ignored;
        if (defer(ctx, 1, 1, &ignored)) return 0;
    }
    /* the original also requires r3 == 0 here, which always holds (the fog test above left it 0) */
    if (rm & RM_ALPHA_TEST) {
        blend(ctx, type, src, dst, op);
        zmode(ctx, 0, 1, GX_CMP_LEQUAL, 1);
        return guest_call(ctx, NJ_FN_SET_ALPHA_REF, mem_read32(ctx, NJ_ALPHA_REF) & 0xFF);
    }
    blend(ctx, type, src, dst, op);
    zmode(ctx, 0, 1, GX_CMP_LEQUAL, 0);
    return guest_call(ctx, NJ_FN_SET_ALPHA_REF, 0);
}

void port_Nj_ApplyMeshMaterial(CPUState* ctx) {
    /* step 1: save r26-r31 in the frame, like the original prologue */
    const u32 mesh = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 26; r <= 31; r++) mem_write32(ctx, f + 8 + (r - 26) * 4, ctx->gpr[r]);   /* _savegpr_26 */
    /* step 2: run every material command that changes the cached GX state */
    u32 cmd = mem_read32(ctx, mesh);
    for (s32 n = (s32)mem_read32(ctx, mesh + 4); n > 0; n--, cmd += 8) {
        const u32 kind = mem_read8(ctx, cmd), arg = mem_read32(ctx, cmd + 4);
        const u32 what = guest_call(ctx, NJ_FN_MAT_LOOKUP, kind, arg);
        if (what) guest_call(ctx, mem_read32(ctx, NJ_MAT_HANDLERS + 4 * mem_read8(ctx, cmd)), mem_read32(ctx, cmd + 4), what);
    }
    /* step 3: set blend / depth / alpha test */
    const u32 r3 = apply_state(ctx);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r3;
}
