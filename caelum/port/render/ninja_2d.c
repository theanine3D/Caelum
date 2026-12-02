/* ninja_2d.c - Sega's Ninja library, 2D drawing (the screen matrix, the 2D vertex format, sprite
 * strips) and the fog settings (rendering ports; see port.h for the rules of a port,
 * layout.h for the addresses). Memory through mem_read32/mem_write32; single-precision float
 * instructions done in double and rounded once, as the recompiler emits them. */
#include "port.h"
#include "layout.h"

static const u32 GX_FIFO = 0xCC008000u;

/* the 2D view (NJ_2D_VIEW) and the screen (NJ_SCREEN) */
enum {
    VIEW_NEAR = 0x44,           /* near plane */
    VIEW_FAR = 0x48,            /* far plane */
    VIEW_DISTANCE = 0x4C,       /* projection distance */
    VIEW_SCALE_2D = 0x54,       /* 2D scale */
    SCREEN_WIDTH = 4,           /* u16 */
    SCREEN_HEIGHT = 6           /* u16 */
};

/* stack slots */
enum {
    STK_SAVED_R29 = 0x14,       /* Draw2DSprites: r29..r31 saved here */
    STK_MATRIX = 8,             /* Load2DScreenMatrix: the 3x4 matrix */
    STK_CVT_W_HI = 0x38, STK_CVT_W = 0x3C,          /* int -> double conversion words */
    STK_CVT_H_HI = 0x40, STK_CVT_H = 0x44,
    STK_CVT_W2_HI = 0x48, STK_CVT_W2 = 0x4C,
    STK_CVT_NEGH_HI = 0x50, STK_CVT_NEGH = 0x54,
    STK_FOG_COLOUR = 8,         /* FogApply: the GXColor handed to GXSetFog */
    STK_SAVED_R31 = 0xC         /* saved r31 */
};

/* 2D vertex {x, y, w, colour} */
enum { VTX_X = 0, VTX_Y = 4, VTX_W = 8, VTX_COLOUR = 0xC, VTX_SIZE = 0x10 };

/* screen matrix elements (bytes, row-major 3x4 f32) */
enum { MTX_00 = 0x00, MTX_02 = 0x08, MTX_11 = 0x14, MTX_12 = 0x18 };

/* the f32 at r2-0x1E80 is -1.0 (sprite depth constant k); the f32 at r2-0x1E98 is 0.5 (c) */
#define F32_NEG_1_0_OFF 0x1E80u
#define F32_0_5_OFF 0x1E98u

static f32 f32_at(CPUState* ctx, u32 a) { union { u32 u; f32 f; } x = { mem_read32(ctx, a) }; return x.f; }
static u32 f32_bits(f32 v) { union { f32 f; u32 u; } x = { v }; return x.u; }
static f32 fmuls(f32 a, f32 b) { return (f32)((f64)a * (f64)b); }
static f32 fdivs(f32 a, f32 b) { return (f32)((f64)a / (f64)b); }

/* PSO3_Nj_Draw2DSprites(vertices, count, blend) (original: 0x8039190C): a triangle strip of 2D
 * vertices {x, y, w, colour}: the screen matrix is loaded, the opaque or blending 2D state set,
 * and each vertex goes out as (x * q, y * q, q) with q = k / w (k at r2-0x1E80), colour as RGBA */
void port_Nj_Draw2DSprites(CPUState* ctx) {
    u32 v = ctx->gpr[3];
    const s32 count = (s32)ctx->gpr[4];
    const u32 blending = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + STK_SAVED_R29 + (r - 29) * 4, ctx->gpr[r]);
    guest_call(ctx, PSO3_Nj_Load2DScreenMatrix);
    guest_call(ctx, blending ? NJ_FN_2D_BLEND_STATE : NJ_FN_2D_OPAQUE_STATE);
    guest_call(ctx, PSO3_GXBegin, 0x98, 4, (u32)count & 0xFFFFu);   /* triangle strip, format 4 */
    const f32 k = g_f32(ctx, GUEST_R2 - F32_NEG_1_0_OFF);
    for (s32 i = 0; i < count; i++, v += VTX_SIZE) {
        const f32 q = fdivs(k, f32_at(ctx, v + VTX_W));
        mem_write32(ctx, GX_FIFO, f32_bits(fmuls(f32_at(ctx, v), q)));
        mem_write32(ctx, GX_FIFO, f32_bits(fmuls(f32_at(ctx, v + VTX_Y), q)));
        mem_write32(ctx, GX_FIFO, f32_bits(q));
        const u32 c = mem_read32(ctx, v + VTX_COLOUR);
        mem_write32(ctx, GX_FIFO, (c << 8) | (c >> 24));             /* ARGB -> RGBA */
    }
    ctx->gpr[3] = guest_call(ctx, NJ_FN_2D_END);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Nj_Load2DScreenMatrix() (original: 0x80391318): GPU matrix 0 = the 2D projection for the
 * current screen (NJ_SCREEN: u16 width +4, height +6): with s = view +0x54 and the aspect a =
 * width / height, m[0][0] = -s * (view +0x4C / a), m[0][2] = that scale * c * width * s, m[1][1] =
 * s, m[1][2] = c * -height * s (c at r2-0x1E98; view = NJ_2D_VIEW) */
