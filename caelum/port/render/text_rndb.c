/* text_rndb.c - render: 21 port(s), split out of hand_rndb.c, hand_rndc.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

static const u32 K_R13 = 0x80581F20u;

  /* f64: radians -> Ninja angle units */
static const u32 K_MagicU  = G_MAGIC_U;

       /* f64 0x4330000000000000 (unsigned int -> double) */
static const u32 K_MagicS  = G_MAGIC_S;

       /* f64 0x4330000080000000 (signed int -> double) */
static const u32 K_MagicU2 = G_MAGIC_U2;

static const u32 K_MagicU3 = G_MAGIC_U3;

static const u32 K_MagicU4 = G_MAGIC_U4;

static const u32 K_MagicU5 = G_MAGIC_U5;

static const u32 K_MagicU6 = G_MAGIC_U6;

static const u32 K_MagicS6 = G_MAGIC_S6;

static const u32 K_MagicU7 = G_MAGIC_U7;

static const u32 K_OperatorNew     = PSO3_OperatorNew_800A5494;

static const u32 K_OperatorDelete  = PSO3_OperatorDelete_800A546C;

static const u32 K_Nj_SetBlendSrcAlpha = PSO3_Nj_SetBlendSrcAlpha_8009F584;

static const u32 K_Nj_Begin2D  = PSO3_Nj_Begin2D_8038D610;

static const u32 K_Nj_End2D    = PSO3_Nj_End2D_8038D650;

static const u32 K_Nj_SetSpriteTexAndColor = PSO3_Nj_SetSpriteTexAndColor_8038D904;

static const u32 K_Nj_DrawSpriteQuad = PSO3_Nj_DrawSpriteQuad_8038D670;

        /* (quad, f1 scale) */
static const u32 K_Stub_Nop_FH = PSO3_Stub_Nop_FH;

              /* blr */
static const u32 K_FontSmall_BuildGlyphQuad = PSO3_FontSmall_BuildGlyphQuad;

 /* (code, quad) */
static const u32 K_Table_GetScaledInt = PSO3_Table_GetScaledInt;

       /* (code) -> glyph advance */
static const u32 K_cvt_fp2unsigned = SDK___cvt_fp2unsigned;

static const u32 K_TNECFont_ParseEscapeCodes = PSO3_TNECFontEORFunction_ParseEscapeCodes_800A2068;

 /* (str, flag*, 0, glyph out*) */
static const u32 K_SJIS_ToGlyphIndex = PSO3_SJIS_ToGlyphIndex_800A2700;

static const u32 K_Text_GetCharWidthClass = PSO3_Text_GetCharWidthClass_800A2678;

static const u32 K_Font_DrawString = PSO3_Font_DrawString_800A2C18;

static const u32 K_Sprite_ClipToWindowRect = PSO3_Sprite_ClipToWindowRect_80158960;

static const u32 K_Window_ScaleRect = PSO3_Window_ScaleRect_801585A0;

static const u32 K_Str_Len256 = PSO3_Str_Len256;

static const u32 K_strncpy = SDK_strncpy;

static const u32 K_Gfx_DrawColoredStrip2D = PSO3_Gfx_DrawColoredStrip2D_800FC024;

   /* (desc, 4, 6, f1) */
static const u32 K_Font_SetGlyphQuadWidth = PSO3_Font_SetGlyphQuadWidth_800A2324;

static const u32 K_Font_SetupGlyphSprite = PSO3_Font_SetupGlyphSprite_800A2AF8;

static const u32 K_Float_Clamp = PSO3_Float_Clamp;

static const u32 K_UI_SetPending4F98 = PSO3_UI_SetPending4F98_801599CC;

static const u32 K_Font_DrawText = PSO3_Font_DrawText_8015961C;

static const u32 K_Vec2_Copy            = PSO3_Vec2_Copy_8002AE98;

static const u32 K_strlen               = SDK_strlen;

/* ===================================================================================== */
/* fonts                                                                                  */
/* ===================================================================================== */
static const u32 K_Font_MeasureWidth = PSO3_Font_MeasureWidth_800A239C;

/* ---- constants of this file ---- */
#define MAGIC_HI_WORD     0x43300000u   /* high word of the int -> double magic (lfd + fsubs) pair */
#define SIGN_FLIP_BIT     0x80000000u   /* xor turns an s32 into the biased value of the S magic double */
#define TXT_COLOR_TABLE   G_TXT_COLOR_TABLE   /* u32[]: text colour words (entry 1 = first block, 2 = others) */
#define TXT_MAGIC_S_BIAS  G_TXT_MAGIC_S_BIAS   /* f64 0x4330000080000000 (signed int -> double bias) */

/* constant pool offsets (r2 - x), values read with tools/port_peek.py */
#define TXT_TOC_SMALL_WIDTH_INIT    (-0x75B8)  /* f32 0.0: widest line starts at 0 */
#define TXT_TOC_SMALL_SPACE_WIDTH   (-0x75B4)  /* f32 5.0: width of a space in the small font */
#define TXT_TOC_GLYPH_UV_SCALE      (-0x75BC)  /* f32 1/256: texel -> uv */
#define TXT_TOC_GLYPH_V_BIAS        (-0x75C0)  /* f32 109.0 */
#define TXT_TOC_GLYPH_ROW_HEIGHT    (-0x75B0)  /* f32 13.0: glyph cell height in the sheet */
#define TXT_TOC_WIDTH_INIT          (-0x6DD8)  /* f32 0.0: widest line starts at 0 */
#define TXT_TOC_DEFAULT_SCALE       (-0x6DCC)  /* f32 0.5: default text scale */
#define TXT_TOC_CLIP_SPACE_ADVANCE  (-0x6080)  /* f32 5.0: a space advances the pen by this */
#define TXT_TOC_CLIP_MIN_WIDTH      (-0x607C)  /* f32 0.0: no width left -> drop the rest */
#define TXT_TOC_DIGIT_ADVANCE       (-0x5E58)  /* f32 10.0: per-digit advance (approximation) */
#define TXT_TOC_DIGIT_HEIGHT_FIXED  (-0x5E54)  /* f32 13.0: line height, fixed-width mode */
#define TXT_TOC_DIGIT_HEIGHT_SJIS   (-0x5E50)  /* f32 18.0: line height, SJIS mode */
#define TXT_TOC_DIGIT_START         (-0x5E4C)  /* f32 0.0: start of the digit width sum */
#define TXT_TOC_MEASURED_BASE       (-0x5D7C)  /* f32 208.5 */
#define TXT_TOC_MEASURED_PER_PX     (-0x5D78)  /* f32 0.5 */
#define TXT_TOC_LINE_STEP           (-0x5D40)  /* f32 20.0: line height when the pen wraps */
#define TXT_TOC_STRIP_SCALE_BASE    (-0x5D30)  /* f32 0.0598 (+ window scale = strip f1) */
#define TXT_TOC_SPRITE_SCALE_BASE   (-0x5D28)  /* f32 0.0897 (+ window scale = divisor) */
#define TXT_TOC_SPRITE_SCALE_NUM    (-0x5D2C)  /* f32 -1.0 */
#define TXT_TOC_PENDING_X_BIAS      (-0x5830)  /* f32 160.0 */
#define TXT_TOC_PENDING_HALF        (-0x5808)  /* f32 0.5 */
#define TXT_TOC_PENDING_Y_BIAS      (-0x5804)  /* f32 4.0 */
#define TXT_TOC_PENDING_SCALE_BASE  (-0x5800)  /* f32 0.0598 */
#define TXT_TOC_PENDING_SCALE_NUM   (-0x582C)  /* f32 -1.0 */
#define TXT_TOC_PENDING_F2          (-0x57FC)  /* f32 100000.0: f2 of UI_SetPending4F98 */
#define TXT_TOC_PENDING_TEXT_F2     (-0x580C)  /* f32 0.0: f2 of Font_DrawText */
#define TXT_POOL_END_X_BIAS         0x5110     /* f32 180.0: level text right edge offset */
#define TXT_POOL_END_Y_BIAS         0x510C     /* f32 20.0: level text y offset */
#define TXT_POOL_CHANNEL_SCALE      0x4204     /* f32 255.0: 0..1 channel -> byte */
#define TXT_POOL_STRING_F1          0x4210     /* f32 0.0 */

/* small-data offsets (r13 + x) */
#define TXT_R13_SJIS_MODE        (-0x5A04)  /* u32: 0 = two-byte (Shift-JIS) characters are on */
#define TXT_R13_SMALL_CELL_TABLE (-0x5BC0)  /* -> small-font cell table, {f32 w, f32 h} per glyph from 0x20 */
#define TXT_R13_ESCAPE_OUT       (-0x5080)  /* -> output cursor of the escape-stripped copy */
#define TXT_R13_USE_METRICS      (-0x4F88)  /* u32: non-zero = glyph quads from ComputeGlyphMetrics */
#define TXT_R13_CLIP_TO_RECT     (-0x4F8C)  /* u32: non-zero = clip each quad to the window rect */
#define TXT_R13_QUAD_SCALE       (-0x4F94)  /* f32: scale of the drawn quads */
#define TXT_R13_WINDOW_RECT      (-0x4F98)  /* -> window rect for ClipToWindowRect / ScaleRect */

