/* gxquad.c - the game's own little GX helpers: the three FIFO writers and the textured quads the
 * battle figures' effects draw with them (rendering ports; see port.h for the rules of
 * a port, layout.h for the addresses).
 *
 * The GPU command FIFO is the write-gather pipe at 0xCC008000: every store there appends to the
 * command stream (host.c hands it to host_gfx.c). These functions write vertices into it directly,
 * between the SDK's GXBegin (the draw command header) and GXEnd (a no-op in this build).
 *
 * FLOAT RULES (bit-exact with the recompiled originals, checked by tools/gx_ab.py): the single
 * precision instructions (fadds, fsubs, fmuls, fdivs) are done in double and rounded to single
 * once, exactly as the recompiler emits them - not as host float arithmetic, which would round
 * differently in rare cases. A plain float store (stfs) writes the single's bits as they are. */
#include "port.h"
#include "layout.h"

static const u32 GX_FIFO = 0xCC008000u;

static f32 f32_at(CPUState* ctx, u32 a) { union { u32 u; f32 f; } x = { mem_read32(ctx, a) }; return x.f; }
static u32 f32_bits(f32 v) { union { f32 f; u32 u; } x = { v }; return x.u; }
static void put_f32(CPUState* ctx, u32 a, f32 v) { mem_write32(ctx, a, f32_bits(v)); }
static f32 fadds(f32 a, f32 b) { return (f32)((f64)a + (f64)b); }
static f32 fsubs(f32 a, f32 b) { return (f32)((f64)a - (f64)b); }
static f32 fmuls(f32 a, f32 b) { return (f32)((f64)a * (f64)b); }
static f32 fdivs(f32 a, f32 b) { return (f32)((f64)a / (f64)b); }

/* PSO3_Gx_Write3Floats(f1, f2, f3) (original: 0x802D29B0): three floats into the FIFO */
void port_Gx_Write3Floats(CPUState* ctx) {
    mem_write32(ctx, GX_FIFO, f32_bits((f32)ctx->fpr[1]));
    mem_write32(ctx, GX_FIFO, f32_bits((f32)ctx->fpr[2]));
    mem_write32(ctx, GX_FIFO, f32_bits((f32)ctx->fpr[3]));
}

/* PSO3_Gx_Write2Floats(f1, f2) (original: 0x802D2994) */
void port_Gx_Write2Floats(CPUState* ctx) {
    mem_write32(ctx, GX_FIFO, f32_bits((f32)ctx->fpr[1]));
    mem_write32(ctx, GX_FIFO, f32_bits((f32)ctx->fpr[2]));
}

/* PSO3_Gx_WriteWord(r3) (original: 0x802D29A4) */
void port_Gx_WriteWord(CPUState* ctx) { mem_write32(ctx, GX_FIFO, ctx->gpr[3]); }

/* The quad: a triangle strip of 4 vertices around the point c = (x, y, z) at r3, half sizes
 * (hx, hy) in f1/f2. Vertex i = c + (+-hx, +-hy) in the order (+,+) (-,+) (+,-) (-,-); its texture
 * coordinate is its own position divided by two constants (r2-0x350C, r2-0x3508). Each vertex goes
 * out as position (x * s, y * s, s) - the z written is the scale s itself (r2-0x34D0), c.z is
 * stored in the frame but never drawn - then the colour (r4 as RGBA: rotated left 8 bits) and the
 * texture coordinate. Variants:
 *   QUAD_PLAIN    every vertex colour r4                     (TCFigureEffect_DrawQuad)
 *   QUAD_GRADIENT the first two vertices with alpha 0        (TCFigureEffect_DrawGradientQuad)
 *   QUAD_SHEARED  the gradient, and after the texture coordinates are taken the corners move by
 *                 ((f3 - k) * hx, (f4 - k) * hy), k at r2-0x3554 - a skewed quad (Gx_DrawQuadList)
 * The vertex records sit in the frame at +8, 0x18 bytes each {x, y, z, u, v, colour}, as in the
 * original; the frame also keeps the registers the original saves (r29-r31, f31). */
enum { QUAD_PLAIN, QUAD_GRADIENT, QUAD_SHEARED };

/* constant pool (r2-relative) used by quad() */
#define QUAD_TEX_U_DIV   0x350C   /* f32 640.0: u = x / 640 (screen width) */
#define QUAD_TEX_V_DIV   0x3508   /* f32 480.0: v = y / 480 (screen height) */
#define QUAD_SHEAR_BASE  0x3554   /* f32 1.0: shear factor 1 means no shear */
#define QUAD_VERT_SCALE  0x34D0   /* f32 -1.0: scale s; the FIFO gets (x*s, y*s, s) */

/* frame layout of quad() (offsets from the frame base f) */
enum {
    QUAD_FRM_VERTS = 8,          /* four vertex records */
    QUAD_FRM_REC_SIZE = 0x18,    /* one vertex record */
    QUAD_REC_X = 0, QUAD_REC_Y = 4, QUAD_REC_Z = 8, QUAD_REC_U = 0xC, QUAD_REC_V = 0x10, QUAD_REC_COLOUR = 0x14,
    QUAD_FRM_SAVED_GPRS = 0x74,  /* r29-r31 */
    QUAD_FRM_SAVED_F31 = 0x80,   /* f31 as a double */
    QUAD_FRM_SAVED_F31_PS = 0x88 /* f31 as two singles (psq_st) */
};

static void quad(CPUState* ctx, int kind) {
    const u32 c = ctx->gpr[3], colour = ctx->gpr[4];
    const f32 hx = (f32)ctx->fpr[1], hy = (f32)ctx->fpr[2], sx = (f32)ctx->fpr[3], sy = (f32)ctx->fpr[4];
    const u32 f = port_frame_enter(ctx, 0x90);
    /* 1. save the registers the original saves (stfd / psq_st f31, stmw r29) */
    {
        union { f64 d; u64 u; } d = { ctx->fpr[31] };
        mem_write32(ctx, f + QUAD_FRM_SAVED_F31, (u32)(d.u >> 32));
        mem_write32(ctx, f + QUAD_FRM_SAVED_F31 + 4, (u32)d.u);
        for (int lane = 0; lane < 2; lane++) {
            u32 b = f32_bits((f32)(lane ? ctx->ps1[31] : ctx->fpr[31]));
            if ((b & 0x7F800000u) == 0 && (b & 0x007FFFFFu) != 0) b = 0;   /* psq_st: a denormal stores as 0 */
            mem_write32(ctx, f + QUAD_FRM_SAVED_F31_PS + 4 * (u32)lane, b);
        }
        for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + QUAD_FRM_SAVED_GPRS + (r - 29) * 4, ctx->gpr[r]);
    }
    /* 2. vertex corners c +- half size, with texture coordinates = position / screen size */
    const f32 cx = f32_at(ctx, c), cy = f32_at(ctx, c + 4), cz = f32_at(ctx, c + 8);
    const f32 ku = g_f32(ctx, GUEST_R2 - QUAD_TEX_U_DIV), kv = g_f32(ctx, GUEST_R2 - QUAD_TEX_V_DIV);
    const f32 xp = fadds(cx, hx), xm = fsubs(cx, hx), yp = fadds(cy, hy), ym = fsubs(cy, hy);
    const f32 vx[4] = {xp, xm, xp, xm}, vy[4] = {yp, yp, ym, ym};
    f32 px[4], py[4];
    for (u32 i = 0; i < 4; i++) {
        const u32 rec = f + QUAD_FRM_VERTS + i * QUAD_FRM_REC_SIZE;
        put_f32(ctx, rec, vx[i]);
        put_f32(ctx, rec + QUAD_REC_Y, vy[i]);
        put_f32(ctx, rec + QUAD_REC_Z, cz);
        put_f32(ctx, rec + QUAD_REC_U, fdivs(vx[i], ku));
        put_f32(ctx, rec + QUAD_REC_V, fdivs(vy[i], kv));
        mem_write32(ctx, rec + QUAD_REC_COLOUR, (kind != QUAD_PLAIN && i < 2) ? (colour & 0x00FFFFFFu) : colour);
        px[i] = vx[i]; py[i] = vy[i];
    }
    /* 3. sheared variant: move the corners by (shear - 1) * half size */
    if (kind == QUAD_SHEARED) {
        const f32 k = g_f32(ctx, GUEST_R2 - QUAD_SHEAR_BASE);
        const f32 dx = fmuls(fsubs(sx, k), hx), dy = fmuls(fsubs(sy, k), hy);
        static const int sxs[4] = {+1, -1, +1, -1}, sys[4] = {+1, +1, -1, -1};
        for (u32 i = 0; i < 4; i++) {
            px[i] = sxs[i] > 0 ? fadds(px[i], dx) : fsubs(px[i], dx);
            py[i] = sys[i] > 0 ? fadds(py[i], dy) : fsubs(py[i], dy);
            put_f32(ctx, f + QUAD_FRM_VERTS + i * QUAD_FRM_REC_SIZE, px[i]);
            put_f32(ctx, f + QUAD_FRM_VERTS + i * QUAD_FRM_REC_SIZE + QUAD_REC_Y, py[i]);
        }
    }
    /* 4. send the 4 vertices to the GPU FIFO */
    guest_call(ctx, PSO3_GXBegin, 0x98, 4, 4);         /* triangle strip, vertex format 4, 4 vertices */
    const f32 s = g_f32(ctx, GUEST_R2 - QUAD_VERT_SCALE);
    for (u32 i = 0; i < 4; i++) {
        const u32 rec = f + QUAD_FRM_VERTS + i * QUAD_FRM_REC_SIZE, rgba = mem_read32(ctx, rec + QUAD_REC_COLOUR);
        mem_write32(ctx, GX_FIFO, f32_bits(fmuls(s, f32_at(ctx, rec))));
        mem_write32(ctx, GX_FIFO, f32_bits(fmuls(s, f32_at(ctx, rec + QUAD_REC_Y))));
        mem_write32(ctx, GX_FIFO, f32_bits(s));
        mem_write32(ctx, GX_FIFO, (rgba >> 24) | (rgba << 8));
        mem_write32(ctx, GX_FIFO, mem_read32(ctx, rec + QUAD_REC_U));
        mem_write32(ctx, GX_FIFO, mem_read32(ctx, rec + QUAD_REC_V));
    }
    guest_call(ctx, PSO3_Stub_Nop_F);                   /* GXEnd */
    port_frame_leave(ctx, 0x90);
}

/* (originals: 0x802D1AD4, 0x802D1DD8, 0x802D1C90) */
void port_Gx_DrawQuadList(CPUState* ctx) { quad(ctx, QUAD_SHEARED); }
void port_TCFigureEffect_DrawQuad(CPUState* ctx) { quad(ctx, QUAD_PLAIN); }
void port_TCFigureEffect_DrawGradientQuad(CPUState* ctx) { quad(ctx, QUAD_GRADIENT); }

/* ---- the game's line / strip drawers (0x800FBD24-0x800FC318) and their leaf helpers ----
 * Their flags argument: 4 = blended (Ninja's 2D blend state, else the opaque one), 8 = textured
 * (Begin2DBlend / Begin2DOpaque + the texture), 0x10 = a strip (else separate lines); colours are
 * ARGB words sent as RGBA unless noted. f31, where the original keeps a value in it, is saved and
 * restored as the original does (its second lane comes back through the paired-single slot). */

/* flags argument of the line / strip drawers */
enum { DRAW_FLAG_FILLED = 2, DRAW_FLAG_BLEND = 4, DRAW_FLAG_TEXTURED = 8, DRAW_FLAG_STRIP = 0x10 };
/* GXBegin primitive types (the GX command byte) */
enum { GX_PRIM_QUADS = 0x80, GX_PRIM_TRIANGLESTRIP = 0x98, GX_PRIM_TRIANGLEFAN = 0xA0, GX_PRIM_LINES = 0xA8, GX_PRIM_LINESTRIP = 0xB0 };
/* GX attributes for GXSetVtxDesc / GXSetVtxAttrFmt */
enum { GX_VA_POS = 9, GX_VA_CLR0 = 0xB, GX_VA_TEX0 = 0xD };
/* GXSetBlendMode(type, src, dst, op) arguments used here */
enum { GX_BM_BLEND = 1, GX_BL_ZERO = 0, GX_BL_ONE = 1, GX_BL_SRCALPHA = 4, GX_BL_INVSRCALPHA = 5 };
/* the shape record the line / strip drawers take: +0 points, +4 colours, +8 UV pairs, +0xC count */
enum { SHAPE_POINTS = 0, SHAPE_COLOURS = 4, SHAPE_UVS = 8, SHAPE_COUNT = 0xC };
enum { VEC3_SIZE = 0xC, UV_REC_SIZE = 8 };
/* port_save_fpr's slot: the double at +0, and the psq_st pair whose second single is at +0xC */
enum { FPR_SAVE_SIZE = 0x10, FPR_SAVE_PS1 = 0xC };
#define GFX_LINE_WIDTH_DEFAULT 12            /* the line width every drawer here restores */
#define GX_FIFO_BASE_REG 0xCC010000u         /* the FIFO base the original's last write helper leaves in a register */

/* AeSprite record (the 2D effect sprite): +0 -> the definition, +0xC depth divisor, +0x10 flags,
 * +0x14 alpha, +0x18/+0x1C/+0x20 red/green/blue (floats 0..1), +0x24 projected-overlay flag,
 * +0x28 the 4 overlay points */
enum { SPRITE_DEPTH = 0xC, SPRITE_FLAGS = 0x10, SPRITE_ALPHA = 0x14, SPRITE_RED = 0x18, SPRITE_GREEN = 0x1C,
       SPRITE_BLUE = 0x20, SPRITE_PROJECTED = 0x24, SPRITE_POINTS = 0x28 };