void port_Nj_Load2DScreenMatrix(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x60), m = f + STK_MATRIX;
    guest_call(ctx, PSO3_MTXIdentity, m);
    const f32 s = f32_at(ctx, NJ_2D_VIEW + VIEW_SCALE_2D), dist = f32_at(ctx, NJ_2D_VIEW + VIEW_DISTANCE);
    const u32 screen = mem_read32(ctx, NJ_SCREEN);
    const u32 w = mem_read16(ctx, screen + SCREEN_WIDTH), h = mem_read16(ctx, screen + SCREEN_HEIGHT);
    const u32 hv = mem_read16(ctx, screen + NJ_SCREEN_VIEW_H_OFF);      /* the height of the last conversion (NTSC-U: +8) */
    /* the int -> double conversions leave their words in the frame */
    mem_write32(ctx, f + STK_CVT_W_HI, 0x43300000u); mem_write32(ctx, f + STK_CVT_W, w);
    mem_write32(ctx, f + STK_CVT_H_HI, 0x43300000u); mem_write32(ctx, f + STK_CVT_H, h);
    mem_write32(ctx, f + STK_CVT_W2_HI, 0x43300000u); mem_write32(ctx, f + STK_CVT_W2, w);
    mem_write32(ctx, f + STK_CVT_NEGH_HI, 0x43300000u); mem_write32(ctx, f + STK_CVT_NEGH, (u32)-(s32)hv ^ 0x80000000u);
    const f32 fw = (f32)(f64)w, fh = (f32)(f64)h, fnegh = (f32)(f64)-(s32)hv;   /* fsubs of the exact doubles */
    const f32 sx = fdivs(dist, fdivs(fw, fh));
    const f32 c = g_f32(ctx, GUEST_R2 - F32_0_5_OFF);
    mem_write32(ctx, m + MTX_00, f32_bits(fmuls(-s, sx)));
    mem_write32(ctx, m + MTX_02, f32_bits(fmuls(sx, fmuls(fmuls(c, fw), s))));
    mem_write32(ctx, m + MTX_11, f32_bits(s));
    mem_write32(ctx, m + MTX_12, f32_bits(fmuls(fmuls(c, fnegh), s)));
    guest_call(ctx, PSO3_GXLoadPosMtxImm, m, 0);
    ctx->gpr[3] = guest_call(ctx, PSO3_GXSetCurrentMtx, 0);
    port_frame_leave(ctx, 0x60);
}

/* PSO3_Nj_Set2DVertexFormat() (original: 0x80391630): vertex format 4 = direct position (xyz f32),
 * colour 0 (RGBA8), texture coordinate 0 (st f32); then the 2D colour channels, TEV stages and\n * texture coordinate generation */
void port_Nj_Set2DVertexFormat(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_GXClearVtxDesc);
    guest_call(ctx, PSO3_GXSetVtxDesc, 9, 1);              /* GX_VA_POS, direct */
    guest_call(ctx, PSO3_GXSetVtxDesc, 0xB, 1);            /* GX_VA_CLR0 */
    guest_call(ctx, PSO3_GXSetVtxDesc, 0xD, 1);            /* GX_VA_TEX0 */
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 9, 1, 4, 0);  /* xyz, f32 */
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 0xB, 1, 5, 0);/* rgba, RGBA8 */
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 0xD, 1, 4, 0);/* st, f32 */
    guest_call(ctx, NJ_FN_2D_CHANNELS, 1);
    guest_call(ctx, NJ_FN_2D_TEV, 1);
    ctx->gpr[3] = guest_call(ctx, NJ_FN_2D_TEXGEN);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_Begin2DOpaque / PSO3_Nj_Begin2DBlend() (originals: 0x80391468, 0x8039148C) */
static void begin_2d(CPUState* ctx, u32 state) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, state);
    ctx->gpr[3] = guest_call(ctx, PSO3_Nj_Set2DVertexFormat);
    port_frame_leave(ctx, 0x10);
}
void port_Nj_Begin2DOpaque(CPUState* ctx) { begin_2d(ctx, NJ_FN_2D_OPAQUE_SETUP); }
void port_Nj_Begin2DBlend(CPUState* ctx) { begin_2d(ctx, NJ_FN_2D_BLEND_SETUP); }

