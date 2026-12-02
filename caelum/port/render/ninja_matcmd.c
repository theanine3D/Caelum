/* ninja_matcmd.c - Sega's Ninja library, the material command handlers (rendering ports,
see port.h for the rules of a port, layout.h for the addresses).
 *
 * A mesh's material is a list of commands {u8 kind, .., u32 value}; ApplyMeshMaterial
 * (ninja_material.c) asks the GX state cache (NJ_FN_MAT_LOOKUP) whether the value changed and, if
 * so, calls the handler of that kind (NJ_MAT_HANDLERS) with (value, what changed). Kinds 3 and 11
 * have no handler. The handlers turn the packed value into GX calls; several also record it in
 * the GX state cache (NJ_GX_CACHE). With render-mode bit 0x80000 the game reserves the first
 * colour channels / texgens / TEV stages for its own use (counts at cache +0x73..+0x78) and the
 * material's are placed after them, with hooks (NJ_HOOK_*) that set the reserved ones up.
 *
 * NJ_FOG_FLAGS bit 2, which also turns the fog off for model draws (DrawBegin), here means
 * "lighting off, the alternative material colour" - FLAGGED: the word is a general draw-flags word
 * and its layout.h name is narrower than its use. */
#include "port.h"
#include "layout.h"

/* Byte / word offsets inside the GX state cache (NJ_GX_CACHE). */
enum {
    GXC_MAT_COLOUR = 0x60,      /* RGBA bytes of the material colour (kind 5) */
    GXC_MAT_COLOUR2 = 0x64,     /* RGBA bytes of kind 6 */
    GXC_MAT_COLOUR3 = 0x68,     /* RGBA bytes of kind 7 */
    GXC_CHANS_N = 0x70,         /* material's colour channel count */
    GXC_TEXGENS_N = 0x71,       /* material's texgen count */
    GXC_TEVS_N = 0x72,          /* material's TEV stage count */
    GXC_CHANS_RESERVED = 0x73,  /* reserved colour channels (render mode 0x80000) */
    GXC_TEXGENS_RESERVED = 0x74,
    GXC_TEVS_RESERVED = 0x75,
    GXC_CHANS_EXTRA = 0x76,     /* extra channels placed after the material's */
    GXC_TEXGENS_EXTRA = 0x77,
    GXC_TEVS_EXTRA = 0x78,
    GXC_CHANS_TOTAL = 0x79,     /* totals sent to GX */
    GXC_TEXGENS_TOTAL = 0x7A,
    GXC_TEVS_TOTAL = 0x7B,
    GXC_CHANGED = 0x7C,         /* bit 0 blend, bit 1 texture, bit 2 counts: changed */
    GXC_BLEND = 0x80,
    GXC_TEXGEN_COUNT = 0x84,
    GXC_TEXTURE = 0x88,
    GXC_RESEND_TEV = 0x58,      /* set to -1: send again */
    GXC_RESEND_TEXGEN = 0x5C
};

static u32 cache8(CPUState* ctx, u32 off) { return mem_read8(ctx, NJ_GX_CACHE + off); }
static void cache_or(CPUState* ctx, u32 off, u32 bits) {
    mem_write32(ctx, NJ_GX_CACHE + off, mem_read32(ctx, NJ_GX_CACHE + off) | bits);
}
static void store_bytes(CPUState* ctx, u32 at, u32 v) {
    for (u32 i = 0; i < 4; i++) mem_write8(ctx, at + i, (v >> (24 - 8 * i)) & 0xFF);
}
static bool reserved_slots(CPUState* ctx) { return (mem_read32(ctx, NJ_RENDER_MODE) & 0x80000u) != 0; }

/* kind 0 (original: 0x8038A284): GXSetVtxAttrFmt(format 0, attribute, component count, component
 * type, fraction bits) - value = {u8 -, u8 attribute, 4 bits count, 4 bits type, u8 fraction} */
