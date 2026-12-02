/* render_text.c - the game's text drawing: PSO3_Font_DrawText, behind every menu,
 * window and HUD string. Rendering port; see port.h for the rules of a port, layout.h for the
 * addresses. The float registers f28-f31 and r26-r31 are the original's working registers and
 * keep its values while the callees run. */
#include "port.h"
#include "layout.h"

/* text-pool constants: offsets below r2 (read with tools/port_peek.py r2-0x...) */
enum {
    POOL_LINE_GAP    = 0x6078,  /* f32 20.0: added to the line height for the next line (DrawText) */
    POOL_VERT_STEP   = 0x6074,  /* f32 9.0: x step of a newline in vertical text (DrawText) */
    POOL_MIN_ROOM    = 0x607C,  /* f32 0.0: nothing is drawn once the room is <= this */
    POOL_STEP_X      = 0x6DD4,  /* f32 9.0: DrawString's space width / vertical newline x step */
    POOL_LINE_HEIGHT = 0x6DD0,  /* f32 20.0: DrawString's next-line y step */
    POOL_DEPTH       = 0x6DD8,  /* f32 0.0: depth fed to Nj_CalcPoint for the 2-corner quad */
    POOL_TEXEL       = 0x6DE0,  /* f32 0.00390625 (1/256): texel size / cell size in the font texture */
    POOL_CELL_H      = 0x6DE4,  /* f32 18.0: glyph cell height */
    POOL_V_SPAN      = 0x6DDC,  /* f32 0.0703125: v extent of a glyph cell */
    POOL_COLOUR_A    = 0x6DE8   /* u32 0xFFF5A052: the colour of TAB C a */
};
/* Font_DrawText frame slots (sp + ...) */
enum {
    DT_GLYPH = 0x8,       /* u16: the character / glyph being drawn (escape parser's glyph out) */
    DT_TWO_BYTE = 0xC,    /* u32: 1 = two-byte (SJIS) characters */
    DT_COLOUR = 0x10,     /* u32: the current text colour */
    DT_QUAD = 0x14,      /* the glyph quad {x0, y0, x1, y1, u0, v0, u1, v1}, fields QUAD_* */
    DT_WIDTH_A = 0x38,   /* 0x4330 magic pair for the width class */
    DT_WIDTH_B = 0x40,
    DT_SAVE_GPR26 = 0x48, /* r26..r31 saved here */
    DT_SAVE_FPR28 = 0x60  /* f28..f31 saved here, 0x10 apart (the ps1 half at +0xC) */
};
/* the glyph quad {x0, y0, x1, y1, u0, v0, u1, v1} (f32 fields, same names as render/sprite.c) */
enum { QUAD_X0 = 0, QUAD_Y0 = 4, QUAD_X1 = 8, QUAD_Y1 = 0xC, QUAD_U0 = 0x10, QUAD_V0 = 0x14, QUAD_U1 = 0x18, QUAD_V1 = 0x1C };
/* the high word of the int-to-double trick (2^52) */
#define MAGIC_I2F_HI 0x43300000u
/* Font_DrawString frame slots (sp + ...) */
enum {
    DS_COLOUR = 0x8,      /* u32: the current text colour */
    DS_GLYPH = 0xC,       /* u16: the character / glyph being drawn */
    DS_TWO_BYTE = 0x10,   /* u32: 1 = two-byte (SJIS) characters */
    DS_PT = 0x14,         /* a point {x, y, z} the 2-corner path runs through Nj_CalcPoint */
    DS_BOX = 0x20,        /* the 2-corner quad {x0, y0, x1, y1} drawn when flag 2 is set */
    DS_X = 0x40,          /* glyph quad x0 (the pen x) */
    DS_Y = 0x44,          /* glyph quad y0 (the pen y) */
    DS_X1 = 0x48,         /* glyph quad x1 */
    DS_Y1 = 0x4C,         /* glyph quad y1 */
    DS_WIDTH_TMP = 0x60,  /* 0x4330 magic pair for the width class */
    DS_SAVE_GPR25 = 0x74, /* r25..r31 saved here */
    DS_SAVE_FPR30 = 0x90, /* f30 (ps1 half at +0xC) */
    DS_SAVE_FPR31 = 0xA0  /* f31 (ps1 half at +0xC) */
};


static f32 pool(CPUState* ctx, u32 off) { return g_f32(ctx, GUEST_R2 - off); }
static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }
static f32 fa(f64 a, f64 b) { return (f32)(a + b); }
static f32 fs(f64 a, f64 b) { return (f32)(a - b); }
static void st_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }
/* a byte through the 0x43300000 trick into the frame words at `at`: unsigned (magic 2^52) or
 * signed (2^52 + 2^31) - the value is the same for 0..255 */