enum { SPRITE_FLAG_ALPHA = 2, SPRITE_FLAG_ADDITIVE = 4 };
/* sprite definition: {u16 texture, u, v, du, dv, width, height, flags} */
enum { SPRDEF_U = 2, SPRDEF_V = 4, SPRDEF_DU = 6, SPRDEF_DV = 8, SPRDEF_WIDTH = 0xA, SPRDEF_HEIGHT = 0xC, SPRDEF_FLAGS = 0xE };
/* texture header (GX image pointer, size, format) and how the texture list leads to it */
enum { TEXHDR_FORMAT = 4, TEXHDR_WIDTH = 0x10, TEXHDR_HEIGHT = 0x14, TEXHDR_IMAGE = 0x20 };
enum { TEXLIST_CTX_ENTRIES = 0x20, TEXENT_SIZE = 0xC, TEXENT_TEXTURE = 8, TEXTURE_HDR = 0xC };
/* constant pool (r2-relative) of the sprite drawers */
#define SPRITE_R2_255        0x3FA0          /* f32 255.0: colour channel scale */
#define SPRITE_R2_NEG1       0x3FAC          /* f32 -1.0: depth = -1 / sprite depth divisor */
#define SPRITE_R2_ZERO       0x3FB0          /* f32 0.0 */
#define SPRITE_R2_TEXEL      0x3FA4          /* f32 0.00390625 (1/256): texel size */
#define SPRITE_R2_HALF_TEXEL 0x3FA8          /* f32 0.001953125 (1/512): half a texel */
#define SPRITE_R2_ONE        0x3F9C          /* f32 1.0: alpha for an opaque sprite */
/* constant pool of the frame-buffer texture quads */
#define FB_R2_SCALE_FULL     0x7ACC          /* f32 -2.0: scale and depth of the full-screen quad */
#define FB_R2_SCALE_QUAD     0x7AC8          /* f32 -1.0: scale and depth of the positioned quad */
#define FB_R2_WIDTH          0x7B04          /* f32 640.0 */
#define FB_R2_HEIGHT         0x7B00          /* f32 480.0 */
#define FB_R2_UV0            0x7B38          /* f32 0.0: UV low corner */
#define FB_R2_UV1            0x7B30          /* f32 1.0: UV high corner */
/* constant pool of the indirect-effect editor's quads (f32 values: the screen-space corners) */
#define ED_R2_N200           0x5324          /* f32 -200.0 */
#define ED_R2_N400           0x5344          /* f32 -400.0 */
#define ED_R2_N300           0x5340          /* f32 -300.0 */
#define ED_R2_N600           0x5338          /* f32 -600.0 */
#define ED_R2_N500           0x5330          /* f32 -500.0 */
#define ED_R2_N800           0x532C          /* f32 -800.0 */

static void fifo_f(CPUState* ctx, f64 v) { mem_write32(ctx, GX_FIFO, f32_bits((f32)v)); }
static u32 argb_to_rgba(u32 c) { return (c >> 24) | (c << 8); }
static void set_lanes(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

/* PSO3_GX_Position3f32(f1, f2, f3) (original: 0x800FBE68) */
void port_GX_Position3f32(CPUState* ctx) {
    fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); fifo_f(ctx, ctx->fpr[3]);
    ctx->gpr[3] = GX_FIFO_BASE_REG;
}
/* PSO3_GX_WriteFifo32(word) (original: 0x800FBE5C) */
void port_GX_WriteFifo32(CPUState* ctx) { mem_write32(ctx, GX_FIFO, ctx->gpr[3]); ctx->gpr[4] = GX_FIFO_BASE_REG; }
/* PSO3_Gx_Write2FloatsAlt5(f1, f2) (original: 0x800FC1E4) */
void port_Gx_Write2FloatsAlt5(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); ctx->gpr[3] = 0xCC010000u; }
/* PSO3_Struct_CopyWord(dst, src) (original: 0x800FC1F4) */
void port_Struct_CopyWord(CPUState* ctx) { mem_write32(ctx, ctx->gpr[3], mem_read32(ctx, ctx->gpr[4])); }
/* PSO3_Global_Set7a58_C() (original: 0x800FBF78): the line width word = 12 */
void port_Global_Set7a58_C(CPUState* ctx) { mem_write32(ctx, GFX_LINE_WIDTH, GFX_LINE_WIDTH_DEFAULT); }
/* PSO3_Vec2_Copy(dst, src) (original: 0x8002AE98): two floats, as bits (lfs/stfs) */
void port_Vec2_Copy(CPUState* ctx) {
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    mem_write32(ctx, d, mem_read32(ctx, s));
    set_lanes(ctx, 0, (f64)f32_at(ctx, s + 4));
    mem_write32(ctx, d + 4, mem_read32(ctx, s + 4));
}

static void save_f31(CPUState* ctx, u32 at) { port_save_fpr(ctx, at, 31); }
static void restore_f31_lane(CPUState* ctx, u32 at) { ctx->ps1[31] = (f64)f32_at(ctx, at + FPR_SAVE_PS1); }
static void state_2d(CPUState* ctx, u32 flags) { guest_call(ctx, (flags & DRAW_FLAG_BLEND) ? NJ_FN_2D_BLEND_STATE : NJ_FN_2D_OPAQUE_STATE); }

/* frame layout of Gfx_DrawLineStrip2D */
enum { LS2_FRM_SAVED_GPRS = 0x10, LS2_FRM_SAVED_F31 = 0x20 };

/* PSO3_Gfx_DrawLineStrip2D(lines, n, flags, f1 z) (original: 0x800FBD6C): lines +0 = n 2D points,
 * +4 = n colours. Screen matrix, the 2D state, line width 12; GXBegin(line strip with flag 0x10,
 * else lines, format 4, n); the points go out from the LAST to the first as (x z, y z, z). */
void port_Gfx_DrawLineStrip2D(CPUState* ctx) {
    const u32 lines = ctx->gpr[3], flags = ctx->gpr[5];
    s32 n = (s32)ctx->gpr[4];
    const f64 z = ctx->fpr[1];
    const u32 f = port_frame_enter(ctx, 0x30);
    /* prologue as the original: f31 and r28-r31 into the frame; f31 then holds z */
    save_f31(ctx, f + LS2_FRM_SAVED_F31);
    for (u32 r = 28; r <= 31; r++) mem_write32(ctx, f + LS2_FRM_SAVED_GPRS + (r - 28) * 4, ctx->gpr[r]);   /* stmw r28 */
    ctx->fpr[31] = z;                                                   /* fmr: ps0 only */
    /* set up: screen matrix, blend or opaque 2D state, line width, GXBegin(strip or lines, format 4, n) */
    guest_call(ctx, PSO3_Nj_Load2DScreenMatrix);
    state_2d(ctx, flags);
    guest_call(ctx, PSO3_GXSetLineWidth, GFX_LINE_WIDTH_DEFAULT, 0);
    guest_call(ctx, PSO3_GXBegin, (flags & DRAW_FLAG_STRIP) ? GX_PRIM_LINESTRIP : GX_PRIM_LINES, 4, (u32)n & 0xFFFF);
    /* send the points from the last to the first: (x z, y z, z), then the ARGB colour as RGBA */
    u32 point_off = (u32)n << 3, colour_off = (u32)n << 2;
    while (n > 0) {
        point_off -= 8; colour_off -= 4; n--;
        const u32 point = mem_read32(ctx, lines) + point_off;
        ctx->fpr[3] = z;
        set_lanes(ctx, 1, (f64)f32_at(ctx, point));
        set_lanes(ctx, 0, (f64)f32_at(ctx, point + 4));
        set_lanes(ctx, 1, (f64)(f32)(z * ctx->fpr[1]));
        set_lanes(ctx, 2, (f64)(f32)(z * ctx->fpr[0]));
        fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); fifo_f(ctx, ctx->fpr[3]);
        ctx->gpr[3] = argb_to_rgba(mem_read32(ctx, mem_read32(ctx, lines + SHAPE_COLOURS) + colour_off));
        mem_write32(ctx, GX_FIFO, ctx->gpr[3]);
    }
    /* epilogue: f31 back (its second lane through the paired-single slot, then the double) */
    restore_f31_lane(ctx, f + LS2_FRM_SAVED_F31);
    {   union { u64 u; f64 d; } d = { ((u64)mem_read32(ctx, f + LS2_FRM_SAVED_F31) << 32) | mem_read32(ctx, f + LS2_FRM_SAVED_F31 + 4) };
        ctx->fpr[31] = d.d; }                                           /* lfd */
    port_frame_leave(ctx, 0x30);
}

/* frame layout of Gfx_DrawLines3D */
enum { LS3_FRM_SAVED_GPRS = 0xC };

/* PSO3_Gfx_DrawLines3D(lines, n, flags) (original: 0x800FBE7C): lines +0 = 3D points, +4 =
 * colours. The current matrix as position matrix 0 (unnamed 0x803913F8), the 2D state, line width
 * GFX_LINE_WIDTH; GXBegin(strip / lines, 4, 2n). Each step sends two points (with their colours):
 * in strip mode the points advance by one, else by two. GFX_LINE_WIDTH is reset to 12. */
void port_Gfx_DrawLines3D(CPUState* ctx) {
    const u32 lines = ctx->gpr[3], flags = ctx->gpr[5];
    s32 n = (s32)ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 27; r <= 31; r++) mem_write32(ctx, f + LS3_FRM_SAVED_GPRS + (r - 27) * 4, ctx->gpr[r]);   /* stmw r27 */
    /* set up: current matrix as position matrix 0, 2D state, the stored line width, GXBegin(2 n vertices) */
    guest_call(ctx, NJ_FN_LOAD_CURRENT_POS_MTX);
    state_2d(ctx, flags);
    guest_call(ctx, PSO3_GXSetLineWidth, mem_read32(ctx, GFX_LINE_WIDTH) & 0xFF, 0);
    const u32 strip = flags & DRAW_FLAG_STRIP;
    guest_call(ctx, PSO3_GXBegin, strip ? GX_PRIM_LINESTRIP : GX_PRIM_LINES, 4, ((u32)n << 1) & 0xFFFE);
    /* each step sends two vertices (point + ARGB colour as RGBA) */
    u32 p = mem_read32(ctx, lines), c = mem_read32(ctx, lines + SHAPE_COLOURS);
    for (; n > 0; n--) {
        for (u32 k = 0; k < 2; k++) {
            const u32 vertex = p + VEC3_SIZE * k;
            for (u32 i = 0; i < 3; i++) set_lanes(ctx, 1 + i, (f64)f32_at(ctx, vertex + 4 * i));
            fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); fifo_f(ctx, ctx->fpr[3]);
            if (k) c += 4;
            ctx->gpr[3] = argb_to_rgba(mem_read32(ctx, c));
            mem_write32(ctx, GX_FIFO, ctx->gpr[3]);
        }
        p += VEC3_SIZE;
        if (!strip) { p += VEC3_SIZE; c += 4; }
    }
    /* the width goes back to the default */
    mem_write32(ctx, GFX_LINE_WIDTH, GFX_LINE_WIDTH_DEFAULT);
    port_frame_leave(ctx, 0x20);
}

/* the UV of a textured strip vertex: two s16 / 255 (fsubs of the 2^52 + 2^31 magic double, then
 * fdivs by r2-0x67F8); the magic double's words are left in the frame at `tmp` as the original */
static void strip_uv(CPUState* ctx, u32 at, u32 tmp) {
    const s32 a = (s16)mem_read16(ctx, at), b = (s16)mem_read16(ctx, at + 2);
    mem_write32(ctx, tmp, 0x43300000u); mem_write32(ctx, tmp + 4, (u32)a ^ 0x80000000u);
    mem_write32(ctx, tmp + 8, 0x43300000u); mem_write32(ctx, tmp + 0xC, (u32)b ^ 0x80000000u);
    const f64 k = (f64)g_f32(ctx, GUEST_R2 - 0x67F8);
    set_lanes(ctx, 1, (f64)(f32)((f64)a / k));                          /* fsubs gives a exactly */
    set_lanes(ctx, 2, (f64)(f32)((f64)b / k));
    fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]);
}
static void textured_begin(CPUState* ctx, u32 flags) {
    guest_call(ctx, (flags & DRAW_FLAG_BLEND) ? PSO3_Nj_Begin2DBlend : PSO3_Nj_Begin2DOpaque);
}

/* frame layout of Gfx_DrawColoredStrip2D: the closing line's two points and two colours, a 2-point
 * shape record for DrawLineStrip2D, the UV scratch words, the saved registers */
enum {
    CS_FRM_START_COL = 8, CS_FRM_END_COL = 0xC, CS_FRM_START_PT = 0x10, CS_FRM_END_PT = 0x18,
    CS_FRM_LINE = 0x20, CS_FRM_UV_TMP = 0x30, CS_FRM_SAVED_GPRS = 0x4C, CS_FRM_SAVED_F31 = 0x60
};

/* PSO3_Gfx_DrawColoredStrip2D(shape, n, flags, f1 z) (original: 0x800FC024): shape +0 = 2D points,
 * +4 = colours (or UV pairs), +0xC = the point count. Without flag 2 an OUTLINE: the points as a
 * line strip (DrawLineStrip2D, flag 0x10 added), then the closing line from the first point to the
 * last (a 2-point shape in the frame). With flag 2 a filled fan: screen matrix, the 2D state (8 =
 * textured: Begin2D, else the plain 2D state), GXBegin(fan, 4, n), each vertex (x z, y z, z), its
 * word sent AS IT IS, and with flag 8 that word's two s16 halves / 255 as the UV. */