void port_Nj_MatVtxAttrFmt(CPUState* ctx) {
    const u32 v = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 0, mem_read32(ctx, NJ_GX_ATTR_TABLE + 4 * ((v >> 16) & 0xFF)),
               mem_read32(ctx, NJ_GX_COMP_COUNTS + 4 * ((v >> 12) & 0xF)),
               mem_read32(ctx, NJ_GX_COMP_TYPES + 4 * ((v >> 8) & 0xF)), v & 0xFF);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x80389C30, unnamed) the 2-bit field `index` of a packed word */
void port_Nj_Field2(CPUState* ctx) { ctx->gpr[3] = (ctx->gpr[3] >> ((ctx->gpr[4] << 1) & 0x3F)) & 3; }

/* kind 1 (original: 0x80389C7C): the vertex descriptor - 2 bits each (none / direct / index8 /
 * index16) for position (field 1), normal (2), colour 0 (3) and texture coordinate 0 (5) */
void port_Nj_MatVtxDesc(CPUState* ctx) {
    const u32 v = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    guest_call(ctx, PSO3_GXClearVtxDesc);
    static const u32 attr[4] = {9, 0xA, 0xB, 0xD}, field[4] = {1, 2, 3, 5};
    for (u32 i = 0; i < 4; i++)
        guest_call(ctx, PSO3_GXSetVtxDesc, attr[i], guest_call(ctx, NJ_FN_FIELD2, v, field[i]));
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x80389D08, unnamed) colour channel ch and its alpha channel ch + 2 for a material:
 * lighting on unless value bit 0x100, ambient from the vertex with 0x1000, material colour from
 * the vertex with 0x800 (never in render modes 0x10/0x20); light mask, diffuse and attenuation
 * functions from Ninja's globals. With draw flag 2 only channel 4 (COLOR0A0), unlit, is set. */
void port_Nj_MatChannel(CPUState* ctx) {
    const u32 ch = ctx->gpr[3], v = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + 0x14 + (r - 29) * 4, ctx->gpr[r]);
    const u32 lit = (v & 0x100) ? 0 : 1, amb = (v & 0x1000) ? 1 : 0;
    if (mem_read32(ctx, NJ_FOG_FLAGS) & 2) {
        guest_call(ctx, PSO3_GXSetChanCtrl, 4, 0, 0, 0, 0, 2, 2);
    } else {
        const u32 mat = (mem_read32(ctx, NJ_RENDER_MODE) & 0x30) ? 0 : ((v & 0x800) ? 1 : 0);
        guest_call(ctx, PSO3_GXSetChanCtrl, ch, lit, amb, mat, mem_read32(ctx, NJ_LIGHT_MASK),
                   mem_read32(ctx, NJ_DIFFUSE_FN), mem_read32(ctx, NJ_ATTN_FN));
        guest_call(ctx, PSO3_GXSetChanCtrl, ch + 2, 0, amb, mat, mem_read32(ctx, NJ_LIGHT_MASK),
                   mem_read32(ctx, NJ_DIFFUSE_FN), mem_read32(ctx, NJ_ATTN_FN));
    }
    port_frame_leave(ctx, 0x20);
}

/* one of the three counts of kind 2: with reserved slots the material's n go after the reserved
 * `base` (cache byte base_at) and before `extra` more (byte extra_at); n (n_at) and the total
 * (total_at) are recorded, the hook sets the reserved ones up. *extra = the extra count read here
 * (0 without reserved slots). Returns base + n. */
static u32 set_count(CPUState* ctx, u32 n, u32 set_fn, u32 base_at, u32 extra_at, u32 n_at, u32 total_at,
                     u32 hook_base, u32* extra) {
    *extra = 0;
    if (!reserved_slots(ctx)) { guest_call(ctx, set_fn, n); return n; }
    const u32 base = cache8(ctx, base_at);
    *extra = cache8(ctx, extra_at);
    mem_write8(ctx, NJ_GX_CACHE + n_at, n);
    const u32 t = base + n;
    mem_write8(ctx, NJ_GX_CACHE + total_at, (*extra + t) & 0xFF);
    guest_call(ctx, set_fn, (*extra + t) & 0xFF);
    if (base && mem_read32(ctx, hook_base)) guest_call(ctx, mem_read32(ctx, hook_base), 0);
    return t;
}