static f32 byte_single(CPUState* ctx, u32 at, u32 v, bool is_signed) {
    mem_write32(ctx, at, MAGIC_I2F_HI); mem_write32(ctx, at + 4, is_signed ? v ^ 0x80000000u : v);
    return (f32)(f64)v;
}

/* the character's width class as a float, written through two frame pairs as the original's
 * advance does, then x += w and the room left -= w */
static void advance(CPUState* ctx, u32 f, u32 cls, bool is_signed) {
    const f32 w = byte_single(ctx, f + DT_WIDTH_B, cls & 0xFF, is_signed);
    byte_single(ctx, f + DT_WIDTH_A, cls & 0xFF, is_signed);
    set_both(ctx, 30, fa(ctx->fpr[30], w));
    set_both(ctx, 28, fs(ctx->fpr[28], w));
}
/* the glyph quad's right edge cut to the room left: +0x1C = left + room when the width class is
 * wider than the room (> - NaN keeps it) */
static bool cut_to_room(CPUState* ctx, u32 f, u32 cls) {
    const f32 w = byte_single(ctx, f + DT_WIDTH_B, cls & 0xFF, false);
    if (!((f64)w > ctx->fpr[28])) return false;
    st_f32(ctx, f + DT_QUAD + QUAD_X1, fa(g_f32(ctx, f + DT_QUAD), ctx->fpr[28]));
    return true;
}

/* PSO3_Font_DrawText(pos {f32 x, y}, text, colour, mode, f1 room, f2 line height) (original:
 * 0x8015961C) -> 1, or 0 when the text did not fit (the room ran out or a glyph was cut).
 * The text's escape codes are read by TNECFontEORFunction_ParseEscapeCodes (state in the frame: +0xC
 * two-byte mode - on unless GAME_FONT_SINGLE_BYTE_OK says not, +0x10 the colour - mode 1 keeps the
 * caller's, +8 the character it may produce). Bytes 0x80-0x9F / 0xE0-0xFF start a two-byte (SJIS)
 * character in two-byte mode. Newline (mode 0 only): in vertical text (GAME_FONT_VERTICAL) x moves
 * on by the pool constant and the room shrinks, else the next line (y += height + the pool's
 * line gap, x back to pos.x). A character is drawn as a 2D sprite quad: glyph index
 * (SJIS_ToGlyphIndex) and width class (Text_GetCharWidthClass); a line wraps when x + width passes
 * GAME_FONT_WRAP_X; a space only advances; other glyphs are set up (Font_SetGlyphQuadWidth /
 * Font_SetupGlyphSprite), cut to the room, tested against and clipped to the clip window
 * (GAME_FONT_CLIP / GAME_FONT_WINDOW: Geometry_PointInBox, Sprite_ClipToWindowRect), scaled to the
 * window (Window_ScaleRect) and drawn at depth GAME_FONT_Z (Nj_DrawSpriteQuad). The whole string is
 * one Nj_Begin2DAndSetSprite(0) / Nj_End2D_Thunk pair. Nothing is drawn once the room is <= the
 * pool's minimum. */