void port_Gfx_DrawColoredStrip2D(CPUState* ctx) {
    const u32 shape = ctx->gpr[3], n = ctx->gpr[4], flags = ctx->gpr[5];
    const f64 z = ctx->fpr[1];
    const u32 f = port_frame_enter(ctx, 0x70);
    /* prologue as the original: f31 and r27-r31 into the frame; f31 then holds z */
    save_f31(ctx, f + CS_FRM_SAVED_F31);
    for (u32 r = 27; r <= 31; r++) mem_write32(ctx, f + CS_FRM_SAVED_GPRS + (r - 27) * 4, ctx->gpr[r]);   /* stmw r27 */
    ctx->fpr[31] = z;
    /* outline (no flag 2): the strip, then the closing line from the first point to the last */
    if (!(flags & DRAW_FLAG_FILLED)) {
        /* the closing line as a 2-point shape in the frame */
        mem_write32(ctx, f + CS_FRM_LINE + SHAPE_POINTS, f + CS_FRM_START_PT);
        mem_write32(ctx, f + CS_FRM_LINE + SHAPE_COLOURS, f + CS_FRM_START_COL);
        mem_write32(ctx, f + CS_FRM_LINE + SHAPE_UVS, mem_read32(ctx, shape + SHAPE_UVS));
        mem_write32(ctx, f + CS_FRM_LINE + SHAPE_COUNT, 2);
        guest_call(ctx, PSO3_Gfx_DrawLineStrip2D, shape, n, flags | DRAW_FLAG_STRIP);
        const u32 last = mem_read32(ctx, shape + SHAPE_COUNT) - 1;
        guest_call(ctx, PSO3_Vec2_Copy, f + CS_FRM_START_PT, mem_read32(ctx, shape));
        guest_call(ctx, PSO3_Vec2_Copy, f + CS_FRM_END_PT, mem_read32(ctx, shape) + (last << 3));
        guest_call(ctx, PSO3_Struct_CopyWord, f + CS_FRM_START_COL, mem_read32(ctx, shape + SHAPE_COLOURS));
        guest_call(ctx, PSO3_Struct_CopyWord, f + CS_FRM_END_COL, mem_read32(ctx, shape + SHAPE_COLOURS) + ((mem_read32(ctx, shape + SHAPE_COUNT) - 1) << 2));
        ctx->fpr[1] = z;                                                /* fmr: ps0 only */
        guest_call(ctx, PSO3_Gfx_DrawLineStrip2D, f + CS_FRM_LINE, 2, flags);
    } else {
        guest_call(ctx, PSO3_Nj_Load2DScreenMatrix);
        if (flags & DRAW_FLAG_TEXTURED) textured_begin(ctx, flags);
        else state_2d(ctx, flags);
        guest_call(ctx, PSO3_GXBegin, GX_PRIM_TRIANGLEFAN, 4, n & 0xFFFF);
        u32 point = mem_read32(ctx, shape), colour_ptr = mem_read32(ctx, shape + SHAPE_COLOURS);
        for (s32 i = 0; i < (s32)n; i++, point += 8, colour_ptr += 4) {
            ctx->fpr[3] = z;
            set_lanes(ctx, 1, (f64)f32_at(ctx, point));
            set_lanes(ctx, 0, (f64)f32_at(ctx, point + 4));
            set_lanes(ctx, 1, (f64)(f32)(ctx->fpr[1] * z));
            set_lanes(ctx, 2, (f64)(f32)(ctx->fpr[0] * z));
            fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); fifo_f(ctx, ctx->fpr[3]);
            mem_write32(ctx, GX_FIFO, mem_read32(ctx, colour_ptr));
            if (flags & DRAW_FLAG_TEXTURED) strip_uv(ctx, colour_ptr, f + CS_FRM_UV_TMP);
        }
    }
    /* epilogue: f31 back */
    restore_f31_lane(ctx, f + CS_FRM_SAVED_F31);
    {   union { u64 u; f64 d; } d = { ((u64)mem_read32(ctx, f + CS_FRM_SAVED_F31) << 32) | mem_read32(ctx, f + CS_FRM_SAVED_F31 + 4) };
        ctx->fpr[31] = d.d; }
    port_frame_leave(ctx, 0x70);
}

/* frame layout of Gfx_DrawTriStrip */
enum { TS_FRM_UV_TMP = 8, TS_FRM_SAVED_GPRS = 0x18 };

/* PSO3_Gfx_DrawTriStrip(shape, n, flags) (original: 0x800FC200) - in fact a FAN (GXBegin 0xA0):
 * shape +0 = 3D points, +4 = colours (sent as they are), +8 = UV pairs (s16 / 255, with flag 8).
 * The current matrix as position matrix 0; flag 8: Begin2D + the texture (unnamed 0x803914B4),
 * else the plain 2D state; the empty NJ_FN_2D_END at the end. */
void port_Gfx_DrawTriStrip(CPUState* ctx) {
    const u32 shape = ctx->gpr[3], n = ctx->gpr[4], flags = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x30);
    for (u32 r = 26; r <= 31; r++) mem_write32(ctx, f + TS_FRM_SAVED_GPRS + (r - 26) * 4, ctx->gpr[r]);   /* stmw r26 */
    /* set up: current matrix as position matrix 0; textured (Begin2D + texture) or the plain 2D state */
    guest_call(ctx, NJ_FN_LOAD_CURRENT_POS_MTX);
    if (flags & DRAW_FLAG_TEXTURED) { textured_begin(ctx, flags); guest_call(ctx, NJ_FN_2D_LOAD_TEXTURE); }
    else state_2d(ctx, flags);
    guest_call(ctx, PSO3_GXBegin, GX_PRIM_TRIANGLEFAN, 4, n & 0xFFFF);
    /* one fan vertex per step: point, colour word as it is, UV pair with flag 8 */
    u32 colour_ptr = mem_read32(ctx, shape + SHAPE_COLOURS), point = mem_read32(ctx, shape), uv = mem_read32(ctx, shape + SHAPE_UVS);
    for (s32 i = 0; i < (s32)n; i++, point += VEC3_SIZE, colour_ptr += 4) {
        for (u32 k = 0; k < 3; k++) set_lanes(ctx, 1 + k, (f64)f32_at(ctx, point + 4 * k));
        fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); fifo_f(ctx, ctx->fpr[3]);
        mem_write32(ctx, GX_FIFO, mem_read32(ctx, colour_ptr));
        if (flags & DRAW_FLAG_TEXTURED) { strip_uv(ctx, uv, f + TS_FRM_UV_TMP); uv += 4; }
    }
    /* the 2D end is an empty function */
    guest_call(ctx, NJ_FN_2D_END);
    port_frame_leave(ctx, 0x30);
}

/* frame layout of Nj_DrawWithSetup */
enum { DWS_FRM_SAVED_GPRS = 0x14 };

/* PSO3_Nj_DrawWithSetup(vertices, n, texture, blend) (original: 0x800FBD24): the texture made
 * current (unnamed 0x80389408), then the textured 2D strip (0x80391A78) */
void port_Nj_DrawWithSetup(CPUState* ctx) {
    const u32 vertices = ctx->gpr[3], n = ctx->gpr[4], texture_id = ctx->gpr[5], blend = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + DWS_FRM_SAVED_GPRS + (r - 29) * 4, ctx->gpr[r]);   /* stmw r29 */
    /* make the texture current, then draw the textured 2D strip */
    guest_call(ctx, NJ_FN_SET_TEXTURE_BY_ID, texture_id);
    guest_call(ctx, NJ_FN_2D_STRIP_TEXTURED, vertices, n, blend);
    port_frame_leave(ctx, 0x20);
}

/* frame layout and offsets of ScreenFlash_Draw */
enum {
    SF_FRM_SAVED_R31 = 0xC,
    SF_VERTS_TEXTURED_A = 0x40, SF_VERTS_TEXTURED_B = 0xA0,   /* the two textured quads after the plain one */
    SF_FLAG_TEXTURE_1 = 4                                     /* SCREEN_FLASH_FLAGS: use texture 1 */
};

/* PSO3_ScreenFlash_Draw() (original: 0x801BC2AC): the full-screen flash - full-screen view, blend
 * source alpha, fog off; the untextured 2D state (unnamed 0x80391F78(1)) and the 4 vertices at
 * SCREEN_FLASH_VERTS (0x80391E34, then 0x80391E14). With a texture list in SCREEN_FLASH_TEXLIST:
 * its texture 1 (flag 4 of SCREEN_FLASH_FLAGS) or 0, the default alpha blend, the textured 2D
 * state (0x8039214C(1)) and the quad at +0x40 (0x80391FD8, 0x80391FB8); then the texture list
 * SCREEN_FLASH_TEXLIST2's texture 0 and the quad at +0xA0. Then source alpha, the screen shift,
 * fog back on. */
void port_ScreenFlash_Draw(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + SF_FRM_SAVED_R31, ctx->gpr[31]);
    const u32 verts = SCREEN_FLASH_VERTS;
    /* 1. the plain flash: full-screen view, source-alpha blend, fog off, 4 untextured vertices */
    guest_call(ctx, PSO3_Gx_ResetFullScreenView);
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    guest_call(ctx, PSO3_Fog_Disable);
    guest_call(ctx, NJ_FN_2D_UNTEXTURED_BEGIN, 1);
    guest_call(ctx, NJ_FN_2D_EMIT_PROJECTED, verts, 4);
    guest_call(ctx, NJ_FN_2D_UNTEXTURED_END);
    /* 2. with a texture list: the textured flash quad, then the second list's texture on top */
    const u32 texlist = mem_read32(ctx, SCREEN_FLASH_TEXLIST);
    if (texlist) {
        /* first textured quad: texture 1 or 0, default alpha blend */
        guest_call(ctx, PSO3_Nj_SetTexList, texlist);
        guest_call(ctx, PSO3_Nj_SetTextureNum, (mem_read32(ctx, SCREEN_FLASH_FLAGS) & SF_FLAG_TEXTURE_1) ? 1 : 0);
        guest_call(ctx, PSO3_Nj_SetAlphaBlendDefault);
        guest_call(ctx, NJ_FN_2D_TEXTURED_BEGIN, 1);
        guest_call(ctx, NJ_FN_2D_EMIT_PROJECTED_UV, verts + SF_VERTS_TEXTURED_A, 4);
        guest_call(ctx, NJ_FN_2D_TEXTURED_END);
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
        /* second textured quad: texture 0 of the second list */
        guest_call(ctx, PSO3_Nj_SetTexList, mem_read32(ctx, SCREEN_FLASH_TEXLIST2));
        guest_call(ctx, PSO3_Nj_SetTextureNum, 0);
        guest_call(ctx, NJ_FN_2D_TEXTURED_BEGIN, 1);
        guest_call(ctx, NJ_FN_2D_EMIT_PROJECTED_UV, verts + SF_VERTS_TEXTURED_B, 4);
        guest_call(ctx, NJ_FN_2D_TEXTURED_END);
    }
    /* 3. restore: source-alpha blend, the screen shift, fog back on */
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    guest_call(ctx, PSO3_Gx_ApplyScreenShift);
    guest_call(ctx, PSO3_Fog_Enable);
    port_frame_leave(ctx, 0x10);
}

/* ---- the battle effects' sprite quads (0x80251894) and their FIFO helpers ---- */

/* PSO3_Gx_Write3FloatsAlt3(f1, f2, f3) / PSO3_Gx_Write2FloatsAlt3(f1, f2) (originals: 0x80251D94,
 * 0x80251D84) */
void port_Gx_Write3FloatsAlt3(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); fifo_f(ctx, ctx->fpr[3]); ctx->gpr[3] = 0xCC010000u; }
void port_Gx_Write2FloatsAlt3(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); ctx->gpr[3] = 0xCC010000u; }

/* fmadds: the recompiler's own fused multiply-add, so the rounding is the original's */
static f64 fmadds_d(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, false, false, &r)) r = (f64)(f32)(a * c + b);   /* not reached in practice */
    return r;
}
/* a u16 / s32 through the 0x4330 magic double (the words left in the frame at `tmp`) */
static f64 u16_single(CPUState* ctx, u32 tmp, u32 v) {
    mem_write32(ctx, tmp, 0x43300000u); mem_write32(ctx, tmp + 4, v);
    return (f64)(f32)(f64)v;                                            /* fsubs of the exact double */
}
static f64 s32_single(CPUState* ctx, u32 tmp, s32 v) {
    mem_write32(ctx, tmp, 0x43300000u); mem_write32(ctx, tmp + 4, (u32)v ^ 0x80000000u);
    return (f64)(f32)(f64)v;
}
/* one colour channel: __cvt_fp2unsigned(255 * the float at `at`) */
static u32 channel_255(CPUState* ctx, u32 at) {
    ctx->fpr[1] = (f64)(f32)((f64)g_f32(ctx, GUEST_R2 - SPRITE_R2_255) * (f64)f32_at(ctx, at));
    ctx->ps1[1] = ctx->fpr[1];
    guest_call(ctx, PSO3_cvt_fp2unsigned);
    return ctx->gpr[3];
}

/* frame layout of AeSprite_DrawQuad (shared with Ui_DrawProjectedOverlay where the offsets agree) */
enum {
    AS_FRM_MATCOLOUR = 8, AS_FRM_COLOUR = 0xC, AS_FRM_TEXOBJ = 0x10,
    AS_FRM_UVS = 0x30,           /* 4 x {u, v} */
    AS_FRM_PROJECTED = 0x50,     /* 4 x vec3 after the current matrix */
    AS_FRM_QUAD = 0x80,          /* 4 x vec3 before it */
    AS_FRM_TMP_W = 0xB0, AS_FRM_TMP_H = 0xB8, AS_FRM_TMP_U0 = 0xC0, AS_FRM_TMP_V0 = 0xC8,
    AS_FRM_TMP_U1 = 0xD0, AS_FRM_TMP_V1 = 0xD8,    /* the 0x4330 magic-double words of the integer conversions */
    AS_FRM_SAVED_GPRS = 0xE0, AS_FRM_SAVED_F31 = 0xF0
};

/* PSO3_AeSprite_DrawQuad(sprite) (original: 0x80251894). With sprite +0x24 set it is
 * Ui_DrawProjectedOverlay's. Else: sprite +0 -> its definition {u16 texture, u, v, du, dv, width,
 * height, flags at +0xE}; the texture's GX header from the current texture list (unnamed leaf
 * 0x80388E30). The quad (0,0) (0,h) (w,h) (w,0) at depth -1 / sprite +0xC (r2 constants) goes
 * through the current matrix (Nj_CalcPoints) and out as (x d, y d, z) with d that depth; its UVs
 * are the texels / 256, the low corner plus half a texel (fmadds). The colour is RGBA = 255 x the
 * floats at sprite +0x18, +0x1C, +0x20, +0x14. Blending (type 1): src 1 / dst 0 when neither
 * sprite +0x10 nor the definition's flags have 2 or 4 and the alpha (+0x14) is exactly 1; else
 * src 4 with dst 1 (flag 4: additive) or 5 (alpha blend). The texture goes in as an
 * untiled, unfiltered GXTexObj in the frame. */
