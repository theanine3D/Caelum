/* ninja_state.c - Sega's Ninja library, draw-state setters: the texture load, the sprite colour,
 * Begin2D/End2D, the constant attributes / material colour and the blending factors (rendering
 * ports; see port.h for the rules of a port, layout.h for the addresses). Memory goes
 * through mem_read32/mem_write32. */
#include "port.h"
#include "layout.h"

/* offsets of the texture-list context (NJ_TEXLIST_PTR points at it) */
enum {
    TLCTX_LIST_PTR = 0x20,    /* -> the texture list pointer (the list: 12-byte entries) */
    TLCTX_BLEND_WORD = 0xC,   /* blend word: bits 31-29 source, 28-26 destination factor */
};
/* texture list entry and texture / GX header offsets */
enum {
    TLENTRY_SIZE = 0xC,       /* bytes per texture-list entry */
    TLENTRY_TEXTURE = 8,      /* the texture (its +8 is the palette name) */
    TEX_PALETTE_NAME = 8,
    TEX_GX_HEADER = 0xC,
    GXHDR_FORMAT = 4,
    GXHDR_WIDTH = 0x10,
    GXHDR_HEIGHT = 0x14,
    GXHDR_FLAGS = 0x1C,
    GXHDR_IMAGE = 0x20,
};
#define GXHDR_FLAG_MIPMAPPED 0x80000000u
#define GXHDR_FLAG_CI 0x8000u
/* stack slots of port_Nj_LoadTexNum */
enum { STK_TEX_PALETTE_ARG = 8, STK_TEX_SAVED_R31 = 0x1C };
/* stack slots of port_Nj_ColorBlendingMode */
enum { STK_BLEND_TABLE = 8 };
/* stack slots of the light colour helpers (colour_word / colour_byte) */
enum {
    STK_COLOUR_WORD = 8,      /* the GXColor handed to GX */
    STK_COLOUR_BYTES = 0xC,   /* the r, g, b, 0xFF bytes it is built from */
    STK_COLOUR_CONV = 0x10,   /* the fctiwz result doubles, 8 bytes each */
    STK_LIGHT_SAVED_R31 = 0x2C,
    STK_LIGHTVEC_SAVED_R31 = 0xC,
};
/* the screen record (NJ_SCREEN points at it) */
enum { SCREEN_WIDTH = 4, SCREEN_FIELD_FLAG = 0x18 };
/* texture-list context fields set by SetTextureNum */
enum { TLCTX_GX_HEADER_FORMAT_PTR = 8, TLCTX_PALETTE_NAME = 0x18 };
/* stack slots of the env-map begin / strips */
enum { STK_ENVMAP_OUT = 8, STK_ENVMAP_TRANS = 0x38, STK_ENVMAP_SCALE = 0x68, STK_STRIPS_SAVED_GPRS = 8 };
/* stack slots of the viewport and print-size conversions */
enum { STK_VP_SAVED_R31 = 0x1C, STK_VP_SLOT_A = 8, STK_VP_SLOT_B = 0x10, STK_FRAME_R31 = 0xC };
enum { STK_PRINT_N = 0xC, STK_PRINT_MAGIC_HI = 8 };
/* common frame slots: the saved callee registers of a small frame */
enum { STK_SAVED_R31 = 0x1C, STK_SAVED_R30 = 0x18, STK_SAVED_R29 = 0x14 };
enum { STK_SAVED_R31_SMALL = 0xC };   /* r31 save slot of a 0x10-byte frame */
/* texture list: +4 = the number of entries; entry +4 = the global index (low half) and flags */
enum { TEXLIST_COUNT = 4, TLENTRY_ATTR = 4 };
/* GVM header: +4 = size, +8 = entry flags, +0xA = the texture count; the flags */
enum {
    GVMH_SIZE = 4, GVMH_FLAGS = 8, GVMH_COUNT = 0xA,
    GVM_FLAG_NAME = 1, GVM_FLAG_SKIP_A = 2, GVM_FLAG_SKIP_B = 4, GVM_FLAG_ATTR = 8,
    GVM_NAME_SIZE = 0x1C,
};
#define GVM_TAG_GVMH 0x484D5647u    /* "GVMH" read as a little-endian word */
#define GVM_TAG_GVRT 0x54525647u    /* "GVRT" */
/* stack slots of BuildTextureTable, Gvr_UploadToGX, GVR_LoadFile */
enum {
    STK_BTT_SAVED_GPRS = 0x10, STK_BTT_RECORD_HEAD = 8,
    STK_GVR_SLOT = 8, STK_GVR_ATTRS = 0xC, STK_GVR_GLOBAL_INDEX = 0x10,
    STK_GVR_SAVED_GPRS = 0x24,
    STK_LOAD_SAVED_GPRS = 0x88, STK_LOAD_FILEINFO = 0x40, STK_LOAD_NAME = 0x20,
    STK_LOAD_PARSED_A = 0x18, STK_LOAD_PARSED_B = 0x14,
};
/* the DVD file info (length), a texture slot (NJ_TEX_SLOTS entry) */
enum { DVDFILE_LENGTH = 0x34, TEXSLOT_SIZE = 0x18, TEXSLOT_OBJ = 0xC, TEXSLOT_OBJ_IMAGE = 0x20, GVR_HEADER_SIZE = 0x20 };
/* env-map vertex cache: the index at +0x100 of the cache, entries {ptr, size} of 8 bytes; the
 * NJ_ENVMAP_CACHE_MODE bits; a chunk model's polygon pointer */
enum {
    ENVMAP_CACHE_INDEX = 0x100, ENVMAP_CACHE_ENTRY_SIZE = 8, ENVMAP_CACHE_ENTRY_BYTES = 4,
    ENVMAP_MODE_BUILD = 1, ENVMAP_MODE_FILL = 2, ENVMAP_MODE_USE = 4,
    CHNKMODEL_POLYGONS = 4,
};
#define OSPANIC_LINE_RELOAD 0x30       /* line 48 of nuReLoadTexture.c */
/* stack slots of Nj_ParseChunk */
enum {
    STK_CHUNK_SAVED_GPRS = 0x20, STK_CHUNK_TAG = 0x10, STK_CHUNK_SIZE = 0xC,
    STK_POF_BYTE0 = 0xB, STK_POF_BYTE1 = 0xA, STK_POF_BYTE2 = 9, STK_POF_BYTE3 = 8,
};
#define CHUNK_TAG_UNKNOWN 0x2A2A2A2Au  /* "****" */
#define CHUNK_TAG_POF0 0x504F4630u     /* "POF0" */
#define NJ_LIGHT_SIZE_SHIFT 6          /* each GXLightObj is 0x40 bytes */
#define NJ_MAX_LIGHT_ID 5
#define OSPANIC_LINE_GJLIGHT 0x12      /* line 18 of gjLight.c */
#define COLOUR_ALPHA_OPAQUE 0xFF

/* PSO3_Nj_LoadTexNum(number, wrap s, wrap t, map) (original: 0x80390FF8): texture `number` of the
 * current texture list (NJ_TEXLIST_PTR -> +0x20 -> the list, 12 bytes per entry, +8 the texture;
 * its +0xC the GX header: +4 format, +0x10 width, +0x14 height, +0x1C flags, +0x20 image) is set up
 * in Ninja's texture object (NJ_TEXOBJ) and loaded into GX texture map NJ_GX_TEXMAP_IDS[map].
 * Flag 0x80000000 = mipmapped; 0x8000 = colour-indexed: GXInitTexObjCI with the texture's palette
 * name (texture +8) as the 9th argument, on the stack. */
void port_Nj_LoadTexNum(CPUState* ctx) {
    const u32 num = ctx->gpr[3], wrap_s = ctx->gpr[4], wrap_t = ctx->gpr[5], map = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + STK_TEX_SAVED_R31, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = map;   /* or r31, r6, r6: callees save it into their frames (2026-11-19, sweep 3 cards 61/73) */
    const u32 list = mem_read32(ctx, mem_read32(ctx, mem_read32(ctx, NJ_TEXLIST_PTR) + TLCTX_LIST_PTR));
    const u32 tex = mem_read32(ctx, list + num * TLENTRY_SIZE + TLENTRY_TEXTURE);
    const u32 hdr = mem_read32(ctx, tex + TEX_GX_HEADER);
    const u32 fl = mem_read32(ctx, hdr + GXHDR_FLAGS);
    const u32 mip = (fl & GXHDR_FLAG_MIPMAPPED) ? 1 : 0;
    const u32 img = mem_read32(ctx, hdr + GXHDR_IMAGE), w = mem_read32(ctx, hdr + GXHDR_WIDTH) & 0xFFFF,
              h = mem_read32(ctx, hdr + GXHDR_HEIGHT) & 0xFFFF, fmt = mem_read32(ctx, hdr + GXHDR_FORMAT);
    if (fl & GXHDR_FLAG_CI) {
        mem_write32(ctx, f + STK_TEX_PALETTE_ARG, mem_read32(ctx, tex + TEX_PALETTE_NAME));          /* the palette name, 9th argument */
        guest_call(ctx, PSO3_GXInitTexObjCI, NJ_TEXOBJ, img, w, h, fmt, wrap_s, wrap_t, mip);
    } else {
        guest_call(ctx, PSO3_GXInitTexObj, NJ_TEXOBJ, img, w, h, fmt, wrap_s, wrap_t, mip);
    }
    guest_call(ctx, PSO3_GXLoadTexObj, NJ_TEXOBJ, mem_read32(ctx, NJ_GX_TEXMAP_IDS + 4 * map));
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* ARGB -> the RGBA word Ninja keeps as the sprite colour */
static u32 rgba(u32 argb) { return ((argb & 0xFFFFFFu) << 8) | (argb >> 24); }

/* PSO3_Nj_SetSpriteTexAndColor(texture, argb) (original: 0x8038D904): texture into map 0 (wrap
 * clamp), the sprite colour */
void port_Nj_SetSpriteTexAndColor(CPUState* ctx) {
    const u32 argb = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_SAVED_R31_SMALL, ctx->gpr[31]);
    guest_call(ctx, PSO3_Nj_LoadTexNum, ctx->gpr[3], 0, 0, 0);
    mem_write32(ctx, NJ_SPRITE_COLOUR, rgba(argb));
    ctx->gpr[3] = (argb & 0xFFFFFFu) << 8;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_SetColorARGB(argb) (original: 0x8038D954): the sprite colour */
void port_Nj_SetColorARGB(CPUState* ctx) {
    const u32 argb = ctx->gpr[3];
    mem_write32(ctx, NJ_SPRITE_COLOUR, rgba(argb));
    ctx->gpr[4] = (argb & 0xFFFFFFu) << 8;
}

/* PSO3_Nj_Begin2D(blending) (original: 0x8038D610): the 2D screen matrix and the 2D state */
void port_Nj_Begin2D(CPUState* ctx) {
    const u32 blending = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_SAVED_R31_SMALL, ctx->gpr[31]);
    guest_call(ctx, PSO3_Nj_Load2DScreenMatrix);
    guest_call(ctx, blending ? PSO3_Nj_Begin2DBlend : PSO3_Nj_Begin2DOpaque);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_End2D() (original: 0x8038D650): calls the empty 2D end function */
void port_Nj_End2D(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, NJ_FN_2D_END);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_SetConstantAttr(and, or) (original: 0x8038D51C): the two attribute override words */
void port_Nj_SetConstantAttr(CPUState* ctx) {
    mem_write32(ctx, NJ_CONST_ATTR_A, ctx->gpr[3]);
    mem_write32(ctx, NJ_CONST_ATTR_B, ctx->gpr[4]);
}

/* PSO3_Nj_SetConstantMaterial(f32 argb[4]) (original: 0x8038D528): NJ_ADD_COLOUR = each of the
 * four floats clamped to [lo, hi] (r2-0x1FA0 / r2-0x1FA4); below lo or NaN -> lo (fcmpo + bge) */
void port_Nj_SetConstantMaterial(CPUState* ctx) {
    const u32 src = ctx->gpr[3];
    union { u32 u; f32 f; } x = {0}, lo = { g_u32(ctx, GUEST_R2 - 0x1FA0) }, hi = { g_u32(ctx, GUEST_R2 - 0x1FA4) }, r = {0};
    for (u32 i = 0; i < 4; i++) {
        x.u = mem_read32(ctx, src + 4 * i);
        r = !(x.f >= lo.f) ? lo : (x.f >= hi.f) ? hi : x;
        mem_write32(ctx, NJ_ADD_COLOUR + 4 * i, r.u);
    }
    ctx->fpr[1] = (f64)x.f; ctx->ps1[1] = (f64)x.f;          /* lfs */
    ctx->fpr[0] = (f64)r.f;
    ctx->gpr[3] = NJ_ADD_COLOUR;
    ctx->gpr[4] = NJ_ADD_COLOUR;
}

/* PSO3_Nj_ColorBlendingMode(which, mode) (original: 0x8038B390, a leaf with a 0x40 frame): the
 * blend word (+0xC behind NJ_TEXLIST_PTR, bits 31-29 source / 28-26 destination factor). Mode 0
 * sets both at once (top 6 bits = 0xB0000000: 5 / 4); else the factor = the table NJ_BLEND_MODES
 * (12 words, copied to the frame first and read from there) for `which` = 0 source, else the
 * destination. (The original's second "mode 0" case, 0x94000000, can never run: it tests the
 * same condition again.) */
void port_Nj_ColorBlendingMode(CPUState* ctx) {
    const u32 which = ctx->gpr[3], mode = ctx->gpr[4];
    const u32 sp = ctx->gpr[1] - 0x40;
    mem_write32(ctx, sp, ctx->gpr[1]);                         /* stwu: the back chain only (a leaf) */
    for (u32 i = 0; i < 12; i++) mem_write32(ctx, sp + STK_BLEND_TABLE + 4 * i, mem_read32(ctx, NJ_BLEND_MODES + 4 * i));
    const u32 ctxp = mem_read32(ctx, NJ_TEXLIST_PTR);
    const u32 w = mem_read32(ctx, ctxp + TLCTX_BLEND_WORD);
    if (mode == 0) {
        mem_write32(ctx, ctxp + TLCTX_BLEND_WORD, (w & 0x03FFFFFFu) | 0xB0000000u);
        ctx->gpr[3] = ctxp;
        return;
    }
    const u32 factor = mem_read32(ctx, sp + STK_BLEND_TABLE + 4 * mode);
    if (which == 0) mem_write32(ctx, ctxp + TLCTX_BLEND_WORD, (w & 0x1FFFFFFFu) | (factor << 29));
    else mem_write32(ctx, ctxp + TLCTX_BLEND_WORD, (w & 0xE3FFFFFFu) | (factor << 26));
    ctx->gpr[3] = sp + STK_BLEND_TABLE;
}

/* ---- the lights: Ninja keeps 6 GXLightObj (NJ_LIGHTS, 0x40 each); gjLight_CheckId panics on an id
 * outside 0..5 (still the original, reached by guest_call) ---- */

/* a colour component as the byte fctiwz(k * x) gives (k at r2-0x1F8C), the conversion's double
 * word left in the frame at `at` (stfd) as the original leaves it */
static u32 colour_byte(CPUState* ctx, u32 at, f64 x, f64 k) {
    u64 r = 0;
    if (!ppc_fctiw(ctx, (f64)(f32)(k * x), true, &r)) port_branch("Nj: light colour conversion refused");
    mem_write32(ctx, at, (u32)(r >> 32));
    mem_write32(ctx, at + 4, (u32)r);
    union { u64 u; f64 d; } b = { r };
    ctx->fpr[0] = b.d;                                   /* f0 holds the last conversion */
    return (u32)r & 0xFF;
}

/* the GXColor {r, g, b, 0xFF} built at f + STK_COLOUR_BYTES and copied to f + STK_COLOUR_WORD */
static void colour_word(CPUState* ctx, u32 f, const f64 c[3], f64 k) {
    for (u32 i = 0; i < 3; i++) mem_write8(ctx, f + STK_COLOUR_BYTES + i, colour_byte(ctx, f + STK_COLOUR_CONV + 8 * i, c[i], k));
    mem_write8(ctx, f + STK_COLOUR_BYTES + 3, COLOUR_ALPHA_OPAQUE);
    mem_write32(ctx, f + STK_COLOUR_WORD, mem_read32(ctx, f + STK_COLOUR_BYTES));
}

/* PSO3_Nj_SetLightAmbient(f1 r, f2 g, f3 b) (original: 0x8038DA0C): GX channel 0's ambient colour;
 * each component first limited to at most k1 (r2-0x1F90) - "x >= k1" takes k1, NaN stays */
void port_Nj_SetLightAmbient(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x30);
    /* k1 = the upper limit of a component, k = the factor to bytes (f32 255.0) */
    const f64 k1 = (f64)g_f32(ctx, GUEST_R2 - 0x1F90), k = (f64)g_f32(ctx, GUEST_R2 - 0x1F8C);
    f64 c[3];
    /* limit each component to k1; the limited values stay in f1-f3 */
    for (u32 i = 0; i < 3; i++) {
        c[i] = ctx->fpr[1 + i] >= k1 ? k1 : ctx->fpr[1 + i];
        ctx->fpr[1 + i] = c[i];                          /* fmr: the limited values stay in f1-f3 */
    }
    ctx->fpr[4] = k; ctx->ps1[4] = k;                    /* lfs */
    /* build the GXColor and hand it to GX as channel 0's ambient colour */
    colour_word(ctx, f, c, k);
    guest_call(ctx, PSO3_GXSetChanAmbColor, 4, f + STK_COLOUR_WORD);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Nj_SetLightColor(id, f1 r, f2 g, f3 b) (original: 0x8038DBA8): light id's colour */
void port_Nj_SetLightColor(CPUState* ctx) {
    const u32 id = ctx->gpr[3];
    const f64 c[3] = { ctx->fpr[1], ctx->fpr[2], ctx->fpr[3] };
    const u32 f = port_frame_enter(ctx, 0x60);
    for (u32 r = 31, at = 0x50; r >= 29; r--, at -= 0x10) port_save_fpr(ctx, f + at, r);
    mem_write32(ctx, f + STK_LIGHT_SAVED_R31, ctx->gpr[31]);
    guest_call(ctx, PSO3_gjLight_CheckId, id);
    const f64 k = (f64)g_f32(ctx, GUEST_R2 - 0x1F8C);
    ctx->fpr[1] = k; ctx->ps1[1] = k;                    /* lfs */
    /* convert the colour to bytes and set it on light `id` */
    colour_word(ctx, f, c, k);
    guest_call(ctx, PSO3_GXInitLightColor, NJ_LIGHTS + (id << NJ_LIGHT_SIZE_SHIFT), f + STK_COLOUR_WORD);
    port_frame_leave(ctx, 0x60);
}

/* PSO3_Nj_SetLightVector(id, f1 x, f2 y, f3 z) (original: 0x8038DC78): light 0 = a positional light
 * at d x -(x, y, z) (d = NJ_LIGHT_DISTANCE; fmuls), the others = directional along (x, y, z) */
void port_Nj_SetLightVector(CPUState* ctx) {
    const u32 id = ctx->gpr[3];
    const f64 v[3] = { ctx->fpr[1], ctx->fpr[2], ctx->fpr[3] };
    const u32 f = port_frame_enter(ctx, 0x40);
    for (u32 r = 31, at = 0x30; r >= 29; r--, at -= 0x10) port_save_fpr(ctx, f + at, r);
    mem_write32(ctx, f + STK_LIGHTVEC_SAVED_R31, ctx->gpr[31]);
    guest_call(ctx, PSO3_gjLight_CheckId, id);
    const u32 light = NJ_LIGHTS + (id << NJ_LIGHT_SIZE_SHIFT);
    /* light 0: positional, placed at distance d opposite the vector; the others: directional */
    if (id == 0) {
        const f64 d = (f64)g_f32(ctx, NJ_LIGHT_DISTANCE);
        for (u32 i = 0; i < 3; i++) ctx->fpr[1 + i] = (f64)(f32)(d * -v[i]);
        ctx->fpr[0] = -v[2];                             /* fneg: f0 holds -z */
        guest_call(ctx, PSO3_GXInitLightPos, light);
    } else {
        for (u32 i = 0; i < 3; i++) ctx->fpr[1 + i] = v[i];
        guest_call(ctx, PSO3_GXInitLightDir, light);
    }
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Nj_LoadLight(id) (original: 0x8038DD3C): GXLoadLightObjImm(light id, NJ_GX_LIGHT_IDS[id]) */
void port_Nj_LoadLight(CPUState* ctx) {
    const u32 id = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_SAVED_R31_SMALL, ctx->gpr[31]);
    guest_call(ctx, PSO3_gjLight_CheckId, id);
    guest_call(ctx, PSO3_GXLoadLightObjImm, NJ_LIGHTS + (id << NJ_LIGHT_SIZE_SHIFT), mem_read32(ctx, NJ_GX_LIGHT_IDS + 4 * id));
    port_frame_leave(ctx, 0x10);
}

/* ---- the viewport and the environment-map draw begin/end ---- */

/* u16 -> single the way the compiler does it: the double {0x43300000, n} minus 2^52 (r2-0x1FD8),
 * fsubs; the two words are left in the frame at `at` */
static f64 u16_to_single(CPUState* ctx, u32 at, u32 n) {
    mem_write32(ctx, at, 0x43300000u);
    mem_write32(ctx, at + 4, n);
    return (f64)(f32)(f64)n;
}

/* PSO3_Nj_ApplyViewport() (original: 0x8038B558): the viewport = the whole screen (NJ_SCREEN:
 * u16 width +4, height +6), depth 0..1 (r2-0x1FE0 / r2-0x1FDC); with the screen's field flag (+0x18)
 * GXSetViewportJitter on VIGetNextField's field, else GXSetViewport; then the vertex and texture
 * caches are invalidated. (The two paths use the frame's two conversion slots the other way round.) */
void port_Nj_ApplyViewport(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + STK_VP_SAVED_R31, ctx->gpr[31]);
    /* the screen size, and whether the screen is in field (interlaced) mode */
    const u32 scr = mem_read32(ctx, NJ_SCREEN);
    const bool jitter = mem_read8(ctx, scr + SCREEN_FIELD_FLAG) != 0;
    if (jitter) guest_call(ctx, PSO3_VIGetNextField);
    const f64 zero = (f64)g_f32(ctx, GUEST_R2 - 0x1FE0), one = (f64)g_f32(ctx, GUEST_R2 - 0x1FDC);
    const u32 w = mem_read16(ctx, scr + SCREEN_WIDTH), h = mem_read16(ctx, scr + NJ_SCREEN_VIEW_H_OFF);
    const u32 wslot = jitter ? f + STK_VP_SLOT_A : f + STK_VP_SLOT_B, hslot = jitter ? f + STK_VP_SLOT_B : f + STK_VP_SLOT_A;
    const f64 fw = u16_to_single(ctx, wslot, w), fh = u16_to_single(ctx, hslot, h);
    union { u64 u; f64 d; } last = { ((u64)0x43300000u << 32) | h };
    ctx->fpr[0] = last.d;                                     /* lfd: the last conversion double */
    ctx->fpr[1] = zero; ctx->ps1[1] = zero; ctx->fpr[2] = zero; ctx->fpr[5] = zero;
    ctx->fpr[3] = fw; ctx->fpr[4] = fh;
    ctx->fpr[6] = one; ctx->ps1[6] = one;
    /* set the viewport (f1-f6: left 0, top 0, width, height, near 0, far 1), then flush the caches */
    if (jitter) guest_call(ctx, PSO3_GXSetViewportJitter, ctx->gpr[3]);   /* the field from VIGetNextField */
    else guest_call(ctx, PSO3_GXSetViewport);
    guest_call(ctx, PSO3_GXInvalidateVtxCache);
    guest_call(ctx, PSO3_GXInvalidateTexAll);
    port_frame_leave(ctx, 0x20);
}