void port_Font_DrawText(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], colour = ctx->gpr[5], mode = ctx->gpr[6];
    u32 str = ctx->gpr[4];
    /* f1 = room left, f2 = line height */
    const f64 room = ctx->fpr[1], height = ctx->fpr[2];
    const u32 f = port_frame_enter(ctx, 0xA0);
    for (u32 r = 31, at = DT_SAVE_FPR28 + 0x30; r >= 28; r--, at -= 0x10) port_save_fpr(ctx, f + at, r);
    const f64 sf[4] = { ctx->fpr[28], ctx->fpr[29], ctx->fpr[30], ctx->fpr[31] };
    u32 s[6];
    for (u32 r = 26; r <= 31; r++) { mem_write32(ctx, f + DT_SAVE_GPR26 + (r - 26) * 4, ctx->gpr[r]); s[r - 26] = ctx->gpr[r]; }
    ctx->gpr[28] = colour; ctx->gpr[27] = str; ctx->gpr[26] = pos; ctx->gpr[29] = mode; ctx->gpr[30] = 1;
    ctx->fpr[28] = room; ctx->fpr[31] = height;                         /* fmr: ps0 only */
    mem_write32(ctx, f + DT_COLOUR, colour);
    mem_write32(ctx, f + DT_TWO_BYTE, 0);
    u32 result = 1;
    if (!str || mem_read8(ctx, str) == 0) goto out;
    if (mem_read32(ctx, GAME_FONT_SINGLE_BYTE_OK) == 0) mem_write32(ctx, f + DT_TWO_BYTE, 1);
    set_both(ctx, 30, g_f32(ctx, pos));
    set_both(ctx, 29, g_f32(ctx, pos + 4));
    str = guest_call(ctx, PSO3_TNECFontEORFunction_ParseEscapeCodes, str, f + DT_TWO_BYTE, f + DT_COLOUR, f + DT_GLYPH);
    ctx->gpr[27] = str;
    if (mode == 1) mem_write32(ctx, f + DT_COLOUR, colour);
    guest_call(ctx, PSO3_Nj_Begin2DAndSetSprite, 0);
    set_both(ctx, 31, fa(pool(ctx, POOL_LINE_GAP), ctx->fpr[31]));
    /* per character: parse escapes, fetch one (SJIS pair), handle newline, wrap, draw */
    while (mem_read8(ctx, str) != 0) {
        str = guest_call(ctx, PSO3_TNECFontEORFunction_ParseEscapeCodes, str, f + DT_TWO_BYTE, f + DT_COLOUR, f + DT_GLYPH);
        ctx->gpr[27] = str;
        if (mode == 1) mem_write32(ctx, f + DT_COLOUR, colour);
        if (mem_read16(ctx, f + DT_GLYPH) == 0) {
            const u32 c = mem_read8(ctx, str);
            if (c == 0) continue;                                       /* the loop test ends it */
            mem_write16(ctx, f + DT_GLYPH, (u16)c);
            str++; ctx->gpr[27] = str;
            if (mem_read32(ctx, f + DT_TWO_BYTE) != 0 && ((c & 0xE0) == 0x80 || (c & 0xE0) == 0xE0)) {
                mem_write16(ctx, f + DT_GLYPH, (u16)(((c << 8) & 0xFF00) | mem_read8(ctx, str)));
                str++; ctx->gpr[27] = str;
            }
        }
        const u32 ch = mem_read16(ctx, f + DT_GLYPH);
        if (ch == 0xA) {
            if (mode != 0) continue;
            if (mem_read32(ctx, GAME_FONT_VERTICAL) != 0) {
                const f32 step = pool(ctx, POOL_VERT_STEP);
                set_both(ctx, 30, fa(ctx->fpr[30], step));
                set_both(ctx, 28, fs(ctx->fpr[28], step));
            } else {
                set_both(ctx, 29, fa(ctx->fpr[29], ctx->fpr[31]));
                set_both(ctx, 30, g_f32(ctx, pos));
            }
            continue;
        }
        const f32 minimum = pool(ctx, POOL_MIN_ROOM);
        if (ctx->fpr[28] < (f64)minimum || ctx->fpr[28] == (f64)minimum) { result = 0; ctx->gpr[30] = 0; continue; }
        /* character code -> glyph index and width class */
        const u32 glyph = guest_call(ctx, PSO3_SJIS_ToGlyphIndex, ch);
        mem_write16(ctx, f + DT_GLYPH, (u16)glyph);
        const u32 cls = guest_call(ctx, PSO3_Text_GetCharWidthClass, glyph & 0xFFFF);
        ctx->gpr[31] = cls;
        const f32 w = byte_single(ctx, f + DT_WIDTH_A, cls & 0xFF, false);
        if ((f64)fa(ctx->fpr[30], w) > (f64)g_f32(ctx, GAME_FONT_WRAP_X)) {
            set_both(ctx, 30, g_f32(ctx, pos));
            set_both(ctx, 29, fa(ctx->fpr[29], ctx->fpr[31]));
        }
        /* a space only advances */
        if (mem_read16(ctx, f + DT_GLYPH) == 0x20) { advance(ctx, f, cls, true); continue; }
        st_f32(ctx, f + DT_QUAD, (f32)ctx->fpr[30]);
        st_f32(ctx, f + DT_QUAD + QUAD_Y0, (f32)ctx->fpr[29]);
        guest_call(ctx, PSO3_Font_SetGlyphQuadWidth, cls, f + DT_QUAD);
        if (cut_to_room(ctx, f, cls)) { result = 0; ctx->gpr[30] = 0; }
        /* clip-window test, then set up, clip, scale and draw the sprite quad */
        bool draw = true;
        if (mem_read32(ctx, GAME_FONT_CLIP) != 0)
            draw = guest_call(ctx, PSO3_Geometry_PointInBox, mem_read32(ctx, GAME_FONT_WINDOW), f + DT_QUAD) != 0;
        if (draw) {
            guest_call(ctx, PSO3_Font_SetupGlyphSprite, mem_read16(ctx, f + DT_GLYPH), f + DT_QUAD, mem_read32(ctx, f + DT_COLOUR));
            guest_call(ctx, PSO3_Font_SetGlyphQuadWidth, cls, f + DT_QUAD);
            cut_to_room(ctx, f, cls);
            if (mem_read32(ctx, GAME_FONT_CLIP) != 0) guest_call(ctx, PSO3_Sprite_ClipToWindowRect, mem_read32(ctx, GAME_FONT_WINDOW), f + DT_QUAD);
            guest_call(ctx, PSO3_Window_ScaleRect, mem_read32(ctx, GAME_FONT_WINDOW), f + DT_QUAD);
            set_both(ctx, 1, g_f32(ctx, GAME_FONT_Z));
            guest_call(ctx, PSO3_Nj_DrawSpriteQuad, f + DT_QUAD);
        }
        advance(ctx, f, cls, false);
    }
    guest_call(ctx, PSO3_Nj_End2D_Thunk);