void port_AeSprite_DrawQuad(CPUState* ctx) {
    const u32 sprite = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x100);
    /* prologue as the original: f31 and r28-r31 into the frame */
    save_f31(ctx, f + AS_FRM_SAVED_F31);
    for (u32 r = 28; r <= 31; r++) mem_write32(ctx, f + AS_FRM_SAVED_GPRS + (r - 28) * 4, ctx->gpr[r]);   /* stmw r28 */
    if (mem_read32(ctx, sprite + SPRITE_PROJECTED)) {
        guest_call(ctx, PSO3_Ui_DrawProjectedOverlay, sprite);
    } else {
        /* the definition, the texture header from the current list, and the depth d = -1 / divisor (kept in f31) */
        const u32 def = mem_read32(ctx, sprite);
        const u32 tex_entries = mem_read32(ctx, mem_read32(ctx, NJ_TEXLIST_PTR) + TEXLIST_CTX_ENTRIES);   /* 0x80388E30 */
        const f64 d = (f64)(f32)((f64)g_f32(ctx, GUEST_R2 - SPRITE_R2_NEG1) / (f64)f32_at(ctx, sprite + SPRITE_DEPTH));
        ctx->fpr[31] = d; ctx->ps1[31] = d;
        const u32 hdr = mem_read32(ctx, mem_read32(ctx, mem_read32(ctx, tex_entries) + mem_read16(ctx, def) * TEXENT_SIZE + TEXENT_TEXTURE) + TEXTURE_HDR);
        /* the quad (0,0) (0,h) (w,h) (w,0) at depth d, through the current matrix */
        const f64 w = u16_single(ctx, f + AS_FRM_TMP_W, mem_read16(ctx, def + SPRDEF_WIDTH));
        const f64 h = u16_single(ctx, f + AS_FRM_TMP_H, mem_read16(ctx, def + SPRDEF_HEIGHT));
        const f32 z0 = g_f32(ctx, GUEST_R2 - SPRITE_R2_ZERO);
        const f64 quad[4][2] = { { z0, z0 }, { z0, h }, { w, h }, { w, z0 } };
        for (u32 i = 0; i < 4; i++) {
            put_f32(ctx, f + AS_FRM_QUAD + VEC3_SIZE * i, (f32)quad[i][0]);
            put_f32(ctx, f + AS_FRM_QUAD + 4 + VEC3_SIZE * i, (f32)quad[i][1]);
            put_f32(ctx, f + AS_FRM_QUAD + 8 + VEC3_SIZE * i, (f32)d);
        }
        guest_call(ctx, PSO3_Nj_CalcPoints, 0, f + AS_FRM_QUAD, f + AS_FRM_PROJECTED, 4);
        /* the UV rectangle in texels / 256; the low corner is moved half a texel in */
        const u32 u0 = mem_read16(ctx, def + SPRDEF_U), v0 = mem_read16(ctx, def + SPRDEF_V);
        const u32 du = mem_read16(ctx, def + SPRDEF_DU), dv = mem_read16(ctx, def + SPRDEF_DV);
        const f64 k = (f64)g_f32(ctx, GUEST_R2 - SPRITE_R2_TEXEL), half = (f64)g_f32(ctx, GUEST_R2 - SPRITE_R2_HALF_TEXEL);
        const f64 ul = fmadds_d(ctx, u16_single(ctx, f + AS_FRM_TMP_U0, u0), k, half);
        const f64 vl = fmadds_d(ctx, u16_single(ctx, f + AS_FRM_TMP_V0, v0), k, half);
        const f64 uh = (f64)(f32)(s32_single(ctx, f + AS_FRM_TMP_U1, (s32)(u0 + du)) * k);
        const f64 vh = (f64)(f32)(s32_single(ctx, f + AS_FRM_TMP_V1, (s32)(v0 + dv)) * k);
        const f64 uv[4][2] = { { ul, vl }, { ul, vh }, { uh, vh }, { uh, vl } };
        for (u32 i = 0; i < 4; i++) { put_f32(ctx, f + AS_FRM_UVS + UV_REC_SIZE * i, (f32)uv[i][0]); put_f32(ctx, f + AS_FRM_UVS + 4 + UV_REC_SIZE * i, (f32)uv[i][1]); }
        /* the RGBA colour: 255 x the sprite's colour and alpha floats */
        u32 rgba = (channel_255(ctx, sprite + SPRITE_GREEN) << 16) & 0xFF0000u;
        rgba |= channel_255(ctx, sprite + SPRITE_RED) << 24;
        rgba |= (channel_255(ctx, sprite + SPRITE_BLUE) << 8) & 0xFF00u;
        rgba |= channel_255(ctx, sprite + SPRITE_ALPHA) & 0xFF;
        mem_write32(ctx, f + AS_FRM_COLOUR, rgba);
        /* blending: opaque (src 1, dst 0) unless a blend flag is set or alpha is not exactly 1 */
        const u32 sprite_flags = mem_read16(ctx, sprite + SPRITE_FLAGS);
        u32 src = GX_BL_ONE, dst = GX_BL_ZERO;
        if (((sprite_flags | mem_read16(ctx, def + SPRDEF_FLAGS)) & (SPRITE_FLAG_ALPHA | SPRITE_FLAG_ADDITIVE)) || !(g_f32(ctx, GUEST_R2 - SPRITE_R2_ONE) == f32_at(ctx, sprite + SPRITE_ALPHA))) {
            src = GX_BL_SRCALPHA; dst = (sprite_flags & SPRITE_FLAG_ADDITIVE) ? GX_BL_ONE : GX_BL_INVSRCALPHA;
        }
        guest_call(ctx, PSO3_GXSetBlendMode, GX_BM_BLEND, src, dst, 0);
        /* the untiled, unfiltered texture object in the frame, then material colour and 4 vertices */
        guest_call(ctx, PSO3_GXInitTexObj, f + AS_FRM_TEXOBJ, mem_read32(ctx, hdr + TEXHDR_IMAGE), mem_read32(ctx, hdr + TEXHDR_WIDTH) & 0xFFFF,
                   mem_read32(ctx, hdr + TEXHDR_HEIGHT) & 0xFFFF, mem_read32(ctx, hdr + TEXHDR_FORMAT), 0, 0, 0);
        guest_call(ctx, PSO3_GXLoadTexObj, f + AS_FRM_TEXOBJ, 0);
        mem_write32(ctx, f + AS_FRM_MATCOLOUR, mem_read32(ctx, f + AS_FRM_COLOUR));
        guest_call(ctx, PSO3_GXSetChanMatColor, 4, f + AS_FRM_MATCOLOUR);
        guest_call(ctx, PSO3_GXBegin, GX_PRIM_QUADS, 4, 4);
        for (u32 i = 0; i < 4; i++) {
            const u32 p = f + AS_FRM_PROJECTED + VEC3_SIZE * i;
            fifo_f(ctx, (f64)(f32)((f64)f32_at(ctx, p) * d));
            fifo_f(ctx, (f64)(f32)((f64)f32_at(ctx, p + 4) * d));
            fifo_f(ctx, (f64)f32_at(ctx, p + 8));
            fifo_f(ctx, (f64)f32_at(ctx, f + AS_FRM_UVS + UV_REC_SIZE * i));
            fifo_f(ctx, (f64)f32_at(ctx, f + AS_FRM_UVS + 4 + UV_REC_SIZE * i));
        }
    }
    /* epilogue: f31 back */
    restore_f31_lane(ctx, f + AS_FRM_SAVED_F31);
    {   union { u64 u; f64 d; } x = { ((u64)mem_read32(ctx, f + AS_FRM_SAVED_F31) << 32) | mem_read32(ctx, f + AS_FRM_SAVED_F31 + 4) };
        ctx->fpr[31] = x.d; }
    port_frame_leave(ctx, 0x100);
}

/* PSO3_Gx_Write2FloatsAlt6(f1, f2) / PSO3_Gx_WriteWordD(word) / PSO3_Gx_Write3FloatsAlt5(f1, f2, f3)
 * (originals: 0x80032000, 0x80032010, 0x8003201C) */
void port_Gx_Write2FloatsAlt6(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); ctx->gpr[3] = 0xCC010000u; }
void port_Gx_WriteWordD(CPUState* ctx) { mem_write32(ctx, GX_FIFO, ctx->gpr[3]); ctx->gpr[4] = GX_FIFO_BASE_REG; }
void port_Gx_Write3FloatsAlt5(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); fifo_f(ctx, ctx->fpr[3]); ctx->gpr[3] = 0xCC010000u; }

/* ---- the frame-buffer texture quads (0x80032174, 0x800323E0): texture 0 of GX_FB_TEXLIST
 * (with `small` its GX header is set to 256 x 192 for the draw and back to 640 x 480 after),
 * blend source alpha, the 2D blend state, one texture coordinate and one channel, stage 0
 * replace-by-texture (TevOp 1), vertex format 4 = position 3 floats + colour + UV 2 floats; a quad
 * (GXBegin 0x80) of 4 vertices, the colour ARGB sent as RGBA. UV corners: r2-0x7B38 / r2-0x7B30. */
static void fb_texture_size(CPUState* ctx, u32 w, u32 h) {
    const u32 hdr = mem_read32(ctx, mem_read32(ctx, mem_read32(ctx, GX_FB_TEXLIST) + TEXENT_TEXTURE) + TEXTURE_HDR);
    mem_write32(ctx, hdr + TEXHDR_WIDTH, w);
    mem_write32(ctx, hdr + TEXHDR_HEIGHT, h);
}
static void fb_begin(CPUState* ctx, u32 small) {
    guest_call(ctx, PSO3_Nj_SetTexList, GX_FB_TEXLIST);
    if (small) fb_texture_size(ctx, 0x100, 0xC0);
    guest_call(ctx, PSO3_Nj_LoadTexNum, 0, 0, 0, 0);
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    guest_call(ctx, PSO3_Nj_Load2DScreenMatrix);
    guest_call(ctx, PSO3_Nj_Begin2DBlend);
    guest_call(ctx, PSO3_GXSetNumTexGens, 1);
    guest_call(ctx, PSO3_GXSetNumChans, 1);
    guest_call(ctx, PSO3_Gx_SetTexCoordGenViaThunk4, 0, 1, 4, 0x3C);
    guest_call(ctx, PSO3_GXSetTevOp, 0, 1);
    guest_call(ctx, PSO3_GXSetTevOrder, 0, 0, 0, 4);
    guest_call(ctx, PSO3_GXClearVtxDesc);
    guest_call(ctx, PSO3_GXSetVtxDesc, 9, 1);
    guest_call(ctx, PSO3_GXSetVtxDesc, 0xB, 1);
    guest_call(ctx, PSO3_GXSetVtxDesc, 0xD, 1);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 9, 1, 4, 0);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 0xB, 1, 5, 0);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 0xD, 1, 4, 0);
    guest_call(ctx, PSO3_GXBegin, 0x80, 4, 4);
}
static void fb_end(CPUState* ctx, u32 small) {
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    if (small) { fb_texture_size(ctx, 0x280, 0x1E0); ctx->gpr[3] = 0x280; }   /* li r3, 0x280 */
}
static void fb_vertex(CPUState* ctx, f64 x, f64 y, f64 z, u32 rgba, u32 u_off, u32 v_off) {
    fifo_f(ctx, x); fifo_f(ctx, y); fifo_f(ctx, z);
    mem_write32(ctx, GX_FIFO, rgba);
    fifo_f(ctx, (f64)g_f32(ctx, GUEST_R2 - u_off)); fifo_f(ctx, (f64)g_f32(ctx, GUEST_R2 - v_off));
}
static f64 fr2(CPUState* ctx, u32 off) { return (f64)g_f32(ctx, GUEST_R2 - off); }

/* frame layout of Gx_Setup2DTexturedBlendState */
enum { FB1_FRM_SAVED_GPRS = 0x14, FB1_FRM_SAVED_FPRS_TOP = 0x40 };   /* f31 at the top, f30 and f29 below */

/* PSO3_Gx_Setup2DTexturedBlendState(argb, small, f1 z) (original: 0x80032174) - in fact a
 * full-screen quad: corners -z k and (c + z) k (k = r2-0x7ACC; c = r2-0x7B04 for x, r2-0x7B00 for
 * y), all at depth k. f29-f31 are saved and restored as the original. */
void port_Gx_Setup2DTexturedBlendState(CPUState* ctx) {
    const u32 argb = ctx->gpr[3], small = ctx->gpr[4];
    const f64 z = ctx->fpr[1];
    const u32 f = port_frame_enter(ctx, 0x50);
    /* prologue as the original: f29-f31 and r29-r31 into the frame */
    for (u32 r = 31, at = FB1_FRM_SAVED_FPRS_TOP; r >= 29; r--, at -= FPR_SAVE_SIZE) port_save_fpr(ctx, f + at, r);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + FB1_FRM_SAVED_GPRS + (r - 29) * 4, ctx->gpr[r]);   /* stmw r29 */
    /* state: frame-buffer texture, blend, 2D screen matrix, vertex format 4 and the GXBegin(quad) */
    fb_begin(ctx, small);
    /* the 4 corners (-z k, -z k) .. ((640 + z) k, (480 + z) k), UVs 0..1 */
    const u32 rgba = argb_to_rgba(argb);
    const f64 k = fr2(ctx, FB_R2_SCALE_FULL);
    const f64 lo = (f64)(f32)(-z * k);
    const f64 x1 = (f64)(f32)((f64)(f32)(fr2(ctx, FB_R2_WIDTH) + z) * k);
    const f64 y1 = (f64)(f32)((f64)(f32)(fr2(ctx, FB_R2_HEIGHT) + z) * k);
    fb_vertex(ctx, lo, lo, k, rgba, FB_R2_UV0, FB_R2_UV0);
    fb_vertex(ctx, x1, lo, k, rgba, FB_R2_UV1, FB_R2_UV0);
    fb_vertex(ctx, x1, y1, k, rgba, FB_R2_UV1, FB_R2_UV1);
    fb_vertex(ctx, lo, y1, k, rgba, FB_R2_UV0, FB_R2_UV1);
    /* blend back; with `small` the texture header returns to 640 x 480 */
    fb_end(ctx, small);
    /* epilogue: f29-f31 back (second lane via psq_l, then the double) */
    for (u32 r = 31, at = FB1_FRM_SAVED_FPRS_TOP; r >= 29; r--, at -= FPR_SAVE_SIZE) {
        ctx->ps1[r] = (f64)f32_at(ctx, f + at + FPR_SAVE_PS1);                   /* psq_l, then lfd */
        union { u64 u; f64 d; } x = { ((u64)mem_read32(ctx, f + at) << 32) | mem_read32(ctx, f + at + 4) };
        ctx->fpr[r] = x.d;
    }
    port_frame_leave(ctx, 0x50);
}