/* (original: 0x80392DB0, unnamed) the alpha test "alpha > ref" (GX_GREATER, ref, AND, ALWAYS, 0) */
void port_Nj_AlphaRef(CPUState* ctx) {
    const u32 ref = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_GXSetAlphaCompare, 4, ref, 0, 7, 0);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_EnvMapBegin() (original: 0x80393774): the fog off (draw flag 2); vertex format 0 =
 * position xyz f32 + normal f32; one colour channel; the env-map state words reset (NJ_ENVMAP_A = 0,
 * NJ_ENVMAP_B = -1); GPU matrix 0 (position + normal) = NJ_ENVMAP_MATRIX and, with render mode
 * 0x100000, texture matrix 0x2A = translate(c, c, d) x scale(a, a, b) x NJ_ENVMAP_MATRIX
 * (r2-0x1E50/-0x1E54/-0x1E4C/-0x1E58); the matrix pushed, Z compare after texturing */
void port_Nj_EnvMapBegin(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0xA0);
    if (mem_read32(ctx, NJ_FOG_FLAGS) & 2) {
        guest_call(ctx, PSO3_Nj_FogSetEnabled0);
        guest_call(ctx, PSO3_Nj_FogApply);
    }
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 0, 9, 1, 4, 0);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 0, 0xA, 0, 4, 0);
    guest_call(ctx, PSO3_GXSetNumChans, 1);
    mem_write32(ctx, NJ_ENVMAP_A, 0);
    mem_write32(ctx, NJ_ENVMAP_B, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_GXLoadPosMtxImm, NJ_ENVMAP_MATRIX, 0);
    guest_call(ctx, PSO3_GXLoadNrmMtxImm, NJ_ENVMAP_MATRIX, 0);
    if (mem_read32(ctx, NJ_RENDER_MODE) & 0x100000u) {
        const u32 scale = f + STK_ENVMAP_SCALE, trans = f + STK_ENVMAP_TRANS, out = f + STK_ENVMAP_OUT;
        const f64 a = (f64)g_f32(ctx, GUEST_R2 - 0x1E50), b = (f64)g_f32(ctx, GUEST_R2 - 0x1E54);
        const f64 c = (f64)g_f32(ctx, GUEST_R2 - 0x1E4C), d = (f64)g_f32(ctx, GUEST_R2 - 0x1E58);
        ctx->fpr[1] = a; ctx->ps1[1] = a; ctx->fpr[2] = a; ctx->fpr[3] = b; ctx->ps1[3] = b;  /* lfs, fmr, lfs */
        guest_call(ctx, PSO3_MTXScale, scale);
        ctx->fpr[1] = c; ctx->ps1[1] = c; ctx->fpr[2] = c; ctx->fpr[3] = d; ctx->ps1[3] = d;
        guest_call(ctx, PSO3_MTXTrans, trans);
        guest_call(ctx, PSO3_MTXConcat, scale, NJ_ENVMAP_MATRIX, out);
        guest_call(ctx, PSO3_MTXConcat, trans, out, out);
        guest_call(ctx, PSO3_GXLoadTexMtxImm, out, 0x2A, 0);
    }
    guest_call(ctx, PSO3_Nj_PushMatrix);
    guest_call(ctx, PSO3_GXSetZCompLoc, 0);
    port_frame_leave(ctx, 0xA0);
}

/* PSO3_Nj_EnvMapEnd() (original: 0x80393888): the fog back on (draw flag 2), the matrix popped, Z
 * compare before texturing, Z test + update on (GX_LESS), alpha test reference 0, then the optional
 * hook NJ_ENVMAP_END_HOOK */
void port_Nj_EnvMapEnd(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    if (mem_read32(ctx, NJ_FOG_FLAGS) & 2) {
        guest_call(ctx, PSO3_Nj_FogSetEnabled1);
        guest_call(ctx, PSO3_Nj_FogApply);
    }
    guest_call(ctx, PSO3_Nj_PopMatrix);
    guest_call(ctx, PSO3_GXSetZCompLoc, 1);
    guest_call(ctx, PSO3_GXSetZMode, 1, 1, 1);
    guest_call(ctx, NJ_FN_ALPHA_REF, 0);
    const u32 hook = mem_read32(ctx, NJ_ENVMAP_END_HOOK);
    if (hook) guest_call(ctx, hook);
    port_frame_leave(ctx, 0x10);
}

static const u32 GX_FIFO = 0xCC008000u;

/* PSO3_Nj_DrawObjectEnvMap(object) (original: 0x80393ADC): EnvMapBegin, the object tree walked by
 * the unnamed 0x803921E0 with the per-node callback 0x803938F4 (FLAGGED: ApplyPsoNames calls that
 * address CHNK_MemoryAssert, which does not fit a node callback), EnvMapEnd */
void port_Nj_DrawObjectEnvMap(CPUState* ctx) {
    const u32 object = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    guest_call(ctx, PSO3_Nj_EnvMapBegin);
    guest_call(ctx, NJ_FN_ENVMAP_WALK, object, NJ_FN_ENVMAP_NODE_CB);
    guest_call(ctx, PSO3_Nj_EnvMapEnd);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_DrawIndexedStrips(strips, vertices, flags) (original: 0x80393B1C): vertex format 0 with
 * direct position + normal; flags bits 0-13 = the number of strips, bits 14-15 = how many extra
 * s16 per index entry to skip. Each strip: s16 n (|n| vertices; the sign is the winding, not used
 * here), then per vertex an s16 index into 32-byte vertices {position, normal}, written to the
 * FIFO as 6 floats (lfs/stfs: the bits as they are). Both loops are do-while, as in the original. */
void port_Nj_DrawIndexedStrips(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    const u32 verts = ctx->gpr[4], flags = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 26; r <= 31; r++) mem_write32(ctx, f + STK_STRIPS_SAVED_GPRS + (r - 26) * 4, ctx->gpr[r]);   /* _savegpr_26 */
    const u32 skip = ((flags >> 14) & 3) << 1;
    u32 strips = flags & 0x3FFF;
    guest_call(ctx, PSO3_GXClearVtxDesc);
    guest_call(ctx, PSO3_GXSetVtxDesc, 9, 1);
    guest_call(ctx, PSO3_GXSetVtxDesc, 0xA, 1);
    u32 v = 0;
    do {
        const s32 n = (s16)mem_read16(ctx, p);
        p += 2;
        s32 count = n < 0 ? -n : n;
        guest_call(ctx, PSO3_GXBegin, 0x98, 0, (u32)count & 0xFFFF);
        do {
            v = verts + ((u32)(s32)(s16)mem_read16(ctx, p) << 5);
            p += 2;
            for (u32 k = 0; k < 6; k++) mem_write32(ctx, GX_FIFO, mem_read32(ctx, v + 4 * k));
            p += skip;
        } while (--count != 0);
    } while (--strips != 0);
    ctx->gpr[3] = v;
    port_frame_leave(ctx, 0x20);
}

/* ---- texture-list setters and the motion interpolation switch (leaves) ---- */

/* PSO3_Nj_SetTexList(list) (original: 0x80388E20): the current texture list (+0x20 behind
 * NJ_TEXLIST_PTR); returns 1 */
void port_Nj_SetTexList(CPUState* ctx) {
    const u32 c = mem_read32(ctx, NJ_TEXLIST_PTR);
    mem_write32(ctx, c + TLCTX_LIST_PTR, ctx->gpr[3]);
    ctx->gpr[4] = c;
    ctx->gpr[3] = 1;
}

/* PSO3_Nj_SetTextureNum(number) (original: 0x80388E3C): texture `number` of the current list made
 * current: context +8 = its GX header + 4, +0x18 = the texture's +8 (the palette name LoadTexNum
 * uses); returns 1 */
void port_Nj_SetTextureNum(CPUState* ctx) {
    const u32 c = mem_read32(ctx, NJ_TEXLIST_PTR);
    const u32 tex = mem_read32(ctx, mem_read32(ctx, mem_read32(ctx, c + TLCTX_LIST_PTR)) + ctx->gpr[3] * TLENTRY_SIZE + TLENTRY_TEXTURE);
    mem_write32(ctx, c + TLCTX_GX_HEADER_FORMAT_PTR, mem_read32(ctx, tex + TEX_GX_HEADER) + GXHDR_FORMAT);
    mem_write32(ctx, mem_read32(ctx, NJ_TEXLIST_PTR) + TLCTX_PALETTE_NAME, mem_read32(ctx, tex + TEX_PALETTE_NAME));
    ctx->gpr[4] = tex;
    ctx->gpr[5] = c;
    ctx->gpr[3] = 1;
}

/* PSO3_Nj_SetTextureInfo(info, a, b, c, d) (original: 0x8038888C): +0 a, +0x10 c, +0x14 d, +4 b */
void port_Nj_SetTextureInfo(CPUState* ctx) {
    const u32 info = ctx->gpr[3];
    mem_write32(ctx, info, ctx->gpr[4]);
    mem_write32(ctx, info + 0x10, ctx->gpr[6]);
    mem_write32(ctx, info + 0x14, ctx->gpr[7]);
    mem_write32(ctx, info + 4, ctx->gpr[5]);
}

/* PSO3_Nj_SetTextureName(name, filename, texaddr, attr) (original: 0x803888A0): +0 filename,
 * +4 attr, +8 texaddr (the original tests attr bit 0x40000000 but both branches store the same) */
void port_Nj_SetTextureName(CPUState* ctx) {
    const u32 n = ctx->gpr[3];
    mem_write32(ctx, n, ctx->gpr[4]);
    mem_write32(ctx, n + 4, ctx->gpr[6]);
    mem_write32(ctx, n + 8, ctx->gpr[5]);
}

/* PSO3_Nj_MotionRotAltInterpOn/Off() (originals: 0x80393FE4, 0x80393FF0): NJ_MOTION_ALT_INTERP = 1 / 0 */
void port_Nj_MotionRotAltInterpOn(CPUState* ctx) { mem_write32(ctx, NJ_MOTION_ALT_INTERP, 1); }
void port_Nj_MotionRotAltInterpOff(CPUState* ctx) { mem_write32(ctx, NJ_MOTION_ALT_INTERP, 0); }

/* ---- the end of a frame, the render mode, the debug print settings, memcpy ---- */

/* PSO3_Nj_EndFrameCopyDisp() (original: 0x8038B624): Z test + update on (GX_LEQUAL), colour
 * update on, the EFB copied to the external frame buffer (NJ_XFB, clearing it), GXDrawDone (a host
 * hook: the GPU is treated as done at once) */
void port_Nj_EndFrameCopyDisp(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_GXSetZMode, 1, 3, 1);
    guest_call(ctx, PSO3_GXSetColorUpdate, 1);
    guest_call(ctx, PSO3_GXCopyDisp, mem_read32(ctx, NJ_XFB), 1);
    guest_call(ctx, PSO3_GXDrawDone);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_Control3D(mode) (original: 0x8038D514): the render mode word */
void port_Nj_Control3D(CPUState* ctx) { mem_write32(ctx, NJ_RENDER_MODE, ctx->gpr[3]); }

/* PSO3_Nj_SetPrintSize(size) (original: 0x803864DC, a leaf with a frame): NJ_PRINT_SIZE = (f32)
 * (size & 0xFFFF), converted through the {0x43300000, n} double minus 2^52 (r2-0x20A8) */
void port_Nj_SetPrintSize(CPUState* ctx) {
    const u32 n = ctx->gpr[3] & 0xFFFF, sp = ctx->gpr[1] - 0x10;
    mem_write32(ctx, sp, ctx->gpr[1]);                           /* stwu: the back chain */
    mem_write32(ctx, sp + STK_PRINT_N, n);
    mem_write32(ctx, sp + STK_PRINT_MAGIC_HI, 0x43300000u);
    const f32 v = (f32)n;                                         /* fsubs of the exact double */
    union { f32 f; u32 u; } b = { v };
    mem_write32(ctx, NJ_PRINT_SIZE, b.u);
    union { u64 u; f64 d; } magic = { ((u64)g_u32(ctx, GUEST_R2 - 0x20A8) << 32) | g_u32(ctx, GUEST_R2 - 0x20A4) };
    ctx->fpr[1] = magic.d;                                        /* lfd */
    ctx->fpr[0] = (f64)v; ctx->ps1[0] = (f64)v;
    ctx->gpr[0] = 0x43300000u;
}

/* PSO3_Nj_SetPrintColor(argb) (original: 0x80386508) */
void port_Nj_SetPrintColor(CPUState* ctx) { mem_write32(ctx, NJ_PRINT_COLOUR, ctx->gpr[3]); }

/* PSO3_Nj_MemCopy(dst, src, size) (original: 0x8038CED4): memcpy */
void port_Nj_MemCopy(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_memcpy, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
    port_frame_leave(ctx, 0x10);
}

/* ---- texture lists: release, reload, the table built from a chunk; the system heap; the light
 * id check; the env-map node callback ---- */

/* the clear of cr1's EQ bit (crxor 6,6,6) before a variadic call: no float arguments */
static void no_float_args(CPUState* ctx) { ctx->cr &= ~(0x80000000u >> 6); }

/* PSO3_gjLight_CheckId(id) (original: 0x8038D9C4): OSPanic("gjLight.c", 18, ...) unless 0 <= id <= 5 */
void port_gjLight_CheckId(CPUState* ctx) {
    const s32 id = (s32)ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    if (id < 0 || id > NJ_MAX_LIGHT_ID) {
        no_float_args(ctx);
        guest_call(ctx, PSO3_OSPanic, NJ_STR_GJLIGHT_FILE, OSPANIC_LINE_GJLIGHT, NJ_STR_GJLIGHT_ID);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_SysHeap_Alloc(size) / PSO3_SysHeap_Free(p) (originals: 0x8038CF94, 0x8038CFEC):
 * through the heap interface NJ_SYS_HEAP (+0 alloc, +4 free; r4 = the interface) */
static void sys_heap(CPUState* ctx, u32 slot) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    const u32 heap = mem_read32(ctx, NJ_SYS_HEAP), fn = mem_read32(ctx, heap + slot);
    ctx->gpr[12] = fn;
    guest_call(ctx, fn, ctx->gpr[3], heap);
    port_frame_leave(ctx, 0x10);
}
void port_SysHeap_Alloc(CPUState* ctx) { sys_heap(ctx, 0); }
void port_SysHeap_Free(CPUState* ctx) { sys_heap(ctx, 4); }

/* PSO3_Nj_ReleaseTexture(list) (original: 0x803887F4): each texture of the list (12 bytes, the
 * handle at +8) released (unnamed 0x80389578) and its handle zeroed; a failure records its index
 * in NJ_TEX_ERROR_INDEX and makes the result -1 (else 1) */
void port_Nj_ReleaseTexture(CPUState* ctx) {
    const u32 list = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 26; r <= 31; r++) mem_write32(ctx, f + STK_STRIPS_SAVED_GPRS + (r - 26) * 4, ctx->gpr[r]);   /* _savegpr_26 */
    s32 result = 1;
    for (u32 i = 0; i < mem_read32(ctx, list + TEXLIST_COUNT); i++) {
        const u32 handle = mem_read32(ctx, mem_read32(ctx, list) + i * TLENTRY_SIZE + TLENTRY_TEXTURE);
        if (handle) {
            guest_call(ctx, NJ_FN_RELEASE_TEX, handle);
            if ((s32)ctx->gpr[3] < 0) { mem_write32(ctx, NJ_TEX_ERROR_INDEX, i); result = -1; }
        }
        mem_write32(ctx, mem_read32(ctx, list) + i * TLENTRY_SIZE + TLENTRY_TEXTURE, 0);
    }
    ctx->gpr[3] = (u32)result;
    port_frame_leave(ctx, 0x20);
}

/* nuReLoadTexture(n, data, attr, size) (original: 0x80391150): OSPanic("nuReLoadTexture.c", 48,
 * ...) unless attr has 0x40000000; texture n of the current list reloaded from data (unnamed
 * 0x803894FC). On the panic path the original passes on the caller's r31, not data. */
void port_nuReLoadTexture(CPUState* ctx) {
    const u32 n = ctx->gpr[3], size = ctx->gpr[6];
    u32 data = ctx->gpr[31];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + STK_SAVED_R31, ctx->gpr[31]);
    mem_write32(ctx, f + STK_SAVED_R30, ctx->gpr[30]);
    mem_write32(ctx, f + STK_SAVED_R29, ctx->gpr[29]);
    if (ctx->gpr[5] & 0x40000000u) data = ctx->gpr[4];
    else {
        no_float_args(ctx);
        guest_call(ctx, PSO3_OSPanic, NJ_STR_RELOAD_FILE, OSPANIC_LINE_RELOAD, NJ_STR_RELOAD_MSG);
    }
    guest_call(ctx, NJ_FN_RELOAD_TEX, n, data, size);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Njtl_BuildTextureTable(table, step, header) (original: 0x8038C524): header +8 flags, +0xA
 * count. Per entry (12 bytes at table +0), a record is taken from the chunk stream
 * (NJ_CHUNK_CURSOR, advanced by `step` each time; unnamed 0x8038C488): +4's low half = the
 * record's first 2 bytes (through the frame, 0x8038C4D4); flag 1: a 0x1C-byte name follows,
 * copied to +0 (Nj_MemCopy, strlen bytes); flags 2, 4: 2 bytes skipped each; flag 8: 4 bytes
 * copied to +8 (0x8038C4F0) and +4 |= 0x01000000 with flag 0x400, else 0x00800000. The copy
 * helpers are done here: they are leaves that copy bytes. */
void port_Njtl_BuildTextureTable(CPUState* ctx) {
    const u32 table = ctx->gpr[3], step = ctx->gpr[4], header = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x40);
    for (u32 r = 20; r <= 31; r++) mem_write32(ctx, f + STK_BTT_SAVED_GPRS + (r - 20) * 4, ctx->gpr[r]);   /* _savegpr_20 */
    const u32 flags = mem_read16(ctx, header + GVMH_FLAGS);
    const s32 count = (s16)mem_read16(ctx, header + GVMH_COUNT);
    for (s32 i = 0; i < count; i++) {
        u32 rec = mem_read32(ctx, NJ_CHUNK_CURSOR);
        mem_write32(ctx, NJ_CHUNK_CURSOR, rec + step);
        const u32 e = mem_read32(ctx, table) + (u32)i * TLENTRY_SIZE;
        for (u32 k = 0; k < 2; k++) mem_write8(ctx, f + STK_BTT_RECORD_HEAD + k, mem_read8(ctx, rec + k));
        ctx->gpr[3] = f + STK_BTT_RECORD_HEAD;
        mem_write32(ctx, e + TLENTRY_ATTR, (mem_read32(ctx, e + TLENTRY_ATTR) & 0xFFFF0000u) | mem_read16(ctx, f + STK_BTT_RECORD_HEAD));
        rec += 2;
        if (flags & GVM_FLAG_NAME) {
            guest_call(ctx, PSO3_strlen, rec);
            const s32 len = (s32)ctx->gpr[3];
            if (len > 0) guest_call(ctx, PSO3_Nj_MemCopy, mem_read32(ctx, e), rec, (u32)len);
            rec += GVM_NAME_SIZE;
        }
        if (flags & GVM_FLAG_SKIP_A) rec += 2;
        if (flags & GVM_FLAG_SKIP_B) rec += 2;
        if (flags & GVM_FLAG_ATTR) {
            for (u32 k = 0; k < 4; k++) mem_write8(ctx, e + TLENTRY_TEXTURE + k, mem_read8(ctx, rec + k));
            ctx->gpr[3] = e + TLENTRY_TEXTURE;
            mem_write32(ctx, e + TLENTRY_ATTR, mem_read32(ctx, e + TLENTRY_ATTR) | ((flags & 0x400) ? 0x01000000u : 0x00800000u));
        }
    }
    port_frame_leave(ctx, 0x40);
}