out:
    ctx->gpr[3] = result;
    for (u32 r = 28; r <= 31; r++) {
        ctx->ps1[r] = g_f32(ctx, f + DT_SAVE_FPR28 + (r - 28) * 0x10 + 0xC);
        ctx->fpr[r] = sf[r - 28];
    }
    for (u32 r = 26; r <= 31; r++) ctx->gpr[r] = s[r - 26];
    port_frame_leave(ctx, 0xA0);
}

/* PSO3_Font_DrawString(text, colour, flags, f1 x, f2 y, f3 z) (original: 0x800A2C18) -> 0 for an
 * empty string, else what Nj_End2D_Thunk leaves in r3. A simpler drawer than Font_DrawText: no
 * room or wrapping. The glyph quad's corners live in the frame (+0x40 x / +0x44 y ...). Flags: 4 =
 * escape codes may change the colour, 8 = a newline resets it to `colour`, 1 = newline moves x by
 * the pool step (vertical text) instead of the next line (x back, y + the pool's line height),
 * 2 = the quad's two corners go through the current matrix (Nj_CalcPoint at depth = the pool's z)
 * before the draw. Space only advances x by the pool step; other glyphs are drawn at depth z
 * (Nj_DrawSpriteQuad) and advance x by their width class. Blend src-alpha, one 2D begin / end. */