/* ---- the fog: the settings are kept in Ninja's globals and handed to GXSetFog by FogApply ---- */
void port_Nj_FogSetEnabled1(CPUState* ctx) { mem_write8(ctx, NJ_FOG_ON, 1); }     /* original: 0x80391218 */
void port_Nj_FogSetEnabled0(CPUState* ctx) { mem_write8(ctx, NJ_FOG_ON, 0); }     /* original: 0x80391224 */

/* PSO3_Nj_FogSetColor(argb) (original: 0x80391230): the bytes A, R, G of the word ... kept as the
 * first three bytes of the GXColor (the fourth is left as it was) */
void port_Nj_FogSetColor(CPUState* ctx) {
    const u32 c = ctx->gpr[3];
    mem_write8(ctx, NJ_FOG_COLOUR, c >> 24);
    mem_write8(ctx, NJ_FOG_COLOUR + 1, (c >> 16) & 0xFF);
    mem_write8(ctx, NJ_FOG_COLOUR + 2, (c >> 8) & 0xFF);
}

/* PSO3_Nj_FogSetRange(f1 start, f2 end) (original: 0x80391264) */
void port_Nj_FogSetRange(CPUState* ctx) {
    mem_write32(ctx, NJ_FOG_START, f32_bits((f32)ctx->fpr[1]));
    mem_write32(ctx, NJ_FOG_END, f32_bits((f32)ctx->fpr[2]));
}

/* PSO3_Nj_FogSetMode(mode) (original: 0x80391270) */
void port_Nj_FogSetMode(CPUState* ctx) { mem_write32(ctx, NJ_FOG_MODE, ctx->gpr[3]); }

/* PSO3_Nj_FogApply() (original: 0x80391278): GXSetFog(mode or 0 when off, start, end, the 2D view's
 * near and far planes (+0x44, +0x48), colour) */
void port_Nj_FogApply(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    const u32 mode = (s8)mem_read8(ctx, NJ_FOG_ON) ? mem_read32(ctx, NJ_FOG_MODE) : 0;
    mem_write32(ctx, f + STK_FOG_COLOUR, mem_read32(ctx, NJ_FOG_COLOUR));
    const f64 vals[4] = {(f64)f32_at(ctx, NJ_FOG_START), (f64)f32_at(ctx, NJ_FOG_END),
                         (f64)f32_at(ctx, NJ_2D_VIEW + VIEW_NEAR), (f64)f32_at(ctx, NJ_2D_VIEW + VIEW_FAR)};
    for (u32 i = 0; i < 4; i++) { ctx->fpr[1 + i] = vals[i]; ctx->ps1[1 + i] = vals[i]; }   /* lfs */
    ctx->gpr[3] = guest_call(ctx, PSO3_GXSetFog, mode, f + STK_FOG_COLOUR);
    port_frame_leave(ctx, 0x10);
}

/* ---- the 2D state helpers (unnamed in the game; layout.h has them as NJ_FN_2D_*) ---- */

/* PSO3_Nj_ApplyBlendMode(blending) (original: 0x8038B494): GXSetBlendMode(blending ? GX_BM_BLEND :
 * GX_BM_NONE, source, destination, GX_LO_CLEAR); the two factors are Ninja's (bits 31-29 and 28-26
 * of the word at +0xC behind NJ_TEXLIST_PTR) mapped through NJ_BLEND_FACTORS */
void port_Nj_ApplyBlendMode(CPUState* ctx) {
    const u32 on = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    const u32 w = mem_read32(ctx, mem_read32(ctx, NJ_TEXLIST_PTR) + 0xC);
    const u32 src = mem_read32(ctx, NJ_BLEND_FACTORS + 4 * (w >> 29));
    const u32 dst = mem_read32(ctx, NJ_BLEND_FACTORS + 4 * ((w >> 26) & 7));
    guest_call(ctx, PSO3_GXSetBlendMode, on ? 1 : 0, src, dst, 0);
    port_frame_leave(ctx, 0x10);
}

/* the leaf helpers below return what their last GX call left in r3: guest_call leaves it there */
static void call_in_frame(CPUState* ctx, u32 a, u32 b) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, a);
    guest_call(ctx, b);
    port_frame_leave(ctx, 0x10);
}