/* CHNK_MemoryAssert(model) (original: 0x803938F4; named after its "CHNK MEM..." report - it is
 * the env-map draw's model callback, called with a node's chunk model: +0 vertex data, +4 polygon
 * data): nothing (returns 0) while NJ_ENVMAP_SKIP has 4. Else NJ_ENVMAP_E0 = 0 and the vertices go
 * to the env-map buffer: copied back from the cache (NJ_ENVMAP_CACHE, entries {ptr, size} at the
 * index in +0x100) in mode 4, or made from +0 into the buffer (unnamed 0x80393650(data, buffer),
 * returning a count of 32-byte vertices). Mode 1 builds the cache - an entry allocated for them
 * (SysHeap_Alloc), or an OSReport if it is already taken - and returns with r3 as it is; mode 2
 * copies them into it. Then the polygons at +4 are drawn from the buffer (unnamed 0x803931AC) and
 * 0 returned. */
static void chnk_memory_assert(CPUState* ctx) {
    const u32 model = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + STK_SAVED_R31, ctx->gpr[31]);
    mem_write32(ctx, f + STK_SAVED_R30, ctx->gpr[30]);
    mem_write32(ctx, f + STK_SAVED_R29, ctx->gpr[29]);
    u32 count = 0;
    ctx->gpr[29] = model; ctx->gpr[30] = 0;
    if (mem_read32(ctx, NJ_ENVMAP_SKIP) & 4) { ctx->gpr[3] = 0; port_frame_leave(ctx, 0x20); return; }
    mem_write32(ctx, NJ_ENVMAP_E0, 0);
    const u32 buf = mem_read32(ctx, NJ_ENVMAP_BUFFER);
    ctx->gpr[31] = buf;
    if (mem_read32(ctx, NJ_ENVMAP_CACHE_MODE) & ENVMAP_MODE_USE) {
        const u32 c = mem_read32(ctx, NJ_ENVMAP_CACHE), e = c + mem_read32(ctx, c + ENVMAP_CACHE_INDEX) * ENVMAP_CACHE_ENTRY_SIZE;
        if (mem_read32(ctx, e + 4)) guest_call(ctx, PSO3_memcpy, buf, mem_read32(ctx, e), mem_read32(ctx, e + 4));
        const u32 c2 = mem_read32(ctx, NJ_ENVMAP_CACHE);
        mem_write32(ctx, c2 + ENVMAP_CACHE_INDEX, mem_read32(ctx, c2 + ENVMAP_CACHE_INDEX) + 1);
    } else if (mem_read32(ctx, model)) {
        guest_call(ctx, NJ_FN_ENVMAP_VERTICES, mem_read32(ctx, model), buf);
        count = ctx->gpr[3];
        ctx->gpr[30] = count;
    }
    const u32 mode = mem_read32(ctx, NJ_ENVMAP_CACHE_MODE);
    if (mode & ENVMAP_MODE_BUILD) {
        const u32 c = mem_read32(ctx, NJ_ENVMAP_CACHE);
        if (!c) { port_frame_leave(ctx, 0x20); return; }                /* r3 as it is */
        if (!mem_read32(ctx, c + mem_read32(ctx, c + ENVMAP_CACHE_INDEX) * ENVMAP_CACHE_ENTRY_SIZE)) {
            if (count) {
                const u32 size = count << 5;
                ctx->gpr[29] = size;
                guest_call(ctx, PSO3_SysHeap_Alloc, size);
                const u32 c2 = mem_read32(ctx, NJ_ENVMAP_CACHE);
                mem_write32(ctx, c2 + mem_read32(ctx, c2 + ENVMAP_CACHE_INDEX) * ENVMAP_CACHE_ENTRY_SIZE, ctx->gpr[3]);
                const u32 c3 = mem_read32(ctx, NJ_ENVMAP_CACHE);
                mem_write32(ctx, c3 + mem_read32(ctx, c3 + ENVMAP_CACHE_INDEX) * ENVMAP_CACHE_ENTRY_SIZE + 4, size);
            }
        } else {
            no_float_args(ctx);
            guest_call(ctx, PSO3_OSReport, NJ_STR_CHNK_MEM);
        }
        const u32 c4 = mem_read32(ctx, NJ_ENVMAP_CACHE);
        mem_write32(ctx, c4 + ENVMAP_CACHE_INDEX, mem_read32(ctx, c4 + ENVMAP_CACHE_INDEX) + 1);
        port_frame_leave(ctx, 0x20);
        return;                                                         /* r3 as it is */
    }
    if (mode & ENVMAP_MODE_FILL) {
        if (count) {
            const u32 c = mem_read32(ctx, NJ_ENVMAP_CACHE);
            guest_call(ctx, PSO3_memcpy, mem_read32(ctx, c + mem_read32(ctx, c + ENVMAP_CACHE_INDEX) * ENVMAP_CACHE_ENTRY_SIZE),
                       mem_read32(ctx, NJ_ENVMAP_BUFFER), count << 5);
        }
        const u32 c = mem_read32(ctx, NJ_ENVMAP_CACHE);
        mem_write32(ctx, c + ENVMAP_CACHE_INDEX, mem_read32(ctx, c + ENVMAP_CACHE_INDEX) + 1);
    }
    const u32 polys = mem_read32(ctx, model + CHNKMODEL_POLYGONS);
    if (polys) guest_call(ctx, NJ_FN_ENVMAP_POLYGONS, polys, buf);
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x20);
}
/* 2026-11-19 (sweep 3, card 73): the original keeps r29 = model (then the cache size), r30 = the vertex
 * count and r31 = the buffer during its calls; callees save them into their frames and later draws read
 * those stack words. The body sets them, this restores them as the epilogue does. */
void port_CHNK_MemoryAssert(CPUState* ctx) {
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    chnk_memory_assert(ctx);
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
}

/* ---- GVM / GVR texture loading ---- */

/* the texture error record (unnamed leaf 0x80388EC0 clears it): +0, +4 = -1 (+0 = the index of a
 * texture whose release failed), +8 = an error code, +0xC, +0x10 = 0 */
static void tex_error_clear(CPUState* ctx) {
    mem_write32(ctx, NJ_TEX_ERROR_INDEX, 0xFFFFFFFFu);
    mem_write32(ctx, NJ_TEX_ERROR_INDEX + 4, 0xFFFFFFFFu);
    for (u32 k = 8; k <= 0x10; k += 4) mem_write32(ctx, NJ_TEX_ERROR_INDEX + k, 0);
}
static void tex_error(CPUState* ctx, u32 code) { mem_write32(ctx, NJ_TEX_ERROR_INDEX + 8, code); }

/* the chunk stream's leaves: the base and position set (0x8038C47C), n bytes taken (0x8038C488),
 * a seek (0x8038C49C: 1 = from the position, 0 = from the base), a word byte-swapped in place
 * (0x8038C444) */
static void chunk_begin(CPUState* ctx, u32 p) { mem_write32(ctx, NJ_CHUNK_BASE, p); mem_write32(ctx, NJ_CHUNK_CURSOR, p); }
static u32 chunk_take(CPUState* ctx, u32 n) {
    const u32 p = mem_read32(ctx, NJ_CHUNK_CURSOR);
    mem_write32(ctx, NJ_CHUNK_CURSOR, p + n);
    return p;
}
static void chunk_seek(CPUState* ctx, u32 off, s32 from) {
    if (from == 1) mem_write32(ctx, NJ_CHUNK_CURSOR, mem_read32(ctx, NJ_CHUNK_CURSOR) + off);
    else if (from == 0) mem_write32(ctx, NJ_CHUNK_CURSOR, mem_read32(ctx, NJ_CHUNK_BASE) + off);
}
static void swap_word(CPUState* ctx, u32 a) {
    const u32 w = mem_read32(ctx, a);
    mem_write32(ctx, a, (w >> 24) | ((w >> 8) & 0xFF00u) | ((w << 8) & 0xFF0000u) | (w << 24));
}
/* the size of a GVM entry record for header flags (0x8038C658): 2 (the global index), 30 with a
 * name (flag 1), +2 per flag 2 / 4, +4 with flag 8 */
static u32 gvm_record_size(u32 flags) {
    u32 n = (flags & GVM_FLAG_NAME) ? 0x1E : 2;
    if (flags & GVM_FLAG_SKIP_A) n += 2;
    if (flags & GVM_FLAG_SKIP_B) n += 2;
    if (flags & GVM_FLAG_ATTR) n += 4;
    return n;
}

/* PSO3_Gvr_UploadToGX(data, list) (original: 0x8038C7E0) - in fact the load of a whole GVM
 * archive in memory into texture list `list`: the "GVMH" header (byte-swapped in place; error 1 for
 * no data, 4 for a bad tag) gives list +4 = the count and the entry table
 * (Njtl_BuildTextureTable); the stream then goes to the first GVRT chunk (unnamed 0x8038C6A8).
 * For each texture number in turn, the entry with that global index (+4 low half) is found;
 * unnamed 0x803884C0 resolves its global index and attributes (-1 = error 7; 1 = it shares the
 * previous entry's image - its GVRT chunk is skipped); otherwise a slot is made (unnamed 0x80389328: 0 = made, -1 = error 6)
 * and the image uploaded (unnamed 0x8038927C; on -1 the slot is freed, 0x803892FC), then waited
 * for (0x8038848C until it returns 1). Returns 1, or -1 on an error (the code in the record). */
void port_Gvr_UploadToGX(CPUState* ctx) {
    const u32 data = ctx->gpr[3], list = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x40);
    for (u32 r = 25; r <= 31; r++) mem_write32(ctx, f + STK_GVR_SAVED_GPRS + (r - 25) * 4, ctx->gpr[r]);   /* _savegpr_25 */
    mem_write32(ctx, f + STK_GVR_ATTRS, 0xFFFFFFFFu);
    tex_error_clear(ctx);
    u32 result = 1;
    if (!data) { tex_error(ctx, 1); result = 0xFFFFFFFFu; goto out; }
    chunk_begin(ctx, data);
    const u32 head = chunk_take(ctx, 0xC);
    swap_word(ctx, head); swap_word(ctx, head + 4);
    if (mem_read32(ctx, head) != GVM_TAG_GVMH) { tex_error(ctx, 4); result = 0xFFFFFFFFu; goto out; }   /* "GVMH" */
    mem_write32(ctx, list + 4, (u32)(s32)(s16)mem_read16(ctx, head + GVMH_COUNT));
    guest_call(ctx, PSO3_Njtl_BuildTextureTable, list, gvm_record_size(mem_read16(ctx, head + GVMH_FLAGS)), head);
    chunk_seek(ctx, mem_read32(ctx, head + GVMH_SIZE) + 8, 0);
    guest_call(ctx, NJ_FN_CHUNK_TO_GVRT);
    const s32 count = (s32)mem_read32(ctx, list + TEXLIST_COUNT);
    for (s32 n = 0; n < count; n++) {
        u32 e = 0;
        for (s32 k = 0; k < count; k++, e++)
            if ((u32)n == (mem_read32(ctx, mem_read32(ctx, list) + e * TLENTRY_SIZE + TLENTRY_ATTR) & 0xFFFF)) break;
        guest_call(ctx, NJ_FN_TEX_RESOLVE, list, e, f + STK_GVR_GLOBAL_INDEX, f + STK_GVR_ATTRS);
        const s32 found = (s32)ctx->gpr[3];
        if (found == -1) { tex_error(ctx, 7); result = 0xFFFFFFFFu; goto out; }
        const u32 gvrt = chunk_take(ctx, 0x10);
        swap_word(ctx, gvrt); swap_word(ctx, gvrt + 4);
        if (mem_read32(ctx, gvrt) != GVM_TAG_GVRT) { tex_error(ctx, 4); result = 0xFFFFFFFFu; goto out; }   /* "GVRT" */
        const u32 image = chunk_take(ctx, mem_read32(ctx, gvrt + 4) - 8);
        if (found) continue;
        guest_call(ctx, NJ_FN_TEX_SLOT_MAKE, list, e, mem_read32(ctx, f + STK_GVR_GLOBAL_INDEX), mem_read32(ctx, f + STK_GVR_ATTRS), gvrt + 8, f + STK_GVR_SLOT);
        const s32 made = (s32)ctx->gpr[3];
        if (made > 0 || made < -1) continue;
        if (made == -1) { tex_error(ctx, 6); result = 0xFFFFFFFFu; goto out; }
        guest_call(ctx, NJ_FN_TEX_UPLOAD, mem_read32(ctx, f + STK_GVR_SLOT), image);
        if ((s32)ctx->gpr[3] == -1) {
            guest_call(ctx, NJ_FN_TEX_SLOT_FREE, mem_read32(ctx, f + STK_GVR_SLOT));
            result = 0xFFFFFFFFu;
            goto out;
        }
        do guest_call(ctx, NJ_FN_TEX_UPLOAD_WAIT); while (ctx->gpr[3] != 1);
    }
out:
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x40);
}

/* GVR_LoadFile(list, n) (original: 0x8038BEE0): texture n of `list` loaded from the disc file
 * "<its name>.GVR" (the name made by unnamed 0x803886C0): unless it shares the previous entry's
 * image (unnamed 0x803884C0 non-zero: that is returned), the file is opened (error 2), its 32-byte
 * header read into NJ_GVR_HEADER_BUF and parsed (unnamed 0x80388320), a slot made (0x80389328 -
 * non-zero is returned), and the rest of the file (rounded up to 32 bytes) read straight into the
 * slot's image memory (NJ_TEX_SLOTS[slot] +0xC -> +0x20). Returns 1, or -1. */
void port_GVR_LoadFile(CPUState* ctx) {
    const u32 list = ctx->gpr[3], n = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0xA0);
    for (u32 r = 26; r <= 31; r++) mem_write32(ctx, f + STK_LOAD_SAVED_GPRS + (r - 26) * 4, ctx->gpr[r]);   /* _savegpr_26 */
    const u32 file = f + STK_LOAD_FILEINFO;
    tex_error_clear(ctx);
    guest_call(ctx, NJ_FN_TEX_RESOLVE, list, n, f + STK_GVR_GLOBAL_INDEX, f + STK_GVR_ATTRS);
    if (ctx->gpr[3]) goto out;                                          /* r3 as it is */
    guest_call(ctx, NJ_FN_TEX_FILE_NAME, f + STK_LOAD_NAME, mem_read32(ctx, mem_read32(ctx, list) + n * TLENTRY_SIZE), NJ_STR_GVR_EXT);
    guest_call(ctx, PSO3_DVDOpen, f + STK_LOAD_NAME, file);
    if (!ctx->gpr[3]) { tex_error(ctx, 2); ctx->gpr[3] = 0xFFFFFFFFu; goto out; }
    const u32 length = (mem_read32(ctx, file + DVDFILE_LENGTH) + 0x1F) & ~0x1Fu;
    guest_call(ctx, PSO3_DVDReadPrio, file, NJ_GVR_HEADER_BUF, GVR_HEADER_SIZE, 0, 2);
    if (ctx->gpr[3] == 0xFFFFFFFFu) { guest_call(ctx, PSO3_DVDClose, file); ctx->gpr[3] = 0xFFFFFFFFu; goto out; }
    guest_call(ctx, NJ_FN_GVR_PARSE_HEADER, f + STK_LOAD_PARSED_A, f + STK_LOAD_PARSED_B, NJ_GVR_HEADER_BUF);
    const u32 body = ctx->gpr[3];
    if (!body) { guest_call(ctx, PSO3_DVDClose, file); ctx->gpr[3] = 0xFFFFFFFFu; goto out; }
    if (mem_read32(ctx, f + STK_GVR_GLOBAL_INDEX) != 0xFFFFFFFFu) mem_write32(ctx, f + STK_LOAD_PARSED_B, mem_read32(ctx, f + STK_GVR_GLOBAL_INDEX));
    guest_call(ctx, NJ_FN_TEX_SLOT_MAKE, list, n, mem_read32(ctx, f + STK_LOAD_PARSED_B), mem_read32(ctx, f + STK_GVR_ATTRS), f + STK_LOAD_PARSED_A, f + STK_GVR_SLOT);
    const u32 made = ctx->gpr[3];
    if (made) { guest_call(ctx, PSO3_DVDClose, file); ctx->gpr[3] = made; goto out; }
    const u32 offset = body - NJ_GVR_HEADER_BUF;
    const u32 slot = mem_read32(ctx, NJ_TEX_SLOTS) + mem_read32(ctx, f + STK_GVR_SLOT) * TEXSLOT_SIZE;
    guest_call(ctx, PSO3_DVDReadPrio, file, mem_read32(ctx, mem_read32(ctx, slot + TEXSLOT_OBJ) + TEXSLOT_OBJ_IMAGE), length - offset, offset, 2);
    guest_call(ctx, PSO3_DVDClose, file);
    ctx->gpr[3] = 1;
out:
    port_frame_leave(ctx, 0xA0);
}

/* ---- the Ninja chunk file reader ---- */

/* PSO3_Nj_ParseChunk(file, &pos, &type) (original: 0x8038CA84): the chunk at file + pos - a tag
 * and a little-endian size (each read through the frame with Nj_MemCopy and byte-swapped in place,
 * unnamed leaves 0x8038CA1C / 0x8038CA54) - copied into a new SysHeap block (DCFlushRange'd).
 * *type = the tag, GameCube variants mapped to the Ninja ones (GJTL -> NJTL, GJCM -> NJCM, GJBM ->
 * NJBM, GCAM -> NCAM, GMDM -> NMDM, GLIM -> NLIM, GSSM -> NSSM; NJCA, NJIN, NJLI kept); an unknown
 * tag gives "****" and 0, as does a failed allocation. A following POF0 chunk is applied: its bytes
 * are pointer-offset steps (top 2 bits: 01 = 6 bits, 10 = 14 bits, 11 = 30 bits, in words; 00 =
 * nothing), and each word reached that is not 0 gets the block's address added. pos advances past
 * all of it (the POF0 size field only by 4 - as the original). Returns the block. */
static const u32 chunk_types[][2] = {
    { 0x4E4A4341u, 0x4E4A4341u }, { 0x474A544Cu, 0x4E4A544Cu }, { 0x4E4A544Cu, 0x4E4A544Cu },
    { 0x474A424Du, 0x4E4A424Du }, { 0x4743414Du, 0x4E43414Du }, { 0x474A434Du, 0x4E4A434Du },
    { 0x4E4A434Du, 0x4E4A434Du }, { 0x474D444Du, 0x4E4D444Du }, { 0x4E4D444Du, 0x4E4D444Du },
    { 0x474C494Du, 0x4E4C494Du }, { 0x4753534Du, 0x4E53534Du }, { 0x4E53534Du, 0x4E53534Du },
    { 0x4E4A494Eu, 0x4E4A494Eu }, { 0x4E4A4C49u, 0x4E4A4C49u },
};
static u32 chunk_swap32(u32 w) { return (w >> 24) | ((w >> 8) & 0xFF00u) | ((w << 8) & 0xFF0000u) | (w << 24); }

void port_Nj_ParseChunk(CPUState* ctx) {
    const u32 file = ctx->gpr[3], pos = ctx->gpr[4], type = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x30);
    for (u32 r = 28; r <= 31; r++) mem_write32(ctx, f + STK_CHUNK_SAVED_GPRS + (r - 28) * 4, ctx->gpr[r]);
    u32 at = file + mem_read32(ctx, pos), word = 0;
    guest_call(ctx, PSO3_Nj_MemCopy, f + STK_CHUNK_TAG, at, 4);
    swap_word(ctx, f + STK_CHUNK_TAG);
    guest_call(ctx, PSO3_Nj_MemCopy, f + STK_CHUNK_SIZE, at + 4, 4);
    swap_word(ctx, f + STK_CHUNK_SIZE);
    at += 8;
    mem_write32(ctx, pos, mem_read32(ctx, pos) + 8);
    const u32 tag = chunk_swap32(mem_read32(ctx, f + STK_CHUNK_TAG));
    mem_write32(ctx, f + STK_CHUNK_TAG, tag);
    u32 kind = 0;
    for (u32 i = 0; i < sizeof chunk_types / sizeof chunk_types[0]; i++)
        if (chunk_types[i][0] == tag) { kind = chunk_types[i][1]; break; }
    if (!kind) { mem_write32(ctx, type, CHUNK_TAG_UNKNOWN); ctx->gpr[3] = 0; goto out; }   /* "****" */
    mem_write32(ctx, type, kind);
    guest_call(ctx, PSO3_SysHeap_Alloc, mem_read32(ctx, f + STK_CHUNK_SIZE));
    const u32 block = ctx->gpr[3];
    if (!block) { ctx->gpr[3] = 0; goto out; }
    guest_call(ctx, PSO3_Nj_MemCopy, block, at, mem_read32(ctx, f + STK_CHUNK_SIZE));
    guest_call(ctx, PSO3_DCFlushRange, block, mem_read32(ctx, f + STK_CHUNK_SIZE));
    at += mem_read32(ctx, f + STK_CHUNK_SIZE);
    mem_write32(ctx, pos, mem_read32(ctx, pos) + mem_read32(ctx, f + STK_CHUNK_SIZE));
    guest_call(ctx, PSO3_Nj_MemCopy, f + STK_CHUNK_TAG, at, 4);
    swap_word(ctx, f + STK_CHUNK_TAG);
    mem_write32(ctx, pos, mem_read32(ctx, pos) + 4);
    mem_write32(ctx, f + STK_CHUNK_TAG, chunk_swap32(mem_read32(ctx, f + STK_CHUNK_TAG)));
    if (mem_read32(ctx, f + STK_CHUNK_TAG) == CHUNK_TAG_POF0) {                     /* "POF0" */
        guest_call(ctx, PSO3_Nj_MemCopy, f + STK_CHUNK_SIZE, at + 4, 4);
        swap_word(ctx, f + STK_CHUNK_SIZE);
        at += 8;
        mem_write32(ctx, pos, mem_read32(ctx, pos) + 4);
        while (mem_read32(ctx, f + STK_CHUNK_SIZE)) {
            guest_call(ctx, PSO3_Nj_MemCopy, f + STK_POF_BYTE0, at, 1);
            at += 1;
            mem_write32(ctx, pos, mem_read32(ctx, pos) + 1);
            mem_write32(ctx, f + STK_CHUNK_SIZE, mem_read32(ctx, f + STK_CHUNK_SIZE) - 1);
            const u32 b = mem_read8(ctx, f + STK_POF_BYTE0);
            u32 step;
            switch (b & 0xC0) {
            case 0x40: step = b & 0x3F; break;
            case 0x80:
                guest_call(ctx, PSO3_Nj_MemCopy, f + STK_POF_BYTE1, at, 1);
                at += 1;
                mem_write32(ctx, f + STK_CHUNK_SIZE, mem_read32(ctx, f + STK_CHUNK_SIZE) - 1);
                mem_write32(ctx, pos, mem_read32(ctx, pos) + 1);
                step = ((mem_read8(ctx, f + STK_POF_BYTE0) & 0x3Fu) << 8) | mem_read8(ctx, f + STK_POF_BYTE1);
                break;
            case 0xC0:
                guest_call(ctx, PSO3_Nj_MemCopy, f + STK_POF_BYTE1, at, 1);
                mem_write32(ctx, f + STK_CHUNK_SIZE, mem_read32(ctx, f + STK_CHUNK_SIZE) - 1);
                guest_call(ctx, PSO3_Nj_MemCopy, f + STK_POF_BYTE2, at + 1, 1);
                mem_write32(ctx, f + STK_CHUNK_SIZE, mem_read32(ctx, f + STK_CHUNK_SIZE) - 1);
                guest_call(ctx, PSO3_Nj_MemCopy, f + STK_POF_BYTE3, at + 2, 1);
                at += 3;
                mem_write32(ctx, f + STK_CHUNK_SIZE, mem_read32(ctx, f + STK_CHUNK_SIZE) - 1);
                mem_write32(ctx, pos, mem_read32(ctx, pos) + 3);
                step = ((mem_read8(ctx, f + STK_POF_BYTE0) & 0x3Fu) << 24) | ((u32)mem_read8(ctx, f + STK_POF_BYTE1) << 16)
                     | ((u32)mem_read8(ctx, f + STK_POF_BYTE2) << 8) | mem_read8(ctx, f + STK_POF_BYTE3);
                break;
            default: continue;                                          /* 00: nothing */
            }
            word += step << 2;
            const u32 v = mem_read32(ctx, block + word);
            if (v) mem_write32(ctx, block + word, v + block);
        }
    }
    ctx->gpr[3] = block;