/* stack slots (sp + x) */
enum {
    STK_QUAD            = 0x08,   /* glyph quad / rect under construction (x, y at +0, +4) */
    STK_STRIP_DESC      = 0x18,   /* colour-strip descriptor: +0 verts, +4 colours, +8 0, +0xC count 4 */
    STK_STRIP_COLORS    = 0x1C,   /* -> the 4 colour words at sp+8 (Layout / Alt) */
    STK_STRIP_VERTS     = 0x28,   /* 4 x (x, y) strip vertices */
    STK_GLYPH_RECT      = 0x48,   /* glyph rect (x1, y1, x2, y2) for the strip */
    STK_LAYOUT_MAGIC_HI = 0x68,   /* int -> double magic pair: high word */
    STK_LAYOUT_MAGIC_LO = 0x6C,   /* ... low word (the integer) */
    STK_SJIS_FLAG       = 0x0C    /* u32 local: two-byte characters on (Font_MeasureWidth) */
};

/* layout of the measured-string object (BuildMeasuredString / MeasureWidth_Thunk) */
enum {
    MSTR_TEXT       = 0x00,   /* const char* (MeasureWidth_Thunk) */
    WENTRY_FLAGS      = 0x02,   /* u16 flags */
    WENTRY_SCALE = 0x0C,  /* f32 */
    MSTR_WIDTH      = 0x10,   /* f32 measured width (MeasureWidth_Thunk) */
    WENTRY_DATA      = 0x1C,   /* u32 */
    MSTR_COPY       = 0x20    /* heap copy of the string */
};

/* Phase 3 round 2 names */
#define TXT_MAX_WIDTH   0x82   /* longest string (in width units) MeasureTextWidth keeps */

/* the 4-float rect / glyph rect (x1, y1, x2, y2) */
enum { GRECT_Y1 = 0x04, GRECT_X2 = 0x08, GRECT_Y2 = 0x0C };
/* the 2D glyph quad (STK_QUAD): x, y at +0, +4, then x1, y1 and the uv rect */
enum { QUAD_X1 = 0x08, QUAD_Y1 = 0x0C, QUAD_U0 = 0x10, QUAD_V0 = 0x14, QUAD_U1 = 0x18, QUAD_V1 = 0x1C };
/* colour-strip vertices at STK_STRIP_VERTS: (x, y) per vertex */
enum { SVERT_V0_Y = 0x04, SVERT_V1_X = 0x08, SVERT_V1_Y = 0x0C, SVERT_V2_X = 0x10, SVERT_V2_Y = 0x14,
       SVERT_V3_X = 0x18, SVERT_V3_Y = 0x1C };
/* strip descriptor words and the 4 colour words at sp+8 */
enum { STK_STRIP_ZERO = 0x20, STK_STRIP_COUNT = 0x24,
       STK_COLOR0 = 0x08, STK_COLOR1 = 0x0C, STK_COLOR2 = 0x10, STK_COLOR3 = 0x14 };
/* int -> double magic pairs (high word = MAGIC_HI_WORD, low word = the integer) */
enum { STK_MAGIC_B_HI = 0x08, STK_MAGIC_B_LO = 0x0C, STK_MAGIC_A_HI = 0x10, STK_MAGIC_A_LO = 0x14,
       STK_MAGIC_C_HI = 0x18, STK_MAGIC_C_LO = 0x1C, STK_MAGIC_D_HI = 0x28, STK_MAGIC_D_LO = 0x2C,
       STK_MAGIC_E_HI = 0x30, STK_MAGIC_E_LO = 0x34 };
/* window rect (the object ClipToWindowRect / ScaleRect take) */
enum { RECT_POS_X = 0x10, RECT_WIDTH = 0x18, RECT_SCALE = 0x38 };
/* text object (TMessageText family): text blocks, and the wrapped-line table (MSG_LINES, as elsewhere) */
enum { TEXTOBJ_BLOCKS = 0xA0, MSG_LINES = 0xA4 };
/* the string buffer MeasureTextWidth cuts */
enum { TXTBUF_STR = 0x44 };
/* number text object (digit width): the number and its measured advance / line height */
enum { NUMTXT_ADVANCE = 0x14, NUMTXT_HEIGHT = 0x18, NUMTXT_VALUE = 0x24 };
/* layout object (MeasureAndDrawText): per-slot text, value, vec2, end position and flags */
enum { LAY_TEXT_BASE = 0x20, LAY_TEXT_STRIDE = 0xFF, LAY_TEXT_MAX = 0xFE, LAY_VALUES = 0x41C, LAY_FLAG_A = 0x42C,
       LAY_FLAG_B = 0x43C, LAY_VEC2 = 0x44C, LAY_VEC2_Y = 0x450, LAY_END_X = 0x46C, LAY_END_Y = 0x470 };
/* the entry record MeasureAndDrawText reads: slot at +0 */
enum { ENTRY_TEXT = 0x04, ENTRY_VALUE = 0x08, ENTRY_VEC2 = 0x0C };
/* modulated-string style: scale and four channel floats */
enum { STYLE_SCALE = 0x0C, STYLE_CH0 = 0x14, STYLE_CH1 = 0x18, STYLE_CH2 = 0x1C, STYLE_CH3 = 0x20 };

static u32 SD(s32 off) { return K_R13 + (u32)off; }

                 /* the small-data address r13 + off */
static u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }

static u32 read_u16(CPUState* c, u32 a) { return mem_read16(c, a); }

static u32 read_u8(CPUState* c, u32 a) { return mem_read8(c, a); }

static void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

static void write_u16(CPUState* c, u32 a, u32 v) { mem_write16(c, a, (u16)v); }

static void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }

static f32 bits_f32(u32 b) { union { u32 u; f32 f; } x = { b }; return x.f; }

static u32 f32_bits(f32 f) { union { f32 f; u32 u; } x = { f }; return x.u; }

static f32 getf(CPUState* c, u32 a) { return bits_f32(mem_read32(c, a)); }

           /* lfs */
static void putf(CPUState* c, u32 a, f32 v) { mem_write32(c, a, f32_bits(v)); }

       /* stfs */
static f32 read_toc_f32(CPUState* c, s32 off) { return bits_f32(mem_read32(c, GUEST_R2 + (u32)off)); }

static f64 g_f64(CPUState* c, u32 a) {                                                /* lfd */
    union { u64 u; f64 d; } x = { ((u64)mem_read32(c, a) << 32) | mem_read32(c, a + 4) };
    return x.d;
}

/* a float argument / result register: the value in both lanes */
static void fset(CPUState* c, int n, f64 v) { c->fpr[n] = v; c->ps1[n] = v; }

/* single precision arithmetic, rounded once like the recompiled instructions */
static f32 fadds(f32 a, f32 b) { return (f32)((f64)a + (f64)b); }

static f32 fsubs(f32 a, f32 b) { return (f32)((f64)a - (f64)b); }

static f32 fmuls(f32 a, f32 b) { return (f32)((f64)a * (f64)b); }

static f32 fdivs(f32 a, f32 b) { return (f32)((f64)a / (f64)b); }

/* fmadds: a * c + b (the recompiler's fused form) */
static f32 fmadds_s(CPUState* c, f32 a, f32 cc, f32 b) {
    f64 r = 0;
    if (!ppc_fma(c, (f64)a, (f64)cc, (f64)b, true, false, false, &r)) r = (f64)(f32)((f64)a * (f64)cc + (f64)b);
    return (f32)r;
}

/* fnmsubs: -(a * c - b) = b - a * c */
static f32 fnmsubs_s(CPUState* c, f32 a, f32 cc, f32 b) {
    f64 r = 0;
    if (!ppc_fma(c, (f64)a, (f64)cc, (f64)b, true, true, true, &r)) r = (f64)(f32)((f64)b - (f64)a * (f64)cc);
    return (f32)r;
}

/* the int -> single trick: the double 0x43300000_hi:lo minus the magic double at `magic` (lfd + fsubs) */
static f32 magic_f(CPUState* c, u32 hi, u32 lo, u32 magic) {
    union { u64 u; f64 d; } x = { ((u64)hi << 32) | lo };
    return (f32)(x.d - g_f64(c, magic));
}

/* the shared glyph loop of LayoutGlyphAdvances / DrawGlyphSprite: fetch one (possibly two-byte)
 * character at *p (advancing p and the remaining count r30) - lead bytes of class 0x80 / 0xE0 take
 * the next byte; the value is sign-extended single byte or lead<<8 | trail */
static u32 sjis_fetch(CPUState* ctx, u32* p, u32* left) {
    u32 c = (u32)(s32)(s8)read_u8(ctx, *p);
    (*p)++;
    const u32 k = c & 0xE0;
    if (k == 0x80 || k == 0xE0) {
        const u32 t = (u32)(s32)(s8)read_u8(ctx, *p);
        c = (c << 8) & 0xFF00u;
        (*left)--;
        (*p)++;
        c = (c & ~0xFFu) | (t & 0xFFu);
        c &= 0xFFFFu;
    }
    return c;
}

/* the colour-strip quad the layout functions draw: vertices at sp+0x28 from the glyph rect at sp+0x48,
 * the 4 identical colour words at sp+8..+0x14 (set by the callers), then DrawColoredStrip2D(desc, 4,
 * 6, f1 = f30) */