void port_Font_DrawString(CPUState* ctx) {
    u32 str = ctx->gpr[3];
    const u32 colour = ctx->gpr[4], flags = ctx->gpr[5];
    const f64 x0 = ctx->fpr[1], y0 = ctx->fpr[2], z = ctx->fpr[3];
    const u32 f = port_frame_enter(ctx, 0xB0);
    port_save_fpr(ctx, f + DS_SAVE_FPR31, 31); port_save_fpr(ctx, f + DS_SAVE_FPR30, 30);
    const f64 s30 = ctx->fpr[30], s31 = ctx->fpr[31];
    u32 s[7];
    for (u32 r = 25; r <= 31; r++) { mem_write32(ctx, f + DS_SAVE_GPR25 + (r - 25) * 4, ctx->gpr[r]); s[r - 25] = ctx->gpr[r]; }
    ctx->gpr[26] = str; ctx->gpr[25] = flags; ctx->gpr[27] = colour;
    ctx->fpr[30] = x0; ctx->fpr[31] = z;                                /* fmr: ps0 only */
    mem_write32(ctx, f + DS_COLOUR, colour);
    mem_write32(ctx, f + DS_TWO_BYTE, 0);
    ctx->gpr[3] = 0;
    if (mem_read8(ctx, str) != 0) {
        if (mem_read32(ctx, GAME_FONT_SINGLE_BYTE_OK) == 0) mem_write32(ctx, f + DS_TWO_BYTE, 1);
        st_f32(ctx, f + DS_X, (f32)x0);
        st_f32(ctx, f + DS_Y, (f32)y0);
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
        guest_call(ctx, PSO3_Nj_Begin2DAndSetSprite, 0);
        ctx->gpr[31] = flags & 4; ctx->gpr[30] = flags & 8; ctx->gpr[29] = flags & 1; ctx->gpr[28] = flags & 2;
        const f32 step = pool(ctx, POOL_STEP_X);
        while (mem_read8(ctx, str) != 0) {
            str = guest_call(ctx, PSO3_TNECFontEORFunction_ParseEscapeCodes, str, f + DS_TWO_BYTE, (flags & 4) ? f + DS_COLOUR : 0, f + DS_GLYPH);
            ctx->gpr[26] = str;
            if (mem_read16(ctx, f + DS_GLYPH) == 0) {
                const u32 c = mem_read8(ctx, str);
                if (c == 0) continue;
                str++; ctx->gpr[26] = str;
                u32 hi = 0, lo = c;
                if (mem_read32(ctx, f + DS_TWO_BYTE) != 0 && ((c & 0xE0) == 0x80 || (c & 0xE0) == 0xE0)) {
                    hi = c; lo = mem_read8(ctx, str);
                    str++; ctx->gpr[26] = str;
                }
                mem_write16(ctx, f + DS_GLYPH, (u16)((hi << 8) | lo));
            }
            const u32 ch = mem_read16(ctx, f + DS_GLYPH);
            if (ch == 0xA) {
                if (flags & 8) mem_write32(ctx, f + DS_COLOUR, colour);
                if (flags & 1) st_f32(ctx, f + DS_X, fa(g_f32(ctx, f + DS_X), step));
                else {
                    const f32 y = g_f32(ctx, f + DS_Y);
                    st_f32(ctx, f + DS_X, (f32)x0);
                    st_f32(ctx, f + DS_Y, fa(y, pool(ctx, POOL_LINE_HEIGHT)));
                }
                continue;
            }
            if (ch == 0x20) { st_f32(ctx, f + DS_X, fa(g_f32(ctx, f + DS_X), step)); continue; }
            const u32 glyph = guest_call(ctx, PSO3_SJIS_ToGlyphIndex, ch);
            mem_write16(ctx, f + DS_GLYPH, (u16)glyph);
            const u32 cls = guest_call(ctx, PSO3_Font_SetupGlyphSprite, glyph & 0xFFFF, f + DS_X, mem_read32(ctx, f + DS_COLOUR));
            ctx->gpr[25] = cls;
            guest_call(ctx, PSO3_Font_SetGlyphQuadWidth, cls, f + DS_X);
            if (flags & 2) {
                const u32 dz = mem_read32(ctx, GUEST_R2 - POOL_DEPTH);
                guest_call(ctx, PSO3_Struct20_CopyFloats, f + DS_BOX, f + DS_X);
                mem_write32(ctx, f + DS_PT, mem_read32(ctx, f + DS_X)); mem_write32(ctx, f + DS_PT + 4, mem_read32(ctx, f + DS_Y));
                mem_write32(ctx, f + DS_PT + 8, dz);
                guest_call(ctx, PSO3_Nj_CalcPoint, 0, f + DS_PT, f + DS_PT);
                const u32 px = mem_read32(ctx, f + DS_PT), py = mem_read32(ctx, f + DS_PT + 4);
                const u32 qx = mem_read32(ctx, f + DS_X1), qy = mem_read32(ctx, f + DS_Y1);
                mem_write32(ctx, f + DS_BOX, px); mem_write32(ctx, f + DS_BOX + 4, py);
                mem_write32(ctx, f + DS_PT, qx); mem_write32(ctx, f + DS_PT + 4, qy); mem_write32(ctx, f + DS_PT + 8, dz);
                guest_call(ctx, PSO3_Nj_CalcPoint, 0, f + DS_PT, f + DS_PT);
                mem_write32(ctx, f + DS_BOX + 8, mem_read32(ctx, f + DS_PT)); mem_write32(ctx, f + DS_BOX + 0xC, mem_read32(ctx, f + DS_PT + 4));
                ctx->fpr[1] = z;                                        /* fmr: ps0 only */
                guest_call(ctx, PSO3_Nj_DrawSpriteQuad, f + DS_BOX);
            } else {
                ctx->fpr[1] = z;
                guest_call(ctx, PSO3_Nj_DrawSpriteQuad, f + DS_X);
            }
            const f32 w = byte_single(ctx, f + DS_WIDTH_TMP, cls & 0xFF, false);
            st_f32(ctx, f + DS_X, fa(g_f32(ctx, f + DS_X), w));
        }
        guest_call(ctx, PSO3_Nj_End2D_Thunk);
    }
    ctx->ps1[31] = g_f32(ctx, f + DS_SAVE_FPR31 + 0xC); ctx->fpr[31] = s31;
    ctx->ps1[30] = g_f32(ctx, f + DS_SAVE_FPR30 + 0xC); ctx->fpr[30] = s30;
    for (u32 r = 25; r <= 31; r++) ctx->gpr[r] = s[r - 25];
    port_frame_leave(ctx, 0xB0);
}

/* ---- the glyph cache lookup, the glyph sprite ---- */

static void stmw_t(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }
static void lmw_t(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }
static f32 t_fm(f64 a, f64 b) { return (f32)(a * b); }
static f64 t_fmadds(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, false, false, &r)) r = (f64)(f32)(a * c + b);
    return r;
}

/* The glyph cache (GAME_FONT_CACHE): 10-byte entries {+0 u16 character, +2 u8 width class,
 * +3 u8 generation, +4 u8 texture page, +5 / +6 u8 cell x / y}. A character is looked for in its
 * two hash slots (char & 0x7F, and that + 0x80 entries), then in 0x1F overflow entries (+0xA00),
 * then in all 0x100. An entry of an old generation (neither GAME_FONT_GEN nor the one before) is
 * re-rasterised for the character on the spot; one of the previous generation is remembered as the
 * fallback. */