out:
    port_frame_leave(ctx, 0x30);
}

/* ---- names used by the env-map, 2D, print and start-up ports below ---- */

/* GX constants (the GX SDK's own enum values) */
enum {
    GXATTR_POS = 9, GXATTR_NRM = 0xA, GXATTR_CLR0 = 0xB, GXATTR_TEX0 = 0xD,   /* GXAttr: vertex attributes */
    GXPRIM_QUADS = 0x80, GXPRIM_TRISTRIP = 0x98,                              /* GXBegin primitive types */
    GXVTXFMT_2D = 4,                                                          /* vertex format of the 2D emitters */
    GX_TEXMTX0 = 0x1E, GX_TEXMTX4 = 0x2A, GX_TEXMTX10 = 0x3C, GX_PTIDENTITY = 0x7D,
    GX_TEVOP_MODULATE = 0, GX_TEVOP_PASSCLR = 4, GX_COLOR0A0 = 4, GX_NULL = 0xFF,
    GX_LEQUAL = 3, GX_GREATER = 4, GX_ALWAYS = 7, GX_AOP_AND = 0,
    GX_TF_CMPR = 0xE, GX_BL_SRCALPHA = 4, GX_BL_INVSRCALPHA = 5,
    GX_WRAP_CLAMP = 0, GX_WRAP_REPEAT = 1, GX_WRAP_MIRROR = 2,
};
#define GXHDR_FLAG_ALPHA 0x40000000u    /* texture has an alpha channel (GX header flags) */
/* strip lists: flags bits 0-13 = strip count, bits 14-15 = extra s16 per index entry */
#define STRIPS_COUNT_MASK 0x3FFF
#define STRIPS_SKIP_SHIFT 14
enum {
    ENVVERT_SHIFT = 5,            /* the vertices are 32 bytes: index << 5 */
    ENVVERT_COLOUR = 0x18,        /* the vertex's ARGB colour */
    ENVVERT_SECOND_SET = 0x40,    /* the second set of 6 floats (FLAGGED) */
    STK_STRIPSKIP_SAVED_GPRS = 0x14,
    STK_ENVPOLY_SAVED_GPRS = 0x18, STK_ENVPOLY_STRIPS = 0x10, STK_ENVPOLY_VERTS = 0xC, STK_ENVPOLY_SFLAGS = 8,
    STK_BLENDSTATE_SAVED_GPRS = 0x10,
    STK_FRAME_R30 = 8,            /* with STK_FRAME_R31: r30 / r31 saved in a 0x10 frame */
};
/* env-map polygon-list commands (the low byte of each s16 command) */
enum {
    ENVCMD_END = 0xFF,
    ENVCMD_BLEND = 1, ENVCMD_CACHE_STORE = 4, ENVCMD_CACHE_DRAW = 5,
    ENVCMD_TEXTURE_FIRST = 8, ENVCMD_COLOUR_FIRST = 0x10, ENVCMD_STRIPS_FIRST = 0x40,
    ENVTYPE_PLAIN = 0x40, ENVTYPE_UV = 0x41, ENVTYPE_UV_HI = 0x42, ENVTYPE_AFTER_STRIPS = 0x43,
    ENVFLAG_SECOND_SET = 0x40,    /* strip flags bit: the second vertex float set / no UV */
    ENVSKIP_BLENDED = 0x200, ENVSKIP_OPAQUE = 0x400,   /* added to NJ_ENVMAP_SKIP by BlendState */
    ENVB_BLEND_SET = 8,           /* NJ_ENVMAP_B bit set by a blend command */
};
#define ENVBLEND_MASK 0x3F00u
#define ENVBLEND_SRC_MASK 0x3800u
#define ENVBLEND_SRC_SHIFT 11
#define ENVBLEND_DST_MASK 0x700u
#define ENVBLEND_DST_SHIFT 8
#define ENVCMD_TEXTURE_MASK 0x1FFF
/* env-map texture command wrap bits */
enum { ENVWRAP_S_CLAMP = 0x2000, ENVWRAP_S_MIRROR = 0x8000, ENVWRAP_T_CLAMP = 0x1000, ENVWRAP_T_MIRROR = 0x4000 };
/* NJ_RENDER_MODE bits */
enum {
    NJRM_COLOUR_SET = 0x10, NJRM_COLOUR_ADD = 0x20,     /* env-map colour: NJ_ADD_COLOUR replaces / is added */
    NJRM_BIT_1 = 1, NJRM_NO_ZWRITE = 0x400, NJRM_CONST_ATTR = 0x800,
    NJRM_EXTRA_STAGE = 0x80000,
    NJRM_ALPHA_REF_ZERO = 0x200000, NJRM_CMPR_ALPHA_ONLY = 0x400000, NJRM_FOG_REF = 0x1000000,
};
/* r2 constant pool: f32 values (read with python tools/port_peek.py r2-0x...) */
#define CP_F32_ONE_A (GUEST_R2 - 0x1E58)         /* f32 1.0: env-value test A */
#define CP_F32_ZERO_A (GUEST_R2 - 0x1E54)        /* f32 0.0: env-value test B */
#define CP_U32_CUT_A (GUEST_R2 - 0x1E60)         /* u32 1 */
#define CP_U32_CUT_B (GUEST_R2 - 0x1E5C)         /* u32 2 */
#define CP_F32_PROJ_C_COLOUR (GUEST_R2 - 0x1E70) /* f32 -1.0: projection constant c */
#define CP_F32_PROJ_C_UV (GUEST_R2 - 0x1E68)     /* f32 -1.0 */
#define CP_F32_PROJ_C_STRIP (GUEST_R2 - 0x1E78)  /* f32 -1.0 */
#define CP_F32_PROJ_C_SPRITE (GUEST_R2 - 0x1F98) /* f32 -1.0 */
#define CP_F32_PRINT_ZERO (GUEST_R2 - 0x2098)    /* f32 0.0: font LOD / projection top, left, near */
#define CP_F32_PRINT_TEXSCALE (GUEST_R2 - 0x2094) /* f32 0.0078125 = 1/128: font texture matrix scale */
#define CP_F32_PRINT_ONE (GUEST_R2 - 0x2090)     /* f32 1.0 */
#define CP_F32_PRINT_BOTTOM (GUEST_R2 - 0x208C)  /* f32 480.0 */
#define CP_F32_PRINT_RIGHT (GUEST_R2 - 0x2088)   /* f32 640.0 */
#define CP_F32_PRINT_FAR (GUEST_R2 - 0x2084)     /* f32 100.0 */
/* r2 pool offsets read by pool_f32 / pool_f64 */
enum {
    POOLOFF_ZERO = 0x1FE0,         /* f32 0.0 */
    POOLOFF_ONE = 0x1FDC,          /* f32 1.0 */
    POOLOFF_VIEW_DIST = 0x1FD0,    /* f32 500.0 */
    POOLOFF_FAR_CLIP = 0x1FCC,     /* f32 60000.0 */
    POOLOFF_INV_65535 = 0x1FC8,    /* f32 1.5259e-5 (about 1 / 65535) */
    POOLOFF_PI = 0x1FC4,           /* f32 3.14159 */
    POOLOFF_TURN = 0x1FC0,         /* f32 65536.0 */
    POOLOFF_MAGIC_U32 = 0x1FD8,    /* f64: 2^52, u32 -> double */
    POOLOFF_MAGIC_S32 = 0x1FB8,    /* f64: 2^52 + 2^31, s32 -> double */
};
#define DOUBLE_2P52_HI 0x43300000u       /* high word of 2^52 */
/* 2D emitters: vertex layouts {stride, colour offset, uv offset} */
enum { V2D_FLAT_STRIDE = 0x10, V2D_FLAT_COLOUR = 0xC, V2D_UV_STRIDE = 0x18, V2D_UV_COLOUR = 0x14, V2D_UV_OFFSET = 0xC };
/* the sprite quad record */
enum {
    SPR_X = 0, SPR_Y = 4, SPR_Z = 8, SPR_EDGE1_X = 0xC, SPR_EDGE1_Y = 0x10, SPR_EDGE2_X = 0x14, SPR_EDGE2_Y = 0x18,
    SPR_U = 0x20, SPR_V = 0x24, SPR_U_EDGE1 = 0x28, SPR_V_EDGE1 = 0x2C, SPR_U_EDGE2 = 0x30, SPR_V_EDGE2 = 0x34,
    STK_SPRITE_F31 = 0x10, STK_SPRITE_F31_PS1 = 0x1C,
};
/* the texture-list context's wrap word and the GX header seen from header + 4 */
enum {
    TLCTX_WRAP_FLAGS = 0xC,
    GXH4_FORMAT = 0, GXH4_WIDTH = 0xC, GXH4_HEIGHT = 0x10, GXH4_FLAGS = 0x18, GXH4_IMAGE = 0x1C,
    TLCTX_SIZE = 0x28, TLCTX_COUNT = 6,
    TEXSLOT_PALETTE_NAME = 8,
};
#define CTXWRAP_S_CLAMP 0x10000
#define CTXWRAP_S_MIRROR 0x40000
#define CTXWRAP_T_CLAMP 0x8000
#define CTXWRAP_T_MIRROR 0x20000
/* the debug print: queue entries and stack slots */
enum {
    PRINTQ_X = 0, PRINTQ_Y = 2, PRINTQ_SIZE = 4, PRINTQ_COLOUR = 8, PRINTQ_TEXT = 0xC, PRINTQ_ENTRY_SIZE = 0x10,
    STK_PRINT_TEXMTX = 0x78, STK_PRINT_PROJ = 0x38, STK_PRINT_POSMTX = 8,
    PRINT_FONT_SIZE = 0x80,
};
/* motion tree node and draw context */
enum {
    MOTNODE_FLAGS = 0, MOTNODE_MODEL = 4, MOTNODE_CHILD = 0x2C, MOTNODE_SIBLING = 0x30, MOTNODE_FLAG_NO_MODEL = 8,
    DRAWCTX_MODEL_FN = 0xC,
};
/* the alternative blend word: a << 14 | b << 11 | c << 8 | d */
enum { ALTBLEND_SHIFT_A = 14, ALTBLEND_SHIFT_B = 11, ALTBLEND_SHIFT_C = 8 };
/* video config block and screen record */
enum {
    VCFG_RMODE = 0, VCFG_INTERVAL = 4, VCFG_XFB_A = 8, VCFG_XFB_B = 0xC, VCFG_VIDEO_10 = 0x10, VCFG_VIDEO_14 = 0x14,
    VCFG_HEAP_START = 0x18, VCFG_HEAP_SIZE = 0x1C,
    SCREEN_TV_MODE = 0, SCREEN_EFB_HEIGHT = 6, SCREEN_XFB_HEIGHT = 8, SCREEN_ANTIALIAS = 0x19,
    SCREEN_SAMPLE_PATTERN = 0x1A, SCREEN_VFILTER = 0x32,
    STK_GX_W_HI = 8, STK_GX_W_LO = 0xC, STK_GX_H_HI = 0x10, STK_GX_H_LO = 0x14, STK_GX_SAVED_GPRS = 0x20,
    TLUT_TMEM_BASE = 0xC0000, TLUT_SMALL_COUNT = 0x40, TLUT_SMALL_STEP = 0x200, TLUT_LARGE_STEP = 0x2000,
    TLUT_REGION_SIZE = 0x10,
};
/* view defaults: NJ_VIEW_SCREEN fields */
enum {
    VIEW_WD = 0, VIEW_HD = 4, VIEW_INV_WD = 0x10, VIEW_INV_HD = 0x14, VIEW_DISTANCE = 0x18,
    VIEW_WIDTH = 0x1C, VIEW_HEIGHT = 0x20, VIEW_ASPECT = 0x24, VIEWCLIP_NEAR = 4,
};
/* VIGetTvFormat results, njSetTvFormat's panic line (gjSystem.c line 829) */
enum { VITV_NTSC = 0, VITV_PAL = 1, VITV_MPAL = 2 };
#define OSPANIC_LINE_TVFORMAT 0x33D
/* the sine table */
enum { SINCOS_TABLE_BYTES = 0x80000, SINCOS_ANGLES = 0x10000, SINCOS_ENTRY_SIZE = 8 };
/* texture-name buffers of InitTexNames */
enum { TLENTRY_NAME = 0, TEXNAME_BUFFER_SIZE = 0x1C };
/* the env-map colour command's stack slots */
enum {
    STK_COLCMD_FOG = 8, STK_COLCMD_PLAIN = 0xC, STK_COLCMD_SET_COPY = 0x10, STK_COLCMD_ADD_COPY = 0x14,
    STK_COLCMD_ADD_OUT = 0x18, STK_COLCMD_SET_OUT = 0x1C, STK_COLCMD_RGBA = 0x20, STK_COLCMD_FLOATS = 0x24,
};

/* ---- the env-map draw of a chunk model's polygon list (the walker 0x803931AC and its strip
 * drawers). Strip lists: flags bits 0-13 = the number of strips, bits 14-15 = how many extra s16
 * per index entry to skip; each strip an s16 count (|n|; the sign is the winding, not used here),
 * then per vertex an s16 index into 32-byte vertices (and the strip's own extra s16s). FIFO
 * floats are copied as bits (lfs/stfs), as in DrawIndexedStrips. ---- */

/* the skip test shared by three strip drawers: with NJ_ENVMAP_SKIP bit 1 and 0x200, or bit 2 and
 * 0x400, the strips are walked but not sent; bits 0x600 are cleared either way (unnamed leaf
 * 0x80393D74) */
static void envmap_skip_clear(CPUState* ctx) { mem_write32(ctx, NJ_ENVMAP_SKIP, mem_read32(ctx, NJ_ENVMAP_SKIP) & ~0x600u); }
static bool envmap_strips_drawn(CPUState* ctx) {
    const u32 s = mem_read32(ctx, NJ_ENVMAP_SKIP);
    bool draw = true;
    if (s) {
        if (s & 1) { if (s & 0x200) { envmap_skip_clear(ctx); draw = false; } }
        else if ((s & 2) && (s & 0x400)) { envmap_skip_clear(ctx); draw = false; }
    }
    envmap_skip_clear(ctx);
    return draw;
}
static void fifo_floats(CPUState* ctx, u32 at, u32 n) { for (u32 k = 0; k < n; k++) mem_write32(ctx, GX_FIFO, mem_read32(ctx, at + 4 * k)); }
static u32 strip_count(CPUState* ctx, u32* p) {
    const s32 n = (s16)mem_read16(ctx, *p);
    *p += 2;
    return (u32)(n < 0 ? -n : n);
}

/* Nj_unnamed_8039292C(strips, vertices, flags): position + normal strips (6 floats a vertex) */
void port_Nj_EnvMapStrips(CPUState* ctx) {
    u32 cursor = ctx->gpr[3];
    const u32 verts = ctx->gpr[4], flags = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 26; r <= 31; r++) mem_write32(ctx, f + STK_STRIPS_SAVED_GPRS + (r - 26) * 4, ctx->gpr[r]);   /* _savegpr_26 */
    const u32 skip = ((flags >> STRIPS_SKIP_SHIFT) & 3) << 1;
    u32 strips = flags & STRIPS_COUNT_MASK, v = 0;
    /* vertex description: position + normal only */
    guest_call(ctx, PSO3_GXClearVtxDesc);
    guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_POS, 1);
    guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_NRM, 1);
    /* one GXBegin per strip, then 6 floats for each of its vertices */
    do {
        u32 count = strip_count(ctx, &cursor);
        guest_call(ctx, PSO3_GXBegin, GXPRIM_TRISTRIP, 0, count & 0xFFFF);
        do {
            v = verts + ((u32)(s32)(s16)mem_read16(ctx, cursor) << ENVVERT_SHIFT);
            cursor += 2;
            fifo_floats(ctx, v, 6);
            cursor += skip;
        } while (--count != 0);
    } while (--strips != 0);
    ctx->gpr[3] = v;
    port_frame_leave(ctx, 0x20);
}

/* Nj_unnamed_80393C00(strips, vertices, flags): as 0x8039292C but with the skip test, and the 6
 * floats taken at the vertex + 0x40 (FLAGGED: what that second set is - two entries on) */
void port_Nj_EnvMapStripsSkip(CPUState* ctx) {
    u32 cursor = ctx->gpr[3];
    const u32 verts = ctx->gpr[4], flags = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x30);
    for (u32 r = 25; r <= 31; r++) mem_write32(ctx, f + STK_STRIPSKIP_SAVED_GPRS + (r - 25) * 4, ctx->gpr[r]);   /* _savegpr_25 */
    const u32 skip = ((flags >> STRIPS_SKIP_SHIFT) & 3) << 1;
    u32 strips = flags & STRIPS_COUNT_MASK, v = 0;
    const bool draw = envmap_strips_drawn(ctx);
    guest_call(ctx, PSO3_GXClearVtxDesc);
    guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_POS, 1);
    guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_NRM, 1);
    /* one GXBegin per strip; the strips are walked but not sent when the skip test says so */
    do {
        u32 count = strip_count(ctx, &cursor);
        if (draw) guest_call(ctx, PSO3_GXBegin, GXPRIM_TRISTRIP, 0, count & 0xFFFF);
        do {
            v = verts + ((u32)(s32)(s16)mem_read16(ctx, cursor) << ENVVERT_SHIFT);
            cursor += 2;
            if (draw) fifo_floats(ctx, v + ENVVERT_SECOND_SET, 6);
            cursor += skip;
        } while (--count != 0);
    } while (--strips != 0);
    ctx->gpr[3] = v;
    port_frame_leave(ctx, 0x30);
}

/* Nj_unnamed_80392794(strips, vertices, flags, uv_hi): position + normal + an s16 UV pair from the
 * strip (vertex format 0 texcoord 0: s16 with 12 fraction bits if uv_hi, else 8), with the skip
 * test */
void port_Nj_EnvMapStripsUV(CPUState* ctx) {
    u32 cursor = ctx->gpr[3];
    const u32 verts = ctx->gpr[4], flags = ctx->gpr[5], uv_hi = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 26; r <= 31; r++) mem_write32(ctx, f + STK_STRIPS_SAVED_GPRS + (r - 26) * 4, ctx->gpr[r]);   /* _savegpr_26 */
    const u32 skip = ((flags >> STRIPS_SKIP_SHIFT) & 3) << 1;
    u32 strips = flags & STRIPS_COUNT_MASK;
    const bool draw = envmap_strips_drawn(ctx);
    /* texcoord 0 as s16: 12 fraction bits with uv_hi, else 8 */
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 0, GXATTR_TEX0, 1, 3, uv_hi ? 0xC : 8);
    guest_call(ctx, PSO3_GXClearVtxDesc);
    guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_POS, 1);
    guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_NRM, 1);
    guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_TEX0, 1);
    do {
        u32 count = strip_count(ctx, &cursor);
        if (draw) guest_call(ctx, PSO3_GXBegin, GXPRIM_TRISTRIP, 0, count & 0xFFFF);
        do {
            const u32 v = verts + ((u32)(s32)(s16)mem_read16(ctx, cursor) << ENVVERT_SHIFT);
            const u16 s = mem_read16(ctx, cursor + 2), t = mem_read16(ctx, cursor + 4);
            cursor += 6;
            if (draw) {
                fifo_floats(ctx, v, 6);
                mem_write16(ctx, GX_FIFO, s);
                mem_write16(ctx, GX_FIFO, t);
            }
            cursor += skip;
        } while (--count != 0);
    } while (--strips != 0);
    if (draw) ctx->gpr[3] = 0xCC010000u;                                /* lis r3 (r3 as it is otherwise) */
    port_frame_leave(ctx, 0x20);
}