/* frame layout of Gx_DrawFramebufferTexQuad */
enum { FB2_FRM_SAVED_GPRS = 0xC };

/* PSO3_Gx_DrawFramebufferTexQuad(argb, pos, size, small) (original: 0x800323E0): the quad from
 * pos to pos + size (2D vectors), scaled by k = r2-0x7AC8, at depth k */
void port_Gx_DrawFramebufferTexQuad(CPUState* ctx) {
    const u32 argb = ctx->gpr[3], pos = ctx->gpr[4], size = ctx->gpr[5], small = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 27; r <= 31; r++) mem_write32(ctx, f + FB2_FRM_SAVED_GPRS + (r - 27) * 4, ctx->gpr[r]);   /* stmw r27 */
    /* state: as Gx_Setup2DTexturedBlendState */
    fb_begin(ctx, small);
    const u32 rgba = argb_to_rgba(argb);
    const f64 k = fr2(ctx, FB_R2_SCALE_QUAD);
    /* corners pos .. pos + size, each scaled by k */
    const f64 x = (f64)f32_at(ctx, pos), y = (f64)f32_at(ctx, pos + 4);
    const f64 xw = (f64)(f32)(x + (f64)f32_at(ctx, size)), yh = (f64)(f32)(y + (f64)f32_at(ctx, size + 4));
    const f64 x0 = (f64)(f32)(x * k), y0 = (f64)(f32)(y * k), x1 = (f64)(f32)(k * xw), y1 = (f64)(f32)(k * yh);
    /* 4 vertices, UVs (0,0) (1,0) (1,1) (0,1) */
    fb_vertex(ctx, x0, y0, k, rgba, FB_R2_UV0, FB_R2_UV0);
    fb_vertex(ctx, x1, y0, k, rgba, FB_R2_UV1, FB_R2_UV0);
    fb_vertex(ctx, x1, y1, k, rgba, FB_R2_UV1, FB_R2_UV1);
    fb_vertex(ctx, x0, y1, k, rgba, FB_R2_UV0, FB_R2_UV1);
    fb_end(ctx, small);
    port_frame_leave(ctx, 0x20);
}

/* frame layout of Ui_DrawProjectedOverlay */
enum {
    UO_FRM_MATCOLOUR = 8, UO_FRM_COLOUR = 0xC, UO_FRM_TEXOBJ = 0x10,
    UO_FRM_UVS = 0x30,           /* n x {u, v} */
    UO_FRM_MATRIX = 0x70,        /* the current matrix, then inverted */
    UO_FRM_VIEW_POINTS = 0xA0,   /* the 4 overlay points through the inverse */
    UO_FRM_PROJECTED = 0xD0,     /* the clipped vertices through the current matrix */
    UO_FRM_VERTS = 0x130,        /* the clipped vertices (n x vec3) */
    UO_FRM_TMP_0 = 0x190, UO_FRM_TMP_1 = 0x198, UO_FRM_TMP_2 = 0x1A0, UO_FRM_TMP_3 = 0x1A8,   /* 0x4330 magic-double words */
    UO_FRM_SAVED_GPRS = 0x1BC, UO_FRM_SAVED_F31 = 0x1D0
};

/* PSO3_Ui_DrawProjectedOverlay(sprite) (original: 0x80251554) - AeSprite_DrawQuad's other half
 * (sprite +0x24 set): the 4 points at sprite +0x28 go through the inverse of the current matrix,
 * are clipped to the definition's w x h rectangle (Obj_CopyPosition, which returns the vertex count
 * n), then given depth d = -1 / sprite +0xC and passed through MoveAndCopyVec3. Each vertex's UV is
 * the definition's UV rectangle (texels / 256, the low corner plus half a texel, fmadds) at
 * (x / w, y / h). Colour, blending and texture as AeSprite_DrawQuad; GXBegin(0x98, format 4, n),
 * each vertex (x d, y d, z, u, v) after the current matrix (Nj_CalcPoints). n < 3 draws nothing. */
void port_Ui_DrawProjectedOverlay(CPUState* ctx) {
    const u32 sprite = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x1E0);
    /* prologue as the original: f31 and r27-r31 into the frame */
    save_f31(ctx, f + UO_FRM_SAVED_F31);
    for (u32 r = 27; r <= 31; r++) mem_write32(ctx, f + UO_FRM_SAVED_GPRS + (r - 27) * 4, ctx->gpr[r]);   /* stmw r27 */
    /* the definition and the texture header from the current list */
    const u32 def = mem_read32(ctx, sprite);
    const u32 tex_entries = mem_read32(ctx, mem_read32(ctx, NJ_TEXLIST_PTR) + TEXLIST_CTX_ENTRIES);   /* 0x80388E30 */
    const u32 hdr = mem_read32(ctx, mem_read32(ctx, mem_read32(ctx, tex_entries) + mem_read16(ctx, def) * TEXENT_SIZE + TEXENT_TEXTURE) + TEXTURE_HDR);
    /* overlay points -> through the inverse of the current matrix -> clipped to the w x h rectangle; n vertices */
    guest_call(ctx, PSO3_Nj_GetMatrix, f + UO_FRM_MATRIX);
    guest_call(ctx, PSO3_Nj_InvertMatrix, f + UO_FRM_MATRIX);
    guest_call(ctx, PSO3_Nj_CalcPoints, f + UO_FRM_MATRIX, sprite + SPRITE_POINTS, f + UO_FRM_VIEW_POINTS, 4);
    guest_call(ctx, PSO3_Obj_CopyPosition, mem_read16(ctx, def + SPRDEF_WIDTH), mem_read16(ctx, def + SPRDEF_HEIGHT), f + UO_FRM_VIEW_POINTS, f + UO_FRM_VERTS);
    /* depth d = -1 / divisor (kept in f31), stored as every vertex's z */
    const s32 n = (s32)ctx->gpr[3];
    const f64 d = (f64)(f32)((f64)g_f32(ctx, GUEST_R2 - SPRITE_R2_NEG1) / (f64)f32_at(ctx, sprite + SPRITE_DEPTH));
    ctx->fpr[31] = d; ctx->ps1[31] = d;
    for (s32 i = 0; i < n; i++) put_f32(ctx, f + UO_FRM_VERTS + VEC3_SIZE * i + 8, (f32)d);
    /* fewer than 3 vertices draw nothing */
    if (n >= 3) {
        guest_call(ctx, PSO3_MoveAndCopyVec3, f + UO_FRM_VERTS, (u32)n);
        /* the UV rectangle: texels / 256, low corner plus half a texel; (uw, vh) are its extents */
        const u32 u0 = mem_read16(ctx, def + SPRDEF_U), v0 = mem_read16(ctx, def + SPRDEF_V);
        const u32 du = mem_read16(ctx, def + SPRDEF_DU), dv = mem_read16(ctx, def + SPRDEF_DV);
        const f64 k = (f64)g_f32(ctx, GUEST_R2 - SPRITE_R2_TEXEL), half = (f64)g_f32(ctx, GUEST_R2 - SPRITE_R2_HALF_TEXEL);
        const f64 ul = fmadds_d(ctx, u16_single(ctx, f + UO_FRM_TMP_0, u0), k, half);
        const f64 vl = fmadds_d(ctx, u16_single(ctx, f + UO_FRM_TMP_1, v0), k, half);
        const f64 uw = (f64)(f32)((f64)(f32)(s32_single(ctx, f + UO_FRM_TMP_2, (s32)(u0 + du)) * k) - ul);
        const f64 vh = (f64)(f32)((f64)(f32)(s32_single(ctx, f + UO_FRM_TMP_3, (s32)(v0 + dv)) * k) - vl);
        for (s32 i = 0; i < n; i++) {
            const u32 p = f + UO_FRM_VERTS + VEC3_SIZE * i;
            const f64 w = u16_single(ctx, f + UO_FRM_TMP_3, mem_read16(ctx, def + SPRDEF_WIDTH));
            const f64 h = u16_single(ctx, f + UO_FRM_TMP_2, mem_read16(ctx, def + SPRDEF_HEIGHT));
            const f64 u = fmadds_d(ctx, uw, (f64)(f32)((f64)f32_at(ctx, p) / w), ul);
            const f64 v = fmadds_d(ctx, vh, (f64)(f32)((f64)f32_at(ctx, p + 4) / h), vl);
            put_f32(ctx, f + UO_FRM_UVS + UV_REC_SIZE * i, (f32)u);
            put_f32(ctx, f + UO_FRM_UVS + 4 + UV_REC_SIZE * i, (f32)v);
        }
        /* the RGBA colour: 255 x the sprite's colour and alpha floats */
        u32 rgba = (channel_255(ctx, sprite + SPRITE_GREEN) << 16) & 0xFF0000u;
        rgba |= channel_255(ctx, sprite + SPRITE_RED) << 24;
        rgba |= (channel_255(ctx, sprite + SPRITE_BLUE) << 8) & 0xFF00u;
        rgba |= channel_255(ctx, sprite + SPRITE_ALPHA) & 0xFF;
        mem_write32(ctx, f + UO_FRM_COLOUR, rgba);
        /* the vertices through the current matrix */
        guest_call(ctx, PSO3_Nj_CalcPoints, 0, f + UO_FRM_VERTS, f + UO_FRM_PROJECTED, (u32)n);
        /* blending: as AeSprite_DrawQuad */
        const u32 sprite_flags = mem_read16(ctx, sprite + SPRITE_FLAGS);
        u32 src = GX_BL_ONE, dst = GX_BL_ZERO;
        if (((sprite_flags | mem_read16(ctx, def + SPRDEF_FLAGS)) & (SPRITE_FLAG_ALPHA | SPRITE_FLAG_ADDITIVE)) || !(g_f32(ctx, GUEST_R2 - SPRITE_R2_ONE) == f32_at(ctx, sprite + SPRITE_ALPHA))) {
            src = GX_BL_SRCALPHA; dst = (sprite_flags & SPRITE_FLAG_ADDITIVE) ? GX_BL_ONE : GX_BL_INVSRCALPHA;
        }
        guest_call(ctx, PSO3_GXSetBlendMode, GX_BM_BLEND, src, dst, 0);
        /* the untiled, unfiltered texture object in the frame, then material colour and the n vertices */
        guest_call(ctx, PSO3_GXInitTexObj, f + UO_FRM_TEXOBJ, mem_read32(ctx, hdr + TEXHDR_IMAGE), mem_read32(ctx, hdr + TEXHDR_WIDTH) & 0xFFFF,
                   mem_read32(ctx, hdr + TEXHDR_HEIGHT) & 0xFFFF, mem_read32(ctx, hdr + TEXHDR_FORMAT), 0, 0, 0);
        guest_call(ctx, PSO3_GXLoadTexObj, f + UO_FRM_TEXOBJ, 0);
        mem_write32(ctx, f + UO_FRM_MATCOLOUR, mem_read32(ctx, f + UO_FRM_COLOUR));
        guest_call(ctx, PSO3_GXSetChanMatColor, 4, f + UO_FRM_MATCOLOUR);
        guest_call(ctx, PSO3_GXBegin, GX_PRIM_TRIANGLESTRIP, 4, (u32)n & 0xFFFF);
        for (s32 i = 0; i < n; i++) {
            const u32 p = f + UO_FRM_PROJECTED + VEC3_SIZE * i;
            fifo_f(ctx, (f64)(f32)((f64)f32_at(ctx, p) * d));
            fifo_f(ctx, (f64)(f32)((f64)f32_at(ctx, p + 4) * d));
            fifo_f(ctx, (f64)f32_at(ctx, p + 8));
            fifo_f(ctx, (f64)f32_at(ctx, f + UO_FRM_UVS + UV_REC_SIZE * i));
            fifo_f(ctx, (f64)f32_at(ctx, f + UO_FRM_UVS + 4 + UV_REC_SIZE * i));
        }
        ctx->gpr[3] = GX_FIFO_BASE_REG;                                       /* left by Gx_Write2FloatsAlt3 */
    }
    /* epilogue: f31 back */
    restore_f31_lane(ctx, f + UO_FRM_SAVED_F31);
    {   union { u64 u; f64 d; } x = { ((u64)mem_read32(ctx, f + UO_FRM_SAVED_F31) << 32) | mem_read32(ctx, f + UO_FRM_SAVED_F31 + 4) };
        ctx->fpr[31] = x.d; }
    port_frame_leave(ctx, 0x1E0);
}

/* ---- the screen-quad state (0x80251B98), the movie-card frame (0x802BE5E0), the projected
 * point quads (0x801E1124) and their FIFO helpers ---- */

/* PSO3_Gx_WriteWordC / Gx_Write2FloatsAlt4 / Gx_Write3FloatsAlt4 / Gx_Write2FloatsAlt2 /
 * Gx_Write3FloatsAlt2 (originals: 0x801E20F4, 0x801E20E4, 0x801E2100, 0x802BF464, 0x802BF474) */
void port_Gx_WriteWordC(CPUState* ctx) { mem_write32(ctx, GX_FIFO, ctx->gpr[3]); ctx->gpr[4] = GX_FIFO_BASE_REG; }
void port_Gx_Write2FloatsAlt4(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); ctx->gpr[3] = 0xCC010000u; }
void port_Gx_Write3FloatsAlt4(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); fifo_f(ctx, ctx->fpr[3]); ctx->gpr[3] = 0xCC010000u; }
void port_Gx_Write2FloatsAlt2(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); ctx->gpr[3] = 0xCC010000u; }
void port_Gx_Write3FloatsAlt2(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); fifo_f(ctx, ctx->fpr[3]); ctx->gpr[3] = 0xCC010000u; }