static void draw_glyph_strip(CPUState* ctx, u32 sp, u32 rect, f32 f30, u32 colorval) {
    const u32 d = read_u32(ctx, sp + STK_STRIP_COLORS);
    write_u32(ctx, d, colorval);
    write_u32(ctx, read_u32(ctx, sp + STK_STRIP_COLORS) + 4, read_u32(ctx, read_u32(ctx, sp + STK_STRIP_COLORS)));
    write_u32(ctx, read_u32(ctx, sp + STK_STRIP_COLORS) + 8, read_u32(ctx, read_u32(ctx, sp + STK_STRIP_COLORS)));
    write_u32(ctx, read_u32(ctx, sp + STK_STRIP_COLORS) + 0xC, read_u32(ctx, read_u32(ctx, sp + STK_STRIP_COLORS)));
    const f32 f4 = getf(ctx, rect), f3 = getf(ctx, rect + GRECT_Y1), f2 = getf(ctx, rect + GRECT_X2), f0 = getf(ctx, rect + GRECT_Y2);
    putf(ctx, sp + STK_STRIP_VERTS, f4);
    putf(ctx, sp + STK_STRIP_VERTS + SVERT_V0_Y, f3);
    putf(ctx, sp + STK_STRIP_VERTS + SVERT_V1_X, f2);
    putf(ctx, sp + STK_STRIP_VERTS + SVERT_V1_Y, f3);
    putf(ctx, sp + STK_STRIP_VERTS + SVERT_V2_X, f2);
    putf(ctx, sp + STK_STRIP_VERTS + SVERT_V2_Y, f0);
    putf(ctx, sp + STK_STRIP_VERTS + SVERT_V3_X, f4);
    putf(ctx, sp + STK_STRIP_VERTS + SVERT_V3_Y, f0);
    fset(ctx, 1, f30);
    guest_call(ctx, K_Gfx_DrawColoredStrip2D, sp + STK_STRIP_DESC, 4, 6);
}

/* ---- memory / float helpers ---- */
static u32 rd(CPUState* c, u32 a) { return mem_read32(c, a); }

static void wr(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

static f64 lfs(CPUState* c, u32 a) { union { u32 u; f32 f; } x; x.u = mem_read32(c, a); return (f64)x.f; }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; mem_write32(c, a, x.u); }

static f64 lfd(CPUState* c, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)mem_read32(c, a) << 32) | mem_read32(c, a + 4);
    return x.d;
}

static void setf(CPUState* c, int n, f64 v) { c->fpr[n] = v; c->ps1[n] = v; }

static f64 round_to_single(f64 v) { return (f64)(f32)v; }

                    /* round to single */
/* the double a 0x43300000:lo word pair reads back as (lfd) */
static f64 magic(u32 hi, u32 lo) { union { u64 u; f64 d; } x; x.u = ((u64)hi << 32) | lo; return x.d; }

/* fctiwz + stfd to `at`: both words of the converted double are stored (high word as the CPU makes
 * it); returns the low word (the integer) */
static u32 fctiwz_st(CPUState* c, u32 at, f64 v) {
    u64 r = 0;
    ppc_fctiw(c, v, true, &r);
    wr(c, at, (u32)(r >> 32));
    wr(c, at + 4, (u32)r);
    return (u32)r;
}

/* PSO3_FontSmall_DrawString(tex, str, f1 x, f2 y, f3 scale) (original: 0x800523B4, 64 ins)
 * Draws a NUL-terminated byte string with the small font: blend = src alpha, 2D mode on, sprite
 * texture/colour from `tex`; per character a glyph quad is built at (x, y) and drawn with `scale`;
 * x advances by the glyph's scaled width. Draws (GX). Loops until the NUL. */
void port_FontSmall_DrawString(CPUState* ctx) {
    const u32 tex = ctx->gpr[3];
    u32 str = ctx->gpr[4];
    f32 x = (f32)ctx->fpr[1];
    const f32 y = (f32)ctx->fpr[2], scale = (f32)ctx->fpr[3];
    const u32 sp = port_frame_enter(ctx, 0x80);
    /* set up: src-alpha blend, 2D mode, sprite texture + colour */
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    guest_call(ctx, K_Nj_Begin2D, 1);
    guest_call(ctx, PSO3_Nj_SetTexListViaThunk2);
    guest_call(ctx, K_Nj_SetSpriteTexAndColor, 0, tex);
    while ((s8)read_u8(ctx, str) != 0) {
        /* per character: build the glyph quad at (x, y), draw it, advance x by the glyph width */
        const u32 ch = read_u8(ctx, str);
        str++;
        putf(ctx, sp + STK_QUAD, x);
        putf(ctx, sp + STK_QUAD + 4, y);
        const u32 c = guest_call(ctx, K_Stub_Nop_FH, ch);
        guest_call(ctx, K_FontSmall_BuildGlyphQuad, c, sp + STK_QUAD);
        fset(ctx, 1, scale);
        guest_call(ctx, K_Nj_DrawSpriteQuad, sp + STK_QUAD);
        const u32 adv = guest_call(ctx, K_Table_GetScaledInt, c) & 0xFF;
        write_u32(ctx, sp + STK_MAGIC_D_HI, MAGIC_HI_WORD);
        write_u32(ctx, sp + STK_MAGIC_D_LO, adv);
        x = fadds(x, magic_f(ctx, MAGIC_HI_WORD, adv, K_MagicU));
    }
    /* leave 2D mode */
    guest_call(ctx, K_Nj_End2D);
    port_frame_leave(ctx, 0x80);
}

/* PSO3_FontSmall_MeasureTextWidth(str) (original: 0x800524D4, 74 ins): width in pixels of the
 * (multi-line) string: sum of scaled glyph widths; a space adds the constant r2-0x75B4 (the sum is
 * re-quantised through float); a newline closes the line (running maximum of line widths). Returns
 * the widest line as an unsigned int (0 for a null pointer). */
void port_FontSmall_MeasureTextWidth(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    if (p == 0) { ctx->gpr[3] = 0; return; }
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* best = widest finished line so far, cur = width of the current line */
    f32 best = read_toc_f32(ctx, TXT_TOC_SMALL_WIDTH_INIT);
    u32 cur = 0;
    while ((s8)read_u8(ctx, p) != 0) {
        const u32 ch = read_u8(ctx, p);
        p++;
        /* newline: the line is finished, keep the maximum */
        if (ch == 0xA) {
            write_u32(ctx, sp + STK_MAGIC_B_LO, cur);
            write_u32(ctx, sp + STK_MAGIC_B_HI, MAGIC_HI_WORD);
            const f32 w = magic_f(ctx, MAGIC_HI_WORD, cur, K_MagicU);
            if (!(best >= w)) {
                write_u32(ctx, sp + STK_MAGIC_A_LO, cur);
                write_u32(ctx, sp + STK_MAGIC_A_HI, MAGIC_HI_WORD);
                best = magic_f(ctx, MAGIC_HI_WORD, cur, K_MagicU);
            }
            cur = 0;
        /* space: adds the constant width, re-quantised through float */
        } else if (ch == 0x20) {
            write_u32(ctx, sp + STK_MAGIC_A_LO, cur);
            write_u32(ctx, sp + STK_MAGIC_A_HI, MAGIC_HI_WORD);
            const f32 w = fadds(magic_f(ctx, MAGIC_HI_WORD, cur, K_MagicU), read_toc_f32(ctx, TXT_TOC_SMALL_SPACE_WIDTH));
            fset(ctx, 1, w);
            cur = guest_call(ctx, K_cvt_fp2unsigned);
        } else {
            cur += guest_call(ctx, K_Table_GetScaledInt, ch) & 0xFF;
        }
    }
    /* the last line counts too; the result is the widest line */
    write_u32(ctx, sp + STK_MAGIC_A_LO, cur);
    write_u32(ctx, sp + STK_MAGIC_A_HI, MAGIC_HI_WORD);
    const f32 w = magic_f(ctx, MAGIC_HI_WORD, cur, K_MagicU);
    if (!(best >= w)) {
        write_u32(ctx, sp + STK_MAGIC_B_LO, cur);
        write_u32(ctx, sp + STK_MAGIC_B_HI, MAGIC_HI_WORD);
        best = magic_f(ctx, MAGIC_HI_WORD, cur, K_MagicU);
    }
    fset(ctx, 1, best);
    ctx->gpr[3] = guest_call(ctx, K_cvt_fp2unsigned);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_FontSmall_MeasureTextWidth_Thunk(str) (original: 0x800524B4, 8 ins) */
void port_FontSmall_MeasureTextWidth_Thunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_FontSmall_MeasureTextWidth, ctx->gpr[3]);
}

/* PSO3_Font_ComputeGlyphMetrics(code, out) (original: 0x80052628, 49 ins)
 * Advances out->y (+4) and out->x (+0) by the glyph's cell size from the table at r13-0x5BC0
 * (8 bytes per glyph from 0x20: {f32 w, f32 h}), and fills the quad: +8 x1, +0xC y1, +0x10 u0, +0x14 v0,
 * +0x18 u1, +0x1C v1 where the uv come from the glyph code's nibbles (code & 0xF0 and (code << 4) & 0xF0
 * scaled by r2-0x75BC (f32 1/256)). */