/* Nj_unnamed_803948BC(strips, vertices, flags, uv_hi): position (3 floats), the vertex's colour
 * (+0x18, ARGB sent as RGBA) and an s16 UV pair from the strip; vertex format 0 set to match;
 * with the skip test */
void port_Nj_EnvMapStripsColourUV(CPUState* ctx) {
    u32 cursor = ctx->gpr[3];
    const u32 verts = ctx->gpr[4], flags = ctx->gpr[5], uv_hi = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 26; r <= 31; r++) mem_write32(ctx, f + STK_STRIPS_SAVED_GPRS + (r - 26) * 4, ctx->gpr[r]);   /* _savegpr_26 */
    const u32 skip = ((flags >> STRIPS_SKIP_SHIFT) & 3) << 1;
    u32 strips = flags & STRIPS_COUNT_MASK, r3 = 0;
    const bool draw = envmap_strips_drawn(ctx);
    /* vertex format 0: position floats, RGBA8 colour, s16 UV */
    guest_call(ctx, PSO3_GXClearVtxDesc);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 0, GXATTR_POS, 1, 4, 0);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 0, GXATTR_CLR0, 1, 5, 0);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 0, GXATTR_TEX0, 1, 3, uv_hi ? 0xC : 8);
    guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_POS, 1);
    guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_CLR0, 1);
    guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_TEX0, 1);
    do {
        u32 count = strip_count(ctx, &cursor);
        if (draw) guest_call(ctx, PSO3_GXBegin, GXPRIM_TRISTRIP, 0, count & 0xFFFF);
        do {
            const u32 v = verts + ((u32)(s32)(s16)mem_read16(ctx, cursor) << ENVVERT_SHIFT);
            const u16 s = mem_read16(ctx, cursor + 2), t = mem_read16(ctx, cursor + 4);
            cursor += 6;
            r3 = v;
            if (draw) {
                fifo_floats(ctx, v, 3);
                const u32 c = mem_read32(ctx, v + ENVVERT_COLOUR);
                r3 = (c & 0xFFFFFFu) << 8;
                mem_write32(ctx, GX_FIFO, r3 | (c >> 24));
                mem_write16(ctx, GX_FIFO, s);
                mem_write16(ctx, GX_FIFO, t);
            }
            cursor += skip;
        } while (--count != 0);
    } while (--strips != 0);
    ctx->gpr[3] = r3;
    port_frame_leave(ctx, 0x20);
}

/* Nj_unnamed_803931AC(polygons, vertices) - the env-map draw of a chunk model's polygon list
 * (called by CHNK_MemoryAssert with the env-map buffer as the vertices). s16 commands until 0xFF;
 * the low byte is the type:
 *   1: unnamed 0x80392B74(cmd); 0, 2, 3, 6, 7: nothing;
 *   4: the position is cached in slot (cmd >> 8) (0x8053D518[], NJ_ENVMAP_CACHE_DEPTH + 1) and the
 *      walk ENDS; 5: the cached list in slot (cmd >> 8) drawn (recursion), the depth - 1;
 *   8-0x0F: unnamed 0x80392B8C(cmd, next s16);
 *   0x10-0x3F: an s16 count n; 0x80392B74(cmd), 0x80392A28(cmd, the data); n s16s skipped;
 *   0x40 and up, strips: u16 size, s16 strip flags, then the strips. The flags are cmd >> 8 (with
 *      NJ_RENDER_MODE 0x800 first ANDed with NJ_CONST_ATTR_A and ORed with B); when bit 0 differs
 *      from NJ_ENVMAP_A, or NJ_ENVMAP_B is set, unnamed 0x80392CE4(flags) runs; ENVMAP_A = flags,
 *      ENVMAP_B = 0. Types 0x41/0x42 with the hook NJ_ENVMAP_STRIP_HOOK set first go through it
 *      (type, &strips, &vertices, &strip flags - it may change them). Then by type and flags:
 *        0x40, flags 0x40: 0x80392DE4(flags, 1), 0x80392C64, texcoord gen (0, 0, 1, 0x2A, 0, 0x7D),
 *                  DrawIndexedStrips; else 0x80392DE4(flags, 0), 0x80392C18, 0x8039292C;
 *        0x41/0x42: 0x80392DE4(flags, 1); flags 0x40: 0x80392C64, the same texcoord gen, 0x80393C00;
 *                  else 0x80392C64, texcoord gen (0, 1, 4, 0x3C, 0, 0x7D), then 0x803948BC when
 *                  NJ_ENVMAP_E0 is set, else 0x80392794 (uv_hi = type 0x42);
 *        0x43 and up: nothing.
 *      The walk then moves on by size - 1 s16s past the strip flags. */
static void envmap_strips_by_type(CPUState* ctx, u32 type, u32 flags, u32 strips, u32 verts, u32 sflags) {
    if (type == ENVTYPE_PLAIN) {
        if (flags & ENVFLAG_SECOND_SET) {
            guest_call(ctx, NJ_FN_ENVMAP_MAT, flags, 1);
            guest_call(ctx, NJ_FN_ENVMAP_TEV_A);
            guest_call(ctx, PSO3_GXSetTexCoordGen, 0, 0, 1, GX_TEXMTX4, 0, GX_PTIDENTITY);
            guest_call(ctx, PSO3_Nj_DrawIndexedStrips, strips, verts, sflags);
        } else {
            guest_call(ctx, NJ_FN_ENVMAP_MAT, flags, 0);
            guest_call(ctx, NJ_FN_ENVMAP_TEV_B);
            guest_call(ctx, NJ_FN_ENVMAP_STRIPS, strips, verts, sflags);
        }
        return;
    }
    if (type < ENVTYPE_UV || type >= ENVTYPE_AFTER_STRIPS) return;
    guest_call(ctx, NJ_FN_ENVMAP_MAT, flags, 1);
    guest_call(ctx, NJ_FN_ENVMAP_TEV_A);
    if (flags & ENVFLAG_SECOND_SET) {
        guest_call(ctx, PSO3_GXSetTexCoordGen, 0, 0, 1, GX_TEXMTX4, 0, GX_PTIDENTITY);
        guest_call(ctx, NJ_FN_ENVMAP_STRIPS_SKIP, strips, verts, sflags);
    } else {
        guest_call(ctx, PSO3_GXSetTexCoordGen, 0, 1, 4, GX_TEXMTX10, 0, GX_PTIDENTITY);
        guest_call(ctx, mem_read32(ctx, NJ_ENVMAP_E0) ? NJ_FN_ENVMAP_STRIPS_COLOUR_UV : NJ_FN_ENVMAP_STRIPS_UV,
                   strips, verts, sflags, type == ENVTYPE_UV_HI);
    }
}

void port_Nj_EnvMapPolygons(CPUState* ctx) {
    u32 cursor = ctx->gpr[3];
    const u32 verts = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 saved[6];
    for (u32 r = 26; r <= 31; r++) {
        saved[r - 26] = ctx->gpr[r];
        mem_write32(ctx, f + STK_ENVPOLY_SAVED_GPRS + (r - 26) * 4, ctx->gpr[r]);   /* _savegpr_26 */
    }
    /* 2026-11-19 (sweep 3, card 73): the original's callee-saved registers during its calls - r26 = the
     * command (then its flags), r27 = the list cursor, r28 = the vertices, r29 = the type (the data count in
     * the 0x10..0x3F commands), r30 = the strip flags, r31 = the size. Callees save them into their frames
     * and later draws read those stack words. */
    ctx->gpr[27] = cursor; ctx->gpr[28] = verts;
    /* walk the s16 commands: state commands set up the draw, strip commands (0x40 and up) draw */
    for (;;) {
        s32 cmd = (s16)mem_read16(ctx, cursor);
        cursor += 2;
        ctx->gpr[26] = (u32)cmd; ctx->gpr[27] = cursor;
        if (cmd == ENVCMD_END) break;
        const u32 type = (u32)cmd & 0xFF;
        ctx->gpr[29] = type;
        if (type < ENVCMD_TEXTURE_FIRST) {
            const u32 slot = ((u32)cmd >> 8) & 0xFF;
            if (type == ENVCMD_BLEND) guest_call(ctx, NJ_FN_ENVMAP_CMD_A, (u32)cmd);
            else if (type == ENVCMD_CACHE_STORE) {
                mem_write32(ctx, NJ_ENVMAP_CACHED_LISTS + slot * 4, cursor);
                const u32 depth = mem_read32(ctx, NJ_ENVMAP_CACHE_DEPTH);
                mem_write32(ctx, NJ_ENVMAP_CACHE_DEPTH, depth + 1);
                ctx->gpr[3] = depth;
                break;
            } else if (type == ENVCMD_CACHE_DRAW) {
                guest_call(ctx, NJ_FN_ENVMAP_POLYGONS, mem_read32(ctx, NJ_ENVMAP_CACHED_LISTS + slot * 4), verts);
                mem_write32(ctx, NJ_ENVMAP_CACHE_DEPTH, mem_read32(ctx, NJ_ENVMAP_CACHE_DEPTH) - 1);
            }
            continue;
        }
        if (type < ENVCMD_COLOUR_FIRST) {
            guest_call(ctx, NJ_FN_ENVMAP_CMD_B, (u32)cmd, (u32)(s32)(s16)mem_read16(ctx, cursor));
            cursor += 2;
            ctx->gpr[27] = cursor;
            continue;
        }
        if (type < ENVCMD_STRIPS_FIRST) {
            const s32 n = (s16)mem_read16(ctx, cursor);
            cursor += 2;
            ctx->gpr[29] = (u32)n; ctx->gpr[27] = cursor;
            guest_call(ctx, NJ_FN_ENVMAP_CMD_A, (u32)cmd);
            guest_call(ctx, NJ_FN_ENVMAP_CMD_DATA, (u32)cmd, cursor);
            cursor += (u32)n << 1;
            ctx->gpr[27] = cursor;
            continue;
        }
        /* strip commands: size, strip flags, then the strips; first the state they need */
        const u32 size = mem_read16(ctx, cursor);
        const u32 sflags = (u32)(s32)(s16)mem_read16(ctx, cursor + 2);
        cursor += 4;
        ctx->gpr[31] = size; ctx->gpr[30] = sflags; ctx->gpr[27] = cursor;
        if (mem_read32(ctx, NJ_RENDER_MODE) & NJRM_CONST_ATTR) {
            cmd = (s16)((u32)cmd & mem_read32(ctx, NJ_CONST_ATTR_A));
            cmd = (s16)((u32)cmd | mem_read32(ctx, NJ_CONST_ATTR_B));
        }
        const u32 flags = (u32)(s32)(s16)(cmd >> 8);
        ctx->gpr[26] = flags;
        const u32 changed = (flags ^ mem_read32(ctx, NJ_ENVMAP_A)) | mem_read32(ctx, NJ_ENVMAP_B);
        mem_write32(ctx, NJ_ENVMAP_A, flags);
        mem_write32(ctx, NJ_ENVMAP_B, 0);
        if (changed & 1) guest_call(ctx, NJ_FN_ENVMAP_FLAGS, flags);
        /* types 0x41/0x42 may be changed by the strip hook before they are drawn */
        const u32 hook = mem_read32(ctx, NJ_ENVMAP_STRIP_HOOK);
        if (hook && (type == ENVTYPE_UV_HI || type == ENVTYPE_UV)) {
            mem_write32(ctx, f + STK_ENVPOLY_STRIPS, cursor);
            mem_write32(ctx, f + STK_ENVPOLY_VERTS, verts);
            mem_write32(ctx, f + STK_ENVPOLY_SFLAGS, sflags);
            ctx->gpr[12] = hook;
            guest_call(ctx, hook, type, f + STK_ENVPOLY_STRIPS, f + STK_ENVPOLY_VERTS, f + STK_ENVPOLY_SFLAGS);
            envmap_strips_by_type(ctx, type, flags, mem_read32(ctx, f + STK_ENVPOLY_STRIPS), mem_read32(ctx, f + STK_ENVPOLY_VERTS), mem_read32(ctx, f + STK_ENVPOLY_SFLAGS));
        } else envmap_strips_by_type(ctx, type, flags, cursor, verts, sflags);
        /* skip the rest of the strip data (size counts the strip-flags s16) */
        cursor += (size - 1) << 1;
        ctx->gpr[27] = cursor;
    }
    for (u32 r = 26; r <= 31; r++) ctx->gpr[r] = saved[r - 26];
    port_frame_leave(ctx, 0x30);
}

/* ---- the env-map polygon list's state commands ---- */

/* Nj_unnamed_80392B74(cmd): the blend factors of a material command kept (NJ_ENVMAP_BLEND =
 * cmd & 0x3F00: source in bits 11-13, destination in 8-10) and NJ_ENVMAP_B |= 8 */
void port_Nj_EnvMapBlendCmd(CPUState* ctx) {
    mem_write32(ctx, NJ_ENVMAP_BLEND, ctx->gpr[3] & ENVBLEND_MASK);
    mem_write32(ctx, NJ_ENVMAP_B, mem_read32(ctx, NJ_ENVMAP_B) | ENVB_BLEND_SET);
}

/* Nj_unnamed_80392B8C(cmd, texture): texture (low 13 bits) of the current list loaded (LoadTexNum
 * with the wrap modes of cmd: S clamp 0x2000 / mirror 0x8000, T clamp 0x1000 / mirror 0x4000,
 * else repeat) and kept in NJ_ENVMAP_TEXTURE */
void port_Nj_EnvMapTextureCmd(CPUState* ctx) {
    const u32 cmd = ctx->gpr[3], n = ctx->gpr[4] & ENVCMD_TEXTURE_MASK;
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    const u32 s = (cmd & ENVWRAP_S_CLAMP) ? GX_WRAP_CLAMP : (cmd & ENVWRAP_S_MIRROR) ? GX_WRAP_MIRROR : GX_WRAP_REPEAT;
    const u32 t = (cmd & ENVWRAP_T_CLAMP) ? GX_WRAP_CLAMP : (cmd & ENVWRAP_T_MIRROR) ? GX_WRAP_MIRROR : GX_WRAP_REPEAT;
    /* load the texture into GX map 0 and remember it */
    guest_call(ctx, PSO3_Nj_LoadTexNum, n, s, t, 0);
    mem_write32(ctx, NJ_ENVMAP_TEXTURE, n);
    port_frame_leave(ctx, 0x10);
}

/* Nj_unnamed_80392C18(): one TEV stage passing the rasterised colour, no texture coordinates */
void port_Nj_EnvMapTevUntextured(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_GXSetNumTevStages, 1);
    guest_call(ctx, PSO3_GXSetNumTexGens, 0);
    guest_call(ctx, PSO3_GXSetTevOp, 0, GX_TEVOP_PASSCLR);
    guest_call(ctx, PSO3_GXSetTevOrder, 0, GX_NULL, GX_NULL, GX_COLOR0A0);
    port_frame_leave(ctx, 0x10);
}

/* Nj_unnamed_80392C64(): stage 0 modulating texture 0 with the colour; one stage and one texture
 * coordinate, or with NJ_RENDER_MODE 0x80000 one more than NJ_ENVMAP_STAGES / NJ_ENVMAP_TEXGENS */
void port_Nj_EnvMapTevTextured(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    if (mem_read32(ctx, NJ_RENDER_MODE) & NJRM_EXTRA_STAGE) {
        guest_call(ctx, PSO3_GXSetNumTevStages, (mem_read8(ctx, NJ_ENVMAP_STAGES) + 1) & 0xFF);
        guest_call(ctx, PSO3_GXSetNumTexGens, (mem_read8(ctx, NJ_ENVMAP_TEXGENS) + 1) & 0xFF);
    } else {
        guest_call(ctx, PSO3_GXSetNumTevStages, 1);
        guest_call(ctx, PSO3_GXSetNumTexGens, 1);
    }
    /* stage 0: texture 0 modulated with the colour */
    guest_call(ctx, PSO3_GXSetTevOp, 0, GX_TEVOP_MODULATE);
    guest_call(ctx, PSO3_GXSetTevOrder, 0, 0, 0, GX_COLOR0A0);
    port_frame_leave(ctx, 0x10);
}

/* Nj_unnamed_80392CE4(flags): colour channels 0 and 2 (COLOR0 / ALPHA0) with the light mask:
 * lit by vertex colour when NJ_ENVMAP_E0 is set; else lighting on unless flags bit 0, from the
 * material register */
void port_Nj_EnvMapChannels(CPUState* ctx) {
    const u32 flags = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    const u32 e0 = mem_read32(ctx, NJ_ENVMAP_E0);
    const u32 lit = e0 ? 0 : (flags & 1) ? 0 : 1;
    const u32 src = e0 ? 1 : 0;
    /* channel 0 (colour) and 2 (alpha) get the same control word */
    for (u32 ch = 0; ch <= 2; ch += 2)
        guest_call(ctx, PSO3_GXSetChanCtrl, ch, ch ? 0 : lit, 0, src,
                   mem_read32(ctx, NJ_LIGHT_MASK), mem_read32(ctx, NJ_DIFFUSE_FN), mem_read32(ctx, NJ_ATTN_FN));
    port_frame_leave(ctx, 0x10);
}

/* the texture object of the env-map texture (NJ_ENVMAP_TEXTURE in the current list) */
static u32 envmap_texobj(CPUState* ctx) {
    const u32 list = mem_read32(ctx, mem_read32(ctx, mem_read32(ctx, NJ_TEXLIST_PTR) + TLCTX_LIST_PTR));
    return mem_read32(ctx, mem_read32(ctx, list + mem_read32(ctx, NJ_ENVMAP_TEXTURE) * TLENTRY_SIZE + TLENTRY_TEXTURE) + TEX_GX_HEADER);
}

/* Nj_unnamed_80392DE4(flags, textured): the blend / depth / alpha-test state of an env-map strip
 * list. Blending is on with flags 8; the factors come from NJ_ENVMAP_BLEND. Any skip flags set
 * get 0x200 (blended) or 0x400 (opaque) added, after the 0x600 bits are cleared.
 *   untextured: blend, depth test with writes off;
 *   blended + textured: "cutout" when the env value test passes (NJ_RENDER_MODE 0x10 / 0x20 compare
 *     NJ_ENV_VALUE with r2-0x1E58 / -0x1E54), the texture is CMPR (with mode 0x400000 only when it
 *     has alpha) or mode bit 1 is set, and the factors are src-alpha / inv-src-alpha (4, 5): depth
 *     writes on and alpha reference 0 (mode 0x200000) or NJ_ALPHA_REF; otherwise with mode
 *     0x1000000 and fog off the same with NJ_ALPHA_REF, else depth writes off when the env test
 *     passed, alpha reference 0;
 *   opaque + textured: a CMPR texture with alpha gets alpha reference 0x1F and depth compare after
 *     texturing, else depth compare before texturing.
 * Mode 0x400 finally turns depth writes off. */
void port_Nj_EnvMapBlendState(CPUState* ctx) {
    const u32 flags = ctx->gpr[3], textured = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 28; r <= 31; r++) mem_write32(ctx, f + STK_BLENDSTATE_SAVED_GPRS + (r - 28) * 4, ctx->gpr[r]);
    const u32 blend_on = (flags & 8) ? 1 : 0;
    const u32 blend_word = mem_read32(ctx, NJ_ENVMAP_BLEND);
    const u32 src = (blend_word & ENVBLEND_SRC_MASK) >> ENVBLEND_SRC_SHIFT, dst = (blend_word & ENVBLEND_DST_MASK) >> ENVBLEND_DST_SHIFT;
    if (mem_read32(ctx, NJ_ENVMAP_SKIP)) envmap_skip_clear(ctx);
    /* untextured: blend, depth test with writes off */
    if (!textured) {
        guest_call(ctx, PSO3_GXSetBlendMode, blend_on, src, dst, 0);
        guest_call(ctx, PSO3_GXSetZCompLoc, 0);
        guest_call(ctx, PSO3_GXSetZMode, 1, GX_LEQUAL, 0);
    } else if (blend_on) {
        /* blended + textured: cutout textures (CMPR / mode bit 1 with src-alpha blending) write depth */
        u32 cut = 0, env_ok = 1;
        const u32 texobj = envmap_texobj(ctx);
        const u32 render_mode = mem_read32(ctx, NJ_RENDER_MODE);
        const f32 env = g_f32(ctx, NJ_ENV_VALUE);
        if ((render_mode & NJRM_COLOUR_SET) && !(g_f32(ctx, CP_F32_ONE_A) == env)) env_ok = 0;
        if ((render_mode & NJRM_COLOUR_ADD) && !(g_f32(ctx, CP_F32_ZERO_A) == env)) env_ok = 0;
        if (mem_read32(ctx, texobj + GXHDR_FORMAT) == GX_TF_CMPR && (!(render_mode & NJRM_CMPR_ALPHA_ONLY) || (mem_read32(ctx, texobj + GXHDR_FLAGS) & GXHDR_FLAG_ALPHA)))
            cut = g_u32(ctx, CP_U32_CUT_A);
        if (render_mode & NJRM_BIT_1) cut |= g_u32(ctx, CP_U32_CUT_B);
        const u32 skip = mem_read32(ctx, NJ_ENVMAP_SKIP);
        if (skip) mem_write32(ctx, NJ_ENVMAP_SKIP, skip | ENVSKIP_BLENDED);
        guest_call(ctx, PSO3_GXSetBlendMode, blend_on, src, dst, 0);
        guest_call(ctx, PSO3_GXSetZCompLoc, 0);
        if (env_ok && cut && src == GX_BL_SRCALPHA && dst == GX_BL_INVSRCALPHA) {
            guest_call(ctx, PSO3_GXSetZMode, 1, GX_LEQUAL, 1);
            guest_call(ctx, NJ_FN_ALPHA_REF, (mem_read32(ctx, NJ_RENDER_MODE) & NJRM_ALPHA_REF_ZERO) ? 0 : mem_read32(ctx, NJ_ALPHA_REF) & 0xFF);
        } else if ((render_mode & NJRM_FOG_REF) && !(mem_read32(ctx, NJ_FOG_FLAGS) & 2)) {
            guest_call(ctx, PSO3_GXSetZMode, 1, GX_LEQUAL, 1);
            guest_call(ctx, NJ_FN_ALPHA_REF, mem_read32(ctx, NJ_ALPHA_REF) & 0xFF);
        } else {
            guest_call(ctx, PSO3_GXSetZMode, 1, GX_LEQUAL, env_ok ? 0 : 1);
            guest_call(ctx, NJ_FN_ALPHA_REF, 0);
        }
    } else {
        /* opaque + textured: a CMPR texture with alpha gets alpha reference 0x1F */
        const u32 skip = mem_read32(ctx, NJ_ENVMAP_SKIP);
        if (skip) mem_write32(ctx, NJ_ENVMAP_SKIP, skip | ENVSKIP_OPAQUE);
        const u32 texobj = envmap_texobj(ctx);
        if (mem_read32(ctx, texobj + GXHDR_FORMAT) == GX_TF_CMPR && (mem_read32(ctx, texobj + GXHDR_FLAGS) & GXHDR_FLAG_ALPHA)) {
            guest_call(ctx, NJ_FN_ALPHA_REF, 0x1F);
            guest_call(ctx, PSO3_GXSetBlendMode, 0, src, dst, 0);
            guest_call(ctx, PSO3_GXSetZCompLoc, 0);
        } else {
            guest_call(ctx, PSO3_GXSetBlendMode, 0, src, dst, 0);
            guest_call(ctx, PSO3_GXSetZCompLoc, 1);
        }
        guest_call(ctx, PSO3_GXSetZMode, 1, GX_LEQUAL, 1);
    }
    /* mode 0x400: depth writes off whatever was chosen above */
    if (mem_read32(ctx, NJ_RENDER_MODE) & NJRM_NO_ZWRITE) guest_call(ctx, PSO3_GXSetZMode, 1, GX_LEQUAL, 0);
    port_frame_leave(ctx, 0x20);
}