/* the "after" hook of a count: with extra slots, (base + n) is where they start */
static void after_hook(CPUState* ctx, u32 extra, u32 hook, u32 t) {
    if (extra && mem_read32(ctx, hook)) guest_call(ctx, mem_read32(ctx, hook), t & 0xFF);
}

/* kind 2 (original: 0x80389E14): the counts - value bits 0-1 colour channels (each set by
 * NJ_FN_MAT_CHANNEL), 4-7 texture coordinate generators, 16-19 TEV stages; `what` (the bits that
 * changed) picks which are sent. Records the texgen count (cache +0x84) and marks cache entries
 * +0x5C / +0x58 to be sent again. */
void port_Nj_MatCounts(CPUState* ctx) {
    const u32 v = ctx->gpr[3], what = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 saved[7];
    for (u32 r = 25; r <= 31; r++) {
        saved[r - 25] = ctx->gpr[r];
        mem_write32(ctx, f + 0x14 + (r - 25) * 4, ctx->gpr[r]);   /* _savegpr_25 */
    }
    /* 2026-11-19 (sweep 3, card 12): the original's callee-saved registers during its calls (r30 = value,
     * r31 = what; per count: n, base, extra, base + n, the loop index) - callees save them into their
     * frames and later draws read those stack words. */
    ctx->gpr[30] = v; ctx->gpr[31] = what;
    const bool res = reserved_slots(ctx);
    u32 extra;
    if (what & 0x1903) {
        const u32 n = v & 3;
        ctx->gpr[27] = n;
        if (res) {
            ctx->gpr[26] = cache8(ctx, GXC_CHANS_RESERVED); ctx->gpr[25] = cache8(ctx, GXC_CHANS_EXTRA);
            ctx->gpr[29] = ctx->gpr[26] + n; ctx->gpr[4] = NJ_GX_CACHE;
        } else {
            ctx->gpr[4] = what;
        }
        const u32 t = set_count(ctx, n, PSO3_GXSetNumChans, GXC_CHANS_RESERVED, GXC_CHANS_EXTRA, GXC_CHANS_N, GXC_CHANS_TOTAL, NJ_HOOK_CHANS, &extra);
        for (u32 i = 0; i < n; i++) {
            ctx->gpr[res ? 28 : 29] = i;
            guest_call(ctx, NJ_FN_MAT_CHANNEL, t - n + i, v);
        }
        ctx->gpr[res ? 28 : 29] = n;
        after_hook(ctx, extra, NJ_HOOK_CHANS_AFTER, t);
    }
    if (what & 0xF0) {
        const u32 n = (v >> 4) & 0xF;
        ctx->gpr[25] = n;
        if (res) {
            ctx->gpr[26] = cache8(ctx, GXC_TEXGENS_RESERVED); ctx->gpr[27] = cache8(ctx, GXC_TEXGENS_EXTRA);
            ctx->gpr[29] = ctx->gpr[26] + n; ctx->gpr[4] = NJ_GX_CACHE;
        }
        const u32 t = set_count(ctx, n, PSO3_GXSetNumTexGens, GXC_TEXGENS_RESERVED, GXC_TEXGENS_EXTRA, GXC_TEXGENS_N, GXC_TEXGENS_TOTAL, NJ_HOOK_TEXGENS, &extra);
        after_hook(ctx, extra, NJ_HOOK_TEXGENS_AFTER, t);
        mem_write32(ctx, NJ_GX_CACHE + GXC_RESEND_TEXGEN, 0xFFFFFFFFu);
        cache_or(ctx, GXC_CHANGED, 4);
        mem_write32(ctx, NJ_GX_CACHE + GXC_TEXGEN_COUNT, n);
        ctx->gpr[3] = NJ_GX_CACHE;
    }
    if (what & 0xF0000) {
        const u32 n = (v >> 16) & 0xF;
        if (res) {
            ctx->gpr[25] = cache8(ctx, GXC_TEVS_RESERVED); ctx->gpr[26] = cache8(ctx, GXC_TEVS_EXTRA);
            ctx->gpr[29] = ctx->gpr[25] + n; ctx->gpr[4] = NJ_GX_CACHE;
        }
        const u32 t = set_count(ctx, n, PSO3_GXSetNumTevStages, GXC_TEVS_RESERVED, GXC_TEVS_EXTRA, GXC_TEVS_N, GXC_TEVS_TOTAL, NJ_HOOK_TEVS, &extra);
        after_hook(ctx, extra, NJ_HOOK_TEVS_AFTER, t);
        mem_write32(ctx, NJ_GX_CACHE + GXC_RESEND_TEV, 0xFFFFFFFFu);
        ctx->gpr[3] = NJ_GX_CACHE;
    }
    for (u32 r = 25; r <= 31; r++) ctx->gpr[r] = saved[r - 25];
    port_frame_leave(ctx, 0x30);
}