/* glyph cache entry layout and slots (offsets from GAME_FONT_CACHE / an entry) */
enum {
    FC_ENTRY_SIZE = 0xA,   /* bytes per entry */
    FC_ALT_SLOT = 0x500,   /* the second hash slot: 0x80 entries on */
    FC_OVERFLOW = 0xA00,   /* the 0x1F overflow entries */
    FC_BLANK = 0xB36,      /* the blank entry */
    FCE_WIDTH = 2,         /* u8 width class */
    FCE_GEN = 3,           /* u8 generation */
    FCE_PAGE = 4,          /* u8 texture page */
    FCE_CELL_X = 5         /* u8 cell x, +6 cell y */
};

/* PSO3_FontCache_CheckGeneration(ch, entry, *fallback) (original: 0x800A2924): 1 when the entry was
 * stale and now holds ch (Text_BuildCharWidthTable rasterised it); 0 when it is current, or of the
 * previous generation (then the first such becomes *fallback) */
void port_FontCache_CheckGeneration(CPUState* ctx) {
    const u32 ch = ctx->gpr[3], e = ctx->gpr[4], fb = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    const u32 gen = mem_read8(ctx, GAME_FONT_GEN), eg = mem_read8(ctx, e + FCE_GEN);
    u32 r = 0;
    if (eg == gen) r = 0;
    else if (eg == ((gen - 1) & 0xFF)) {
        if (mem_read32(ctx, fb) == 0) mem_write32(ctx, fb, e);
    } else {
        guest_call(ctx, PSO3_Text_BuildCharWidthTable, ch, e, fb);
        r = 1;
    }
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* PSO3_FontCache_TestGeneration(ch) (original: 0x800A2988): the cache entry for ch, made current -
 * found, re-used from a stale entry, or the remembered previous-generation one re-rasterised; with
 * none of those the blank entry (+0xB36) */
void port_FontCache_TestGeneration(CPUState* ctx) {
    const u32 ch = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[4];
    stmw_t(ctx, f + 0x10, 28, s);
    ctx->gpr[31] = ch;
    mem_write32(ctx, f + 8, 0);
    const u32 c16 = ch & 0xFFFF;
    u32 base = mem_read32(ctx, GAME_FONT_CACHE), r;
    const u32 slot = base + (ch & 0x7F) * FC_ENTRY_SIZE;
    ctx->gpr[30] = slot;
    if (mem_read16(ctx, slot) == c16) { r = slot; goto done; }
    if (mem_read16(ctx, slot + FC_ALT_SLOT) == c16) { r = slot + FC_ALT_SLOT; goto done; }
    if (guest_call(ctx, PSO3_FontCache_CheckGeneration, ch, slot, f + 8) != 0) { r = slot; goto done; }
    if (guest_call(ctx, PSO3_FontCache_CheckGeneration, ch, slot + FC_ALT_SLOT, f + 8) != 0) { r = slot + FC_ALT_SLOT; goto done; }
    for (u32 pass = 0; pass < 2; pass++) {
        u32 e = pass == 0 ? mem_read32(ctx, GAME_FONT_CACHE) + FC_OVERFLOW : mem_read32(ctx, GAME_FONT_CACHE);
        const u32 n = pass == 0 ? 0x1F : 0x100;
        ctx->gpr[30] = c16; ctx->gpr[28] = 0; ctx->gpr[29] = e;
        for (u32 i = 0; i < n; i++, e += FC_ENTRY_SIZE) {
            ctx->gpr[28] = i; ctx->gpr[29] = e;
            if (mem_read16(ctx, e) == c16) { r = e; goto done; }
            if (guest_call(ctx, PSO3_FontCache_CheckGeneration, ch, e, f + 8) != 0) { r = e; goto done; }
        }
        ctx->gpr[28] = n; ctx->gpr[29] = e;
    }
    {
        const u32 fb = mem_read32(ctx, f + 8);
        if (!fb) r = mem_read32(ctx, GAME_FONT_CACHE) + FC_BLANK;
        else {
            guest_call(ctx, PSO3_Text_BuildCharWidthTable, ch, fb);
            r = mem_read32(ctx, f + 8);
        }
    }
done:
    lmw_t(ctx, 28, s);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/* PSO3_Font_SetupGlyphSprite(ch, sprite, colour) (original: 0x800A2AF8): the glyph's cache entry
 * (made current: generation = GAME_FONT_GEN), its texture page and the colour set, the sprite's
 * texel offset (+0x10 / +0x14) = its cell x / y x the cell size (pool r2-0x6DE0); returns its width
 * class */
void port_Font_SetupGlyphSprite(CPUState* ctx) {
    const u32 ch = ctx->gpr[3], spr = ctx->gpr[4], col = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[3];
    stmw_t(ctx, f + 0x24, 29, s);
    ctx->gpr[29] = spr; ctx->gpr[30] = col;
    const u32 e = guest_call(ctx, PSO3_FontCache_TestGeneration, ch);
    ctx->gpr[31] = e;
    mem_write8(ctx, e + FCE_GEN, mem_read8(ctx, GAME_FONT_GEN));
    guest_call(ctx, PSO3_Nj_SetSpriteTexAndColor, mem_read8(ctx, e + FCE_PAGE), col);
    const f64 cell = (f64)pool(ctx, POOL_TEXEL);
    for (u32 i = 0; i < 2; i++) {
        const u32 v = mem_read8(ctx, e + FCE_CELL_X + i);
        mem_write32(ctx, f + 8 + 8 * i, MAGIC_I2F_HI); mem_write32(ctx, f + 0xC + 8 * i, v);
        st_f32(ctx, spr + QUAD_U0 + 4 * i, t_fm((f64)(f32)(f64)v, cell));
        set_both(ctx, 0, (f64)t_fm((f64)(f32)(f64)v, cell));
    }
    set_both(ctx, 1, cell);
    const u32 cls = mem_read8(ctx, e + FCE_WIDTH);
    lmw_t(ctx, 29, s);
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = cls;
}

/* PSO3_Font_SetGlyphQuadWidth(width, quad) (original: 0x800A2324): a glyph quad {x0, y0, x1, y1,
 * u0, v0, u1, v1} completed from its origin: x1 = x0 + width, y1 = y0 + the cell height (pool
 * r2-0x6DE4), u1 = u0 + width x the texel size (r2-0x6DE0, fmadds), v1 = v0 + r2-0x6DDC. A leaf with
 * a 0x20 frame holding the 0x4330 magic words. */
void port_Font_SetGlyphQuadWidth(CPUState* ctx) {
    const u32 w = ctx->gpr[3] & 0xFF, q = ctx->gpr[4];
    const u32 f = ctx->gpr[1] - 0x20;
    mem_write32(ctx, f, ctx->gpr[1]);
    mem_write32(ctx, f + 0xC, w); mem_write32(ctx, f + 8, MAGIC_I2F_HI);
    mem_write32(ctx, f + 0x14, w); mem_write32(ctx, f + 0x10, MAGIC_I2F_HI);
    const f64 wf = (f64)(f32)(f64)w;
    st_f32(ctx, q + QUAD_X1, fa((f64)g_f32(ctx, q + QUAD_X0), wf));
    st_f32(ctx, q + QUAD_Y1, fa((f64)pool(ctx, POOL_CELL_H), (f64)g_f32(ctx, q + QUAD_Y0)));
    st_f32(ctx, q + QUAD_U1, (f32)t_fmadds(ctx, wf, (f64)pool(ctx, POOL_TEXEL), (f64)g_f32(ctx, q + QUAD_U0)));
    st_f32(ctx, q + QUAD_V1, fa((f64)pool(ctx, POOL_V_SPAN), (f64)g_f32(ctx, q + QUAD_V0)));
}

/* ---- text escape codes, Shift-JIS to glyph index, character width class ---- */

/* the special glyph codes of the escape letters B S R I M F X O D u d l r (TAB + letter) */
static u32 esc_glyph(u32 c) {
    switch (c) {
    case 'B': return 0xF065; case 'S': return 0xF066; case 'R': return 0x819C; case 'I': return 0x8187;
    case 'M': return 0x8189; case 'F': return 0x818A; case 'X': return 0x817E; case 'O': return 0x819B;
    case 'D': return 0x8145; case 'u': return 0x81AA; case 'd': return 0x81AB; case 'l': return 0x81A9;
    case 'r': return 0x81A8;
    }
    return 0;
}

/* PSO3_TNECFontEORFunction_ParseEscapeCodes(p, *flag, *colour, *glyph) (original: 0x800A2068): the
 * TAB escapes at p, consumed while p points at a TAB. TAB J / TAB E: *flag = 1 / 0. TAB C + G: the
 * party-name colour (TNECFontEORFunction_GetPartyNameColor), C + a: the pool word r2-0x6DE8, C + 0-9:
 * GAME_TEXT_COLOURS[digit] (to *colour when given). TAB + one of B S R I M F X O D u d l r: *glyph =
 * its special glyph code (when given) and the text after it is returned at once. Anything else stops
 * the scan with p at that letter (an unknown C colour leaves p at the colour character). *glyph is
 * cleared first. Returns the text position after the escapes. */
void port_TNECFontEORFunction_ParseEscapeCodes(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    const u32 flag = ctx->gpr[4], col = ctx->gpr[5], glyph = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[4];
    stmw_t(ctx, f + 0x10, 28, s);
    ctx->gpr[29] = flag; ctx->gpr[30] = col; ctx->gpr[31] = glyph;
    if (glyph) mem_write16(ctx, glyph, 0);
    u32 r;
    for (;;) {
        ctx->gpr[28] = p;
        if (mem_read8(ctx, p) != 9) { r = p; break; }
        p++;
        const u32 c = (u32)(s32)(int8_t)mem_read8(ctx, p);
        ctx->gpr[28] = p;
        if (c - 0x42 > 0x33) continue;                       /* not a letter B..u: stop at it */
        if (c == 'J' || c == 'E') { p++; mem_write32(ctx, flag, c == 'J' ? 1 : 0); continue; }
        if (c == 'C') {
            p++;
            const u32 k = mem_read8(ctx, p);
            const s32 ks = (s32)(int8_t)k;
            if (ks == 'G') {
                if (col) mem_write32(ctx, col, guest_call(ctx, PSO3_TNECFontEORFunction_GetPartyNameColor, k));
                p++;
            } else if (ks == 'a') {
                if (col) mem_write32(ctx, col, mem_read32(ctx, GUEST_R2 - POOL_COLOUR_A));
                p++;
            } else if (ks >= '0' && ks <= '9') {
                if (col) mem_write32(ctx, col, mem_read32(ctx, GAME_TEXT_COLOURS + (u32)(ks - '0') * 4));
                p++;
            }
            continue;
        }
        const u32 g = esc_glyph(c);
        if (g) {
            if (glyph) mem_write16(ctx, glyph, (u16)g);
            r = p + 1;
            break;
        }
        /* any other letter: the scan goes on at it (it is not a TAB, so it stops) */
    }
    lmw_t(ctx, 28, s);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/* PSO3_SJIS_ToGlyphIndex(code) (original: 0x800A2700): a character code to the font's glyph index.
 * Codes with bit 7 set are first decremented (16 bits); below 0x9F as is; below 0x8140 - 0x1F; the
 * Shift-JIS rows 0x81-0x88 by per-range offsets; the kanji rows (from 0x889E, 0xE0-0xEF moved down by
 * 0x4000) at 0xBC per lead byte minus the 0x44 unused trail codes; 0xF040 and up + 0xB1B. All in the
 * original's 32-bit arithmetic (a code above 16 bits keeps its high bits on some paths). */
void port_SJIS_ToGlyphIndex(CPUState* ctx) {
    u32 r3 = ctx->gpr[3];
    if (r3 & 0x80) r3 = ((r3 & 0xFFFF) - 1) & 0xFFFF;
    const u32 v = r3 & 0xFFFF;
    if (v < 0x9F) { ctx->gpr[3] = r3; return; }
    if (v < 0x8140) { ctx->gpr[3] = r3 - 0x1F; return; }
    static const u32 lim[7] = { 0x824F, 0x829E, 0x8340, 0x839E, 0x8440, 0x849E, 0x889E };
    static const u32 add[7] = { 0x5EC0, 0x5E6E, 0x5E6B, 0x5E1C, 0x5E15, 0x5DAB, 0x5D9F };
    for (u32 i = 0; i < 7; i++) if (v < lim[i]) { ctx->gpr[3] = r3 + add[i]; return; }
    if (v >= 0xF040) { ctx->gpr[3] = r3 + 0xB1B; return; }
    if (v > 0xA000) r3 -= 0x4000;
    const u32 lead = (((r3 & 0xFFFF) - 0x8800) >> 8) & 0xFF;
    ctx->gpr[3] = ((r3 - lead * 0x44) & 0xFFFF) + 0x59BF;
}

/* PSO3_Text_GetCharWidthClass(ch) (original: 0x800A2678): below 0x21 class 9, above 0xDF 0x12, else
 * the low byte of GAME_CHAR_WIDTH_CLASS[ch - 0x21] */
void port_Text_GetCharWidthClass(CPUState* ctx) {
    const u32 c = ctx->gpr[3], v = c & 0xFFFF;
    if (v < 0x21) { ctx->gpr[3] = 9; return; }
    if (v > 0xDF) { ctx->gpr[3] = 0x12; return; }
    ctx->gpr[3] = mem_read32(ctx, GAME_CHAR_WIDTH_CLASS + (((c - 0x21) << 2) & 0x0003FFFCu)) & 0xFF;
}