void port_Font_ComputeGlyphMetrics(CPUState* ctx) {
    const u32 code = ctx->gpr[3], out = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* uv source nibbles of the glyph code */
    const u32 lo = code & 0xF0u, hi = (code << 4) & 0xF0u;
    const u32 cell = read_u32(ctx, SD(TXT_R13_SMALL_CELL_TABLE)) + ((code & 0xFFu) - 0x20u) * 8;
    /* advance out->y / out->x by the glyph cell size, store the new x1 / y1 */
    f32 f0 = fadds(getf(ctx, out + 4), getf(ctx, cell + 4));
    write_u32(ctx, sp + STK_MAGIC_A_LO, lo ^ SIGN_FLIP_BIT);
    write_u32(ctx, sp + STK_MAGIC_A_HI, MAGIC_HI_WORD);
    putf(ctx, out + 4, f0);
    const f32 f2 = magic_f(ctx, MAGIC_HI_WORD, lo ^ SIGN_FLIP_BIT, K_MagicS);
    f0 = fadds(getf(ctx, out), getf(ctx, cell));
    write_u32(ctx, sp + STK_MAGIC_B_LO, hi ^ SIGN_FLIP_BIT);
    write_u32(ctx, sp + STK_MAGIC_B_HI, MAGIC_HI_WORD);
    const f32 f1 = fadds(read_toc_f32(ctx, TXT_TOC_GLYPH_V_BIAS), f2);
    putf(ctx, out + QUAD_X1, f0);
    const f32 f5 = magic_f(ctx, MAGIC_HI_WORD, hi ^ SIGN_FLIP_BIT, K_MagicS);
    /* fill u0 / v0 / u1 / v1 (texels * 1/256) and y1 */
    const f32 k = read_toc_f32(ctx, TXT_TOC_GLYPH_UV_SCALE), c = read_toc_f32(ctx, TXT_TOC_GLYPH_ROW_HEIGHT);
    f0 = fadds(c, f1);
    const f32 y1 = getf(ctx, out + 4);
    const f32 f1k = fmuls(f1, k);
    const f32 f4 = fadds(c, y1);
    f0 = fmuls(f0, k);
    const f32 f2k = fmuls(f5, k);
    putf(ctx, out + QUAD_Y1, f4);
    putf(ctx, out + QUAD_U0, f2k);
    putf(ctx, out + QUAD_V0, f1k);
    const f32 f1b = fmuls(fadds(f5, getf(ctx, cell)), k);
    putf(ctx, out + QUAD_U1, f1b);
    putf(ctx, out + QUAD_V1, f0);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Font_MeasureWidth(str) (original: 0x800A239C, 107 ins): pixel width of a (multi-line) string
 * with the Shift-JIS font: escape codes are parsed (ParseEscapeCodes), a two-byte lead (0x80 / 0xE0
 * class) is combined with its trail when the SJIS flag (local, set when r13-0x5A04 == 0) is on, newline
 * (0xA) ends a line (running maximum of line widths, as float), space is 9, others use the glyph
 * class width of SJIS_ToGlyphIndex. Returns the widest line as unsigned (0 for a null pointer).
 * Loops until the NUL (escape-code parser may consume). */
void port_Font_MeasureWidth(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    if (p == 0) { ctx->gpr[3] = 0; return; }
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* two-byte characters are on when the small-data flag is 0 */
    write_u32(ctx, sp + STK_SJIS_FLAG, 0);
    u32 width = 0;
    f32 best = read_toc_f32(ctx, TXT_TOC_WIDTH_INIT);
    if (read_u32(ctx, SD(TXT_R13_SJIS_MODE)) == 0) write_u32(ctx, sp + STK_SJIS_FLAG, 1);
    while ((s8)read_u8(ctx, p) != 0) {
        /* skip escape codes, then fetch one character (lead + trail for two-byte ones) */
        p = guest_call(ctx, K_TNECFont_ParseEscapeCodes, p, sp + STK_SJIS_FLAG, 0, sp + 8);
        if (read_u16(ctx, sp + 8) == 0) {
            const u32 c = read_u8(ctx, p);
            if ((s8)c == 0) continue;                  /* the loop condition re-reads the NUL */
            u32 lead, trail;
            p++;
            if (read_u32(ctx, sp + STK_SJIS_FLAG) != 0 && ((c & 0xE0) == 0x80 || (c & 0xE0) == 0xE0)) {
                trail = read_u8(ctx, p);
                p++;
                lead = c;
            } else {
                trail = c;
                lead = 0;
            }
            write_u16(ctx, sp + 8, ((lead & 0xFF) << 8) | (trail & 0xFF));
        }
        const u32 g = read_u16(ctx, sp + 8);
        /* newline: close the line (running maximum, as float); space = 9; else glyph class width */
        if (g == 0xA) {
            write_u32(ctx, sp + STK_MAGIC_A_LO, width);
            write_u32(ctx, sp + STK_MAGIC_A_HI, MAGIC_HI_WORD);
            const f32 w = magic_f(ctx, MAGIC_HI_WORD, width, K_MagicU2);
            if (!(best >= w)) {
                write_u32(ctx, sp + STK_MAGIC_C_LO, width);
                write_u32(ctx, sp + STK_MAGIC_C_HI, MAGIC_HI_WORD);
                best = magic_f(ctx, MAGIC_HI_WORD, width, K_MagicU2);
            }
            width = 0;
        } else if (g == 0x20) {
            width += 9;
        } else {
            const u32 gi = guest_call(ctx, K_SJIS_ToGlyphIndex, g);
            write_u16(ctx, sp + 8, gi);
            width += guest_call(ctx, K_Text_GetCharWidthClass, gi & 0xFFFF) & 0xFF;
        }
    }
    /* last line, then return the widest as unsigned */
    write_u32(ctx, sp + STK_MAGIC_C_LO, width);
    write_u32(ctx, sp + STK_MAGIC_C_HI, MAGIC_HI_WORD);
    const f32 w = magic_f(ctx, MAGIC_HI_WORD, width, K_MagicU2);
    if (!(best >= w)) {
        write_u32(ctx, sp + STK_MAGIC_A_LO, width);
        write_u32(ctx, sp + STK_MAGIC_A_HI, MAGIC_HI_WORD);
        best = magic_f(ctx, MAGIC_HI_WORD, width, K_MagicU2);
    }
    fset(ctx, 1, best);
    ctx->gpr[3] = guest_call(ctx, K_cvt_fp2unsigned);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Font_DrawString_Thunk(a, b, f1..f3) (original: 0x800A2F14, 9 ins): Font_DrawString(a, b, 0) */
void port_Font_DrawString_Thunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Font_DrawString, ctx->gpr[3], ctx->gpr[4], 0);
}

/* PSO3_Font_DrawStringDefaultScale(a, b, f1, f2) (original: 0x800A2F38, 10 ins): f3 = r2-0x6DCC
 * (the default scale), Font_DrawString(a, b, 0) */
void port_Font_DrawStringDefaultScale(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    fset(ctx, 3, read_toc_f32(ctx, TXT_TOC_DEFAULT_SCALE));
    ctx->gpr[3] = guest_call(ctx, K_Font_DrawString, a, b, 0);
}

/* PSO3_Font_DrawStringViaThunk(a, f1, f2) (original: 0x800A2F60, 11 ins): f3 = r2-0x6DCC,
 * Font_DrawString(a, -1, 0) */
void port_Font_DrawStringViaThunk(CPUState* ctx) {
    const u32 a = ctx->gpr[3];
    fset(ctx, 3, read_toc_f32(ctx, TXT_TOC_DEFAULT_SCALE));
    ctx->gpr[3] = guest_call(ctx, K_Font_DrawString, a, 0xFFFFFFFFu, 0);
}

/* PSO3_Font_ParseEscapeCodesThunk(str) (original: 0x80132F0C, 64 ins): copies a string to the output
 * cursor buffer at r13-0x5080, skipping escape codes (ParseEscapeCodes) and stopping at the terminating
 * "\t" 'P' pair; two-byte characters (lead 0x80 / 0xE0 class when the SJIS flag - set when r13-0x5A04
 * is 0 - is on) copy both bytes. Writes the NUL, stores the cursor back and returns str + 2 (0 when
 * the string ended). Loops until NUL or the terminator. */
void port_Font_ParseEscapeCodesThunk(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    write_u32(ctx, sp + 8, 0);
    if (read_u32(ctx, SD(TXT_R13_SJIS_MODE)) == 0) write_u32(ctx, sp + 8, 1);
    /* out = write cursor of the escape-stripped copy */
    u32 out = read_u32(ctx, SD(TXT_R13_ESCAPE_OUT));
    while ((s8)read_u8(ctx, p) != 0) {
        if (read_u8(ctx, p) == 9 && read_u8(ctx, p + 1) == 0x50) break;
        /* skip escape codes; stop at the "\t P" terminator or NUL; copy one character (two bytes for lead bytes) */
        p = guest_call(ctx, K_TNECFont_ParseEscapeCodes, p, sp + 8, 0, 0);
        const u32 c = read_u8(ctx, p);
        if (c == 9 && read_u8(ctx, p + 1) == 0x50) continue;
        if ((s8)c == 0) continue;
        const u32 b = read_u8(ctx, p);
        p++;
        write_u8(ctx, out, b);
        if (read_u32(ctx, sp + 8) != 0) {
            const u32 k = read_u8(ctx, out) & 0xE0;
            if (k == 0x80 || k == 0xE0) {
                const u32 t = read_u8(ctx, p);
                p++;
                out++;
                write_u8(ctx, out, t);
            }
        }
        out++;
    }
    /* store the cursor back, NUL-terminate, return the rest after the terminator */
    write_u32(ctx, SD(TXT_R13_ESCAPE_OUT), out);
    write_u8(ctx, out, 0);
    ctx->gpr[3] = ((s8)read_u8(ctx, p) == 0) ? 0 : p + 2;
    port_frame_leave(ctx, 0x20);
}