/* frame layout of Gx_SetupScreenQuadState (the matrix is 3 x 4 floats at SQ_FRM_MATRIX) */
enum {
    SQ_FRM_MATRIX = 8, SQ_FRM_M02 = 0x10, SQ_FRM_M11 = 0x1C, SQ_FRM_M12 = 0x20,
    SQ_FRM_TMP_W = 0x38, SQ_FRM_TMP_H = 0x40, SQ_FRM_TMP_W2 = 0x48, SQ_FRM_TMP_NEG_VIEW_H = 0x50   /* 0x4330 magic-double words */
};
enum { NJSCR_WIDTH = 4, NJSCR_HEIGHT = 6 };        /* NJ_SCREEN record: u16 width, u16 height */
enum { NJ2D_DISTANCE = 0x4C, NJ2D_SCALE = 0x54 };  /* NJ_2D_VIEW fields */
#define SQ_R2_HALF 0x3F98                           /* f32 0.5 */

/* PSO3_Gx_SetupScreenQuadState() (original: 0x80251B98): position matrix 0 = a screen projection
 * for the NJ_SCREEN w x h: with s = the 2D scale (NJ_2D_VIEW +0x54), a = distance / (w / h)
 * (+0x4C), k = r2-0x3F98: m00 = -s a, m02 = a (k w s), m11 = s, m12 = k (-h) s, the rest identity.
 * One colour channel (register colours, attenuation 2), Z test LEQUAL with update off, no culling,
 * vertex format 4 = position 3 floats + UV 2 floats, one texture coordinate, one stage
 * (TevOp 0 = modulate), order (0, 0, 0, colour 4). */
void port_Gx_SetupScreenQuadState(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x60);
    const u32 m = f + SQ_FRM_MATRIX;
    /* the projection matrix, built in the frame (m00, m02, m11, m12 set, the rest identity) */
    guest_call(ctx, PSO3_MTXIdentity, m);
    const u32 scr = mem_read32(ctx, NJ_SCREEN);
    const u32 w = mem_read16(ctx, scr + NJSCR_WIDTH), h = mem_read16(ctx, scr + NJSCR_HEIGHT);
    const f64 s = (f64)f32_at(ctx, NJ_2D_VIEW + NJ2D_SCALE), dist = (f64)f32_at(ctx, NJ_2D_VIEW + NJ2D_DISTANCE);
    const f64 k = (f64)g_f32(ctx, GUEST_R2 - SQ_R2_HALF);
    const f64 fw = u16_single(ctx, f + SQ_FRM_TMP_W, w), fh = u16_single(ctx, f + SQ_FRM_TMP_H, h);
    const f64 a = (f64)(f32)(dist / (f64)(f32)(fw / fh));
    (void)u16_single(ctx, f + SQ_FRM_TMP_W2, w);
    const f64 nh = s32_single(ctx, f + SQ_FRM_TMP_NEG_VIEW_H, -(s32)mem_read16(ctx, scr + NJ_SCREEN_VIEW_H_OFF));
    put_f32(ctx, f + SQ_FRM_M11, (f32)s);
    put_f32(ctx, m, (f32)(-s * a));
    put_f32(ctx, f + SQ_FRM_M12, (f32)((f64)(f32)(k * nh) * s));
    put_f32(ctx, f + SQ_FRM_M02, (f32)(a * (f64)(f32)((f64)(f32)(k * fw) * s)));
    /* load it as position matrix 0 and make it current */
    guest_call(ctx, PSO3_GXLoadPosMtxImm, m, 0);
    guest_call(ctx, PSO3_GXSetCurrentMtx, 0);
    /* one colour channel (register colours), Z test LEQUAL no update, no culling */
    guest_call(ctx, PSO3_GXSetNumChans, 1);
    guest_call(ctx, PSO3_GXSetChanCtrl, 4, 0, 0, 0, 0, 0, 2);
    guest_call(ctx, PSO3_GXSetZMode, 1, 7, 0);
    guest_call(ctx, PSO3_GXSetCullMode, 0);
    /* vertex format 4: position + one texture coordinate */
    guest_call(ctx, PSO3_GXClearVtxDesc);
    guest_call(ctx, PSO3_GXSetVtxDesc, 9, 1);
    guest_call(ctx, PSO3_GXSetVtxDesc, 0xD, 1);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 9, 1, 4, 0);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 0xD, 1, 4, 0);
    /* one texture coordinate generator, one TEV stage (modulate) */
    guest_call(ctx, PSO3_GXSetNumTexGens, 1);
    guest_call(ctx, PSO3_Gx_SetTexCoordGenViaThunk5, 0, 1, 4, 0x3C);
    guest_call(ctx, PSO3_GXSetNumTevStages, 1);
    guest_call(ctx, PSO3_GXSetTevOp, 0, 0);
    guest_call(ctx, PSO3_GXSetTevOrder, 0, 0, 0, 4);
    port_frame_leave(ctx, 0x60);
}

/* frame layout and constants of TMovieCard_DrawFrame */
enum { MC_FRM_MATCOLOUR = 8, MC_FRM_COLOUR = 0xC, MC_FRM_TEXOBJ = 0x10, MC_FRM_SAVED_GPRS = 0x94, MC_FRM_SAVED_F31 = 0xA0 };
#define MC_R2_ZERO       0x36EC             /* f32 0.0: corner and UV origin */
#define MC_R2_DEPTH      0x36D4             /* f32 -2.0: depth and output scale */
#define MC_R2_BOTTOM     0x36D0             /* f32 480.0: bottom edge */
#define MC_R2_RIGHT      0x36CC             /* f32 640.0: right edge and texture width */
#define MC_R2_TEX_HEIGHT 0x36C8             /* f32 448.0: texture height */
#define MC_R2_ONE        0x36F4             /* f32 1.0: the UV extent */
#define MC_COLOUR_WHITE  0xFFFFFFFFu
enum { MOVIECARD_SOURCE = 0x1C, MOVIECARD_MOVIE = 0x20 };   /* TMovieCard: movie source (0 = nothing), -> the TMovie */

/* PSO3_TMovieCard_DrawFrame(card) (original: 0x802BE5E0): nothing unless card +0x1C and +0x20 are
 * both set. Else the frame-buffer copy (texture 0 of GX_FB_TEXLIST) as an opaque quad through the
 * screen-quad state: corners (a, a) (a, c) (b, c) (b, a) at depth z, scaled by z on output, UVs
 * (a, a) (a, u1) (u1, u1) (u1, a); the texture object is w x h = (int) r2-0x36CC x r2-0x36C8,
 * untiled, unfiltered; material colour white. (a, b, c, z, u1 are the locals zero, right, bottom, depth, one = r2-0x36EC, -0x36CC, -0x36D0,
 * -0x36D4, -0x36F4.) */
void port_TMovieCard_DrawFrame(CPUState* ctx) {
    const u32 card = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0xB0);
    /* prologue as the original: f31 and r29-r31 into the frame */
    save_f31(ctx, f + MC_FRM_SAVED_F31);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + MC_FRM_SAVED_GPRS + (r - 29) * 4, ctx->gpr[r]);   /* stmw r29 */
    /* draws only when card +0x1C and +0x20 are both set */
    if (mem_read32(ctx, card + MOVIECARD_SOURCE) && mem_read32(ctx, card + MOVIECARD_MOVIE)) {
        const u32 hdr = mem_read32(ctx, mem_read32(ctx, mem_read32(ctx, GX_FB_TEXLIST) + TEXENT_TEXTURE) + TEXTURE_HDR);
        /* the corners and UVs: 0 .. right (640) / bottom (480), depth -2 */
        const f32 zero = g_f32(ctx, GUEST_R2 - MC_R2_ZERO), depth = g_f32(ctx, GUEST_R2 - MC_R2_DEPTH);
        const f32 bottom = g_f32(ctx, GUEST_R2 - MC_R2_BOTTOM), right = g_f32(ctx, GUEST_R2 - MC_R2_RIGHT);
        const f32 one = g_f32(ctx, GUEST_R2 - MC_R2_ONE);
        const f32 pos[4][2] = { { zero, zero }, { zero, bottom }, { right, bottom }, { right, zero } };
        const f32 uv[4][2] = { { zero, zero }, { zero, one }, { one, one }, { one, zero } };
        /* opaque blend, the screen-quad state, the frame-buffer texture as a 640 x 448 texture object */
        guest_call(ctx, PSO3_Gx_SetupScreenQuadState);
        guest_call(ctx, PSO3_GXSetBlendMode, GX_BM_BLEND, GX_BL_ONE, GX_BL_ZERO, 0);
        const s32 tw = (s32)g_f32(ctx, GUEST_R2 - MC_R2_RIGHT), th = (s32)g_f32(ctx, GUEST_R2 - MC_R2_TEX_HEIGHT);   /* fctiwz */
        guest_call(ctx, PSO3_GXInitTexObj, f + MC_FRM_TEXOBJ, mem_read32(ctx, hdr + TEXHDR_IMAGE), (u32)tw, (u32)th,
                   mem_read32(ctx, hdr + TEXHDR_FORMAT), 0, 0, 0);
        guest_call(ctx, PSO3_GXLoadTexObj, f + MC_FRM_TEXOBJ, 0);
        /* material colour white */
        mem_write32(ctx, f + MC_FRM_COLOUR, MC_COLOUR_WHITE);
        mem_write32(ctx, f + MC_FRM_MATCOLOUR, MC_COLOUR_WHITE);
        guest_call(ctx, PSO3_GXSetChanMatColor, 4, f + MC_FRM_MATCOLOUR);
        guest_call(ctx, PSO3_GXBegin, GX_PRIM_QUADS, 4, 4);
        /* the 4 vertices: (x depth, y depth, depth, u, v) */
        ctx->fpr[31] = depth; ctx->ps1[31] = depth;
        for (u32 i = 0; i < 4; i++) {
            fifo_f(ctx, (f64)(f32)((f64)pos[i][0] * (f64)depth));
            fifo_f(ctx, (f64)(f32)((f64)pos[i][1] * (f64)depth));
            fifo_f(ctx, (f64)depth);
            fifo_f(ctx, (f64)uv[i][0]);
            fifo_f(ctx, (f64)uv[i][1]);
        }
        ctx->gpr[3] = GX_FIFO_BASE_REG;                                       /* left by Gx_Write2FloatsAlt2 */
    }
    /* epilogue: f31 back */
    restore_f31_lane(ctx, f + MC_FRM_SAVED_F31);
    {   union { u64 u; f64 d; } x = { ((u64)mem_read32(ctx, f + MC_FRM_SAVED_F31) << 32) | mem_read32(ctx, f + MC_FRM_SAVED_F31 + 4) };
        ctx->fpr[31] = x.d; }
    port_frame_leave(ctx, 0xB0);
}

/* frame layout and constants of Gx_DrawAtProjectedPoint */
enum {
    AP_FRM_VS = 8,            /* 4 V coordinates */
    AP_FRM_US = 0x18,         /* 4 U coordinates */
    AP_FRM_PROJECTED = 0x28,  /* the point through the current matrix (x, y, z) */
    AP_FRM_CORNERS = 0x34,    /* the 4 corners (vec3) */
    AP_FRM_SAVED_GPRS = 0x74, AP_FRM_SAVED_FPRS_TOP = 0xC0   /* f31 at the top, f28 below */
};
#define AP_R2_LO 0x4868       /* f32 0.0: UV low value and the z limit */
#define AP_R2_HI 0x4870       /* f32 1.0: UV high value */

/* PSO3_Gx_DrawAtProjectedPoint(points, n, argb, f1 dz, f2 hx, f3 hy) (original: 0x801E1124): for
 * each of the n points (12 bytes each) p = the current matrix x point; unless p.z > lo (r2-0x4868)
 * (an unordered compare draws), a quad (GXBegin 0x98, format 4) of corners (x -+ hx, y -+ hy) at
 * depth z + dz, colour ARGB sent as RGBA, UVs (lo, lo) (lo, hi) (hi, lo) (hi, hi) with
 * hi = r2-0x4870. f28-f31 are saved and restored as the original. */
void port_Gx_DrawAtProjectedPoint(CPUState* ctx) {
    u32 pts = ctx->gpr[3], n = ctx->gpr[4];
    const u32 rgba = argb_to_rgba(ctx->gpr[5]);
    const f64 dz = ctx->fpr[1], hx = ctx->fpr[2], hy = ctx->fpr[3];
    const u32 f = port_frame_enter(ctx, 0xD0);
    /* prologue as the original: f28-f31 and r25-r31 into the frame */
    for (u32 r = 31, at = AP_FRM_SAVED_FPRS_TOP; r >= 28; r--, at -= FPR_SAVE_SIZE) port_save_fpr(ctx, f + at, r);
    for (u32 r = 25; r <= 31; r++) mem_write32(ctx, f + AP_FRM_SAVED_GPRS + (r - 25) * 4, ctx->gpr[r]);   /* stmw r25 */
    /* the 4 UV pairs, kept in the frame (the quads all share them) */
    const f32 lo = g_f32(ctx, GUEST_R2 - AP_R2_LO), hi = g_f32(ctx, GUEST_R2 - AP_R2_HI);
    const f32 us[4] = { lo, lo, hi, hi }, vs[4] = { lo, hi, lo, hi };
    for (u32 i = 0; i < 4; i++) { put_f32(ctx, f + AP_FRM_US + 4 * i, us[i]); put_f32(ctx, f + AP_FRM_VS + 4 * i, vs[i]); }
    /* per point: through the current matrix; points with z above lo are skipped */
    for (; n != 0; n--, pts += VEC3_SIZE) {
        guest_call(ctx, PSO3_Nj_CalcPoint, 0, pts, f + AP_FRM_PROJECTED);
        const f64 z = (f64)f32_at(ctx, f + AP_FRM_PROJECTED + 8);
        if (z > (f64)lo) continue;
        /* the quad corners (x -+ hx, y -+ hy) at depth z + dz */
        const f64 x = (f64)f32_at(ctx, f + AP_FRM_PROJECTED), y = (f64)f32_at(ctx, f + AP_FRM_PROJECTED + 4);
        const f32 d = (f32)(z + dz);
        const f32 x0 = (f32)(x - hx), x1 = (f32)(x + hx), y0 = (f32)(y - hy), y1 = (f32)(y + hy);
        const f32 corner[4][2] = { { x0, y0 }, { x0, y1 }, { x1, y0 }, { x1, y1 } };
        for (u32 i = 0; i < 4; i++) {
            put_f32(ctx, f + AP_FRM_CORNERS + VEC3_SIZE * i, corner[i][0]);
            put_f32(ctx, f + AP_FRM_CORNERS + 4 + VEC3_SIZE * i, corner[i][1]);
            put_f32(ctx, f + AP_FRM_CORNERS + 8 + VEC3_SIZE * i, d);
        }
        /* send the 4 vertices: position, colour as RGBA, UV */
        guest_call(ctx, PSO3_GXBegin, GX_PRIM_TRIANGLESTRIP, 4, 4);
        for (u32 i = 0; i < 4; i++) {
            fifo_f(ctx, (f64)corner[i][0]); fifo_f(ctx, (f64)corner[i][1]); fifo_f(ctx, (f64)d);
            mem_write32(ctx, GX_FIFO, rgba);
            fifo_f(ctx, (f64)us[i]); fifo_f(ctx, (f64)vs[i]);
        }
        ctx->gpr[3] = GX_FIFO_BASE_REG;                                       /* left by Gx_Write2FloatsAlt4 */
    }
    /* epilogue: f28-f31 back (second lane via psq_l, then the double) */
    for (u32 r = 31, at = AP_FRM_SAVED_FPRS_TOP; r >= 28; r--, at -= FPR_SAVE_SIZE) {
        ctx->ps1[r] = (f64)f32_at(ctx, f + at + FPR_SAVE_PS1);                   /* psq_l, then lfd */
        union { u64 u; f64 d; } x = { ((u64)mem_read32(ctx, f + at) << 32) | mem_read32(ctx, f + at + 4) };
        ctx->fpr[r] = x.d;
    }
    port_frame_leave(ctx, 0xD0);
}