/* Nj_unnamed_80392A28(cmd, data): the env-map list's material colour (odd command types only):
 * data = two s16 holding A R / G B, sent to GX channel 0 as RGBA - in render mode 0x10 NJ_ADD_COLOUR
 * (4 floats) instead, in 0x20 the colour plus it (as floats, through the u8 <-> float helpers).
 * With fog flag 2 the colour NJ_FOG_MAT_COLOUR follows. (As kind 5 of the material commands.) */
void port_Nj_EnvMapColourCmd(CPUState* ctx) {
    const u32 type = ctx->gpr[3] & 0xFF, data = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x40);
    if ((type - 0x10) & 1) {
        /* unpack the two s16 (A R / G B) into the 4 colour bytes */
        const u32 a = (u32)(s32)(s16)mem_read16(ctx, data), b = (u32)(s32)(s16)mem_read16(ctx, data + 2);
        mem_write8(ctx, f + STK_COLCMD_RGBA + 3, (b >> 8) & 0xFF);
        mem_write8(ctx, f + STK_COLCMD_RGBA, b & 0xFF);
        mem_write8(ctx, f + STK_COLCMD_RGBA + 1, (a >> 8) & 0xFF);
        mem_write8(ctx, f + STK_COLCMD_RGBA + 2, a & 0xFF);
        const u32 render_mode = mem_read32(ctx, NJ_RENDER_MODE);
        if (render_mode & NJRM_COLOUR_SET) {
            guest_call(ctx, NJ_FN_FLOATS_TO_RGBA, NJ_ADD_COLOUR, f + STK_COLCMD_SET_OUT);
            mem_write32(ctx, f + STK_COLCMD_ADD_COPY, mem_read32(ctx, f + STK_COLCMD_SET_OUT));
            guest_call(ctx, PSO3_GXSetChanMatColor, 4, f + STK_COLCMD_ADD_COPY);
        } else if (render_mode & NJRM_COLOUR_ADD) {
            guest_call(ctx, NJ_FN_RGBA_TO_FLOATS, f + STK_COLCMD_RGBA, f + STK_COLCMD_FLOATS);
            f32 x = 0, s = 0;
            for (u32 i = 0; i < 4; i++) {                               /* fadds: in double, rounded once */
                x = g_f32(ctx, f + STK_COLCMD_FLOATS + 4 * i);
                s = (f32)((f64)x + (f64)g_f32(ctx, NJ_ADD_COLOUR + 4 * i));
                union { f32 v; u32 u; } w = { s };
                mem_write32(ctx, f + STK_COLCMD_FLOATS + 4 * i, w.u);
            }
            ctx->fpr[1] = (f64)x; ctx->ps1[1] = (f64)x;                /* lfs */
            ctx->fpr[0] = (f64)s; ctx->ps1[0] = (f64)s;
            guest_call(ctx, NJ_FN_FLOATS_TO_RGBA, f + STK_COLCMD_FLOATS, f + STK_COLCMD_ADD_OUT);
            mem_write32(ctx, f + STK_COLCMD_SET_COPY, mem_read32(ctx, f + STK_COLCMD_ADD_OUT));
            guest_call(ctx, PSO3_GXSetChanMatColor, 4, f + STK_COLCMD_SET_COPY);
        } else {
            mem_write32(ctx, f + STK_COLCMD_PLAIN, mem_read32(ctx, f + STK_COLCMD_RGBA));
            guest_call(ctx, PSO3_GXSetChanMatColor, 4, f + STK_COLCMD_PLAIN);
        }
    }
    /* fog flag 2: the fog material colour follows */
    if (mem_read32(ctx, NJ_FOG_FLAGS) & 2) {
        mem_write32(ctx, f + STK_COLCMD_FOG, mem_read32(ctx, NJ_FOG_MAT_COLOUR));
        guest_call(ctx, PSO3_GXSetChanMatColor, 4, f + STK_COLCMD_FOG);
    }
    port_frame_leave(ctx, 0x40);
}

/* ---- Ninja's 2D polygon emitters: GXBegin(triangle strip, vertex format 4, n), then n vertices.
 * Projected ones send x * w, y * w, w with w = c / z (fdivs, then fmuls; c an r2 constant); the
 * colour word ARGB goes out as RGBA; UVs as two floats. The loops run in pairs, then one more if
 * n is odd, as the original (n <= 0 sends nothing, except where noted). ---- */
typedef struct { u32 stride, colour, uv; int project; } vtx2d;

static f32 f32_mem(CPUState* ctx, u32 a) { union { u32 u; f32 f; } x = { mem_read32(ctx, a) }; return x.f; }
static void sp_set(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }
static void emit_2d(CPUState* ctx, u32 v, const vtx2d* k, f64 c) {
    if (k->project) {
        sp_set(ctx, 0, (f64)f32_mem(ctx, v + 8));
        sp_set(ctx, 3, (f64)(f32)DR_FDIV(c, ctx->fpr[0]));               /* fdivs (DR_F*: same NaN bits on every CPU) */
        sp_set(ctx, 0, (f64)f32_mem(ctx, v + 4));
        sp_set(ctx, 2, (f64)(f32)DR_FMUL(ctx->fpr[0], ctx->fpr[3]));
        sp_set(ctx, 0, (f64)f32_mem(ctx, v));
        sp_set(ctx, 0, (f64)(f32)DR_FMUL(ctx->fpr[0], ctx->fpr[3]));
        const f64 out[3] = { ctx->fpr[0], ctx->fpr[2], ctx->fpr[3] };
        for (u32 i = 0; i < 3; i++) { union { f32 x; u32 u; } w = { (f32)out[i] }; mem_write32(ctx, GX_FIFO, w.u); }
    } else {
        sp_set(ctx, 2, (f64)f32_mem(ctx, v + 8));
        sp_set(ctx, 1, (f64)f32_mem(ctx, v + 4));
        sp_set(ctx, 0, (f64)f32_mem(ctx, v));
        fifo_floats(ctx, v, 3);
    }
    const u32 col = mem_read32(ctx, v + k->colour);
    mem_write32(ctx, GX_FIFO, ((col & 0xFFFFFFu) << 8) | (col >> 24));
    if (k->uv) {
        const u32 r_v = k->project ? 2 : 1;                             /* lfs f2/f1 (v), lfs f0 (u) */
        sp_set(ctx, r_v, (f64)f32_mem(ctx, v + k->uv + 4));
        sp_set(ctx, 0, (f64)f32_mem(ctx, v + k->uv));
        fifo_floats(ctx, v + k->uv, 2);
    }
}
/* returns what the original leaves in r3 */
static u32 emit_2d_list(CPUState* ctx, u32 v, u32 n, int any_n, const vtx2d* k, f64 c) {
    if (any_n ? n == 0 : (s32)n <= 0) return n;
    u32 r3 = n;
    u32 pairs = n >> 1;
    if (pairs) {
        do { emit_2d(ctx, v, k, c); emit_2d(ctx, v + k->stride, k, c); v += 2 * k->stride; } while (--pairs);
        r3 = n & 1;
        if (!r3) return r3;
    }
    for (u32 i = 0; i < r3; i++) { emit_2d(ctx, v, k, c); v += k->stride; }
    return r3;
}
static void begin_2d_list(CPUState* ctx, u32 n) { guest_call(ctx, PSO3_GXBegin, GXPRIM_TRISTRIP, GXVTXFMT_2D, n & 0xFFFF); }

/* Nj_unnamed_80391E34(vertices, n): projected, 16-byte vertices {x, y, z, ARGB}; c = r2-0x1E70.
 * Only n == 0 sends nothing here (the original tests n == 0, then counts unsigned). */
void port_Nj_Emit2DProjected(CPUState* ctx) {
    const u32 v = ctx->gpr[3], n = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    mem_write32(ctx, f + STK_FRAME_R30, ctx->gpr[30]);
    /* GXBegin(triangle strip, format 4, n), then the n vertices */
    begin_2d_list(ctx, n);
    sp_set(ctx, 1, (f64)g_f32(ctx, CP_F32_PROJ_C_COLOUR));
    static const vtx2d k = { V2D_FLAT_STRIDE, V2D_FLAT_COLOUR, 0, 1 };
    ctx->gpr[3] = emit_2d_list(ctx, v, n, 1, &k, ctx->fpr[1]);
    port_frame_leave(ctx, 0x10);
}

/* Nj_unnamed_80391FD8(vertices, n): projected, 24-byte vertices {x, y, z, u, v, ARGB};
 * c = r2-0x1E68 */
void port_Nj_Emit2DProjectedUV(CPUState* ctx) {
    const u32 v = ctx->gpr[3], n = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    mem_write32(ctx, f + STK_FRAME_R30, ctx->gpr[30]);
    /* GXBegin(triangle strip, format 4, n), then the n vertices */
    begin_2d_list(ctx, n);
    sp_set(ctx, 1, (f64)g_f32(ctx, CP_F32_PROJ_C_UV));
    static const vtx2d k = { V2D_UV_STRIDE, V2D_UV_COLOUR, V2D_UV_OFFSET, 1 };
    ctx->gpr[3] = emit_2d_list(ctx, v, n, 0, &k, ctx->fpr[1]);
    port_frame_leave(ctx, 0x10);
}

/* Nj_unnamed_80391C84(vertices, n): as 0x80391FD8 but x, y, z sent as they are */
void port_Nj_Emit2DUV(CPUState* ctx) {
    const u32 v = ctx->gpr[3], n = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    mem_write32(ctx, f + STK_FRAME_R30, ctx->gpr[30]);
    /* GXBegin(triangle strip, format 4, n), then the n vertices */
    begin_2d_list(ctx, n);
    static const vtx2d k = { V2D_UV_STRIDE, V2D_UV_COLOUR, V2D_UV_OFFSET, 0 };
    ctx->gpr[3] = emit_2d_list(ctx, v, n, 0, &k, 0);
    port_frame_leave(ctx, 0x10);
}

/* Nj_unnamed_80391A78(vertices, n, blend): a textured 2D strip in one call - the screen matrix
 * loaded, Begin2DBlend or Begin2DOpaque, the current texture loaded (unnamed 0x803914B4), then the
 * vertices as 0x80391FD8 with c = r2-0x1E78, then the empty NJ_FN_2D_END */
void port_Nj_Draw2DStripTextured(CPUState* ctx) {
    const u32 v = ctx->gpr[3], n = ctx->gpr[4], blend = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + STK_SAVED_R31, ctx->gpr[31]);
    mem_write32(ctx, f + STK_SAVED_R30, ctx->gpr[30]);
    mem_write32(ctx, f + STK_SAVED_R29, ctx->gpr[29]);
    /* screen matrix, 2D blend/opaque state, current texture */
    guest_call(ctx, PSO3_Nj_Load2DScreenMatrix);
    guest_call(ctx, blend ? PSO3_Nj_Begin2DBlend : PSO3_Nj_Begin2DOpaque);
    guest_call(ctx, NJ_FN_2D_LOAD_TEXTURE);
    begin_2d_list(ctx, n);
    sp_set(ctx, 1, (f64)g_f32(ctx, CP_F32_PROJ_C_STRIP));
    static const vtx2d k = { V2D_UV_STRIDE, V2D_UV_COLOUR, V2D_UV_OFFSET, 1 };
    ctx->gpr[3] = emit_2d_list(ctx, v, n, 0, &k, ctx->fpr[1]);
    guest_call(ctx, NJ_FN_2D_END);
    port_frame_leave(ctx, 0x20);
}

/* Nj_unnamed_8038DDF8(vertices, n): 16-byte vertices {x, y, z, ARGB} sent as they are; the loop
 * runs in fours, then n & 3 more (only n == 0 sends nothing: the count is unsigned) */
void port_Nj_Emit2DColour(CPUState* ctx) {
    u32 v = ctx->gpr[3];
    const u32 n = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    mem_write32(ctx, f + STK_FRAME_R30, ctx->gpr[30]);
    /* GXBegin(triangle strip, format 4, n), then the n vertices */
    begin_2d_list(ctx, n);
    static const vtx2d k = { V2D_FLAT_STRIDE, V2D_FLAT_COLOUR, 0, 0 };
    /* the loop runs in fours, then n & 3 more */
    u32 r3 = n;
    if (n) {
        u32 fours = n >> 2;
        if (fours) {
            do { for (u32 i = 0; i < 4; i++) { emit_2d(ctx, v, &k, 0); v += V2D_FLAT_STRIDE; } } while (--fours);
            r3 = n & 3;
        }
        for (u32 i = 0; i < r3; i++) { emit_2d(ctx, v, &k, 0); v += V2D_FLAT_STRIDE; }
    }
    ctx->gpr[3] = r3;
    port_frame_leave(ctx, 0x10);
}

/* Nj_unnamed_8038D7B0(sprite): one projected quad. sprite: +0 x, +4 y, +8 z, +0xC/+0x10 the
 * first edge, +0x14/+0x18 the second (screen units, scaled by w = c / z, c = r2-0x1F98), +0x20/
 * +0x24 u, v, +0x28/+0x2C and +0x30/+0x34 the UV edges. The corners go out as p, p + e1,
 * p + e1 + e2, p + e2 (each x, y, w, the colour NJ_SPRITE_COLOUR as it is, u, v). f31 is saved and
 * restored by the original (its second lane comes back through the paired-single slot). */
void port_Nj_DrawSpriteQuadProjected(CPUState* ctx) {
    const u32 sprite = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    port_save_fpr(ctx, f + STK_SPRITE_F31, 31);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    mem_write32(ctx, f + STK_FRAME_R30, ctx->gpr[30]);
    sp_set(ctx, 1, (f64)g_f32(ctx, CP_F32_PROJ_C_SPRITE));
    sp_set(ctx, 0, (f64)f32_mem(ctx, sprite + SPR_Z));
    const f64 w = (f64)(f32)(ctx->fpr[1] / ctx->fpr[0]);                /* fdivs f31 */
    const u32 col = mem_read32(ctx, NJ_SPRITE_COLOUR);
    guest_call(ctx, PSO3_GXBegin, GXPRIM_QUADS, GXVTXFMT_2D, 4);
#define FS(r, v) sp_set(ctx, r, (f64)(f32)(v))
#define LD(r, o) sp_set(ctx, r, (f64)f32_mem(ctx, sprite + (o)))
#define PUT(v) do { union { f32 x; u32 u; } q_ = { (f32)(v) }; mem_write32(ctx, GX_FIFO, q_.u); } while (0)
    /* corner 0: p (x, y, w), colour, u, v */
    LD(0, SPR_X);    FS(2, ctx->fpr[0] * w);
    LD(0, SPR_Y);    FS(1, ctx->fpr[0] * w);
    LD(3, SPR_U); LD(4, SPR_V);
    PUT(ctx->fpr[2]); PUT(ctx->fpr[1]); PUT(w); mem_write32(ctx, GX_FIFO, col); PUT(ctx->fpr[3]); PUT(ctx->fpr[4]);
    /* corner 1: p + e1, UV + the first UV edge */
    LD(0, SPR_EDGE1_X);  FS(0, ctx->fpr[0] * w); FS(5, ctx->fpr[2] + ctx->fpr[0]);
    LD(0, SPR_EDGE1_Y); FS(0, ctx->fpr[0] * w); FS(6, ctx->fpr[1] + ctx->fpr[0]);
    LD(0, SPR_U_EDGE1); FS(7, ctx->fpr[3] + ctx->fpr[0]);
    LD(0, SPR_V_EDGE1); FS(8, ctx->fpr[4] + ctx->fpr[0]);
    PUT(ctx->fpr[5]); PUT(ctx->fpr[6]); PUT(w); mem_write32(ctx, GX_FIFO, col); PUT(ctx->fpr[7]); PUT(ctx->fpr[8]);
    /* corner 2: p + e1 + e2 */
    LD(0, SPR_EDGE2_X); FS(0, ctx->fpr[0] * w); FS(5, ctx->fpr[5] + ctx->fpr[0]);
    LD(0, SPR_EDGE2_Y); FS(0, ctx->fpr[0] * w); FS(6, ctx->fpr[6] + ctx->fpr[0]);
    LD(0, SPR_U_EDGE2); FS(7, ctx->fpr[7] + ctx->fpr[0]);
    LD(0, SPR_V_EDGE2); FS(8, ctx->fpr[8] + ctx->fpr[0]);
    PUT(ctx->fpr[5]); PUT(ctx->fpr[6]); PUT(w); mem_write32(ctx, GX_FIFO, col); PUT(ctx->fpr[7]); PUT(ctx->fpr[8]);
    /* corner 3: p + e2 (the UVs follow after the colour) */
    LD(0, SPR_EDGE2_Y); FS(0, ctx->fpr[0] * w); FS(1, ctx->fpr[1] + ctx->fpr[0]);
    LD(0, SPR_EDGE2_X); FS(0, ctx->fpr[0] * w); FS(0, ctx->fpr[2] + ctx->fpr[0]);
    PUT(ctx->fpr[0]); PUT(ctx->fpr[1]); PUT(w); mem_write32(ctx, GX_FIFO, col);
    LD(0, SPR_V_EDGE2); FS(1, ctx->fpr[4] + ctx->fpr[0]);
    LD(0, SPR_U_EDGE2); FS(0, ctx->fpr[3] + ctx->fpr[0]);
    PUT(ctx->fpr[0]); PUT(ctx->fpr[1]);
#undef FS
#undef LD
#undef PUT
    ctx->ps1[31] = (f64)f32_mem(ctx, f + STK_SPRITE_F31_PS1);                         /* psq_l; lfd restores ps0 */
    ctx->gpr[3] = 0xCC010000u;
    port_frame_leave(ctx, 0x20);
}

/* Nj_unnamed_803914B4(): the current texture (set by SetTextureNum: list context +8 = its GX
 * header + 4, +0xC its wrap flags, +0x18 its palette name) set up in NJ_TEXOBJ_2D and loaded as
 * GX texture 0. Wrap S: clamp 0x10000 / mirror 0x40000, T: clamp 0x8000 / mirror 0x20000, else
 * repeat; mipmapped and colour-indexed as LoadTexNum. */
void port_Nj_2DLoadTexture(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    const u32 tex_ctx = mem_read32(ctx, NJ_TEXLIST_PTR);
    const u32 hdr4 = mem_read32(ctx, tex_ctx + TLCTX_GX_HEADER_FORMAT_PTR), hdr_flags = mem_read32(ctx, hdr4 + GXH4_FLAGS), wrap_flags = mem_read32(ctx, tex_ctx + TLCTX_WRAP_FLAGS);
    const u32 mipmapped = (hdr_flags & GXHDR_FLAG_MIPMAPPED) ? 1 : 0;
    const u32 wrap_s = (wrap_flags & CTXWRAP_S_CLAMP) ? GX_WRAP_CLAMP : (wrap_flags & CTXWRAP_S_MIRROR) ? GX_WRAP_MIRROR : GX_WRAP_REPEAT;
    const u32 wrap_t = (wrap_flags & CTXWRAP_T_CLAMP) ? GX_WRAP_CLAMP : (wrap_flags & CTXWRAP_T_MIRROR) ? GX_WRAP_MIRROR : GX_WRAP_REPEAT;
    const u32 image = mem_read32(ctx, hdr4 + GXH4_IMAGE), width = mem_read32(ctx, hdr4 + GXH4_WIDTH) & 0xFFFF,
              height = mem_read32(ctx, hdr4 + GXH4_HEIGHT) & 0xFFFF, format = mem_read32(ctx, hdr4 + GXH4_FORMAT);
    /* colour-indexed textures take the palette name as the 9th argument */
    if (hdr_flags & GXHDR_FLAG_CI) {
        mem_write32(ctx, f + STK_TEX_PALETTE_ARG, mem_read32(ctx, tex_ctx + TLCTX_PALETTE_NAME));            /* the palette name, 9th argument */
        guest_call(ctx, PSO3_GXInitTexObjCI, NJ_TEXOBJ_2D, image, width, height, format, wrap_s, wrap_t, mipmapped);
    } else {
        guest_call(ctx, PSO3_GXInitTexObj, NJ_TEXOBJ_2D, image, width, height, format, wrap_s, wrap_t, mipmapped);
    }
    /* GX texture map 0 */
    guest_call(ctx, PSO3_GXLoadTexObj, NJ_TEXOBJ_2D, 0);
    port_frame_leave(ctx, 0x10);
}