/* ======================================================================================
 * Fonts: clipped glyph sprites, glyph advances, layout
 * ====================================================================================== */

/* PSO3_Font_DrawClippedGlyphSprite(pos, str, color, f1 width) (original: 0x80159440, 119 ins)
 * Draws a string of small-font glyphs starting at *pos = {x, y} inside the remaining width f1:
 * 2D mode on, sprite texture / colour `color`; for each character: space advances x by r2-0x6080 (and
 * the width shrinks); once the width is <= r2-0x607C everything else is dropped (result 0); a glyph
 * quad is built (ComputeGlyphMetrics when r13-0x4F88 is set, else FontSmall BuildGlyphQuad), a glyph
 * wider than the remaining width is clipped (right edge = left + remaining, result 0), the pen advances
 * by the scaled glyph width and, when r13-0x4F8C is set, the quad is clipped to the window rect
 * (r13-0x4F98) first (dropped if outside); the quad is scaled to the window and drawn with scale
 * r13-0x4F94. Returns 1 when the whole string fitted (also for an empty / null string). Draws (GX). */
void port_Font_DrawClippedGlyphSprite(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], color = ctx->gpr[5];
    u32 str = ctx->gpr[4];
    f32 remaining = (f32)ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x80);
    u32 result = 1;
    if (str == 0 || (s8)read_u8(ctx, str) == 0) {
        ctx->gpr[3] = 1;
        port_frame_leave(ctx, 0x80);
        return;
    }
    /* pen position from *pos; remaining = width still available */
    f32 pen_x = getf(ctx, pos), pen_y = getf(ctx, pos + 4);
    /* set up 2D mode, sprite texture + colour */
    guest_call(ctx, K_Nj_Begin2D, 1);
    guest_call(ctx, PSO3_Nj_SetTexListViaThunk2);
    guest_call(ctx, K_Nj_SetSpriteTexAndColor, 0, color);
    while ((s8)read_u8(ctx, str) != 0) {
        const u32 ch = read_u8(ctx, str);
        str++;
        /* space: advance the pen and shrink the remaining width */
        if (ch == 0x20) {
            const f32 k = read_toc_f32(ctx, TXT_TOC_CLIP_SPACE_ADVANCE);
            pen_x = fadds(pen_x, k);
            remaining = fsubs(remaining, k);
            continue;
        }
        /* no width left: drop the character (result 0) */
        if (remaining <= read_toc_f32(ctx, TXT_TOC_CLIP_MIN_WIDTH)) { result = 0; continue; }
        /* build the glyph quad at the pen */
        const u32 glyph = guest_call(ctx, K_Stub_Nop_FH, ch);
        const u32 advance = guest_call(ctx, K_Table_GetScaledInt, glyph);
        putf(ctx, sp + STK_QUAD, pen_x);
        putf(ctx, sp + STK_QUAD + 4, pen_y);
        if (read_u32(ctx, SD(TXT_R13_USE_METRICS)) != 0) guest_call(ctx, PSO3_Font_ComputeGlyphMetrics, glyph, sp + STK_QUAD);
        else guest_call(ctx, K_FontSmall_BuildGlyphQuad, glyph, sp + STK_QUAD);
        write_u32(ctx, sp + STK_MAGIC_D_LO, advance & 0xFF);
        write_u32(ctx, sp + STK_MAGIC_D_HI, MAGIC_HI_WORD);
        const f32 glyph_w = magic_f(ctx, MAGIC_HI_WORD, advance & 0xFF, K_MagicU3);
        /* glyph wider than what is left: clip the right edge */
        if (glyph_w > remaining) {
            result = 0;
            putf(ctx, sp + 0x10, fadds(getf(ctx, sp + STK_QUAD), remaining));
        }
        const u32 clip_to_rect = read_u32(ctx, SD(TXT_R13_CLIP_TO_RECT));
        write_u32(ctx, sp + STK_MAGIC_D_LO, advance & 0xFF);
        write_u32(ctx, sp + STK_MAGIC_D_HI, MAGIC_HI_WORD);
        write_u32(ctx, sp + STK_MAGIC_E_LO, advance & 0xFF);
        write_u32(ctx, sp + STK_MAGIC_E_HI, MAGIC_HI_WORD);
        pen_x = fadds(pen_x, magic_f(ctx, MAGIC_HI_WORD, advance & 0xFF, K_MagicU3));
        remaining = fsubs(remaining, magic_f(ctx, MAGIC_HI_WORD, advance & 0xFF, K_MagicU3));
        /* optionally clip to the window rect (dropped when outside), then scale and draw */
        if (clip_to_rect != 0) {
            if (guest_call(ctx, K_Sprite_ClipToWindowRect, read_u32(ctx, SD(TXT_R13_WINDOW_RECT)), sp + STK_QUAD) == 0) continue;
        }
        guest_call(ctx, K_Window_ScaleRect, read_u32(ctx, SD(TXT_R13_WINDOW_RECT)), sp + STK_QUAD);
        fset(ctx, 1, getf(ctx, SD(TXT_R13_QUAD_SCALE)));
        guest_call(ctx, K_Nj_DrawSpriteQuad, sp + STK_QUAD);
    }
    guest_call(ctx, K_Nj_End2D);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x80);
}

/* PSO3_Font_MeasureGlyphAdvance(obj) (original: 0x80160BC4, 74 ins)
 * Width of the number obj+0x24 drawn in digits: obj+0x14 = total advance (float), obj+0x18 = line
 * height constant. With flag 4 in the u16 at obj+2 the count is approximated by decimal digits:
 * start r2-0x5E58, +r2-0x5E58 per further digit (value / 10 repeated); otherwise each decimal digit
 * (low to high) adds its glyph class width (Shift-JIS '0'+d), and 0 or less is the single digit '0'. */
void port_Font_MeasureGlyphAdvance(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    s32 n = (s32)read_u32(ctx, obj + NUMTXT_VALUE);
    /* flag 4: approximate by the number of decimal digits; else sum the glyph class widths */
    if ((read_u16(ctx, obj + 2) & 4) != 0) {
        const f32 digit_adv = read_toc_f32(ctx, TXT_TOC_DIGIT_ADVANCE);
        n = port_div(n, 10);
        putf(ctx, obj + NUMTXT_ADVANCE, digit_adv);
        putf(ctx, obj + NUMTXT_HEIGHT, read_toc_f32(ctx, TXT_TOC_DIGIT_HEIGHT_FIXED));
        while (n > 0) {
            n = port_div(n, 10);
            putf(ctx, obj + NUMTXT_ADVANCE, fadds(getf(ctx, obj + NUMTXT_ADVANCE), digit_adv));
        }
    } else {
        putf(ctx, obj + NUMTXT_HEIGHT, read_toc_f32(ctx, TXT_TOC_DIGIT_HEIGHT_SJIS));
        if (n <= 0) {
            const u32 g = guest_call(ctx, K_SJIS_ToGlyphIndex, 0x30);
            const u32 w = guest_call(ctx, K_Text_GetCharWidthClass, g) & 0xFF;
            write_u32(ctx, sp + STK_MAGIC_B_LO, w);
            write_u32(ctx, sp + STK_MAGIC_B_HI, MAGIC_HI_WORD);
            putf(ctx, obj + NUMTXT_ADVANCE, magic_f(ctx, MAGIC_HI_WORD, w, K_MagicU4));
        } else {
            putf(ctx, obj + NUMTXT_ADVANCE, read_toc_f32(ctx, TXT_TOC_DIGIT_START));
            while (n > 0) {
                const s32 digit = n - port_div(n, 10) * 10;
                const u32 g = guest_call(ctx, K_SJIS_ToGlyphIndex, ((u32)digit & 0xFFFF) + 0x30);
                const u32 wc = guest_call(ctx, K_Text_GetCharWidthClass, g);
                n = port_div(n, 10);
                const u32 w = wc & 0xFF;
                write_u32(ctx, sp + STK_MAGIC_B_LO, w);
                write_u32(ctx, sp + STK_MAGIC_B_HI, MAGIC_HI_WORD);
                putf(ctx, obj + NUMTXT_ADVANCE, fadds(getf(ctx, obj + NUMTXT_ADVANCE), magic_f(ctx, MAGIC_HI_WORD, w, K_MagicU4)));
            }
        }
    }
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Font_BuildMeasuredString(obj, str, v) (original: 0x80162588, 45 ins): frees obj+0x20, stores a
 * heap copy of `str` there (Str_Len256 + 1 bytes, strncpy) when str is non-null; obj+0x1C = v;
 * u16 obj+2 |= 0x15; obj+0xC = r2-0x5D7C - r2-0x5D78 * Font_MeasureWidth(str) (fused, single).
 * Frees and allocates heap memory. */
void port_Font_BuildMeasuredString(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], str = ctx->gpr[4], value = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* replace the heap copy of the string */
    guest_call(ctx, K_OperatorDelete, read_u32(ctx, obj + MSTR_COPY));
    write_u32(ctx, obj + MSTR_COPY, 0);
    if (str != 0) {
        const u32 n = guest_call(ctx, K_Str_Len256, str);
        write_u32(ctx, obj + MSTR_COPY, guest_call(ctx, K_OperatorNew, n + 1));
        guest_call(ctx, K_strncpy, read_u32(ctx, obj + MSTR_COPY), str, n + 1);
    }
    write_u32(ctx, obj + WENTRY_DATA, value);
    write_u16(ctx, obj + WENTRY_FLAGS, read_u16(ctx, obj + WENTRY_FLAGS) | 0x15);
    /* width scale = base - per_px * measured width (fused multiply-subtract) */
    const u32 w = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, str);
    write_u32(ctx, sp + STK_MAGIC_B_LO, w);
    write_u32(ctx, sp + STK_MAGIC_B_HI, MAGIC_HI_WORD);
    const f32 f2 = magic_f(ctx, MAGIC_HI_WORD, w, K_MagicU5);
    const f32 f1 = read_toc_f32(ctx, TXT_TOC_MEASURED_PER_PX), f0 = read_toc_f32(ctx, TXT_TOC_MEASURED_BASE);
    putf(ctx, obj + WENTRY_SCALE, fnmsubs_s(ctx, f1, f2, f0));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Font_LayoutGlyphAdvances(obj, rc, pen) (original: 0x80164F48, 159 ins)
 * Walks the text blocks at obj+0xA0 ({u8 ?, u8 count, u8 ?, count chars...}, ended by a 0 first byte)
 * and draws every glyph as a coloured 2D strip: for each character (two-byte lead 0x80 / 0xE0 class
 * combined) the glyph class width (SJIS_ToGlyphIndex -> Text_GetCharWidthClass) is added to the pen x
 * (*pen = {x, y}); when it would pass rc+0x10 + rc+0x18 the pen wraps to x = rc+0x10 and y += r2-0x5D40.
 * A space only advances. Other glyphs: quad rect from the pen via SetGlyphQuadWidth + ScaleRect, colour
 * from the table at 0x8045B35C (entry 1 for the first block at obj+0xA4, else entry 2), drawn with
 * DrawColoredStrip2D with f1 = r2-0x5D30 + rc+0x38. Draws (GX). Loops over the data's own terminator. */