/* (originals: 0x80391420 / 0x80391444) the untextured 2D state, opaque or blending */
void port_Nj_2DOpaqueState(CPUState* ctx) { call_in_frame(ctx, NJ_FN_2D_OPAQUE_SETUP, NJ_FN_2D_FORMAT_UNTEXTURED); }
void port_Nj_2DBlendState(CPUState* ctx) { call_in_frame(ctx, NJ_FN_2D_BLEND_SETUP, NJ_FN_2D_FORMAT_UNTEXTURED); }

/* (originals: 0x80391748 / 0x8039176C) blending off / on */
static void blend_setup(CPUState* ctx, u32 on) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_Nj_ApplyBlendMode, on);
    port_frame_leave(ctx, 0x10);
}
void port_Nj_2DOpaqueSetup(CPUState* ctx) { blend_setup(ctx, 0); }
void port_Nj_2DBlendSetup(CPUState* ctx) { blend_setup(ctx, 1); }

/* (original: 0x803915B8) vertex format 4 = direct position (xyz f32) and colour 0 (RGBA8), no
 * texture coordinate; one colour channel, one TEV stage passing the vertex colour, no texgen */
void port_Nj_2DFormatUntextured(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_GXClearVtxDesc);
    guest_call(ctx, PSO3_GXSetVtxDesc, 9, 1);              /* GX_VA_POS, direct */
    guest_call(ctx, PSO3_GXSetVtxDesc, 0xB, 1);            /* GX_VA_CLR0 */
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 9, 1, 4, 0);  /* xyz, f32 */
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 0xB, 1, 5, 0);/* rgba, RGBA8 */
    guest_call(ctx, NJ_FN_2D_CHANNELS, 1);
    guest_call(ctx, NJ_FN_2D_TEV_UNTEXTURED);
    guest_call(ctx, NJ_FN_2D_NO_TEXGEN);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x803916D0) n colour channels: channel COLOR0A0 (and with n = 2 COLOR1A1) lit off,
 * material colour from the vertex, GX_AF_NONE */
void port_Nj_2DChannels(CPUState* ctx) {
    const u32 n = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_SAVED_R31, ctx->gpr[31]);
    guest_call(ctx, PSO3_GXSetNumChans, n & 0xFF);
    guest_call(ctx, PSO3_GXSetChanCtrl, 4, 0, 0, 1, 0, 0, 2);
    if ((s32)n == 2) guest_call(ctx, PSO3_GXSetChanCtrl, 5, 0, 0, 1, 0, 0, 2);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x80391790) one TEV stage: no texture, colour channel 0, GX_PASSCLR */
void port_Nj_2DTevUntextured(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_GXSetNumTevStages, 1);
    guest_call(ctx, PSO3_GXSetTevOrder, 0, 0xFF, 0xFF, 4);
    guest_call(ctx, PSO3_GXSetTevOp, 0, 4);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x803917D4) n TEV stages: stage 0 = texture 0 x colour channel 0 (GX_MODULATE); with
 * n = 2 stage 1 adds colour channel 1 to it (inputs a..d = GX_CC_ZERO, GX_CC_RASC, GX_CC_ONE,
 * GX_CC_CPREV, i.e. CPREV + RASC; GX_TEV_ADD, no bias, scale 1, clamped, into GX_TEVPREV). Other
 * counts set only the number. */
void port_Nj_2DTev(CPUState* ctx) {
    const s32 n = (s32)ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_SAVED_R31, ctx->gpr[31]);
    guest_call(ctx, PSO3_GXSetNumTevStages, (u32)n & 0xFF);
    if (n == 1 || n == 2) {
        guest_call(ctx, PSO3_GXSetTevOrder, 0, 0, 0, 4);
        if (n == 2) guest_call(ctx, PSO3_GXSetTevOrder, 1, 0xFF, 0xFF, 5);
        guest_call(ctx, PSO3_GXSetTevOp, 0, 0);
        if (n == 2) {
            guest_call(ctx, PSO3_GXSetTevColorOp, 1, 0, 0, 0, 1, 0);
            guest_call(ctx, PSO3_GXSetTevColorIn, 1, 0xF, 0xA, 0xC, 0);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x803918A8) no texture coordinate generation */
void port_Nj_2DNoTexGen(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_GXSetNumTexGens, 0);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x803918CC) one texture coordinate: TEXCOORD0 = GX_TG_MTX2x4 of GX_TG_TEX0, identity
 * matrix (0x3C), no normalisation, post-transform identity (0x7D) */
void port_Nj_2DTexGen(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    guest_call(ctx, PSO3_GXSetNumTexGens, 1);
    guest_call(ctx, PSO3_GXSetTexCoordGen, 0, 1, 4, 0x3C, 0, 0x7D);
    port_frame_leave(ctx, 0x10);
}