/* ---- small 2D begin / end helpers and the texture-by-id setter ---- */

/* Nj_unnamed_80391F78(blend): the screen matrix, then Ninja's plain 2D blend or opaque state */
void port_Nj_2DUntexturedBegin(CPUState* ctx) {
    const u32 blend = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    guest_call(ctx, PSO3_Nj_Load2DScreenMatrix);
    guest_call(ctx, blend ? NJ_FN_2D_BLEND_STATE : NJ_FN_2D_OPAQUE_STATE);
    port_frame_leave(ctx, 0x10);
}

/* Nj_unnamed_8039214C(blend): the screen matrix, Begin2DBlend / Begin2DOpaque, the texture */
void port_Nj_2DTexturedBegin(CPUState* ctx) {
    const u32 blend = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    guest_call(ctx, PSO3_Nj_Load2DScreenMatrix);
    guest_call(ctx, blend ? PSO3_Nj_Begin2DBlend : PSO3_Nj_Begin2DOpaque);
    guest_call(ctx, NJ_FN_2D_LOAD_TEXTURE);
    port_frame_leave(ctx, 0x10);
}

/* Nj_unnamed_80391E14() / Nj_unnamed_80391FB8(): the empty NJ_FN_2D_END, in a frame */
void port_Nj_2DEnd(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, NJ_FN_2D_END);
    port_frame_leave(ctx, 0x10);
}

/* Nj_unnamed_803913F8(): the current matrix as GX position matrix 0 */
void port_Nj_LoadCurrentPosMtx(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_GXLoadPosMtxImm, mem_read32(ctx, NJ_CURRENT), 0);
    port_frame_leave(ctx, 0x10);
}

/* Nj_unnamed_80389408(id): the texture slot of `id` (unnamed 0x80388BE4; < 0 = none: -1) made the
 * current texture - list context +8 = its image header + 4, +0x18 = its palette name; returns 1 */
void port_Nj_SetTextureById(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, NJ_FN_TEX_SLOT_FIND, ctx->gpr[3]);
    /* slot < 0: no such texture, returns -1 */
    const s32 slot = (s32)ctx->gpr[3];
    if (slot < 0) ctx->gpr[3] = 0xFFFFFFFFu;
    else {
        const u32 slot_addr = mem_read32(ctx, NJ_TEX_SLOTS) + (u32)slot * TEXSLOT_SIZE;
        mem_write32(ctx, mem_read32(ctx, NJ_TEXLIST_PTR) + TLCTX_GX_HEADER_FORMAT_PTR, mem_read32(ctx, slot_addr + TEXSLOT_OBJ) + GXHDR_FORMAT);
        mem_write32(ctx, mem_read32(ctx, NJ_TEXLIST_PTR) + TLCTX_PALETTE_NAME, mem_read32(ctx, slot_addr + TEXSLOT_PALETTE_NAME));
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x10);
}

/* ---- the debug text flush (0x80386BE8, called by Frame_End every frame) ---- */

/* PSO3_Nj_PrintFlush(mode) (original: 0x80386BE8). The state, always: the 128 x 128 I4 font
 * (NJ_PRINT_FONT_IMAGE, texture object NJ_PRINT_TEXOBJ, unfiltered, LOD r2-0x2098) on map 0, a
 * texture matrix 0x1E scaling (s, s, r2-0x2090), s = r2-0x2094; an orthographic projection
 * (MTXOrtho(t = r2-0x2098, b = r2-0x208C, l = t, r = r2-0x2088, n = t, f = r2-0x2084)); position
 * matrix 0 = identity; one stage (modulate), one channel (vertex colour), blend src alpha.
 * With mode 1, each queued entry (16 bytes from NJ_PRINT_FIRST to NJ_PRINT_NEXT: s16 x, y, size,
 * u32 colour +8, string +0xC) is drawn with vertex format 0 (s16 position, colour, s16 UV with 1
 * fraction bit): a quad (GXBegin 0x80, 4 vertices per
 * character) per character, UV = the character's 16 x 16 cell (low nibble = column, high = row,
 * the byte signed). Then the queue is emptied (NEXT = FIRST, POOL_NEXT = POOL_BASE). */
void port_Nj_PrintFlush(CPUState* ctx) {
    const u32 mode = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0xD0);
    for (u32 r = 25; r <= 31; r++) mem_write32(ctx, f + 0xD0 - 4 * (32 - r), ctx->gpr[r]);   /* _savegpr_25 */
    /* the font texture on map 0, unfiltered */
    guest_call(ctx, PSO3_GXInitTexObj, NJ_PRINT_TEXOBJ, NJ_PRINT_FONT_IMAGE, PRINT_FONT_SIZE, PRINT_FONT_SIZE, 0, 0, 0, 0);
    const f64 zero = (f64)g_f32(ctx, CP_F32_PRINT_ZERO);
    ctx->fpr[1] = zero; ctx->fpr[2] = zero; ctx->fpr[3] = zero;
    guest_call(ctx, PSO3_GXInitTexObjLOD, NJ_PRINT_TEXOBJ, 0, 0, 0, 0, 0);
    guest_call(ctx, PSO3_GXLoadTexObj, NJ_PRINT_TEXOBJ, 0);
    const f64 tex_scale = (f64)g_f32(ctx, CP_F32_PRINT_TEXSCALE);
    ctx->fpr[1] = tex_scale; ctx->fpr[2] = tex_scale; ctx->fpr[3] = (f64)g_f32(ctx, CP_F32_PRINT_ONE);
    guest_call(ctx, PSO3_MTXScale, f + STK_PRINT_TEXMTX);
    guest_call(ctx, PSO3_GXLoadTexMtxImm, f + STK_PRINT_TEXMTX, GX_TEXMTX0, 1);
    guest_call(ctx, PSO3_GXSetNumTexGens, 1);
    guest_call(ctx, PSO3_GXSetTexCoordGen, 0, 1, 4, GX_TEXMTX0, 0, GX_PTIDENTITY);
    ctx->fpr[1] = zero; ctx->fpr[2] = (f64)g_f32(ctx, CP_F32_PRINT_BOTTOM); ctx->fpr[3] = zero;
    ctx->fpr[4] = (f64)g_f32(ctx, CP_F32_PRINT_RIGHT); ctx->fpr[5] = zero; ctx->fpr[6] = (f64)g_f32(ctx, CP_F32_PRINT_FAR);
    /* orthographic projection and an identity position matrix */
    guest_call(ctx, PSO3_MTXOrtho, f + STK_PRINT_PROJ);
    guest_call(ctx, PSO3_GXSetProjection, f + STK_PRINT_PROJ, 1);
    guest_call(ctx, PSO3_MTXIdentity, f + STK_PRINT_POSMTX);
    guest_call(ctx, PSO3_GXLoadPosMtxImm, f + STK_PRINT_POSMTX, 0);
    guest_call(ctx, PSO3_GXSetCurrentMtx, 0);
    /* one modulate stage, vertex colour, alpha blending */
    guest_call(ctx, PSO3_GXSetNumTevStages, 1);
    guest_call(ctx, PSO3_GXSetTevOp, 0, GX_TEVOP_MODULATE);
    guest_call(ctx, PSO3_GXSetTevOrder, 0, 0, 0, GX_COLOR0A0);
    guest_call(ctx, PSO3_GXSetNumChans, 1);
    guest_call(ctx, PSO3_GXSetChanCtrl, 4, 0, 0, 1, 0, 2, 2);
    guest_call(ctx, PSO3_GXSetBlendMode, 1, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, 0);
    /* mode 1: draw the queued strings, 4 vertices per character */
    if (mode == 1) {
        guest_call(ctx, PSO3_GXClearVtxDesc);
        guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_POS, 1);
        guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_CLR0, 1);
        guest_call(ctx, PSO3_GXSetVtxDesc, GXATTR_TEX0, 1);
        guest_call(ctx, PSO3_GXSetVtxAttrFmt, 0, GXATTR_POS, 1, 3, 0);
        guest_call(ctx, PSO3_GXSetVtxAttrFmt, 0, GXATTR_CLR0, 1, 5, 0);
        guest_call(ctx, PSO3_GXSetVtxAttrFmt, 0, GXATTR_TEX0, 1, 3, 1);
        for (u32 e = mem_read32(ctx, NJ_PRINT_FIRST); e != mem_read32(ctx, NJ_PRINT_NEXT); e += PRINTQ_ENTRY_SIZE) {
            s32 x = (s16)mem_read16(ctx, e + PRINTQ_X);
            const s32 y = (s16)mem_read16(ctx, e + PRINTQ_Y), size = (s16)mem_read16(ctx, e + PRINTQ_SIZE);
            const u32 text = mem_read32(ctx, e + PRINTQ_TEXT);
            guest_call(ctx, PSO3_strlen, text);
            const s32 len = (s32)ctx->gpr[3];
            const u32 col = mem_read32(ctx, e + PRINTQ_COLOUR);
            guest_call(ctx, PSO3_GXBegin, GXPRIM_QUADS, 0, ((u32)len << 2) & 0xFFFF);
            const u16 y0 = (u16)y, y1 = (u16)(y + size);
            for (s32 i = 0; i < len; i++, x += size) {
                const s32 c = (s8)mem_read8(ctx, mem_read32(ctx, e + PRINTQ_TEXT) + (u32)i);
                const u16 u = (u16)((c & 0xF) << 4), v = (u16)(c & ~0xF);
                const u16 x0 = (u16)x, x1 = (u16)(x + size);
                const u16 q[4][4] = { { x0, y0, u, v }, { x1, y0, (u16)(u + 0x10), v },
                                      { x1, y1, (u16)(u + 0x10), (u16)(v + 0x10) }, { x0, y1, u, (u16)(v + 0x10) } };
                for (u32 k = 0; k < 4; k++) {
                    mem_write16(ctx, GX_FIFO, q[k][0]); mem_write16(ctx, GX_FIFO, q[k][1]);
                    mem_write16(ctx, GX_FIFO, 0xFFFF);
                    mem_write32(ctx, GX_FIFO, col);
                    mem_write16(ctx, GX_FIFO, q[k][2]); mem_write16(ctx, GX_FIFO, q[k][3]);
                }
            }
        }
    }
    /* empty the queue */
    mem_write32(ctx, NJ_PRINT_NEXT, mem_read32(ctx, NJ_PRINT_FIRST));
    mem_write32(ctx, NJ_PRINT_POOL_NEXT, mem_read32(ctx, NJ_PRINT_POOL_BASE));
    port_frame_leave(ctx, 0xD0);
}

/* ---- Ninja's small state setters, the motion tree draw, the frame flip and the video set-up
 * (unnamed in Ghidra; names FLAGGED: inferred) ---- */

/* (original: 0x8038A4C4 NJ_FN_SET_ALPHA_REF) (ref): GXSetAlphaCompare(GREATER, ref, AND, ALWAYS, 0) */
void port_Nj_SetAlphaRef(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GXSetAlphaCompare, GX_GREATER, ctx->gpr[3], GX_AOP_AND, GX_ALWAYS, 0);
    port_frame_leave(ctx, 0x10);
}

/* one-word setters (originals: 0x8038AA98 NJ_ARRAY_HOOK, 0x8038AF88 NJ_DRAW_MODE, 0x8038AF90
 * NJ_STATE_ECE0, 0x8038AFC0 NJ_AFTER_DRAW_HOOK, 0x8038AFE8 NJ_MOTION_NODE_HOOK, 0x8038B504 NJ_ALPHA_REF) */
void port_Nj_SetArrayHook(CPUState* ctx) { mem_write32(ctx, NJ_ARRAY_HOOK, ctx->gpr[3]); }
void port_Nj_SetDrawMode(CPUState* ctx) { mem_write32(ctx, NJ_DRAW_MODE, ctx->gpr[3]); }
void port_Nj_SetStateECE0(CPUState* ctx) { mem_write32(ctx, NJ_STATE_ECE0, ctx->gpr[3]); }
void port_Nj_SetAfterDrawHook(CPUState* ctx) { mem_write32(ctx, NJ_AFTER_DRAW_HOOK, ctx->gpr[3]); }
void port_Nj_SetMotionNodeHook(CPUState* ctx) { mem_write32(ctx, NJ_MOTION_NODE_HOOK, ctx->gpr[3]); }
void port_Nj_SetAlphaRefValue(CPUState* ctx) { mem_write32(ctx, NJ_ALPHA_REF, ctx->gpr[3]); }

/* (originals: 0x8038AF98, 0x8038AFAC) (n): NJ_GX_CACHE +0x77 / +0x78 = n & 0xFF - two of the counts
 * of GX resources the game keeps for its own use (FLAGGED: which ones inferred) */
static void cache_byte(CPUState* ctx, u32 at) {
    ctx->gpr[0] = ctx->gpr[3] & 0xFF; ctx->gpr[3] = NJ_GX_CACHE;
    mem_write8(ctx, NJ_GX_CACHE + at, (u8)ctx->gpr[0]);
}
void port_Nj_SetReserved77(CPUState* ctx) { cache_byte(ctx, 0x77); }
void port_Nj_SetReserved78(CPUState* ctx) { cache_byte(ctx, 0x78); }

/* (original: 0x8038AFC8) (a, b, c, d): NJ_ALT_BLEND = a << 14 | b << 11 | c << 8 | d */
void port_Nj_SetAltBlend(CPUState* ctx) {
    ctx->gpr[5] <<= ALTBLEND_SHIFT_C;
    ctx->gpr[3] <<= ALTBLEND_SHIFT_A;
    ctx->gpr[0] = ctx->gpr[3] | (ctx->gpr[4] << ALTBLEND_SHIFT_B) | ctx->gpr[5] | ctx->gpr[6];
    mem_write32(ctx, NJ_ALT_BLEND, ctx->gpr[0]);
}

/* (original: 0x8038B29C) (node): a motion's node tree drawn - for each sibling: push the matrix, the
 * node's motion transform (NJ_FN_MOTION_NODE), the tree hook NJ_MOTION_TREE_HOOK(node) if set, the
 * node's model (+4, unless flag 8) by the draw context's model callback, the children (+0x2C), pop */
void port_Nj_DrawMotionTree(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    const u32 saved_r31 = ctx->gpr[31];
    do {
        /* per sibling: matrix push, motion transform, hook, model, children, pop */
        ctx->gpr[31] = node;
        guest_call(ctx, PSO3_Nj_PushMatrix);
        guest_call(ctx, NJ_FN_MOTION_NODE, node);
        const u32 hook = mem_read32(ctx, NJ_MOTION_TREE_HOOK);
        if (hook) guest_call(ctx, hook, node);
        const u32 model = mem_read32(ctx, node + MOTNODE_MODEL);
        if (model && !(mem_read32(ctx, node + MOTNODE_FLAGS) & MOTNODE_FLAG_NO_MODEL)) {
            const u32 dc = mem_read32(ctx, NJ_DRAW_CONTEXT);
            guest_call(ctx, mem_read32(ctx, dc + DRAWCTX_MODEL_FN), model, dc);
        }
        const u32 child = mem_read32(ctx, node + MOTNODE_CHILD);
        if (child) guest_call(ctx, NJ_FN_DRAW_MOTION_TREE, child);
        guest_call(ctx, PSO3_Nj_PopMatrix);
        node = mem_read32(ctx, node + MOTNODE_SIBLING);
    } while (node);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038B334) (n): NJ_TEXLIST_PTR = texture list context n (NJ_TEXLIST_CTXS, 0x28 each) */
void port_Nj_SelectTexList(CPUState* ctx) {
    ctx->gpr[4] = ctx->gpr[3] * TLCTX_SIZE; ctx->gpr[3] = 0x80540000u;
    ctx->gpr[0] = NJ_TEXLIST_CTXS + ctx->gpr[4];
    mem_write32(ctx, NJ_TEXLIST_PTR, ctx->gpr[0]);
}

/* (original: 0x8038B34C) (p): a default parameter block {0x808C0000, -, 0, 0x949004C0, 0x80012,
 * -1, -1, 0x20000000, 0} (FLAGGED: meaning unknown) */
void port_Nj_DefaultParams(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    static const u32 at[8] = {0, 8, 0xC, 0x10, 0x14, 0x18, 0x1C, 0x20};
    static const u32 v[8] = {0x808C0000u, 0, 0x949004C0u, 0x00080012u, 0xFFFFFFFFu, 0xFFFFFFFFu, 0x20000000u, 0};
    for (u32 i = 0; i < 8; i++) mem_write32(ctx, p + at[i], v[i]);
    ctx->gpr[0] = 0x20000000u; ctx->gpr[4] = 0x00080000u; ctx->gpr[5] = 0;
}

/* (original: 0x8038B740) () - the vsync hook NJ_VSYNC_HOOK if set */
void port_Nj_CallVSyncHook(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 hook = mem_read32(ctx, NJ_VSYNC_HOOK);
    if (hook) guest_call(ctx, hook);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038B688) () - the frame flip: VISetNextFrameBuffer(NJ_XFB), VISetBlack(0) once if
 * NJ_VI_BLACK, wait (interrupts off) until the retrace count reaches the last flip + the interval -
 * 1, VIFlush, VIWaitForRetrace, the new last flip, NJ_VSYNC_HOOK, and NJ_XFB swapped between the
 * two frame buffers */
void port_Nj_FlipFrame(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    const u32 saved_r31 = ctx->gpr[31];
    guest_call(ctx, PSO3_VISetNextFrameBuffer, mem_read32(ctx, NJ_XFB));
    if (mem_read8(ctx, NJ_VI_BLACK)) {
        guest_call(ctx, PSO3_VISetBlack, 0);
        mem_write8(ctx, NJ_VI_BLACK, 0);
    }
    /* wait (interrupts off) until the retrace count reaches the last flip + interval - 1 */
    const u32 level = guest_call(ctx, PSO3_OSDisableInterrupts);
    ctx->gpr[31] = level;
    for (;;) {
        const u32 now = guest_call(ctx, PSO3_VIGetRetraceCount);
        if (now >= mem_read32(ctx, NJ_RETRACE_LAST) + (mem_read32(ctx, NJ_RETRACE_INTERVAL) - 1)) break;
        guest_call(ctx, PSO3_VIWaitForRetrace);
    }
    guest_call(ctx, PSO3_OSRestoreInterrupts, level);
    guest_call(ctx, PSO3_VIFlush);
    guest_call(ctx, PSO3_VIWaitForRetrace);
    mem_write32(ctx, NJ_RETRACE_LAST, guest_call(ctx, PSO3_VIGetRetraceCount));
    const u32 hook = mem_read32(ctx, NJ_VSYNC_HOOK);
    if (hook) guest_call(ctx, hook);
    /* swap NJ_XFB between the two frame buffers */
    const u32 xfb_a = mem_read32(ctx, NJ_XFB_A);
    ctx->gpr[0] = mem_read32(ctx, NJ_XFB);
    ctx->gpr[3] = ctx->gpr[0] == xfb_a ? mem_read32(ctx, NJ_XFB_B) : xfb_a;
    mem_write32(ctx, NJ_XFB, ctx->gpr[3]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038B668) () - Nj_FlipFrame */
void port_Nj_EndFrame(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, NJ_FN_FLIP_FRAME);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038B7DC) (render mode or 0, interval): NJ_SCREEN = the mode - or with 0, njSetTvFormat
 * fills NJ_DEFAULT_RMODE from the current one and the interval is 1; NJ_RETRACE_INTERVAL, and the
 * last flip = the retrace count now */
void port_Nj_SetVideoMode(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (ctx->gpr[3]) mem_write32(ctx, NJ_SCREEN, ctx->gpr[3]);
    else {
        guest_call(ctx, PSO3_njSetTvFormat, mem_read32(ctx, NJ_SCREEN), NJ_DEFAULT_RMODE);
        ctx->gpr[0] = NJ_DEFAULT_RMODE;
        mem_write32(ctx, NJ_SCREEN, NJ_DEFAULT_RMODE);
        ctx->gpr[4] = 1;
    }
    mem_write32(ctx, NJ_RETRACE_INTERVAL, ctx->gpr[4]);
    mem_write32(ctx, NJ_RETRACE_LAST, guest_call(ctx, PSO3_VIGetRetraceCount));
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038B770) (config): NJ_FN_VIDEO_PREP(config), the two frame buffers (+8 A, +0xC B =
 * the first NJ_XFB), +0x10 / +0x14 to NJ_VIDEO_10 / NJ_VIDEO_14, and the texture heap made from
 * +0x18 for +0x1C bytes (0x803188C4 - named OSDestroyHeap, but it returns the heap: FLAGGED, likely
 * OSCreateHeap); NJ_TEX_HEAP_INFO = the size */