void port_Font_LayoutGlyphAdvances(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], rc = ctx->gpr[4], pen = ctx->gpr[5];
    u32 text = read_u32(ctx, obj + TEXTOBJ_BLOCKS);
    if (text == 0) return;
    const u32 sp = port_frame_enter(ctx, 0xC0);
    /* f30 = f1 of the strip draw; set up the strip descriptor */
    const f32 f30 = fadds(read_toc_f32(ctx, TXT_TOC_STRIP_SCALE_BASE), getf(ctx, rc + RECT_SCALE));
    write_u32(ctx, sp + STK_STRIP_DESC, sp + STK_STRIP_VERTS);
    write_u32(ctx, sp + STK_STRIP_COLORS, sp + 8);
    write_u32(ctx, sp + STK_STRIP_ZERO, 0);
    write_u32(ctx, sp + STK_STRIP_COUNT, 4);
    /* for each text block (header: ?, count, ?) */
    while ((s8)read_u8(ctx, text) != 0) {
        u32 left = read_u8(ctx, text + 1);
        const u32 first = read_u32(ctx, obj + MSG_LINES);
        const u32 colorIdx = (text == first) ? 1 : 2;
        text += 3;
        for (;;) {
            const bool go = (left & 0xFF) != 0;
            left--;
            if (!go) break;
            const u32 c = sjis_fetch(ctx, &text, &left);
            const u32 g = guest_call(ctx, K_SJIS_ToGlyphIndex, c);
            const u32 wc = guest_call(ctx, K_Text_GetCharWidthClass, g);
            write_u32(ctx, sp + STK_LAYOUT_MAGIC_HI, MAGIC_HI_WORD);
            write_u32(ctx, sp + STK_LAYOUT_MAGIC_LO, wc & 0xFF);
            const f32 f2 = getf(ctx, pen), f3 = getf(ctx, rc + RECT_POS_X);
            f32 f1 = magic_f(ctx, MAGIC_HI_WORD, wc & 0xFF, K_MagicU6);
            const f32 limit = fadds(f3, getf(ctx, rc + RECT_WIDTH));
            f1 = fadds(f2, f1);
            /* wrap the pen when the glyph passes the right edge */
            if (f1 > limit) {
                putf(ctx, pen, f3);
                putf(ctx, pen + 4, fadds(getf(ctx, pen + 4), read_toc_f32(ctx, TXT_TOC_LINE_STEP)));
            }
            /* a space only advances the pen */
            if ((c & 0xFFFF) == 0x20) {
                write_u32(ctx, sp + STK_LAYOUT_MAGIC_LO, (wc & 0xFF) ^ SIGN_FLIP_BIT);
                write_u32(ctx, sp + STK_LAYOUT_MAGIC_HI, MAGIC_HI_WORD);
                putf(ctx, pen, fadds(getf(ctx, pen), magic_f(ctx, MAGIC_HI_WORD, (wc & 0xFF) ^ SIGN_FLIP_BIT, K_MagicS6)));
                continue;
            }
            /* build the glyph rect at the pen and draw it as a colour strip, then advance */
            putf(ctx, sp + STK_GLYPH_RECT, getf(ctx, pen));
            putf(ctx, sp + STK_GLYPH_RECT + 4, getf(ctx, pen + 4));
            guest_call(ctx, K_Font_SetGlyphQuadWidth, wc, sp + STK_GLYPH_RECT);
            guest_call(ctx, K_Window_ScaleRect, rc, sp + STK_GLYPH_RECT);
            draw_glyph_strip(ctx, sp, sp + STK_GLYPH_RECT, f30, read_u32(ctx, TXT_COLOR_TABLE + colorIdx * 4));
            write_u32(ctx, sp + STK_LAYOUT_MAGIC_LO, (wc & 0xFF) ^ SIGN_FLIP_BIT);
            write_u32(ctx, sp + STK_LAYOUT_MAGIC_HI, MAGIC_HI_WORD);
            putf(ctx, pen, fadds(getf(ctx, pen), magic_f(ctx, MAGIC_HI_WORD, (wc & 0xFF) ^ SIGN_FLIP_BIT, K_MagicS6)));
        }
    }
    port_frame_leave(ctx, 0xC0);
}

/* PSO3_Font_LayoutGlyphAdvancesAlt(a, rc, pen, text16, max) (original: 0x801651C4, 130 ins)
 * Same layout as LayoutGlyphAdvances for a flat u16 character string `text16` (ended by 0, at most
 * `max` characters), every glyph with colour word 2 of the table at 0x8045B35C (copied to 4 colour
 * words). Draws (GX). */
void port_Font_LayoutGlyphAdvancesAlt(CPUState* ctx) {
    const u32 rc = ctx->gpr[4], pen = ctx->gpr[5];
    u32 text = ctx->gpr[6], max = ctx->gpr[7];
    const u32 sp = port_frame_enter(ctx, 0xB0);
    /* one colour word (table entry 2) copied into the 4 strip colours */
    const u32 col = read_u32(ctx, TXT_COLOR_TABLE + 8);
    const f32 f30 = fadds(read_toc_f32(ctx, TXT_TOC_STRIP_SCALE_BASE), getf(ctx, rc + RECT_SCALE));
    write_u32(ctx, sp + 8, col);
    write_u32(ctx, sp + STK_STRIP_COLORS, sp + 8);
    write_u32(ctx, sp + STK_STRIP_DESC, sp + STK_STRIP_VERTS);
    write_u32(ctx, sp + STK_STRIP_ZERO, 0);
    write_u32(ctx, sp + STK_STRIP_COUNT, 4);
    write_u32(ctx, sp + STK_COLOR1, read_u32(ctx, sp + STK_COLOR0));
    write_u32(ctx, sp + STK_COLOR2, read_u32(ctx, sp + STK_COLOR0));
    write_u32(ctx, sp + STK_COLOR3, read_u32(ctx, sp + STK_COLOR0));
    /* for each u16 character until the NUL or max characters */
    for (;;) {
        if (read_u16(ctx, text) == 0) break;
        const bool go = max != 0;
        max--;
        if (!go) break;
        const u32 c = read_u16(ctx, text);
        text += 2;
        const u32 g = guest_call(ctx, K_SJIS_ToGlyphIndex, c);
        const u32 wc = guest_call(ctx, K_Text_GetCharWidthClass, g);
        write_u32(ctx, sp + STK_LAYOUT_MAGIC_HI, MAGIC_HI_WORD);
        write_u32(ctx, sp + STK_LAYOUT_MAGIC_LO, wc & 0xFF);
        const f32 f2 = getf(ctx, pen), f3 = getf(ctx, rc + RECT_POS_X);
        f32 f1 = magic_f(ctx, MAGIC_HI_WORD, wc & 0xFF, K_MagicU6);
        const f32 limit = fadds(f3, getf(ctx, rc + RECT_WIDTH));
        f1 = fadds(f2, f1);
        if (f1 > limit) {
            putf(ctx, pen, f3);
            putf(ctx, pen + 4, fadds(getf(ctx, pen + 4), read_toc_f32(ctx, TXT_TOC_LINE_STEP)));
        }
        if (c == 0x20) {
            write_u32(ctx, sp + STK_LAYOUT_MAGIC_LO, (wc & 0xFF) ^ SIGN_FLIP_BIT);
            write_u32(ctx, sp + STK_LAYOUT_MAGIC_HI, MAGIC_HI_WORD);
            putf(ctx, pen, fadds(getf(ctx, pen), magic_f(ctx, MAGIC_HI_WORD, (wc & 0xFF) ^ SIGN_FLIP_BIT, K_MagicS6)));
            continue;
        }
        putf(ctx, sp + STK_GLYPH_RECT, getf(ctx, pen));
        putf(ctx, sp + STK_GLYPH_RECT + 4, getf(ctx, pen + 4));
        guest_call(ctx, K_Font_SetGlyphQuadWidth, wc, sp + STK_GLYPH_RECT);
        guest_call(ctx, K_Window_ScaleRect, rc, sp + STK_GLYPH_RECT);
        {
            const f32 f4 = getf(ctx, sp + STK_GLYPH_RECT), f3b = getf(ctx, sp + STK_GLYPH_RECT + GRECT_Y1), f2b = getf(ctx, sp + STK_GLYPH_RECT + GRECT_X2), f0 = getf(ctx, sp + STK_GLYPH_RECT + GRECT_Y2);
            putf(ctx, sp + STK_STRIP_VERTS, f4);
            putf(ctx, sp + STK_STRIP_VERTS + SVERT_V0_Y, f3b);
            putf(ctx, sp + STK_STRIP_VERTS + SVERT_V1_X, f2b);
            putf(ctx, sp + STK_STRIP_VERTS + SVERT_V1_Y, f3b);
            putf(ctx, sp + STK_STRIP_VERTS + SVERT_V2_X, f2b);
            putf(ctx, sp + STK_STRIP_VERTS + SVERT_V2_Y, f0);
            putf(ctx, sp + STK_STRIP_VERTS + SVERT_V3_X, f4);
            putf(ctx, sp + STK_STRIP_VERTS + SVERT_V3_Y, f0);
            fset(ctx, 1, f30);
            guest_call(ctx, K_Gfx_DrawColoredStrip2D, sp + STK_STRIP_DESC, 4, 6);
        }
        write_u32(ctx, sp + STK_LAYOUT_MAGIC_LO, wc & 0xFF);
        write_u32(ctx, sp + STK_LAYOUT_MAGIC_HI, MAGIC_HI_WORD);
        putf(ctx, pen, fadds(getf(ctx, pen), magic_f(ctx, MAGIC_HI_WORD, wc & 0xFF, K_MagicU6)));
    }
    port_frame_leave(ctx, 0xB0);
}