/* ---- the 2D screen effect's radial burst (0x802C6DF0) and its FIFO helpers ---- */

/* PSO3_Gx_Write2FloatsAlt / Gx_WriteWordB / Gx_Write3FloatsAlt (originals: 0x802C752C, 0x802C753C,
 * 0x802C7548) */
void port_Gx_Write2FloatsAlt(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); ctx->gpr[3] = 0xCC010000u; }
void port_Gx_WriteWordB(CPUState* ctx) { mem_write32(ctx, GX_FIFO, ctx->gpr[3]); ctx->gpr[4] = GX_FIFO_BASE_REG; }
void port_Gx_Write3FloatsAlt(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); fifo_f(ctx, ctx->fpr[3]); ctx->gpr[3] = 0xCC010000u; }

static f64 rb_sincos(CPUState* ctx, u32 fn, u32 angle) { guest_call(ctx, fn, angle); return ctx->fpr[1]; }
/* frame layout and constants of TEff2DScreen_DrawRadialBurst: the previous and current outer and
 * inner points (2 floats each), scratch words, the saved registers */
enum {
    RB_FRM_PREV_INNER = 8, RB_FRM_INNER = 0x10, RB_FRM_PREV_OUTER = 0x18, RB_FRM_OUTER = 0x20,
    RB_FRM_TMP_T = 0x28, RB_FRM_TMP_LEFT = 0x30,       /* 0x4330 magic-double words */
    RB_FRM_SAVED_GPRS = 0x44, RB_FRM_SAVED_FPRS_TOP = 0xD0   /* f31 at the top, f23 below */
};
/* the outer (f+0x20) and inner (f+0x10) points at `angle`: centre + radius (cos, sin) (fmadds) */
static void rb_points(CPUState* ctx, u32 f, u32 angle, f64 r_out, f64 r_in, f64 cx, f64 cy) {
    put_f32(ctx, f + RB_FRM_OUTER, (f32)fmadds_d(ctx, r_out, rb_sincos(ctx, PSO3_Nj_Cos, angle), cx));
    put_f32(ctx, f + RB_FRM_OUTER + 4, (f32)fmadds_d(ctx, r_out, rb_sincos(ctx, PSO3_Nj_Sin, angle), cy));
    put_f32(ctx, f + RB_FRM_INNER, (f32)fmadds_d(ctx, r_in, rb_sincos(ctx, PSO3_Nj_Cos, angle), cx));
    put_f32(ctx, f + RB_FRM_INNER + 4, (f32)fmadds_d(ctx, r_in, rb_sincos(ctx, PSO3_Nj_Sin, angle), cy));
}
/* one radial-burst vertex: (x d, y d, d), the colour word, UV (x / w, y / h) */
static void rb_vertex(CPUState* ctx, u32 at, f64 d, u32 rgba, f64 w, f64 h) {
    const f64 x = (f64)f32_at(ctx, at), y = (f64)f32_at(ctx, at + 4);
    fifo_f(ctx, x * d); fifo_f(ctx, y * d); fifo_f(ctx, d);
    mem_write32(ctx, GX_FIFO, rgba);
    fifo_f(ctx, x / w); fifo_f(ctx, y / h);
}

enum { RB_EFF_FRAME = 0x20, RB_EFF_END = 0x24 };           /* effect: frame counter, end frame */
enum { RB_GROW_FRAMES = 45, RB_FADE_FRAMES = 10, RB_FANS = 21, RB_ANGLE_STEP = 0xCCC };   /* 0xCCC = 65536 / 20 */
#define RB_OUTER_COLOUR     0xFFFFFF00u          /* RGBA white, alpha 0 */
#define RB_ALPHA_MASK_ARGB  0x00FFFFFFu          /* keeps the colour, alpha from fade */
#define RB_R2_ONE           0x3620               /* f32 1.0: full size */
#define RB_R2_ZERO          0x3618               /* f32 0.0: minimum size */
#define RB_R2_GROW_FRAMES   0x3600               /* f32 45.0 */
#define RB_R2_FADE_FRAMES   0x361C               /* f32 10.0 */
#define RB_R2_OUTER_RADIUS  0x35FC               /* f32 450.0 */
#define RB_R2_INNER_RADIUS  0x35F8               /* f32 390.0 */
#define RB_R2_ALPHA_SCALE   0x35F4               /* f32 4278190080.0 (0xFF000000) */
#define RB_R2_CENTRE_X      0x35F0               /* f32 320.0 */
#define RB_R2_CENTRE_Y      0x35EC               /* f32 240.0 */
#define RB_R2_DEPTH         0x35E8               /* f32 -1.0 */
#define RB_R2_SCREEN_W      0x35E4               /* f32 640.0 */
#define RB_R2_SCREEN_H      0x35E0               /* f32 480.0 */
#define RB_R2_FAN_X         0x35DC               /* f32 -320.0: the fan's fifth vertex */
#define RB_R2_FAN_Y         0x35D8               /* f32 -240.0 */
#define RB_R2_HALF          0x3604               /* f32 0.5: its UV */

/* PSO3_TEff2DScreen_DrawRadialBurst(eff) (original: 0x802C6DF0). Two sizes from the effect's
 * frame counter t (eff +0x20) and end (eff +0x24), both starting at A = r2-0x3620: the outer one
 * grows as A t / r2-0x3600 while t < 45, the inner one fades as A (end - t) / r2-0x361C in the last
 * 10 frames; nothing is drawn unless both are above r2-0x3618, and each is capped at A.
 * Radii: outer r2-0x35FC x the first, inner r2-0x35F8 x the first; the inner colour is
 * __cvt_fp2unsigned(r2-0x35F4 x the second) | 0x00FFFFFF, sent as RGBA. 20 segments (angles
 * 0, 0xCCC, ... ) around the centre (r2-0x35F0, r2-0x35EC), each a 5-vertex fan (GXBegin 0x98):
 * the new and previous outer points (colour 0xFFFFFF00), the new and previous inner points, then
 * the point (r2-0x35DC, r2-0x35D8); all at depth d = r2-0x35E8, UV = position / (r2-0x35E4,
 * r2-0x35E0) (the last (r2-0x3604, r2-0x3604)). Texture: Nj_SetTexListAndLoadTexNum3, then
 * texture 0 in the 2D blend state with the TEV swap (0, 0, 0, 3) and a red-to-alpha swap after.
 * f23-f31 are saved and restored as the original. */
void port_TEff2DScreen_DrawRadialBurst(CPUState* ctx) {
    const u32 eff = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0xE0);
    /* prologue as the original: f23-f31 and r29-r31 into the frame */
    for (u32 r = 31, at = RB_FRM_SAVED_FPRS_TOP; r >= 23; r--, at -= FPR_SAVE_SIZE) port_save_fpr(ctx, f + at, r);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + RB_FRM_SAVED_GPRS + (r - 29) * 4, ctx->gpr[r]);   /* stmw r29 */
    /* sizes: grow = A t / 45 while t < 45, fade = A (end - t) / 10 in the last 10 frames (else A) */
    const f64 A = (f64)g_f32(ctx, GUEST_R2 - RB_R2_ONE), lo = (f64)g_f32(ctx, GUEST_R2 - RB_R2_ZERO);
    f64 grow = A, fade = A;
    const s32 t = (s32)mem_read32(ctx, eff + RB_EFF_FRAME);
    if (t < RB_GROW_FRAMES)
        grow = (f64)(f32)(A * (f64)(f32)((f64)s32_single(ctx, f + RB_FRM_TMP_T, t) / (f64)g_f32(ctx, GUEST_R2 - RB_R2_GROW_FRAMES)));
    const s32 left = (s32)mem_read32(ctx, eff + RB_EFF_END) - t;
    if (left < RB_FADE_FRAMES)
        fade = (f64)(f32)(A * (f64)(f32)((f64)s32_single(ctx, f + RB_FRM_TMP_LEFT, left) / (f64)g_f32(ctx, GUEST_R2 - RB_R2_FADE_FRAMES)));
    /* nothing is drawn unless both are above the minimum */
    const int draw = !(fade < lo || fade == lo) && !(grow < lo || grow == lo);   /* fcmpo + cror: NaN draws */
    if (draw) {
        /* radii and the inner colour (alpha from fade) */
        if (fade > A) fade = A;
        if (grow > A) grow = A;
        const f64 r_out = (f64)(f32)((f64)g_f32(ctx, GUEST_R2 - RB_R2_OUTER_RADIUS) * grow);
        const f64 r_in = (f64)(f32)((f64)g_f32(ctx, GUEST_R2 - RB_R2_INNER_RADIUS) * grow);
        ctx->fpr[1] = (f64)(f32)((f64)g_f32(ctx, GUEST_R2 - RB_R2_ALPHA_SCALE) * fade);
        ctx->ps1[1] = ctx->fpr[1];
        guest_call(ctx, PSO3_cvt_fp2unsigned);
        const u32 inner = argb_to_rgba(ctx->gpr[3] | RB_ALPHA_MASK_ARGB);
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
        /* state: texture 0 in the 2D blend state with the TEV swap table (0, 0, 0, 3), vertex format 4 */
        guest_call(ctx, PSO3_Gx_SetTevSwapModeAndTable, 0, 0, 0, 3);
        guest_call(ctx, PSO3_Nj_SetTexListAndLoadTexNum3);
        guest_call(ctx, PSO3_Nj_LoadTexNum, 0, 0, 0, 0);
        guest_call(ctx, PSO3_Nj_Load2DScreenMatrix);
        guest_call(ctx, PSO3_Nj_Begin2DBlend);
        guest_call(ctx, PSO3_GXSetNumTexGens, 1);
        guest_call(ctx, PSO3_GXSetNumChans, 1);
        guest_call(ctx, PSO3_Gx_SetTexCoordGen_Thunk2, 0, 1, 4, 0x3C);
        guest_call(ctx, PSO3_GXSetTevOp, 0, 1);
        guest_call(ctx, PSO3_GXSetTevOrder, 0, 0, 0, 4);
        guest_call(ctx, PSO3_GXClearVtxDesc);
        guest_call(ctx, PSO3_GXSetVtxDesc, 9, 1);
        guest_call(ctx, PSO3_GXSetVtxDesc, 0xB, 1);
        guest_call(ctx, PSO3_GXSetVtxDesc, 0xD, 1);
        guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 9, 1, 4, 0);
        guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 0xB, 1, 5, 0);
        guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 0xD, 1, 4, 0);
        /* the centre, the depth, and the UV divisors */
        const f64 cx = (f64)g_f32(ctx, GUEST_R2 - RB_R2_CENTRE_X), cy = (f64)g_f32(ctx, GUEST_R2 - RB_R2_CENTRE_Y);
        const f64 d = (f64)g_f32(ctx, GUEST_R2 - RB_R2_DEPTH);
        const f64 w = (f64)g_f32(ctx, GUEST_R2 - RB_R2_SCREEN_W), h = (f64)g_f32(ctx, GUEST_R2 - RB_R2_SCREEN_H);
        /* the points: outer at f+0x20 (previous f+0x18), inner at f+0x10 (previous f+8); the
         * first of the 21 fans repeats angle 0 (a degenerate fan, as the original) */
        rb_points(ctx, f, 0, r_out, r_in, cx, cy);
        for (u32 i = 0, ang = 0; i < RB_FANS; i++, ang += RB_ANGLE_STEP) {
            mem_write32(ctx, f + RB_FRM_PREV_OUTER, mem_read32(ctx, f + RB_FRM_OUTER)); mem_write32(ctx, f + RB_FRM_PREV_OUTER + 4, mem_read32(ctx, f + RB_FRM_OUTER + 4));   /* Vec2_Copy */
            mem_write32(ctx, f + RB_FRM_PREV_INNER, mem_read32(ctx, f + RB_FRM_INNER)); mem_write32(ctx, f + RB_FRM_PREV_INNER + 4, mem_read32(ctx, f + RB_FRM_INNER + 4));
            rb_points(ctx, f, ang, r_out, r_in, cx, cy);
            guest_call(ctx, PSO3_GXBegin, GX_PRIM_TRIANGLESTRIP, 4, 5);
            rb_vertex(ctx, f + RB_FRM_OUTER, d, RB_OUTER_COLOUR, w, h);
            rb_vertex(ctx, f + RB_FRM_PREV_OUTER, d, RB_OUTER_COLOUR, w, h);
            rb_vertex(ctx, f + RB_FRM_INNER, d, inner, w, h);
            rb_vertex(ctx, f + RB_FRM_PREV_INNER, d, inner, w, h);
            fifo_f(ctx, (f64)g_f32(ctx, GUEST_R2 - RB_R2_FAN_X)); fifo_f(ctx, (f64)g_f32(ctx, GUEST_R2 - RB_R2_FAN_Y));
            fifo_f(ctx, d);
            mem_write32(ctx, GX_FIFO, inner);
            fifo_f(ctx, (f64)g_f32(ctx, GUEST_R2 - RB_R2_HALF)); fifo_f(ctx, (f64)g_f32(ctx, GUEST_R2 - RB_R2_HALF));
        }
        /* swap back, blend back */
        guest_call(ctx, PSO3_Gx_SetTevSwapAlphaFromRed);
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    }
    /* epilogue: f23-f31 back (second lane via psq_l, then the double) */
    for (u32 r = 31, at = RB_FRM_SAVED_FPRS_TOP; r >= 23; r--, at -= FPR_SAVE_SIZE) {
        ctx->ps1[r] = (f64)f32_at(ctx, f + at + FPR_SAVE_PS1);                   /* psq_l, then lfd */
        union { u64 u; f64 d; } x = { ((u64)mem_read32(ctx, f + at) << 32) | mem_read32(ctx, f + at + 4) };
        ctx->fpr[r] = x.d;
    }
    port_frame_leave(ctx, 0xE0);
}