/* kind 4 (original: 0x8038A254): the blend word (cache +0x80; NJ_ALT_BLEND instead in render mode
 * 0x8000), marked changed (cache +0x7C bit 1) */
void port_Nj_MatBlend(CPUState* ctx) {
    u32 v = ctx->gpr[3];
    if (mem_read32(ctx, NJ_RENDER_MODE) & 0x8000u) v = mem_read32(ctx, NJ_ALT_BLEND);
    mem_write32(ctx, NJ_GX_CACHE + GXC_BLEND, v);
    cache_or(ctx, GXC_CHANGED, 1);
    ctx->gpr[3] = v;
}

/* kind 5 (original: 0x8038A080): the material colour (cache +0x60, RGBA) as GX channel 0's
 * material colour - with draw flag 2 the alternative colour (NJ_ALT_MAT_COLOUR); in render mode
 * 0x10 the colour NJ_ADD_COLOUR (4 floats) instead, in 0x20 the material colour plus it (as floats,
 * through the u8 <-> float helpers) */
void port_Nj_MatColour(CPUState* ctx) {
    const u32 v = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x30);
    store_bytes(ctx, NJ_GX_CACHE + GXC_MAT_COLOUR, v);
    const u32 rm = mem_read32(ctx, NJ_RENDER_MODE);
    if (mem_read32(ctx, NJ_FOG_FLAGS) & 2) {
        mem_write32(ctx, f + 0x14, mem_read32(ctx, NJ_ALT_MAT_COLOUR));
        guest_call(ctx, PSO3_GXSetChanMatColor, 4, f + 0x14);
    } else if (rm & 0x10) {
        guest_call(ctx, NJ_FN_FLOATS_TO_RGBA, NJ_ADD_COLOUR, f + 0x1C);
        mem_write32(ctx, f + 0x10, mem_read32(ctx, f + 0x1C));
        guest_call(ctx, PSO3_GXSetChanMatColor, 4, f + 0x10);
    } else if (rm & 0x20) {
        guest_call(ctx, NJ_FN_RGBA_TO_FLOATS, NJ_GX_CACHE + GXC_MAT_COLOUR, f + 0x20);
        f32 a = 0, s = 0;
        for (u32 i = 0; i < 4; i++) {          /* fadds: in double, rounded once */
            a = g_f32(ctx, f + 0x20 + 4 * i);
            s = (f32)((f64)a + (f64)g_f32(ctx, NJ_ADD_COLOUR + 4 * i));
            union { f32 x; u32 u; } b = { s };
            mem_write32(ctx, f + 0x20 + 4 * i, b.u);
        }
        ctx->fpr[1] = (f64)a; ctx->ps1[1] = (f64)a;      /* lfs */
        ctx->fpr[0] = (f64)s; ctx->ps1[0] = (f64)s;
        guest_call(ctx, NJ_FN_FLOATS_TO_RGBA, f + 0x20, f + 0x18);
        mem_write32(ctx, f + 0xC, mem_read32(ctx, f + 0x18));
        guest_call(ctx, PSO3_GXSetChanMatColor, 4, f + 0xC);
    } else {
        mem_write32(ctx, f + 8, mem_read32(ctx, NJ_GX_CACHE + GXC_MAT_COLOUR));
        guest_call(ctx, PSO3_GXSetChanMatColor, 4, f + 8);
    }
    port_frame_leave(ctx, 0x30);
}