/* PSO3_Font_DrawGlyphSprite(obj, rc, pen) (original: 0x801653CC, 120 ins)
 * Like LayoutGlyphAdvances but draws each non-space glyph as a sprite: Font_SetupGlyphSprite(SJIS glyph,
 * quad at sp+8, colour -1) returns the class width; rect from the pen, SetGlyphQuadWidth, ScaleRect, then
 * Nj_DrawSpriteQuad with scale 1 / (r2-0x5D28 + rc+0x38) * r2-0x5D2C (f30 = fdivs(r2-0x5D2C, ...)). Draws. */
void port_Font_DrawGlyphSprite(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], rc = ctx->gpr[4], pen = ctx->gpr[5];
    u32 text = read_u32(ctx, obj + TEXTOBJ_BLOCKS);
    if (text == 0) return;
    const u32 sp = port_frame_enter(ctx, 0x70);
    /* sprite scale from the window scale */
    const f32 den = fadds(read_toc_f32(ctx, TXT_TOC_SPRITE_SCALE_BASE), getf(ctx, rc + RECT_SCALE));
    const f32 f30 = fdivs(read_toc_f32(ctx, TXT_TOC_SPRITE_SCALE_NUM), den);
    while ((s8)read_u8(ctx, text) != 0) {
        u32 left = read_u8(ctx, text + 1);
        text += 3;
        for (;;) {
            const bool go = (left & 0xFF) != 0;
            left--;
            if (!go) break;
            const u32 c = sjis_fetch(ctx, &text, &left);
            const u32 g = guest_call(ctx, K_SJIS_ToGlyphIndex, c);
            const u32 wc = guest_call(ctx, K_Font_SetupGlyphSprite, g, sp + STK_QUAD, 0xFFFFFFFFu);
            write_u32(ctx, sp + STK_MAGIC_D_HI, MAGIC_HI_WORD);
            write_u32(ctx, sp + STK_MAGIC_D_LO, wc & 0xFF);
            const f32 f2 = getf(ctx, pen), f3 = getf(ctx, rc + RECT_POS_X);
            f32 f1 = magic_f(ctx, MAGIC_HI_WORD, wc & 0xFF, K_MagicU6);
            const f32 limit = fadds(f3, getf(ctx, rc + RECT_WIDTH));
            f1 = fadds(f2, f1);
            if (f1 > limit) {
                putf(ctx, pen, f3);
                putf(ctx, pen + 4, fadds(getf(ctx, pen + 4), read_toc_f32(ctx, TXT_TOC_LINE_STEP)));
            }
            /* non-space: place the glyph rect at the pen and draw the sprite */
            if ((c & 0xFFFF) != 0x20) {
                putf(ctx, sp + STK_QUAD, getf(ctx, pen));
                putf(ctx, sp + STK_QUAD + 4, getf(ctx, pen + 4));
                guest_call(ctx, K_Font_SetGlyphQuadWidth, wc, sp + STK_QUAD);
                guest_call(ctx, K_Window_ScaleRect, rc, sp + STK_QUAD);
                fset(ctx, 1, f30);
                guest_call(ctx, K_Nj_DrawSpriteQuad, sp + STK_QUAD);
            }
            write_u32(ctx, sp + STK_MAGIC_D_LO, (wc & 0xFF) ^ SIGN_FLIP_BIT);
            write_u32(ctx, sp + STK_MAGIC_D_HI, MAGIC_HI_WORD);
            putf(ctx, pen, fadds(getf(ctx, pen), magic_f(ctx, MAGIC_HI_WORD, (wc & 0xFF) ^ SIGN_FLIP_BIT, K_MagicS6)));
        }
    }
    port_frame_leave(ctx, 0x70);
}

/* PSO3_Font_MeasureWidth_Thunk(obj, str) (original: 0x80182500, 26 ins): when str != 0: obj+0x10 =
 * float(Font_MeasureWidth(str)), obj+0xC = Float_Clamp(obj+0x10), obj+0 = str. */
void port_Font_MeasureWidth_Thunk(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], str = ctx->gpr[4];
    if (str == 0) return;
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* measure, store the width and its clamp, remember the string */
    const u32 w = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, str);
    write_u32(ctx, sp + STK_MAGIC_B_LO, w);
    write_u32(ctx, sp + STK_MAGIC_B_HI, MAGIC_HI_WORD);
    putf(ctx, obj + MSTR_WIDTH, magic_f(ctx, MAGIC_HI_WORD, w, K_MagicU7));
    fset(ctx, 1, getf(ctx, obj + MSTR_WIDTH));
    guest_call(ctx, K_Float_Clamp);
    putf(ctx, obj + WENTRY_SCALE, (f32)ctx->fpr[1]);
    write_u32(ctx, obj, str);
    port_frame_leave(ctx, 0x20);
}

/* Font fields (named in readability round 3). */
enum {
    PENDTXT_ROOM = 0x1C,   /* f32 room left for the text (f1 of Font_DrawText) */
    PENDTXT_COLOUR = 0x14,   /* u32 colour argument of Font_DrawText */
};

/* PSO3_Font_DrawPendingText(obj, ctx2) (original: 0x801828B8, 48 ins): when ctx2+0x30 >= 0: builds
 * the text position (x = ctx2.x + obj.x(+4) + r2-0x5808 * (r2-0x5830 + obj+0xC) - r2-0x5808 *
 * obj+0x10; y = ctx2.y + obj+8 + r2-0x5804), sets the pending UI scale (r2-0x582C / (r2-0x5800 +
 * ctx2+0x38), with f2 = r2-0x57FC) via UI_SetPending4F98(ctx2, 0, 1) and draws the text obj+0 with
 * Font_DrawText(pos, *(obj+0), *(obj+0x14), 1, f1 = obj+0x1C, f2 = r2-0x580C). Draws. */