/* ---- the indirect-effect editor's quads (dev tool; 0x80197E04, 0x80197FEC, 0x801982C4) ---- */

/* PSO3_GXFifo_WriteF32x2 / GXFifo_WriteU32 / GXFifo_WriteF32x3 (originals: 0x80197FBC, 0x80197FCC,
 * 0x80197FD8) */
void port_GXFifo_WriteF32x2(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); ctx->gpr[3] = 0xCC010000u; }
void port_GXFifo_WriteU32(CPUState* ctx) { mem_write32(ctx, GX_FIFO, ctx->gpr[3]); ctx->gpr[4] = GX_FIFO_BASE_REG; }
void port_GXFifo_WriteF32x3(CPUState* ctx) { fifo_f(ctx, ctx->fpr[1]); fifo_f(ctx, ctx->fpr[2]); fifo_f(ctx, ctx->fpr[3]); ctx->gpr[3] = 0xCC010000u; }

/* the editor's vertex format 4 (position 3 floats, colour, UV 2 floats) */
static void ed_format(CPUState* ctx) {
    guest_call(ctx, PSO3_GXClearVtxDesc);
    guest_call(ctx, PSO3_GXSetVtxDesc, 9, 1);
    guest_call(ctx, PSO3_GXSetVtxDesc, 0xB, 1);
    guest_call(ctx, PSO3_GXSetVtxDesc, 0xD, 1);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 9, 1, 4, 0);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 0xB, 1, 5, 0);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, 0xD, 1, 4, 0);
}
/* the 2D textured state of the two previews (texture 0 of the bound list, TevOp 3 = pass the texture) */
static void ed_preview_state(CPUState* ctx) {
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    guest_call(ctx, PSO3_Nj_Load2DScreenMatrix);
    guest_call(ctx, PSO3_Nj_Begin2DBlend);
    guest_call(ctx, PSO3_GXSetNumTexGens, 1);
    guest_call(ctx, PSO3_GXSetNumChans, 1);
    guest_call(ctx, PSO3_Gx_SetTexCoordGen_Thunk5, 0, 1, 4, 0x3C);
    guest_call(ctx, PSO3_GXSetTevOp, 0, 3);
    guest_call(ctx, PSO3_GXSetTevOrder, 0, 0, 0, 4);
    ed_format(ctx);
}
/* a quad (GXBegin 0x80, format 4) with corners (x0, y0) (x1, y0) (x1, y1) (x0, y1) at depth
 * r2-0x533C, colour 0x000000FF, UVs (a, a) (b, a) (b, b) (a, b) (a = r2-0x5348, b = r2-0x5334);
 * the corners are r2 offsets */
static void ed_quad(CPUState* ctx, u32 x0, u32 y0, u32 x1, u32 y1) {
    const u32 xs[4] = { x0, x1, x1, x0 }, ys[4] = { y0, y0, y1, y1 };
    const f64 a = (f64)g_f32(ctx, GUEST_R2 - 0x5348), b = (f64)g_f32(ctx, GUEST_R2 - 0x5334);
    const f64 us[4] = { a, b, b, a }, vs[4] = { a, a, b, b };
    guest_call(ctx, PSO3_GXBegin, 0x80, 4, 4);
    for (u32 i = 0; i < 4; i++) {
        fifo_f(ctx, (f64)g_f32(ctx, GUEST_R2 - xs[i]));
        fifo_f(ctx, (f64)g_f32(ctx, GUEST_R2 - ys[i]));
        fifo_f(ctx, (f64)g_f32(ctx, GUEST_R2 - 0x533C));
        mem_write32(ctx, GX_FIFO, 0xFFu);
        fifo_f(ctx, us[i]); fifo_f(ctx, vs[i]);
    }
    ctx->gpr[3] = 0xCC010000u;                                           /* left by GXFifo_WriteF32x2 */
}

/* frame layout of TEffIndirectEditor_DrawIndirectQuad */
enum { IQ_FRM_SAVED_R31 = 0xC };

/* PSO3_TEffIndirectEditor_DrawIndirectQuad(editor) (original: 0x80197E04): one stage with the
 * editor's indirect warp (Gx_SetupIndirectWarpStages), register colour, texture 1 of
 * EFF_INDIRECT_TEXLIST (Nj_LoadTexNum(0, 1, 1, 0)), TevOp 3; the quad r2-0x5344 .. -0x5338 x
 * r2-0x5340 .. -0x5330; then the direct / indirect stages restored (the thunk at 0x801981D8). */
void port_TEffIndirectEditor_DrawIndirectQuad(CPUState* ctx) {
    const u32 ed = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + IQ_FRM_SAVED_R31, ctx->gpr[31]);
    /* one TEV stage with the editor's indirect warp, register colour, texture 1 of the list, TevOp 3 */
    guest_call(ctx, PSO3_GXSetNumTevStages, 1);
    guest_call(ctx, PSO3_Gx_SetupIndirectWarpStages, ed);
    guest_call(ctx, PSO3_GXSetChanCtrl, 4, 0, 0, 0, 0, 0, 2);
    guest_call(ctx, PSO3_Nj_SetTexList, EFF_INDIRECT_TEXLIST);
    guest_call(ctx, PSO3_Nj_LoadTexNum, 0, 1, 1, 0);
    guest_call(ctx, PSO3_GXSetTevOrder, 0, 0, 0, 4);
    guest_call(ctx, PSO3_GXSetTevOp, 0, 3);
    /* vertex format 4, then the quad x -400 .. -600, y -300 .. -500 */
    ed_format(ctx);
    ed_quad(ctx, ED_R2_N400, ED_R2_N300, ED_R2_N600, ED_R2_N500);
    /* restore the direct / indirect stages */
    guest_call(ctx, PSO3_Gx_SetTevDirectAndIndStages_Thunk, ed);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TEffIndirectEditor_DrawTexturePreview() (original: 0x80197FEC): texture 0 of
 * EFF_INDIRECT_TEXLIST in the 2D state, the quad r2-0x5338 .. -0x532C (both axes) */
void port_TEffIndirectEditor_DrawTexturePreview(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    /* bind texture 0 of the editor list, then the 2D preview state (the original binds it again after it) */
    guest_call(ctx, PSO3_Nj_SetTexList, EFF_INDIRECT_TEXLIST);
    guest_call(ctx, PSO3_Nj_LoadTexNum, 0, 0, 0, 0);
    ed_preview_state(ctx);
    guest_call(ctx, PSO3_Nj_SetTexList, EFF_INDIRECT_TEXLIST);
    guest_call(ctx, PSO3_Nj_LoadTexNum, 0, 0, 0, 0);
    /* the quad x and y -600 .. -800 */
    ed_quad(ctx, ED_R2_N600, ED_R2_N600, ED_R2_N800, ED_R2_N800);
    /* blend back */
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    port_frame_leave(ctx, 0x10);
}

enum { ED_CAPTURE_LIST = 0x38 };    /* editor +0x38: the capture texture list */

/* PSO3_TEffIndirectEditor_DrawCapturePreview(editor) (original: 0x801982C4): texture 0 of the
 * editor's capture list (editor +0x38, Nj_SetTexListAndLoadTexNum(list, 0, 0)) in the 2D state,
 * the quad r2-0x5324 .. -0x5344 x r2-0x5338 .. -0x532C */
void port_TEffIndirectEditor_DrawCapturePreview(CPUState* ctx) {
    const u32 ed = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    (void)f;
    /* the editor's capture texture list, texture 0 */
    guest_call(ctx, PSO3_Nj_SetTexListAndLoadTexNum, mem_read32(ctx, ed + ED_CAPTURE_LIST), 0, 0);
    ed_preview_state(ctx);
    /* the quad x -200 .. -400, y -600 .. -800 */
    ed_quad(ctx, ED_R2_N200, ED_R2_N600, ED_R2_N400, ED_R2_N800);
    /* blend back */
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    port_frame_leave(ctx, 0x10);
}

/* ---- the boot-time render state (0x8000E680, called once by GameInit) ---- */

/* PSO3_Gx_Write2Halfs(a, b) (original: 0x8000E7E0): two u16 FIFO writes */
void port_Gx_Write2Halfs(CPUState* ctx) {
    mem_write16(ctx, GX_FIFO, (u16)ctx->gpr[3]);
    mem_write16(ctx, GX_FIFO, (u16)ctx->gpr[4]);
    ctx->gpr[5] = 0xCC010000u;
}

/* frame layout and constants of GX_RenderStateInit */
enum { RS_FRM_MATCOLOUR = 8, RS_FRM_COLOUR = 0xC, RS_FRM_IDENTITY = 0x10, RS_FRM_PROJECTION = 0x40 };
enum { RS_SCREEN_W = 0x280, RS_SCREEN_H = 0x1E0 };      /* 640 x 480 */
#define RS_R2_ZERO   0x7FF4                              /* f32 0.0: top, left, near */
#define RS_R2_BOTTOM 0x7FF0                              /* f32 480.0 */
#define RS_R2_RIGHT  0x7FEC                              /* f32 640.0 */
#define RS_R2_FAR    0x7FE8                              /* f32 100.0 */

/* PSO3_GX_RenderStateInit() (original: 0x8000E680): an orthographic projection (MTXOrtho(t, b, l,
 * r, n, f) = (r2-0x7FF4, -0x7FF0, t, -0x7FEC, t, -0x7FE8)), position matrix 0 = identity,
 * material colour 0 (black, alpha 0), one stage (modulate) with no texture, one channel, Z test
 * LEQUAL with update off, no blending; then a 640 x 480 quad (GXBegin 0x98, format 4 = s16
 * position 2D) - the first draw after boot. */
void port_GX_RenderStateInit(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x80);
    /* orthographic projection (t, b, l, r, n, f) = (0, 480, 0, 640, 0, 100) */
    const f64 t = (f64)g_f32(ctx, GUEST_R2 - RS_R2_ZERO);
    ctx->fpr[1] = t; ctx->fpr[2] = (f64)g_f32(ctx, GUEST_R2 - RS_R2_BOTTOM); ctx->fpr[3] = t;
    ctx->fpr[4] = (f64)g_f32(ctx, GUEST_R2 - RS_R2_RIGHT); ctx->fpr[5] = t; ctx->fpr[6] = (f64)g_f32(ctx, GUEST_R2 - RS_R2_FAR);
    guest_call(ctx, PSO3_MTXOrtho, f + RS_FRM_PROJECTION);
    guest_call(ctx, PSO3_GXSetProjection, f + RS_FRM_PROJECTION, 1);
    /* position matrix 0 = identity, current */
    guest_call(ctx, PSO3_MTXIdentity, f + RS_FRM_IDENTITY);
    guest_call(ctx, PSO3_GXLoadPosMtxImm, f + RS_FRM_IDENTITY, 0);
    guest_call(ctx, PSO3_GXSetCurrentMtx, 0);
    /* material colour 0 (black, alpha 0) */
    mem_write32(ctx, f + RS_FRM_COLOUR, 0);
    mem_write32(ctx, f + RS_FRM_MATCOLOUR, 0);
    guest_call(ctx, PSO3_GXSetChanMatColor, 4, f + RS_FRM_MATCOLOUR);
    /* one TEV stage (modulate) without a texture, one channel, Z test LEQUAL no update, no blending */
    guest_call(ctx, PSO3_GXSetNumTevStages, 1);
    guest_call(ctx, PSO3_GXSetTevOp, 0, 0);
    guest_call(ctx, PSO3_GXSetTevOrder, 0, 0xFF, 0xFF, 4);
    guest_call(ctx, PSO3_GXSetNumChans, 1);
    guest_call(ctx, PSO3_GXSetChanCtrl, 4, 0, 0, 0, 0, 2, 2);
    guest_call(ctx, PSO3_GXSetZMode, 1, 7, 0);
    guest_call(ctx, PSO3_GXSetBlendMode, GX_BM_BLEND, GX_BL_ONE, GX_BL_ZERO, 0);
    /* vertex format 4: s16 2D position only; a 640 x 480 quad (the first draw after boot) */
    guest_call(ctx, PSO3_GXClearVtxDesc);
    guest_call(ctx, PSO3_GXSetVtxDesc, GX_VA_POS, 1);
    guest_call(ctx, PSO3_GXSetVtxAttrFmt, 4, GX_VA_POS, 0, 3, 0);
    guest_call(ctx, PSO3_GXBegin, GX_PRIM_TRIANGLESTRIP, 4, 4);
    const u16 q[4][2] = { { 0, 0 }, { RS_SCREEN_W, 0 }, { 0, RS_SCREEN_H }, { RS_SCREEN_W, RS_SCREEN_H } };
    for (u32 i = 0; i < 4; i++) { mem_write16(ctx, GX_FIFO, q[i][0]); mem_write16(ctx, GX_FIFO, q[i][1]); }
    ctx->gpr[5] = GX_FIFO_BASE_REG;                                           /* left by Gx_Write2Halfs */
    port_frame_leave(ctx, 0x80);
}