void port_Nj_SetVideoConfig(CPUState* ctx) {
    const u32 config = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    const u32 saved_r31 = ctx->gpr[31];
    ctx->gpr[31] = config;
    guest_call(ctx, NJ_FN_VIDEO_PREP);
    mem_write32(ctx, NJ_XFB_A, mem_read32(ctx, config + VCFG_XFB_A));
    mem_write32(ctx, NJ_XFB_B, mem_read32(ctx, config + VCFG_XFB_B));
    mem_write32(ctx, NJ_XFB, mem_read32(ctx, config + VCFG_XFB_B));
    mem_write32(ctx, NJ_VIDEO_10, mem_read32(ctx, config + VCFG_VIDEO_10));
    mem_write32(ctx, NJ_VIDEO_14, mem_read32(ctx, config + VCFG_VIDEO_14));
    const u32 heap_start = mem_read32(ctx, config + VCFG_HEAP_START);
    mem_write32(ctx, NJ_TEX_HEAP, guest_call(ctx, PSO3_OSDestroyHeap, heap_start, heap_start + mem_read32(ctx, config + VCFG_HEAP_SIZE)));
    ctx->gpr[0] = mem_read32(ctx, config + VCFG_HEAP_SIZE);
    mem_write32(ctx, NJ_TEX_HEAP_INFO, ctx->gpr[0]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038B50C) (config {+0 render mode, +4 interval, ...}): Nj_SetVideoMode, Nj_SetVideoConfig,
 * VIConfigure(NJ_SCREEN), Nj_InitGX, NJ_FN_VIDEO_DONE */
void port_Nj_InitVideo(CPUState* ctx) {
    const u32 config = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]);
    const u32 saved_r31 = ctx->gpr[31];
    ctx->gpr[31] = config;
    guest_call(ctx, NJ_FN_SET_VIDEO_MODE, mem_read32(ctx, config + VCFG_RMODE), mem_read32(ctx, config + VCFG_INTERVAL));
    guest_call(ctx, NJ_FN_SET_VIDEO_CONFIG, config);
    guest_call(ctx, PSO3_VIConfigure, mem_read32(ctx, NJ_SCREEN));
    guest_call(ctx, PSO3_Nj_InitGX);
    guest_call(ctx, NJ_FN_VIDEO_DONE);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* ---- Ninja's GX / video start-up: Nj_InitGX, the first frame, the view defaults and the sine
 * table, the TV format (unnamed ones FLAGGED: names inferred) ---- */

static void wf32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }
static f32 pool_f32(CPUState* ctx, u32 off) { return g_f32(ctx, GUEST_R2 - off); }
static f64 pool_f64(CPUState* ctx, u32 off) {
    union { u64 u; f64 d; } x = { ((u64)mem_read32(ctx, GUEST_R2 - off) << 32) | mem_read32(ctx, GUEST_R2 - off + 4) };
    return x.d;
}
static void sp_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

/* (original: 0x8038B834) () - GXInit(NJ_VIDEO_10, NJ_VIDEO_14 - the FIFO base and size) (its FIFO kept in
 * NJ_GX_FIFO / NJ_GX_FIFO2), then from the screen render mode NJ_SCREEN: the viewport (0, 0, fb
 * width, EFB height, 0, 1), the scissor and display copy source (the same rectangle), the copy
 * destination (width, XFB height), its Y scale (GXGetYScaleFactor), the copy filter (+0x19 anti-
 * aliasing, +0x1A sample pattern, +0x32 vertical filter) and the pixel format (RGB565_Z16 with
 * anti-aliasing, else RGB8_Z24); the 80 TLUT regions NJ_TLUT_REGIONS - 64 of 256 entries from TMEM
 * 0xC0000, 16 of 4096 after them - with their callback (unnamed 0x8038BB24), and a first display
 * copy to NJ_XFB with clearing */
void port_Nj_InitGX(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 saved[4];
    for (u32 r = 28; r <= 31; r++) { mem_write32(ctx, f + STK_GX_SAVED_GPRS + (r - 28) * 4, ctx->gpr[r]); saved[r - 28] = ctx->gpr[r]; }
    /* GX init with the FIFO, and the FIFO pointers kept */
    const u32 fifo = guest_call(ctx, PSO3_GXInit, mem_read32(ctx, NJ_VIDEO_10), mem_read32(ctx, NJ_VIDEO_14));
    mem_write32(ctx, NJ_GX_FIFO, fifo);
    mem_write32(ctx, NJ_GX_FIFO2, fifo);
    u32 screen = mem_read32(ctx, NJ_SCREEN);
    const f64 magic = pool_f64(ctx, POOLOFF_MAGIC_U32);                            /* 2^52: u32 -> double */
    const u32 w = mem_read16(ctx, screen + SCREEN_WIDTH), h = mem_read16(ctx, screen + NJ_SCREEN_VIEW_H_OFF);
    mem_write32(ctx, f + STK_GX_W_LO, w); mem_write32(ctx, f + STK_GX_W_HI, DOUBLE_2P52_HI);
    mem_write32(ctx, f + STK_GX_H_LO, h); mem_write32(ctx, f + STK_GX_H_HI, DOUBLE_2P52_HI);
    const f64 zero = pool_f32(ctx, POOLOFF_ZERO);
    sp_both(ctx, 1, zero);
    ctx->fpr[2] = zero;                                                 /* fmr: ps0 only */
    ctx->fpr[0] = 4503599627370496.0 + (f64)h;                          /* the last lfd: ps0 only */
    sp_both(ctx, 3, (f32)((4503599627370496.0 + (f64)w) - magic));
    sp_both(ctx, 4, (f32)((4503599627370496.0 + (f64)h) - magic));
    ctx->fpr[5] = zero;
    sp_both(ctx, 6, pool_f32(ctx, POOLOFF_ONE));
    ctx->gpr[0] = h; ctx->gpr[3] = DOUBLE_2P52_HI; ctx->gpr[4] = screen;
    guest_call(ctx, PSO3_GXSetViewport);
    screen = mem_read32(ctx, NJ_SCREEN);
    /* scissor, display copy source / destination and Y scale from the screen record */
    guest_call(ctx, PSO3_GXSetScissor, 0, 0, mem_read16(ctx, screen + SCREEN_WIDTH), mem_read16(ctx, screen + SCREEN_EFB_HEIGHT));
    screen = mem_read32(ctx, NJ_SCREEN);
    guest_call(ctx, PSO3_GXSetDispCopySrc, 0, 0, mem_read16(ctx, screen + SCREEN_WIDTH), mem_read16(ctx, screen + SCREEN_EFB_HEIGHT));
    screen = mem_read32(ctx, NJ_SCREEN);
    guest_call(ctx, PSO3_GXSetDispCopyDst, mem_read16(ctx, screen + SCREEN_WIDTH), mem_read16(ctx, screen + SCREEN_XFB_HEIGHT));
    screen = mem_read32(ctx, NJ_SCREEN);
#if PSO_THIS_BUILD == PSO_BUILD_NTSC
    /* NTSC-U: no GXGetYScaleFactor in this SDK; the factor is display height / EFB height, in single precision */
    ctx->fpr[1] = (f64)((f32)mem_read16(ctx, screen + SCREEN_XFB_HEIGHT) / (f32)mem_read16(ctx, screen + SCREEN_EFB_HEIGHT));
#else
    guest_call(ctx, PSO3_GXGetYScaleFactor, mem_read16(ctx, screen + SCREEN_EFB_HEIGHT), mem_read16(ctx, screen + SCREEN_XFB_HEIGHT));
#endif
    guest_call(ctx, PSO3_GXSetDispCopyYScale);                          /* f1 = the factor */
    screen = mem_read32(ctx, NJ_SCREEN);
    guest_call(ctx, PSO3_GXSetCopyFilter, mem_read8(ctx, screen + SCREEN_ANTIALIAS), screen + SCREEN_SAMPLE_PATTERN, 1, screen + SCREEN_VFILTER);
    screen = mem_read32(ctx, NJ_SCREEN);
    ctx->gpr[0] = mem_read8(ctx, screen + SCREEN_ANTIALIAS);
    guest_call(ctx, PSO3_GXSetPixelFmt, ctx->gpr[0] ? 2 : 0, 0);
    /* the 80 TLUT regions: 64 small ones, then 16 large ones, then the callback */
    u32 tmem = TLUT_TMEM_BASE, i;
    for (i = 0; i < TLUT_SMALL_COUNT; i++, tmem += TLUT_SMALL_STEP) {
        ctx->gpr[28] = tmem; ctx->gpr[29] = i; ctx->gpr[30] = i; ctx->gpr[31] = NJ_TLUT_REGIONS + i * TLUT_REGION_SIZE;
        guest_call(ctx, PSO3_GXInitTlutRegion, ctx->gpr[31], tmem, 1);
    }
    ctx->gpr[29] = i;
    for (u32 j = 0; j < 0x10; j++, tmem += TLUT_LARGE_STEP) {
        ctx->gpr[28] = tmem; ctx->gpr[30] = j; ctx->gpr[31] = NJ_TLUT_REGIONS + (i + j) * TLUT_REGION_SIZE;
        guest_call(ctx, PSO3_GXInitTlutRegion, ctx->gpr[31], tmem, 0x10);
    }
    ctx->gpr[28] = tmem; ctx->gpr[30] = 0x10; ctx->gpr[31] = NJ_TLUT_REGIONS + (i + 0x10) * TLUT_REGION_SIZE;
    guest_call(ctx, PSO3_GXSetTlutRegionCallback, NJ_FN_TLUT_REGION);
    /* first display copy, with clearing */
    guest_call(ctx, PSO3_GXCopyDisp, mem_read32(ctx, NJ_XFB), 1);
    for (u32 r = 28; r <= 31; r++) ctx->gpr[r] = saved[r - 28];
    port_frame_leave(ctx, 0x30);
}

/* (original: 0x8038B9F0) () - the first frame shown: VISetNextFrameBuffer(frame buffer A), NJ_XFB =
 * frame buffer B, VIFlush and one retrace waited - two when the render mode's TV mode word has bit
 * 0 (FLAGGED: the non-interlaced modes, inferred) */
void port_Nj_ShowFirstFrame(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_VISetNextFrameBuffer, mem_read32(ctx, NJ_XFB_A));
    ctx->gpr[0] = mem_read32(ctx, NJ_XFB_B);
    mem_write32(ctx, NJ_XFB, ctx->gpr[0]);
    guest_call(ctx, PSO3_VIFlush);
    guest_call(ctx, PSO3_VIWaitForRetrace);
    /* TV mode bit 0: wait for a second retrace */
    ctx->gpr[3] = mem_read32(ctx, NJ_SCREEN);
    ctx->gpr[0] = mem_read32(ctx, ctx->gpr[3] + SCREEN_TV_MODE) & 1;
    if (ctx->gpr[0]) guest_call(ctx, PSO3_VIWaitForRetrace);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038BA3C) () - Nj_InitViewDefaults */
void port_Nj_InitView(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, NJ_FN_VIEW_DEFAULTS);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038BA5C) () - the view defaults: NJ_VIEW_SCREEN width = height = aspect 1 and
 * distance 500 (+0 w d, +4 -h d, +0x10 / +0x14 their inverses), NJ_VIEW_CLIP far 60000 and near 1
 * (FLAGGED: as layout.h has them), NJ_RENDER_MODE and NJ_MOTION_TREE_HOOK 0, NJ_INV_65535 = 1 /
 * 65535; then the sine table (unnamed 0x8038BC48), the six texture list contexts set to defaults
 * (Nj_DefaultParams) and context 0 selected */
void port_Nj_InitViewDefaults(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]); mem_write32(ctx, f + STK_FRAME_R30, ctx->gpr[30]);
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const f32 one = pool_f32(ctx, POOLOFF_ONE), dist = pool_f32(ctx, POOLOFF_VIEW_DIST);
    /* the view: width = height = aspect 1, distance 500 */
    const u32 view = NJ_VIEW_SCREEN;
    wf32(ctx, view + VIEW_WIDTH, one); wf32(ctx, view + VIEW_HEIGHT, one); wf32(ctx, view + VIEW_ASPECT, one);
    wf32(ctx, view + VIEW_DISTANCE, dist);
    const f32 wd = one * dist, hd = -wd;
    wf32(ctx, view + VIEW_WD, wd);
    wf32(ctx, view + VIEW_HD, hd);
    wf32(ctx, view + VIEW_INV_WD, one / wd);
    wf32(ctx, view + VIEW_INV_HD, one / hd);
    wf32(ctx, NJ_VIEW_CLIP, pool_f32(ctx, POOLOFF_FAR_CLIP));
    wf32(ctx, NJ_VIEW_CLIP + VIEWCLIP_NEAR, one);
    /* render mode and the motion tree hook cleared, 1 / 65535 kept */
    ctx->gpr[0] = 0;
    mem_write32(ctx, NJ_RENDER_MODE, 0);
    mem_write32(ctx, NJ_MOTION_TREE_HOOK, 0);
    const f32 scale = pool_f32(ctx, POOLOFF_INV_65535);
    wf32(ctx, NJ_INV_65535, scale);
    sp_both(ctx, 0, scale);
    ctx->fpr[1] = hd;                                                   /* fneg: ps0 only */
    sp_both(ctx, 2, one);
    /* the sine table, the default texture list contexts, context 0 selected */
    ctx->gpr[3] = NJ_VIEW_CLIP;
    guest_call(ctx, NJ_FN_SINCOS_INIT);
    for (u32 i = 0; i < TLCTX_COUNT; i++) {
        ctx->gpr[30] = i; ctx->gpr[31] = NJ_TEXLIST_CTXS + i * TLCTX_SIZE;
        guest_call(ctx, NJ_FN_DEFAULT_PARAMS, ctx->gpr[31]);
    }
    ctx->gpr[30] = TLCTX_COUNT; ctx->gpr[31] = NJ_TEXLIST_CTXS + TLCTX_COUNT * TLCTX_SIZE;
    guest_call(ctx, NJ_FN_SELECT_TEXLIST, 0);
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038BB24) (n) -> TLUT region n (GXSetTlutRegionCallback's callback) */
void port_Nj_TlutRegion(CPUState* ctx) {
    const u32 n = ctx->gpr[3];
    ctx->gpr[4] = n << 4;
    ctx->gpr[0] = NJ_TLUT_REGIONS;
    ctx->gpr[3] = NJ_TLUT_REGIONS + ctx->gpr[4];
}

/* (original: 0x8038BB38) (render mode or 0) -> the bytes of its external frame buffer: the frame
 * buffer width rounded up to 16 x the XFB height x 2 (with 0: the default mode, njSetTvFormat) */
void port_Nj_XfbSize(CPUState* ctx) {
    u32 rm = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x50);
    if (!rm) {
        guest_call(ctx, PSO3_njSetTvFormat, 0, f + 8);
        rm = f + 8;
    }
    ctx->gpr[4] = ((mem_read16(ctx, rm + SCREEN_WIDTH) + 0xF) & ~0xFu) & 0xFFFF;
    ctx->gpr[0] = ctx->gpr[4] * mem_read16(ctx, rm + SCREEN_XFB_HEIGHT);
    ctx->gpr[3] = ctx->gpr[0] << 1;
    port_frame_leave(ctx, 0x50);
}

/* (original: 0x8038BB84) (fn) - NJ_VSYNC_HOOK = fn */
void port_Nj_SetVSyncHook(CPUState* ctx) { mem_write32(ctx, NJ_VSYNC_HOOK, ctx->gpr[3]); }

/* njSetTvFormat(render mode, out) (original: 0x8038BB8C): out = the GX render mode of the console's
 * TV format (VIGetTvFormat: NTSC, PAL, MPAL) adjusted for overscan (GXAdjustForOverscan, 0, 0); the
 * mode passed in is used only after the "invalid TV format" panic */
void port_njSetTvFormat(CPUState* ctx) {
    const u32 rm = ctx->gpr[3], out = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_FRAME_R31, ctx->gpr[31]); mem_write32(ctx, f + STK_FRAME_R30, ctx->gpr[30]);
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    ctx->gpr[30] = rm; ctx->gpr[31] = out;
    const s32 fmt = (s32)guest_call(ctx, PSO3_VIGetTvFormat);
    u32 src = rm;
    if (fmt >= VITV_NTSC && fmt <= VITV_MPAL) {
        src = fmt == VITV_NTSC ? GX_RMODE_NTSC : fmt == VITV_PAL ? GX_RMODE_PAL : GX_RMODE_MPAL;
        ctx->gpr[0] = src;
    } else {
        no_float_args(ctx);
        guest_call(ctx, PSO3_OSPanic, NJ_STR_GJSYSTEM_C, OSPANIC_LINE_TVFORMAT, NJ_STR_INVALID_TV);
    }
    ctx->gpr[30] = src;
    guest_call(ctx, PSO3_GXAdjustForOverscan, src, out, 0, 0);
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038BC48) () - the sine table NJ_SINCOS_TABLE: 512 KB taken from the bottom of the
 * arena (OSGetArenaLo, then 0x80318CA8 = OSSetArenaLo, FLAGGED: unnamed in Ghidra), and for each of
 * the 65536 Ninja angles a = pi * 2i / 65536 (single precision) the pair {sin a, cos a}
 * (0x8034C8E8 / 0x8034C1FC - fdlibm, unnamed; which is which FLAGGED: from the table's use) */
void port_Nj_InitSinCos(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x70);
    for (u32 r = 31, at = 0x60; r >= 28; r--, at -= 0x10) port_save_fpr(ctx, f + at, r);
    u32 saved[5];
    for (u32 r = 27; r <= 31; r++) { mem_write32(ctx, f + 0x30 - 4 * (32 - r), ctx->gpr[r]); saved[r - 27] = ctx->gpr[r]; }
    /* take 512 KB from the bottom of the arena for the table */
    ctx->gpr[11] = f + 0x30;
    const u32 arena_lo = guest_call(ctx, PSO3_OSGetArenaLo);
    ctx->gpr[27] = arena_lo;
    guest_call(ctx, PSO3_OSSetArenaLo, arena_lo + SINCOS_TABLE_BYTES);
    mem_write32(ctx, NJ_SINCOS_TABLE, arena_lo);
    const f32 pi = pool_f32(ctx, POOLOFF_PI), turn = pool_f32(ctx, POOLOFF_TURN);
    const f64 magic = pool_f64(ctx, POOLOFF_MAGIC_S32);                            /* 2^52 + 2^31: s32 -> double */
    sp_both(ctx, 29, pi);
    ctx->fpr[30] = magic;                                               /* lfd: ps0 only */
    sp_both(ctx, 31, turn);
    ctx->gpr[30] = DOUBLE_2P52_HI; ctx->gpr[31] = 0x10000u;
    /* for each Ninja angle: {sin, cos} of pi * 2i / 65536 */
    u32 entry = arena_lo;
    for (u32 i = 0; i < SINCOS_ANGLES; i++, entry += SINCOS_ENTRY_SIZE) {
        ctx->gpr[27] = i; ctx->gpr[28] = entry; ctx->gpr[29] = 2 * i;
        mem_write32(ctx, f + STK_GX_W_LO, (2 * i) ^ 0x80000000u);
        mem_write32(ctx, f + STK_GX_W_HI, DOUBLE_2P52_HI);
        const f32 x = (f32)((f64)(s32)(2 * i));                         /* fsubs: exact */
        const f32 a = (f32)((f32)((f64)pi * (f64)x) / (f64)turn);
        sp_both(ctx, 0, (f32)((f64)pi * (f64)x));
        sp_both(ctx, 28, a);
        ctx->fpr[1] = a;                                                /* fmr: ps0 only */
        guest_call(ctx, PSO3_sin);
        sp_both(ctx, 0, (f32)ctx->fpr[1]);
        wf32(ctx, entry, (f32)ctx->fpr[1]);
        ctx->fpr[1] = a;
        guest_call(ctx, PSO3_cos);
        sp_both(ctx, 0, (f32)ctx->fpr[1]);
        wf32(ctx, entry + 4, (f32)ctx->fpr[1]);
    }
    ctx->gpr[27] = 0x10000u; ctx->gpr[28] = entry; ctx->gpr[29] = 0x20000u;
    for (u32 r = 31, at = 0x60; r >= 28; r--, at -= 0x10) {
        ctx->ps1[r] = g_f32(ctx, f + at + 0xC);
        union { u64 u; f64 d; } x = { ((u64)mem_read32(ctx, f + at) << 32) | mem_read32(ctx, f + at + 4) };
        ctx->fpr[r] = x.d;
    }
    ctx->gpr[11] = f + 0x30;
    for (u32 r = 27; r <= 31; r++) ctx->gpr[r] = saved[r - 27];
    port_frame_leave(ctx, 0x70);
}

/* (original: 0x8038BD3C) (flags) - NJ_FOG_FLAGS = flags */
void port_Nj_SetFogFlags(CPUState* ctx) { mem_write32(ctx, NJ_FOG_FLAGS, ctx->gpr[3]); }

/* (original: 0x8038BD44) (&list, entries, names, n) - each of the n 12-byte entries given its own
 * 0x1C-byte name buffer (+0 = names + i * 0x1C), and *list = entries (the count is not stored).
 * The original's 8-way unrolled loop leaves its counters in r0 and r7..r10 and CTR. */
void port_Nj_InitTexNames(CPUState* ctx) {
    const u32 out = ctx->gpr[3], e = ctx->gpr[4], names = ctx->gpr[5];
    const s32 n = (s32)ctx->gpr[6];
    ctx->gpr[9] = 0;
    if (n > 0) {
        ctx->gpr[10] = (u32)(n - 8);
        if (n > 8) ctx->gpr[9] = ((u32)(n - 1) >> 3) * 8;
        for (s32 k = 0; k < n; k++) mem_write32(ctx, e + (u32)k * TLENTRY_SIZE + TLENTRY_NAME, names + (u32)k * TEXNAME_BUFFER_SIZE);
        ctx->gpr[7] = (u32)n * TEXNAME_BUFFER_SIZE;
        ctx->gpr[8] = e + (u32)n * TLENTRY_SIZE;
        ctx->gpr[0] = names + (u32)(n - 1) * TEXNAME_BUFFER_SIZE;
        ctx->ctr = 0;
    }
    mem_write32(ctx, out, e);
}