/* kinds 6 and 7 (originals: 0x8038A1D4, 0x8038A214): two more RGBA colours kept in the cache
 * (+0x64, +0x68) for later use - FLAGGED: which colours (ambient / specular?) is not established */
void port_Nj_MatColour2(CPUState* ctx) { store_bytes(ctx, NJ_GX_CACHE + GXC_MAT_COLOUR2, ctx->gpr[3]); }
void port_Nj_MatColour3(CPUState* ctx) { store_bytes(ctx, NJ_GX_CACHE + GXC_MAT_COLOUR3, ctx->gpr[3]); }

/* kind 8 (original: 0x8038A2F8): the texture - recorded (cache +0x88, +0x7C bit 2) and loaded:
 * PSO3_Nj_LoadTexNum(number = bits 0-12, bits 18-19, 16-17, 13-14) */
void port_Nj_MatTexture(CPUState* ctx) {
    const u32 v = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    mem_write32(ctx, NJ_GX_CACHE + GXC_TEXTURE, v);
    cache_or(ctx, GXC_CHANGED, 2);
    guest_call(ctx, PSO3_Nj_LoadTexNum, v & 0x1FFF, (v >> 18) & 3, (v >> 16) & 3, (v >> 13) & 3);
    port_frame_leave(ctx, 0x10);
}

/* kind 9 (original: 0x8038A350): a TEV stage - stage = bits 12-15 (after the reserved ones),
 * texture coordinate and map through NJ_GX_TEXCOORDS / NJ_GX_TEXMAPS, colour channel = bits 0-3;
 * GX_PASSCLR without a texture, else GX_MODULATE */
void port_Nj_MatTevStage(CPUState* ctx) {
    const u32 v = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 28; r <= 31; r++) mem_write32(ctx, f + 0x10 + (r - 28) * 4, ctx->gpr[r]);
    u32 stage = (v >> 12) & 0xF;
    if (reserved_slots(ctx)) stage += cache8(ctx, GXC_TEVS_RESERVED);
    const u32 coord = mem_read32(ctx, NJ_GX_TEXCOORDS + 4 * ((v >> 8) & 0xF));
    const u32 map = mem_read32(ctx, NJ_GX_TEXMAPS + 4 * ((v >> 4) & 0xF));
    guest_call(ctx, PSO3_GXSetTevOp, stage, map == 0xFF ? 4 : 0);
    guest_call(ctx, PSO3_GXSetTevOrder, stage, coord, map, v & 0xF);
    port_frame_leave(ctx, 0x20);
}

/* kind 10 (original: 0x8038A424): a texture coordinate generator - GXSetTexCoordGen2(coordinate =
 * bits 16-19 (after the reserved ones) through NJ_GX_TEXCOORDS, type = bits 12-15, source = bits
 * 4-11, matrix = NJ_GX_TEXMTXS[bits 0-3] (the identity 0x3C becomes 0x1E while NJ_TEXMTX_REMAP is
 * set), no normalisation, post-matrix identity) */
void port_Nj_MatTexGen(CPUState* ctx) {
    const u32 v = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    u32 n = (v >> 16) & 0xF;
    if (reserved_slots(ctx)) n += cache8(ctx, GXC_TEXGENS_RESERVED);
    u32 mtx = mem_read32(ctx, NJ_GX_TEXMTXS + 4 * (v & 0xF));
    if (mem_read32(ctx, NJ_TEXMTX_REMAP) && mtx == 0x3C) mtx = 0x1E;
    guest_call(ctx, PSO3_GXSetTexCoordGen, mem_read32(ctx, NJ_GX_TEXCOORDS + 4 * n), (v >> 12) & 0xF,
               (v >> 4) & 0xFF, mtx, 0, 0x7D);
    port_frame_leave(ctx, 0x10);
}