void port_Font_DrawPendingText(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], c = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if ((s32)read_u32(ctx, c + 0x30) >= 0) {
        /* text position x / y */
        const f32 f2 = fadds(read_toc_f32(ctx, TXT_TOC_PENDING_X_BIAS), getf(ctx, obj + 0xC));
        f32 f0 = fadds(getf(ctx, c), getf(ctx, obj + 4));
        const f32 f6 = read_toc_f32(ctx, TXT_TOC_PENDING_HALF);
        f0 = fmadds_s(ctx, f6, f2, f0);
        f0 = fnmsubs_s(ctx, f6, getf(ctx, obj + 0x10), f0);
        putf(ctx, sp + STK_QUAD, f0);
        f0 = fadds(getf(ctx, c + 4), getf(ctx, obj + 8));
        f0 = fadds(read_toc_f32(ctx, TXT_TOC_PENDING_Y_BIAS), f0);
        putf(ctx, sp + STK_QUAD + 4, f0);
        /* pending UI scale, then draw the text */
        f0 = fadds(read_toc_f32(ctx, TXT_TOC_PENDING_SCALE_BASE), getf(ctx, c + RECT_SCALE));
        fset(ctx, 1, fdivs(read_toc_f32(ctx, TXT_TOC_PENDING_SCALE_NUM), f0));
        fset(ctx, 2, read_toc_f32(ctx, TXT_TOC_PENDING_F2));
        guest_call(ctx, K_UI_SetPending4F98, c, 0, 1);
        fset(ctx, 1, getf(ctx, obj + PENDTXT_ROOM));
        fset(ctx, 2, read_toc_f32(ctx, TXT_TOC_PENDING_TEXT_F2));
        ctx->gpr[3] = guest_call(ctx, K_Font_DrawText, sp + STK_QUAD, read_u32(ctx, obj), read_u32(ctx, obj + PENDTXT_COLOUR), 1);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Text_DrawTableRow(obj r3, a r4, b r5, f1) (original: 0x801C9E94, 41 ins): the width scale =
 * Math_DivFmaf(obj+0x58, f1) (the result is left in f1 for the next callee), a 8x6 table at frame+8
 * (Table_Init8x6(-1), Ui_FillEightPairs(b), Ui_BuildUvBands(a), Ui_BuildRows30(a, 0)) and drawn with
 * Nj_DrawWithSetup(table, 8, the nested object of r13-0x4FD0, 1). Host effect: draws (GX FIFO). */
void port_Text_DrawTableRow(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    const f64 f31 = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0xF0);
    /* nested object of the window icon texture list */
    const u32 nested = guest_call(ctx, PSO3_Object_GetNested0, rd(ctx, G_GAME_WINICON_TEXLIST));   /* Object_GetNested0 */
    ctx->fpr[2] = f31;                                             /* fmr f2, f31 */
    setf(ctx, 1, lfs(ctx, obj + 0x58));
    guest_call(ctx, PSO3_Math_DivFmaf, nested);                          /* Math_DivFmaf(f1, f2) -> f1 */
    /* build the 8x6 table (pairs, uv bands, rows) and draw it */
    guest_call(ctx, PSO3_Table_Init8x6, sp + 8, 0xFFFFFFFFu);             /* Table_Init8x6 */
    guest_call(ctx, PSO3_Ui_FillEightPairs, sp + 8, b);                       /* Ui_FillEightPairs */
    guest_call(ctx, PSO3_Ui_BuildUvBands, a, sp + 8);                       /* Ui_BuildUvBands */
    guest_call(ctx, PSO3_Ui_BuildRows30, a, sp + 8, 0);                    /* Ui_BuildRows30 */
    ctx->gpr[3] = guest_call(ctx, PSO3_Nj_DrawWithSetup, sp + 8, 8, nested, 1);   /* Nj_DrawWithSetup */
    port_frame_leave(ctx, 0xF0);
}

     /* (const char*) -> pixel width */

/* PSO3_Font_MeasureAndDrawText(layout r3, entry r4 {+0 slot, +4 text*, +8 value, +0xC vec2}) (original:
 * 0x801A4DC4, 52 ins): copies the text (strncpy, 0xFE bytes) into the slot's 0xFF-byte buffer at
 * layout + 0x20 + slot * 0xFF, stores the value at layout + slot*4 + 0x41C and the vec2 at layout +
 * slot*8 + 0x44C, draws it (LayoutElem_DrawLevelText(layout, value)), measures it
 * (Font_MeasureWidth on the draw's result) and sets the slot's end position x = start x + k1 -
 * width, y = start y + k2 (layout + slot*8 + 0x46C / 0x470), and the slot flags (+0x42C = 0,
 * +0x43C = 1). Host effect: draws text. */
void port_Font_MeasureAndDrawText(CPUState* ctx) {
    const u32 layout = ctx->gpr[3], entry = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 slot = rd(ctx, entry);
    const u32 text = rd(ctx, entry + ENTRY_TEXT);
    /* copy the text into the slot buffer, store value and vec2 */
    guest_call(ctx, K_strncpy, layout + (slot * LAY_TEXT_STRIDE + LAY_TEXT_BASE), text, LAY_TEXT_MAX);
    const u32 a4 = slot << 2;
    const u32 value = rd(ctx, entry + ENTRY_VALUE);
    const u32 slot4 = layout + a4;
    slot <<= 3;
    wr(ctx, slot4 + LAY_VALUES, value);
    guest_call(ctx, K_Vec2_Copy, layout + (slot + LAY_VEC2), entry + ENTRY_VEC2);
    /* draw, measure the drawn text */
    const u32 shown = guest_call(ctx, PSO3_LayoutElem_DrawLevelText, layout, rd(ctx, slot4 + LAY_VALUES));   /* DrawLevelText */
    const u32 width = guest_call(ctx, K_Font_MeasureWidth, shown);
    /* end position: x = start x + bias - width, y = start y + bias; set the slot flags */
    wr(ctx, sp + STK_MAGIC_B_HI, MAGIC_HI_WORD);
    wr(ctx, sp + STK_MAGIC_B_LO, width);
    const u32 p = layout + slot;
    const f64 bias = lfd(ctx, TXT_MAGIC_S_BIAS);
    const f64 w = round_to_single(magic(MAGIC_HI_WORD, width) - bias);
    const f64 f2 = lfs(ctx, CONST_POOL_BELOW(TXT_POOL_END_X_BIAS)), f1 = lfs(ctx, CONST_POOL_BELOW(TXT_POOL_END_Y_BIAS));
    f64 f0 = lfs(ctx, p + LAY_VEC2);
    f0 = round_to_single(f2 + f0);
    f0 = round_to_single(f0 - w);
    stfs(ctx, p + LAY_END_X, f0);
    f0 = lfs(ctx, p + LAY_VEC2_Y);
    f0 = round_to_single(f1 + f0);
    stfs(ctx, p + LAY_END_Y, f0);
    wr(ctx, slot4 + LAY_FLAG_A, 0);
    wr(ctx, slot4 + LAY_FLAG_B, 1);
    ctx->gpr[3] = width;
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Font_DrawModulatedString(style r3 {+0xC f31, +0x14..+0x20 four channel floats}, r4, text r5)
 * (original: 0x80223A94, 51 ins): the four channel floats * k (r2-0x4204) are truncated to ints and
 * packed (ch14 << 24 | ch18 << 16 | ch1C << 8 | ch20, NOT masked), modulated with the word at
 * r13-0x6D88 (Color_Modulate), and the text r5 drawn with Font_DrawString(text, colour, 0xE, f1 =
 * f2 = r2-0x4210, f3 = style+0xC). Host effect: draws text. */
void port_Font_DrawModulatedString(CPUState* ctx) {
    const u32 style = ctx->gpr[3], text = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* channels * 255 -> ints (fctiwz) packed into one colour */
    const f64 k = lfs(ctx, CONST_POOL_BELOW(TXT_POOL_CHANNEL_SCALE));
    f64 f1 = lfs(ctx, style + STYLE_CH0);
    f64 f0 = lfs(ctx, style + STYLE_CH1);
    f64 f2 = lfs(ctx, style + STYLE_CH2);
    f1 = round_to_single(k * f1);
    f0 = round_to_single(k * f0);
    f64 f3 = lfs(ctx, style + STYLE_CH3);
    f2 = round_to_single(k * f2);
    const f64 f31 = lfs(ctx, style + STYLE_SCALE);
    const u32 c14 = fctiwz_st(ctx, sp + 0x18, f1);
    const u32 c18 = fctiwz_st(ctx, sp + 0x20, f0);
    const u32 c1c = fctiwz_st(ctx, sp + 0x10, f2);
    const u32 r4 = rd(ctx, G_GAME_TEXT_TINT);
    f3 = round_to_single(k * f3);
    const u32 c20 = fctiwz_st(ctx, sp + 8, f3);
    const u32 col = c20 | ((c1c << 8) | ((c14 << 24) | (c18 << 16)));
    /* modulate with the global tint, draw the string */
    const u32 mod = guest_call(ctx, PSO3_Color_Modulate_80228548, col, r4);          /* Color_Modulate */
    setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(TXT_POOL_STRING_F1)));
    ctx->fpr[3] = f31;                                             /* fmr f3, f31 */
    ctx->fpr[2] = ctx->fpr[1];                                     /* fmr f2, f1 */
    ctx->gpr[3] = guest_call(ctx, PSO3_Font_DrawString_800A2C18, text, mod, 0xE);    /* Font_DrawString */
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Font_MeasureTextWidth(obj r3) (original: 0x80286D78, 25 ins, loops 1): while
 * Font_MeasureWidth(obj+0x44) > 0x82 the last character of the string at obj+0x44 is cut (strlen,
 * store 0 at obj + 0x43 + len); stops when the string is empty. Returns the final measured width (or
 * the strlen result 0 / negative). Terminates: every pass shortens the string. */
void port_Font_MeasureTextWidth(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* cut the last character until the string fits (width <= 0x82) */
    u32 r3 = guest_call(ctx, K_Font_MeasureWidth, obj + TXTBUF_STR);
    while ((s32)r3 > TXT_MAX_WIDTH) {
        r3 = guest_call(ctx, K_strlen, obj + TXTBUF_STR);
        if ((s32)r3 <= 0) break;
        const u32 at = r3 + 0x43;
        mem_write8(ctx, obj + at, 0);                              /* stbx r31(=0), r30, r0 */
        r3 = guest_call(ctx, K_Font_MeasureWidth, obj + TXTBUF_STR);
    }
    ctx->gpr[3] = r3;
    port_frame_leave(ctx, 0x10);
}
