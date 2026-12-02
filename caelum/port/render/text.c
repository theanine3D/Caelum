/* text.c - render: 15 port(s), split out of hand_drwa.c, hand_drwb.c, hand_rnda.c, hand_scrb.c, hand_scrd.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"


#include "layout.h"


/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

#include <stdlib.h>

#include <stdio.h>

  /* (p) */
static const u32 K_scrb_SysFreeIfNotNull = PSO3_SysFreeIfNotNull_8002C674;

/* File server task record fields (the record at SMALL_DATA(-0x5C00)) */
enum {
    FST_FLAGS = 0x00,      /* FSF_* bits */
    FST_NAME = 0x08,       /* file name */
    FST_DEST = 0x28,       /* destination buffer */
    FST_BYTES = 0x2C,      /* size in bytes */
    FST_SECTORS = 0x30,    /* size in sectors */
    FST_TEXLIST = 0x3C,    /* gvr texture list */
    FST_BML = 0x64,
};

enum { FSF_STARTED = 0x100, FSF_CANCEL = 0x200, FSF_GVR = 0x02, FSF_BML = 0x04 };

/* ---- the "TGStream" reader: a small stream record (0x2C bytes) the loaders below build on the stack.
 *   +0x00 char[0x20] name   +0x20 ADXF handle   +0x24 flag (0 = stream buffer in use)
 *   +0x28 AFS entry (0x30-byte record in the archive table) or 0 for a plain file */
enum { TGS_HANDLE = 0x20, TGS_FLAG = 0x24, TGS_ENTRY = 0x28 };

enum { AFS_ENTRY_SIZE = 0x30, AFS_ENTRY_SECTOR = 0x20, AFS_ENTRY_BYTES = 0x24, AFS_ENTRY_RAWSIZE = 0x28 };

  /* the keyboard state record */
static const u32 K_scrb_Nj_ReleaseTexture  = PSO3_Nj_ReleaseTexture_803887F4;

/* light state record at K_scrb_LightState */
enum {
    TLIGHT_DIR = 0x00,        /* normalised direction vector (3 floats) */
    TLIGHT_DIR2 = 0x0C,       /* direction vector used for the GX / Nj light (3 floats) */
    TLIGHT_B = 0x18,          /* 3 floats copied from source +0x18 */
    TLIGHT_COLOR = 0x28,      /* light colour r,g,b (3 floats) */
    TLIGHT_C = 0x38,          /* 3 floats copied from source +0x38 */
};

  /* 14 button masks, index = hold counter slot */

/* pad record fields (0x50-byte record) */
enum {
    PAD_HELD = 0x48,        /* buttons held this frame */
    PAD_PRESSED = 0x4C,     /* buttons newly pressed this frame */
    PAD_COUNTERS = 0x2C,    /* 14 s16 hold counters, one per entry of the repeat mask table */
};

/* CARD result codes used by the mount logic */
enum {
    CARD_READY = 0, CARD_BUSY = -1, CARD_WRONGDEVICE = -2, CARD_NOCARD = -3,
    CARD_BROKEN = -6, CARD_NOFILE = -4, CARD_IOERROR = -5,
};

     /* size of the decrypted character image */

/* class of a CARD result code, as the original's compare trees group them */
enum { CARDC_OTHER, CARDC_DONE, CARDC_BUSY, CARDC_BROKEN, CARDC_WRONG };

  /* radians -> 16-bit angle units */

/* pad record fields (0x50 bytes, see PadState_ResetAll) */
enum {
    PADR_HELD_RAW = 0x00,    /* buttons from the raw pad, 0x04 pressed, 0x08 released, 0x0C repeat */
    PADR_TRIG_L = 0x10,      /* left / right analog trigger (u16) */
    PADR_TRIG_R = 0x12,
    PADR_STICK_X = 0x14,     /* main stick x, y; C-stick x, y (s16) */
    PADR_STICK_Y = 0x16,
    PADR_CSTICK_X = 0x18,
    PADR_CSTICK_Y = 0x1A,
    PADR_ANGLE_MAIN = 0x1C,  /* stick angle (16-bit units) */
    PADR_ANGLE_C = 0x20,
    PADR_MAG_MAIN = 0x24,    /* stick magnitude 0..max (float) */
    PADR_MAG_C = 0x28,
    PADR_PREV_HELD = 0x48,   /* masked held buttons */
    PADR_PREV_PRESSED = 0x4C
};

/* Skipped functions: none - all 134 functions of the scrb list are ported above. */

/* ---- callee addresses ---- */
static const u32 K_TObject_Ctor        = PSO3_TObject_Ctor_80134A60;

static const u32 K_Heap_Alloc          = PSO3_Heap_Alloc_80134514;

static const u32 K_memmove             = SDK_memmove;

/* =====================================================================================
 *  Item trade state (r13-0x4D4D state byte, r13-0x4D50 flag halfword, r13-0x4D48 timer)
 * ===================================================================================== */
enum {
    TRADE_STATE = -0x4d4d,       /* s8 trade state */
    TRADE_FLAGS = -0x4d50,       /* u16 flag bits */
    TRADE_TIMER = -0x4d48,       /* frames waited for the other side */
    TRADE_PEER  = -0x4d4e,       /* s8 peer slot */
    TRADE_WIN   = -0x4d40        /* the trade window object */
};

enum { NAME_GUILDCARD = G_STR_CARD_GUILD_FALLBACK, NAME_CHARACTER = G_CF_FILE_REC, NAME_SYSTEM = G_STR_CARD_SYSTEM };

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

/* =====================================================================================
 *  Card text, single-player file select, small buffers, PRS stream core
 * ===================================================================================== */
static const u32 K_ADXF_Open           = SDK_ADXF_Open;

static const u32 K_ADXF_Seek           = SDK_ADXF_Seek;

static const u32 K_ADXF_ReadNw         = SDK_ADXF_ReadNw;

static const u32 K_ADXF_GetStat        = SDK_ADXF_GetStat;

static const u32 K_ADXF_Close          = SDK_ADXF_Close;

static const u32 K_TCardPsoText2_GetTextBuffer = PSO3_TCardPsoText2_GetTextBuffer;

static const u32 K_TCardPsoText2_SplitLines = PSO3_TCardPsoText2_SplitLines;

static const u32 K_TCardPsoText2_Reset = PSO3_TCardPsoText2_Reset_802C9334;

static const u32 K_TCardTextMan_Ctor   = PSO3_TCardTextMan_Ctor;

static const u32 K_TextBox_AdvanceGlyph_Thunk = PSO3_TextBox_AdvanceGlyph_Thunk;

static const u32 K_TextBox_AdvanceGlyph = PSO3_TextBox_AdvanceGlyph;

static const u32 K_Text_AppendShift    = PSO3_Text_AppendShift;

static const u32 K_Text_AdvanceChar    = PSO3_Text_AdvanceChar;

static const u32 K_Text_AdvanceCharAlt = PSO3_Text_AdvanceCharAlt;

static const u32 K_Text_BackspaceChar  = PSO3_Text_BackspaceChar;

static const u32 K_SJIS_ToGlyphIndex   = PSO3_SJIS_ToGlyphIndex_800A2700;

static const u32 K_Text_GetCharWidthClass = PSO3_Text_GetCharWidthClass_800A2678;

static const u32 K_Nj_Begin2D           = PSO3_Nj_Begin2D_8038D610;

static const u32 K_Nj_End2D             = PSO3_Nj_End2D_8038D650;

static const u32 K_Nj_SetSpriteTexAndColor = PSO3_Nj_SetSpriteTexAndColor_8038D904;

 /* (tex, rgba) */
static const u32 K_Nj_DrawSpriteQuad    = PSO3_Nj_DrawSpriteQuad_8038D670;

   /* (quad, f1 scale) */
static const u32 K_TObjPlayer_GetBySlot = PSO3_TObjPlayer_GetBySlot_800D7910;

static const u32 K_TObjPlayer_IsFlag30_2000000 = PSO3_TObjPlayer_IsFlag30_2000000;

static const u32 K_Vec3_Copy            = PSO3_Vec3_Copy_8000EF4C;

   /* (dst, src) */
static const u32 K_Nj_PushMatrixFrom    = PSO3_Nj_PushMatrixFrom_80387E78;

static const u32 K_Nj_PushMatrix        = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix         = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Nj_RotateX           = PSO3_Nj_RotateX_80387D2C;

   /* (0, angle) */
static const u32 K_Nj_RotateY           = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_RotateZ           = PSO3_Nj_RotateZ_80387920;

static const u32 K_Nj_CalcVector        = PSO3_Nj_CalcVector_80387438;

   /* (0, in, out) */
static const u32 K_Nj_Vec3_Dot          = PSO3_Nj_Vec3_Dot_80387044;

   /* (a, b) -> f1 */
static const u32 K_Nj_ProjectToScreen   = PSO3_Nj_ProjectToScreen_803873A0;

   /* (0, in3, out2) */
static const u32 K_SplitScreen_IsActive = PSO3_SplitScreen_IsActive_800C64F0;

static const u32 K_Global5DAE_Get       = PSO3_TFontSmallHelp_GetGlobal5DAE;

   /* lha r13-0x5dae */
static const u32 K_Global5DAC_Get       = PSO3_TFontSmallHelp_GetGlobal5DAC;

   /* lha r13-0x5dac */
static const u32 K_GetGlobal5DA4OrZeroB = PSO3_GetGlobal5DA4OrZeroB;

   /* -> f1 */
static const u32 K_GetGlobal5DA4OrZeroA = PSO3_GetGlobal5DA4OrZeroA;

   /* -> f1 */
static const u32 K_cvt_fp2unsigned      = SDK___cvt_fp2unsigned;

   /* f1 -> r3 */
static const u32 K_Battle_GetLocalPlayerIndexEx = PSO3_Battle_GetLocalPlayerIndexEx_800C66E0;

static const u32 K_Global_GetFloat4fa4  = PSO3_Global_GetFloat4fa4;

   /* -> f1 */
static const u32 K_FontSmall_DrawString = PSO3_FontSmall_DrawString;

   /* (rgba, str, f1 x, f2 y, f3 scale) */
static const u32 K_Lobby_GetNthPlayerSlot = PSO3_Lobby_GetNthPlayerSlot;

static const u32 K_Scene_IsSubInList803f02e4 = PSO3_Scene_IsSubInList803f02e4;

static const u32 K_Nj_SetTexListViaThunk2 = PSO3_Nj_SetTexListViaThunk2;

static const u32 K_FontSmallTask_GetScaleForAspect = PSO3_TFontSmallTask_GetScaleForAspect;

 /* (this) -> f1 */
static const u32 K_FontSmall_BuildGlyphQuad = PSO3_FontSmall_BuildGlyphQuad;

 /* (code, quad) */
static const u32 K_Table_GetScaledInt   = PSO3_Table_GetScaledInt;

static const u32 K_Font_MeasureWidth = PSO3_Font_MeasureWidth_800A239C;

static const u32 K_Font_DrawStringDefaultScale = PSO3_Font_DrawStringDefaultScale;

/* ---- field offsets of the text objects below ---- */

/* TCardPsoText2 (the card text loader; also the player text-texture cache) */
enum {
    TCPT_ADXBUF = 0x20,      /* buffer the ADX read goes into (two 0x400-byte halves) */
    TCPT_ENTRIES = 0x24,     /* head of the entry list (most recently used first in the cache) */
    TCPT_CUR = 0x28,         /* entry being loaded (in the cache: the pinned entry) */
    TCPT_STATE = 0x2c,       /* TCPT_ST_* */
    TCPT_ADX = 0x30          /* ADXF handle of the open file, 0 when closed */
};

/* an entry of the TCardPsoText2 list */
enum {
    TCPE_KEY = 0x00,         /* id (-1 = free); bit 0 picks the half of the 0x800 file block */
    TCPE_LOADED = 0x04,      /* 0 = not loaded yet, 1 = text loaded */
    TCPE_NEXT = 0x08,
    TCPE_PREV = 0x0C
};

/* states of the loader (TCPT_STATE) */
enum { TCPT_ST_IDLE = 0, TCPT_ST_OPEN = 1, TCPT_ST_READING = 2, TCPT_ST_ABORT = 3 };

/* ADXF_GetStat results used here */
enum { ADXF_STAT_IDLE = 1, ADXF_STAT_READEND = 3 };

enum { TCPT_HALF_BYTES = 0x400 };                          /* bytes of text per entry */
#define TCPT_ADX_NAME_TABLE G_TCPT_ADX_NAME_TABLE                    /* char*[language]: the ADX file names of the card text */

/* TCardTextMan */
enum {
    TCTM_OWNER = 0x00,
    TCTM_VTABLE = 0x18,
    TCTM_ARR_A = 0x1c,       /* three arrays of 16 words: 0 */
    TCTM_ARR_B = 0x5c,       /* -1 */
    TCTM_ARR_C = 0x9c,       /* 0 */
    TCTM_SLOTS = 16,
    TCTM_SIZE = 0xdc
};

/* r13 globals */
enum {
    LANG_FONT_TEXLIST = -0x5A08,    /* u32 -> the language font's texture list */
    TCTM_GLOBAL = -0x3c30,          /* u32 -> the TCardTextMan */
    TCTM_OWNER_GLOBAL = -0x506c     /* u32 -> its owner */
};

/* text box (the buffer being typed into) */
enum {
    TBOX_BUF = 0x00,         /* u16* NUL-terminated glyph codes */
    TBOX_CURSOR = 0x04,      /* insertion index / number of codes */
    TBOX_LINE_WIDTH = 0x08,  /* width of a line */
    TBOX_HEIGHT = 0x0c,      /* box height (0 = no limit) */
    TBOX_MAX_COUNT = 0x14,   /* maximum number of characters */
    TBOX_LINE_HEIGHT = 0x14  /* y advance of a wrapped line */
};

/* special glyph codes the text box handles itself */
enum { TCODE_ADVANCE = 0x814A, TCODE_ADVANCE_ALT = 0x814B, TCODE_BACKSPACE = 0xFF20 };

/* TFontSmallHelp (floating help text over an object) */
enum {
    FSHELP_VTABLE = 0x18,
    FSHELP_POS = 0x1c,       /* f32[3] world position */
    FSHELP_SHIFT_X = 0x2c,   /* f32, half of it is taken off the screen x */
    FSHELP_TEXT = 0x30,      /* the string */
    FSHELP_RGB = 0x50,       /* colour without alpha */
    FSHELP_AGE = 0x54,       /* frames shown */
    FSHELP_DURATION = 0x58,  /* frames to show (<= 0: forever) */
    FSHELP_SLOT = 0x5c       /* owning player slot */
};

/* TFontSmallTask (the small-font task label) */
enum {
    FSTASK_POS = 0x1c,       /* f32[3] world position */
    FSTASK_OFS_X = 0x28,     /* f32 screen offset */
    FSTASK_OFS_Y = 0x2c,
    FSTASK_TEXT = 0x34,      /* the string */
    FSTASK_RGB = 0x44,       /* colour without alpha */
    FSTASK_LIFE = 0x48,      /* s32 timer, counts the fade */
    FSTASK_TOTAL = 0x4c,     /* s32 limit of the timer */
    FSTASK_ACTIVE = 0x54,    /* s16, 0 = nothing to draw */
    FSTASK_SLOT = 0x56       /* u16 player slot, 0xFFFF = any */
};

/* the camera object (GAME_CAMERA_OBJ) */
enum { CAMOBJ_POS = 0x178, CAMOBJ_ANGLE_X = 0x190, CAMOBJ_ANGLE_Y = 0x194, CAMOBJ_ANGLE_Z = 0x198 };

/* constant pool entries (offsets below GUEST_R2) the help / task labels use */
enum {
    HELP_POOL_MAX_DIST2 = 0x75a4,   /* f32 122500.0 (350^2): farthest distance squared */
    HELP_POOL_MIN_DOT = 0x75a8,     /* f32 0.0: the label must be in front of the camera */
    HELP_POOL_HALF = 0x75a0,        /* f32 0.5 */
    HELP_POOL_FADE_FRAMES = 0x759c, /* f32 6.0: frames of the fade */
    HELP_POOL_255 = 0x7594,         /* f32 255.0 */
    HELP_POOL_SIXTH = 0x7598,       /* f32 0.16666667 (1/6) */
    HELP_POOL_SCALE_BASE = 0x758c,  /* f32 0.1495: added to the float4fa4 global */
    HELP_POOL_SCALE_NUM = 0x7590,   /* f32 -1.0 */
    TASK_POOL_MAX_DIST2 = 0x7568,   /* f32 122500.0 */
    TASK_POOL_ZERO = 0x7564,        /* f32 0.0 */
    TASK_POOL_SCALE_BASE = 0x755c,  /* f32 0.1495 */
    TASK_POOL_SCALE_NUM = 0x7560,   /* f32 -1.0 */
    TASK_POOL_INF = 0x7558,         /* f32 +infinity (no fade) */
    TASK_POOL_ONE = 0x756c,         /* f32 1.0 */
    TASK_POOL_255 = 0x7554,         /* f32 255.0 */
    TASK_POOL_FADE_RATE = 0x7550,   /* f32 5.5 */
    OUTLINE_POOL_2 = 0x7C40         /* f32 2.0: outline offset in pixels */
};

/* the forward vector (0, 0, -1) the camera rotation is applied to */
#define FSHELP_VIEW_FORWARD LISADDI(-0x7fc1, -0x6850)      /* 0x803E97B0 */
#define FSTASK_VIEW_FORWARD LISADDI(-0x7fc1, -0x67e8)      /* 0x803E9818 */

#define COLOR_BLACK 0xFF000000u
#define COLOR_WHITE 0xFFFFFFFFu

/* Appends one glyph code to the text box buffer: Text_AppendShift(this), then stores the 16-bit code
 * at index +4 of the halfword array pointed to by +0 and increments +4. */
static void drwa_textbox_append(CPUState* ctx, u32 self, u32 code) {
    guest_call(ctx, K_Text_AppendShift, self);
    /* store the code at buffer[cursor], then move the cursor on */
    const u32 idx = g_u32(ctx, self + TBOX_CURSOR);
    g_w16(ctx, g_u32(ctx, self + TBOX_BUF) + idx * 2u, code);
    g_w32(ctx, self + TBOX_CURSOR, g_u32(ctx, self + TBOX_CURSOR) + 1);
}

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

       /* lfs fD, -off(r2) */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

       /* a single result / argument */
static f64 fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static f64 fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

static f64 fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }

static f64 fdivs(f64 a, f64 b) { return (f64)(f32)(a / b); }

static f64 fmadds(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}

static f64 fnmsubs(CPUState* c, f64 a, f64 m, f64 b) {         /* -(a * m - b) */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, true, true, &r)) r = (f64)(f32)(-(a * m - b));
    return r;
}

/* a signed int through the magic double: words (0x43300000, v ^ 0x80000000) go to `at`, the result is
 * the int as a single */
static f64 bias_s(CPUState* c, u32 at, u32 v) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v ^ 0x80000000u);
    return (f64)(f32)(f64)(s32)v;
}

/* an unsigned int through 2^52 (words 0x43300000, v) */
static f64 bias_u(CPUState* c, u32 at, u32 v) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v);
    return (f64)(f32)(f64)v;
}

/* rotate the camera-facing vector `vec` (3 floats in guest memory) by the camera's angles (camera
 * object pointer at SMALL_DATA(-0x5DB8): angles at +0x190 X, +0x194 Y, +0x198 Z), inside a pushed matrix */
static void camera_unrotate(CPUState* ctx, u32 vec) {
    /* push a fresh matrix, turn it by the camera angles (Y, X, Z) and run the vector through it */
    guest_call(ctx, K_Nj_PushMatrixFrom, LISADDI(-0x7fac, -0x2cc0));
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMOBJ_ANGLE_Y));
    guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMOBJ_ANGLE_X));
    guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMOBJ_ANGLE_Z));
    guest_call(ctx, K_Nj_CalcVector, 0, vec, vec);
    guest_call(ctx, K_Nj_PopMatrix);
}

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

/* PSO3_Texture_ReleaseAndFree2 (original: 0x8008D718, 19 instructions).
 * Releases the language font texture list at SMALL_DATA(-0x5A08) (when it holds textures) and frees it. */
void port_Texture_ReleaseAndFree2(CPUState* ctx) {
    const u32 list = g_u32(ctx, SMALL_DATA(LANG_FONT_TEXLIST));
    if (list != 0) {
        /* release the textures when the list holds any, then free the list and clear the global */
        const u32 head = g_u32(ctx, list);
        if (g_u32(ctx, head + 8) != 0) guest_call(ctx, K_scrb_Nj_ReleaseTexture, list);
        guest_call(ctx, K_scrb_SysFreeIfNotNull, g_u32(ctx, SMALL_DATA(LANG_FONT_TEXLIST)));
        g_w32(ctx, SMALL_DATA(LANG_FONT_TEXLIST), 0);
    }
}

/* PSO3_TCardPsoText2_Update(this) (original: 0x802C8E98, 108 ins): the card text loader's state
 * machine (state +0x2C).  0: finds the first entry of the list at +0x24 (entries: +0 id != -1, +4 == 0
 * not yet loaded, +8 next) and takes it (+0x28), state 1.  1: opens the language's ADX file
 * (name table 0x80480F58 by r13-0x5A04), seeks to (entry[0] - 1) / 2 when positive and starts the
 * non-blocking read into +0x20, state 2.  2: when the read is done (stat 3) copies the 0x400 text
 * bytes (the first or second half of the buffer, by bit 0 of entry[0]) into the text buffer, closes
 * the file, splits the lines, marks the entry loaded (+4 = 1) and returns to state 0.  3: aborts - the
 * open file is closed when its read is idle (stat 1) and the current entry reset.  Streams a file
 * (host-side I/O). */
void port_TCardPsoText2_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 state = g_s32(ctx, self + TCPT_STATE);
    if (state == TCPT_ST_IDLE) {
        /* idle: take the first entry that has an id and is not loaded yet */
        for (u32 e = g_u32(ctx, self + TCPT_ENTRIES); e != 0; e = g_u32(ctx, e + TCPE_NEXT)) {
            if (g_s32(ctx, e + TCPE_KEY) != -1 && g_s32(ctx, e + TCPE_LOADED) == 0) {
                g_w32(ctx, self + TCPT_CUR, e);
                g_w32(ctx, self + TCPT_STATE, TCPT_ST_OPEN);
                return;
            }
        }
    } else if (state == TCPT_ST_OPEN) {
        /* open the language's ADX file, skip to this entry's block and start the read */
        const u32 lang = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
        const u32 name = g_u32(ctx, TCPT_ADX_NAME_TABLE + (lang << 2));
        g_w32(ctx, self + TCPT_ADX, guest_call(ctx, K_ADXF_Open, name, 0));
        if (g_u32(ctx, self + TCPT_ADX) == 0) return;
        const s32 half = ((s32)g_u32(ctx, g_u32(ctx, self + TCPT_CUR)) - 1) / 2;
        if (half > 0) guest_call(ctx, K_ADXF_Seek, g_u32(ctx, self + TCPT_ADX), (u32)half, 0);
        guest_call(ctx, K_ADXF_ReadNw, g_u32(ctx, self + TCPT_ADX), 1, g_u32(ctx, self + TCPT_ADXBUF));
        g_w32(ctx, self + TCPT_STATE, TCPT_ST_READING);
    } else if (state == TCPT_ST_READING) {
        /* reading: wait for the read to finish, then copy this entry's half of the block into its text buffer */
        if (guest_call(ctx, K_ADXF_GetStat, g_u32(ctx, self + TCPT_ADX)) != ADXF_STAT_READEND) return;
        const u32 ent = g_u32(ctx, self + TCPT_CUR);
        const u32 src = (g_u32(ctx, ent + TCPE_KEY) & 1) ? g_u32(ctx, self + TCPT_ADXBUF) : g_u32(ctx, self + TCPT_ADXBUF) + TCPT_HALF_BYTES;
        const u32 buf = guest_call(ctx, K_TCardPsoText2_GetTextBuffer, ent);
        guest_call(ctx, K_memmove, buf, src, TCPT_HALF_BYTES);
        guest_call(ctx, K_ADXF_Close, g_u32(ctx, self + TCPT_ADX));
        g_w32(ctx, self + TCPT_ADX, 0);
        guest_call(ctx, K_TCardPsoText2_SplitLines, g_u32(ctx, self + TCPT_CUR));
        g_w32(ctx, g_u32(ctx, self + TCPT_CUR) + TCPE_LOADED, 1);
        g_w32(ctx, self + TCPT_CUR, 0);
        g_w32(ctx, self + TCPT_STATE, TCPT_ST_IDLE);
    } else if (state == TCPT_ST_ABORT) {
        /* abort: close the file when its read is idle, reset the entry being loaded */
        if (g_u32(ctx, self + TCPT_ADX) != 0 && guest_call(ctx, K_ADXF_GetStat, g_u32(ctx, self + TCPT_ADX)) == ADXF_STAT_IDLE) {
            guest_call(ctx, K_ADXF_Close, g_u32(ctx, self + TCPT_ADX));
            g_w32(ctx, self + TCPT_ADX, 0);
        }
        const u32 ent = g_u32(ctx, self + TCPT_CUR);
        if (ent != 0) {
            guest_call(ctx, K_TCardPsoText2_Reset, ent);
            g_w32(ctx, self + TCPT_CUR, 0);
        }
    }
}

/* PSO3_TCardTextMan_Ctor(this) (original: 0x802E7070, 29 ins): TObject_Ctor, vtable 0x804842F8,
 * +0 = r13-0x6760, then three 16-word arrays: +0x1C = 0, +0x5C = -1, +0x9C = 0.  Returns `this`. */
void port_TCardTextMan_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* base constructor, vtable, then the owner and the three slot arrays */
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + TCTM_VTABLE, VTABLE_TCardTextMan);
    g_w32(ctx, self + TCTM_OWNER, g_u32(ctx, SMALL_DATA(-0x6760)));
    for (u32 i = 0; i < TCTM_SLOTS; i++) {
        g_w32(ctx, self + TCTM_ARR_A + i * 4, 0);
        g_w32(ctx, self + TCTM_ARR_C + i * 4, 0);
        g_w32(ctx, self + TCTM_ARR_B + i * 4, 0xFFFFFFFFu);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TCardTextMan_Create() (original: 0x802E7118, 18 ins): when no manager exists (r13-0x3C30 == 0)
 * allocates 0xDC bytes and constructs one (owner r13-0x506C) into the global. */
void port_TCardTextMan_Create(CPUState* ctx) {
    if (g_u32(ctx, SMALL_DATA(TCTM_GLOBAL)) != 0) return;
    /* no manager yet: allocate and construct one into the global */
    u32 p = guest_call(ctx, K_Heap_Alloc, TCTM_SIZE);
    if (p != 0) p = guest_call(ctx, K_TCardTextMan_Ctor, p, g_u32(ctx, SMALL_DATA(TCTM_OWNER_GLOBAL)));
    g_w32(ctx, SMALL_DATA(TCTM_GLOBAL), p);
}

/* PSO3_TextBox_AdvanceGlyph_Thunk4(this, str) (original: 0x8002E960, 33 ins): for a non-null
 * 8-bit string, feeds each byte to TextBox_AdvanceGlyph_Thunk; stops at the first byte that
 * returns non-zero (the box is full); otherwise appends the byte to the buffer. */
void port_TextBox_AdvanceGlyph_Thunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 p = ctx->gpr[4];
    if (p == 0) return;
    /* feed every byte to the box; stop when the box is full */
    while ((s8)g_u8(ctx, p) != 0) {
        const u32 c = g_u8(ctx, p);
        p++;
        if (guest_call(ctx, K_TextBox_AdvanceGlyph_Thunk, self, c) != 0) return;
        drwa_textbox_append(ctx, self, c);
    }
}

/* PSO3_TextBox_AdvanceGlyph_Thunk3(this, code) (original: 0x8002EAC4, 49 ins): handles three
 * special 16-bit codes before the normal glyph advance: 0x814A -> Text_AdvanceChar, 0x814B ->
 * Text_AdvanceCharAlt (when they return non-zero the code is consumed; otherwise it falls through to
 * the normal path), 0xFF20 -> Text_BackspaceChar (always consumed).  The normal path is
 * AdvanceGlyph_Thunk(this, code) and, when that returns 0, appending the code. */
void port_TextBox_AdvanceGlyph_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], code = ctx->gpr[4];
    const u32 c16 = code & 0xFFFFu;
    /* the special codes first (consumed when their handler says so) */
    if (c16 == TCODE_ADVANCE_ALT) {
        if (guest_call(ctx, K_Text_AdvanceCharAlt, self) != 0) return;
    } else if (c16 == TCODE_ADVANCE) {
        if (guest_call(ctx, K_Text_AdvanceChar, self) != 0) return;
    } else if (c16 == TCODE_BACKSPACE) {
        guest_call(ctx, K_Text_BackspaceChar, self);
        return;
    }
    /* normal path: append the code when it still fits */
    if (guest_call(ctx, K_TextBox_AdvanceGlyph_Thunk, self, code) == 0) drwa_textbox_append(ctx, self, code);
}

/* PSO3_TextBox_AdvanceGlyph(this, ch, pWidth, pY, pCount) (original: 0x8002EEE4, 56 ins): accounts
 * for one character.  glyph = SJIS_ToGlyphIndex(ch); *pCount += 1 (+1 more for a two-byte glyph,
 * i.e. glyph & 0xFF00); returns 1 when *pCount exceeds this->+0x14.  Returns 0 when this->+0xc is
 * 0.  Otherwise *pWidth += GetCharWidthClass(glyph) (low byte); if that exceeds this->+8 (the line
 * width) the line wraps: *pY += 0x14, *pWidth = the glyph's width, and the result is 1 when *pY has
 * reached this->+0xc (the box height), else 0. */
void port_TextBox_AdvanceGlyph(CPUState* ctx) {
    const u32 self = ctx->gpr[3], ch = ctx->gpr[4], p_width = ctx->gpr[5], p_y = ctx->gpr[6], p_count = ctx->gpr[7];
    /* count the character (two for a double-byte glyph); full when over the limit */
    const u32 glyph = guest_call(ctx, K_SJIS_ToGlyphIndex, ch);
    g_w32(ctx, p_count, g_u32(ctx, p_count) + 1);
    if ((glyph & 0xFF00u) != 0) g_w32(ctx, p_count, g_u32(ctx, p_count) + 1);
    if (g_u32(ctx, p_count) > g_u32(ctx, self + TBOX_MAX_COUNT)) { ctx->gpr[3] = 1; return; }
    if (g_u32(ctx, self + TBOX_HEIGHT) == 0) { ctx->gpr[3] = 0; return; }
    /* add the glyph width to the line; wrap to the next line when it does not fit */
    const u32 w = guest_call(ctx, K_Text_GetCharWidthClass, glyph) & 0xFFu;
    g_w32(ctx, p_width, g_u32(ctx, p_width) + w);
    if (g_u32(ctx, p_width) <= g_u32(ctx, self + TBOX_LINE_WIDTH)) { ctx->gpr[3] = 0; return; }
    g_w32(ctx, p_y, g_u32(ctx, p_y) + TBOX_LINE_HEIGHT);
    g_w32(ctx, p_width, w);
    ctx->gpr[3] = g_u32(ctx, p_y) >= g_u32(ctx, self + TBOX_HEIGHT) ? 1u : 0u;
}

/* PSO3_TextBox_AdvanceGlyph_Thunk(this, ch) (original: 0x8002F130, 41 ins): runs AdvanceGlyph over
 * the 16-bit string at this->+0 (NUL-terminated) with the state (width, y, count) in the frame
 * (sp+0x10, sp+0xc, sp+8, all 0), substituting `ch` for the element at index this->+4.  Returns 1
 * as soon as AdvanceGlyph reports the box full; 0 when the string ended (the insertion index is
 * still visited once when it equals the length).  Does not terminate on an unterminated string. */
void port_TextBox_AdvanceGlyph_Thunk(CPUState* ctx) {
    enum { FRAME = 0x30, STK_COUNT = 0x08, STK_Y = 0x0c, STK_WIDTH = 0x10 };
    const u32 self = ctx->gpr[3], ch = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 n = 0, p;
    /* zero the measuring state (count, y, width) */
    g_w32(ctx, sp + STK_COUNT, 0);
    g_w32(ctx, sp + STK_Y, 0);
    g_w32(ctx, sp + STK_WIDTH, 0);
    p = g_u32(ctx, self + TBOX_BUF);
    /* walk the string; the new code is measured in place of the element at the cursor */
    for (;;) {
        if (g_u16(ctx, p) == 0 && n != g_u32(ctx, self + TBOX_CURSOR)) { ctx->gpr[3] = 0; break; }
        u32 code;
        if (n == g_u32(ctx, self + TBOX_CURSOR)) {
            code = ch;
        } else {
            code = g_u16(ctx, p);
            p += 2;
        }
        n++;
        if (guest_call(ctx, K_TextBox_AdvanceGlyph, self, code, sp + STK_WIDTH, sp + STK_Y, sp + STK_COUNT) != 0) {
            ctx->gpr[3] = 1;
            break;
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* ---- Caelum voice chat: the talking icon left of a lobby name tag (pso_ep3_caelum_voice_chat.md) ----
 * A white speaker with a black outline (tools/make_voice_icon.py), as tall as the name's letters, a third of that
 * left of the first letter, faded with the name tag's own alpha. Drawn just before the name, through the same Ninja 2D
 * sprite path as its letters; the renderer counts it as part of the name tag (pso_ui_layout.hpp voice_talk_icon), so
 * widescreen keeps it with the name. Nothing is drawn while nobody talks (or without voice chat). */
int hostgfx_voice_talk_alpha(unsigned slot);     /* runtime/host_gfx.c: 0..255, fading */
#define VOICE_NAMETAG_VTABLE G_VOICE_NAMETAG_VTABLE          /* TNameTagAura (its Dtor 0x800530BC); other help texts differ */
#define VOICE_ICON_TEX       G_VOICE_ICON_TEX          /* 32x32 GX IA8, 2 KB, in the Caelum guest reserve (lobby_ext.h) */
#define VOICE_ICON_OBJ       G_VOICE_ICON_OBJ          /* its GXTexObj (0x20 bytes) */
#define VOICE_GLYPH_QUAD     PSO3_FontSmall_BuildGlyphQuad          /* PSO3_FontSmall_BuildGlyphQuad(code, quad) */
#define VOICE_FONT_TEXLIST   PSO3_Nj_SetTexListViaThunk2          /* the small font's texture list (as FontSmall_DrawString) */
static const u8 kVoiceIcon[2048] = {
#include "voice_icon.inc"
};

static void voice_tag_icon(CPUState* ctx, u32 self, f64 x, f64 y, f64 depth, u32 argb) {
    enum { FRAME = 0x40, QUAD = 8 };
    if (g_u32(ctx, self + FSHELP_VTABLE) != VOICE_NAMETAG_VTABLE) return;
    const int talk = hostgfx_voice_talk_alpha(g_u32(ctx, self + FSHELP_SLOT));
    if (talk <= 0) return;
    const u32 alpha = ((argb >> 24) * (u32)talk + 127u) / 255u;
    if (alpha == 0) return;
    for (u32 i = 0; i < sizeof kVoiceIcon; i += 4) {      /* written again after a save state load */
        const u32 w = ((u32)kVoiceIcon[i] << 24) | ((u32)kVoiceIcon[i + 1] << 16) | ((u32)kVoiceIcon[i + 2] << 8) |
                      kVoiceIcon[i + 3];
        if (g_u32(ctx, VOICE_ICON_TEX + i) != w) g_w32(ctx, VOICE_ICON_TEX + i, w);
    }
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* the first letter's cell: the font builds it from the same (x, y) the name starts at */
    stfs(ctx, sp + QUAD, x);
    stfs(ctx, sp + QUAD + 4, y);
    guest_call(ctx, VOICE_GLYPH_QUAD, (u32)'M', sp + QUAD);
    const f64 gx0 = lfs(ctx, sp + QUAD), gy0 = lfs(ctx, sp + QUAD + 4);
    const f64 gx1 = lfs(ctx, sp + QUAD + 8), gy1 = lfs(ctx, sp + QUAD + 0xC);
    const f64 top = gy0 < gy1 ? gy0 : gy1, h = gy0 < gy1 ? gy1 - gy0 : gy0 - gy1;
    const f64 x1 = (gx0 < gx1 ? gx0 : gx1) - h / 3, x0 = x1 - h;
    stfs(ctx, sp + QUAD, x0);
    stfs(ctx, sp + QUAD + 4, top);
    stfs(ctx, sp + QUAD + 8, x1);
    stfs(ctx, sp + QUAD + 0xC, top + h);
    stfs(ctx, sp + QUAD + 0x10, 0.0);
    stfs(ctx, sp + QUAD + 0x14, 0.0);
    stfs(ctx, sp + QUAD + 0x18, 1.0);
    stfs(ctx, sp + QUAD + 0x1C, 1.0);
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    guest_call(ctx, PSO3_Nj_Begin2D, 1);
    guest_call(ctx, VOICE_FONT_TEXLIST);
    guest_call(ctx, PSO3_Nj_SetSpriteTexAndColor, 0, (alpha << 24) | 0xFFFFFFu);
    guest_call(ctx, PSO3_GXInitTexObj, VOICE_ICON_OBJ, VOICE_ICON_TEX, 32, 32, 3 /* GX_TF_IA8 */, 0, 0, 0);
    guest_call(ctx, PSO3_GXLoadTexObj, VOICE_ICON_OBJ, g_u32(ctx, NJ_GX_TEXMAP_IDS));
    setf(ctx, 1, depth);
    guest_call(ctx, PSO3_Nj_DrawSpriteQuad, sp + QUAD);
    guest_call(ctx, PSO3_Nj_End2D);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TFontSmallHelp_Render(this) (original: 0x80052848, 172 ins): the small floating help text over
 * an object.  Skipped when the owning player (slot at +0x5C) exists and has flag 0x2000000 at +0x30.
 * Takes the world position (+0x1C) relative to the camera (globals +0x178..0x180), skips it when the
 * squared distance exceeds a limit or it is behind the camera (dot with the unrotated view vector),
 * projects it to the screen (split screen: re-based by the two split-origin globals and divided by
 * the split scale), fades the alpha from the +0x54 / +0x58 counters and draws the string at
 * this+0x30 with FontSmall_DrawString.  Draws. */
void port_TFontSmallHelp_Render(CPUState* ctx) {
    enum { FRAME = 0x50, SCR = 8, POS = 0x10, REL = 0x1c, VIEW = 0x28, STK_BIAS_A = 0x38, STK_BIAS_B = 0x40 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    do {
        /* hidden while the owning player has flag 0x2000000 */
        const u32 plr = guest_call(ctx, K_TObjPlayer_GetBySlot, g_u32(ctx, self + FSHELP_SLOT));
        if (plr != 0 && guest_call(ctx, K_TObjPlayer_IsFlag30_2000000, plr) != 0) break;
        /* the view vector (0, 0, -1), turned by the camera angles */
        const u32 src = FSHELP_VIEW_FORWARD;
        g_w32(ctx, sp + VIEW, g_u32(ctx, src));
        g_w32(ctx, sp + VIEW + 4, g_u32(ctx, src + 4));
        g_w32(ctx, sp + VIEW + 8, g_u32(ctx, src + 8));
        guest_call(ctx, K_Vec3_Copy, sp + POS, self + FSHELP_POS);
        camera_unrotate(ctx, sp + VIEW);
        /* position relative to the camera; skipped when too far away or behind the camera */
        const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
        const f64 x = fsubs(lfs(ctx, sp + POS), lfs(ctx, cam + CAMOBJ_POS));
        const f64 lim = pl(ctx, HELP_POOL_MAX_DIST2);
        stfs(ctx, sp + REL, x);
        f64 d2 = fmuls(x, x);
        f64 y = fsubs(lfs(ctx, sp + POS + 4), lfs(ctx, cam + CAMOBJ_POS + 4));
        stfs(ctx, sp + REL + 4, y);
        y = fmuls(y, y);
        const f64 z = fsubs(lfs(ctx, sp + POS + 8), lfs(ctx, cam + CAMOBJ_POS + 8));
        d2 = fadds(d2, y);
        const f64 z2 = fmuls(z, z);
        stfs(ctx, sp + REL + 8, z);
        d2 = fadds(z2, d2);
        if (d2 > lim) break;
        guest_call(ctx, K_Nj_Vec3_Dot, sp + VIEW, sp + REL);
        const f64 dot = ctx->fpr[1];
        if (dot <= pl(ctx, HELP_POOL_MIN_DOT)) break;
        /* project to the screen */
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_ProjectToScreen, 0, sp + POS, sp + SCR);
        guest_call(ctx, K_Nj_PopMatrix);
        /* split screen: re-base on the split origin and divide by the split scale */
        if (guest_call(ctx, K_SplitScreen_IsActive) != 0) {
            u32 r = guest_call(ctx, K_Global5DAE_Get);
            f64 off = bias_s(ctx, sp + STK_BIAS_A, r);
            stfs(ctx, sp + SCR, fsubs(lfs(ctx, sp + SCR), off));
            guest_call(ctx, K_GetGlobal5DA4OrZeroB);
            stfs(ctx, sp + SCR, fdivs(lfs(ctx, sp + SCR), ctx->fpr[1]));
            r = guest_call(ctx, K_Global5DAC_Get);
            off = bias_s(ctx, sp + STK_BIAS_B, r);
            stfs(ctx, sp + SCR + 4, fsubs(lfs(ctx, sp + SCR + 4), off));
            guest_call(ctx, K_GetGlobal5DA4OrZeroA);
            stfs(ctx, sp + SCR + 4, fdivs(lfs(ctx, sp + SCR + 4), ctx->fpr[1]));
        }
        /* shift x, then the alpha: fades in over the first and out over the last 6 frames */
        const f64 k = pl(ctx, HELP_POOL_HALF);
        g_w32(ctx, sp + STK_BIAS_B, 0x43300000u);
        stfs(ctx, sp + SCR, fnmsubs(ctx, k, lfs(ctx, self + FSHELP_SHIFT_X), lfs(ctx, sp + SCR)));
        const u32 a = g_u32(ctx, self + FSHELP_AGE), b = g_u32(ctx, self + FSHELP_DURATION);
        f64 life = bias_s(ctx, sp + STK_BIAS_B, a);
        if ((s32)b > 0) {
            const f64 lim2 = bias_s(ctx, sp + STK_BIAS_B, b - 6);
            if (life > lim2) life = bias_s(ctx, sp + STK_BIAS_B, b - a);
        }
        u32 rgba;
        if (life < pl(ctx, HELP_POOL_FADE_FRAMES)) {
            const f64 m = fmuls(pl(ctx, HELP_POOL_255), life);
            setf(ctx, 1, fmuls(pl(ctx, HELP_POOL_SIXTH), m));
            rgba = guest_call(ctx, K_cvt_fp2unsigned) << 24;
        } else {
            rgba = 0xFF000000u;
        }
        rgba |= g_u32(ctx, self + FSHELP_RGB);
        /* text scale from the float4fa4 global, then draw (talking icon first) */
        guest_call(ctx, K_Battle_GetLocalPlayerIndexEx);
        guest_call(ctx, K_Global_GetFloat4fa4);
        const f64 den = fadds(pl(ctx, HELP_POOL_SCALE_BASE), ctx->fpr[1]);
        const f64 f1 = lfs(ctx, sp + SCR), f2 = lfs(ctx, sp + SCR + 4);
        const f64 f3 = fdivs(pl(ctx, HELP_POOL_SCALE_NUM), den);
        voice_tag_icon(ctx, self, f1, f2, f3, rgba);   /* Caelum: talking icon (voice chat) */
        setf(ctx, 1, f1); setf(ctx, 2, f2); setf(ctx, 3, f3);
        guest_call(ctx, K_FontSmall_DrawString, rgba, self + FSHELP_TEXT);
    } while (0);
    port_frame_leave(ctx, FRAME);
}

/* TFontSmallTask fields (named in readability round 3). */
enum {
    FSTASK_FADE_WIDTH = 0x30,   /* f32 divisor of the glyph advance giving the fade per glyph */
};

/* PSO3_TFontSmallTask_Render(this) (original: 0x800531A8, 231 ins): the small-font task label.  Does
 * nothing when the halfword at +0x54 is 0 or (when the halfword at +0x56 is not 0xFFFF) the label
 * belongs to another player slot than the local one.  Positions the label at the world position
 * (+0x1C) projected to the screen plus the offset (+0x28, +0x2C); skipped when too far (unless the
 * scene is in the special list) or behind the camera.  Then draws the NUL-terminated string at +0x34
 * glyph by glyph as 2D sprites (alpha fades with the timer ints at +0x48 / +0x4C, advance from
 * Table_GetScaledInt).  Draws. */
void port_TFontSmallTask_Render(CPUState* ctx) {
    enum { FRAME = 0xe0, SCR = 8, REL = 0x10, VIEW = 0x1c, QUAD = 0x28,
           STK_BIAS_A = 0x48, STK_BIAS_B = 0x50, STK_BIAS_C = 0x58 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    do {
        /* the view vector (0, 0, -1) */
        const u32 src = FSTASK_VIEW_FORWARD;
        g_w32(ctx, sp + VIEW, g_u32(ctx, src));
        g_w32(ctx, sp + VIEW + 4, g_u32(ctx, src + 4));
        g_w32(ctx, sp + VIEW + 8, g_u32(ctx, src + 8));
        if ((s16)g_u16(ctx, self + FSTASK_ACTIVE) == 0) break;
        if (g_u16(ctx, self + FSTASK_SLOT) != 0xFFFF) {
            const u32 idx = guest_call(ctx, K_Battle_GetLocalPlayerIndexEx);
            const u32 slot = guest_call(ctx, K_Lobby_GetNthPlayerSlot, idx);
            if ((slot & 0xFFFF) != g_u16(ctx, self + FSTASK_SLOT)) break;
        }
        /* turn the view vector by the camera; position relative to the camera */
        camera_unrotate(ctx, sp + VIEW);
        const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
        stfs(ctx, sp + REL, fsubs(lfs(ctx, self + FSTASK_POS), lfs(ctx, cam + CAMOBJ_POS)));
        stfs(ctx, sp + REL + 4, fsubs(lfs(ctx, self + FSTASK_POS + 4), lfs(ctx, cam + CAMOBJ_POS + 4)));
        stfs(ctx, sp + REL + 8, fsubs(lfs(ctx, self + FSTASK_POS + 8), lfs(ctx, cam + CAMOBJ_POS + 8)));
        /* too far away is skipped (except in the scenes of the special list) */
        if (guest_call(ctx, K_Scene_IsSubInList803f02e4) == 0) {
            const f64 x = lfs(ctx, sp + REL), y = lfs(ctx, sp + REL + 4);
            const f64 x2 = fmuls(x, x);
            const f64 z = lfs(ctx, sp + REL + 8);
            const f64 y2 = fmuls(y, y);
            const f64 lim = pl(ctx, TASK_POOL_MAX_DIST2);
            const f64 z2 = fmuls(z, z);
            f64 d2 = fadds(x2, y2);
            d2 = fadds(z2, d2);
            if (d2 > lim) break;
        }
        /* behind the camera is skipped */
        guest_call(ctx, K_Nj_Vec3_Dot, sp + VIEW, sp + REL);
        if (ctx->fpr[1] <= pl(ctx, TASK_POOL_ZERO)) break;
        /* project the position to the screen and add the label offset */
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_ProjectToScreen, 0, self + FSTASK_POS, sp + SCR);
        guest_call(ctx, K_Nj_PopMatrix);
        f64 px = fadds(lfs(ctx, sp + SCR), lfs(ctx, self + FSTASK_OFS_X));         /* running pen x (f27) */
        stfs(ctx, sp + SCR, px);
        const f64 py = fadds(lfs(ctx, sp + SCR + 4), lfs(ctx, self + FSTASK_OFS_Y)); /* pen y (f29) */
        stfs(ctx, sp + SCR + 4, py);
        /* text scale and fade state, then the glyphs as 2D sprites */
        guest_call(ctx, K_Battle_GetLocalPlayerIndexEx);
        guest_call(ctx, K_Global_GetFloat4fa4);
        const f64 den = fadds(pl(ctx, TASK_POOL_SCALE_BASE), ctx->fpr[1]);
        const f64 sizeScale = fdivs(pl(ctx, TASK_POOL_SCALE_NUM), den);                  /* f28 */
        u32 str = self + FSTASK_TEXT;
        const u32 t0 = g_u32(ctx, self + FSTASK_LIFE), t1 = g_u32(ctx, self + FSTASK_TOTAL);
        g_w32(ctx, sp + STK_BIAS_A + 4, t0 ^ 0x80000000u);
        g_w32(ctx, sp + STK_BIAS_A, 0x43300000u);
        g_w32(ctx, sp + STK_BIAS_B + 4, t1 ^ 0x80000000u);
        g_w32(ctx, sp + STK_BIAS_B, 0x43300000u);
        f64 life = (f64)(f32)(f64)(s32)t0;                                   /* f26 */
        const f64 total = (f64)(f32)(f64)(s32)t1;
        f64 fade;                                                            /* f25 */
        if (life > total) {
            const f64 b = bias_s(ctx, sp + STK_BIAS_C, t1);
            fade = fmuls(pl(ctx, TASK_POOL_INF), fsubs(b, life));
        } else {
            fade = pl(ctx, TASK_POOL_ONE);
        }
        guest_call(ctx, K_FontSmallTask_GetScaleForAspect, self);
        const f64 glyphScale = ctx->fpr[1];                                  /* f30 */
        guest_call(ctx, K_Nj_Begin2D, 1);
        guest_call(ctx, K_Nj_SetTexListViaThunk2);
        const f64 zero = pl(ctx, TASK_POOL_ZERO);                                    /* f31 */
        /* one sprite per character: alpha from the fade, advance from the glyph width table */
        while ((s8)g_u8(ctx, str) != 0) {
            const u32 ch = g_u8(ctx, str);
            str++;
            if (life <= zero) continue;
            u32 a;
            if (life < zero) {
                const f64 m = fmuls(pl(ctx, TASK_POOL_255), life);
                setf(ctx, 1, fmuls(pl(ctx, TASK_POOL_INF), m));
                a = guest_call(ctx, K_cvt_fp2unsigned);
            } else {
                a = 0xff;
            }
            const f64 av = bias_u(ctx, sp + STK_BIAS_C, a);
            setf(ctx, 1, fmuls(av, fade));
            const u32 alpha = guest_call(ctx, K_cvt_fp2unsigned);
            guest_call(ctx, K_Nj_SetSpriteTexAndColor, 0, (alpha << 24) | g_u32(ctx, self + FSTASK_RGB));
            stfs(ctx, sp + QUAD, px);
            stfs(ctx, sp + QUAD + 4, py);
            guest_call(ctx, K_FontSmall_BuildGlyphQuad, ch, sp + QUAD);
            const f64 qx = fsubs(lfs(ctx, sp + QUAD + 8), px);
            const f64 qy = fsubs(lfs(ctx, sp + QUAD + 12), py);
            stfs(ctx, sp + QUAD + 8, fmadds(ctx, glyphScale, qx, px));
            stfs(ctx, sp + QUAD + 12, fmadds(ctx, glyphScale, qy, py));
            setf(ctx, 1, sizeScale);
            guest_call(ctx, K_Nj_DrawSpriteQuad, sp + QUAD);
            const u32 adv = guest_call(ctx, K_Table_GetScaledInt, ch) & 0xFF;
            const f64 w = bias_u(ctx, sp + STK_BIAS_B, adv);
            const f64 per = fdivs(w, lfs(ctx, self + FSTASK_FADE_WIDTH));
            px = fmadds(ctx, w, glyphScale, px);
            life = fnmsubs(ctx, pl(ctx, TASK_POOL_FADE_RATE), per, life);
        }
        guest_call(ctx, K_Nj_End2D);
    } while (0);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Font_DrawStringMeasured(_, right_x, y, str) (original: 0x8002C94C, 98 ins): a right-aligned text
 * with a black outline: x = (float)(right_x - MeasureWidth(str)), y = (float)y; the string drawn
 * eight times in colour 0xFF000000 at the offsets (-2,-2) (0,-2) (+1,-2)... exactly: (x-2,y-2),
 * (x,y-2), (x+1,y-2), (x-2,y), (x+1,y), (x-2,y+1), (x,y+1), (x+1,y+1), then once in colour -1 at
 * (x, y). Host effects: GX sprite draws. */
void port_Font_DrawStringMeasured(CPUState* ctx) {
    const u32 right_x = ctx->gpr[4], y_in = ctx->gpr[5], str = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x70);
    enum { STK_BIAS_X = 0x08, STK_BIAS_Y = 0x10 };
    /* right_x-aligned: x = right_x - width, y as a float */
    const u32 w = guest_call(ctx, K_Font_MeasureWidth, str);
    const f64 text_x = bias_u(ctx, sp + STK_BIAS_X, right_x - w);
    const f64 text_y = bias_s(ctx, sp + STK_BIAS_Y, y_in);
    const f64 outline_px = pl(ctx, OUTLINE_POOL_2);
    const f64 outline = outline_px;
    f64 f1, f2;
    #define DRAW(x, y, col) do { setf(ctx, 1, (x)); setf(ctx, 2, (y)); ctx->gpr[3] = guest_call(ctx, K_Font_DrawStringDefaultScale, str, (col)); } while (0)
    /* the black outline: the string at the eight neighbours (-2 / 0 / +2 steps as the original computes them) */
    f1 = fsubs(text_x, outline); f2 = fsubs(text_y, outline);
    DRAW(f1, f2, COLOR_BLACK);
    f2 = fsubs(text_y, outline);
    DRAW(text_x, f2, COLOR_BLACK);
    const f64 x_plus = fadds(outline, text_x);
    f2 = fsubs(text_y, outline);
    DRAW(x_plus, f2, COLOR_BLACK);
    f1 = fsubs(text_x, outline);
    DRAW(f1, text_y, COLOR_BLACK);
    DRAW(x_plus, text_y, COLOR_BLACK);
    const f64 y_plus = fadds(outline, text_y);
    f1 = fsubs(text_x, outline);
    DRAW(f1, y_plus, COLOR_BLACK);
    DRAW(text_x, y_plus, COLOR_BLACK);
    DRAW(x_plus, y_plus, COLOR_BLACK);
    /* the white text on top */
    DRAW(text_x, text_y, COLOR_WHITE);
    #undef DRAW
    port_frame_leave(ctx, 0x70);
}

/* ---- the player text-texture cache, the screen capture flag ---- */

/* PSO3_TCardPsoText2_ResetThunk(cache, key) (original: 0x802C8D90): the entry for `key` moved to the
 * front of the cache's most-recently-used list (+0x24; entries: +0 key, +8 next, +0xC prev). A missing
 * key takes a free entry (key -1) or else the last one - the one before it when the last is the pinned
 * entry (+0x28) - which is reset (TCardPsoText2_Reset) and keyed */
void port_TCardPsoText2_ResetThunk(CPUState* ctx) {
    const u32 cache = ctx->gpr[3], key = ctx->gpr[4];
    const u32 fp = port_frame_enter(ctx, 0x20);
    u32 saved[3];
    stmw(ctx, fp + 0x14, 29, saved);
    ctx->gpr[29] = cache; ctx->gpr[30] = key;
    /* look the key up in the list */
    const u32 head = rd(ctx, cache + TCPT_ENTRIES);
    u32 cur = head;
    while (cur && rd(ctx, cur + TCPE_KEY) != key) cur = rd(ctx, cur + TCPE_NEXT);
    /* missing: take a free entry, else the last one (the one before it when that is the pinned entry) and re-key it */
    if (cur == 0) {
        u32 prev = 0, next;
        int free = 0;
        cur = head;
        while ((next = rd(ctx, cur + TCPE_NEXT)) != 0) {
            if ((s32)rd(ctx, cur + TCPE_KEY) == -1) { free = 1; break; }
            prev = cur; cur = next;
        }
        if (!free && rd(ctx, cache + TCPT_CUR) != 0 && rd(ctx, cache + TCPT_CUR) == cur) cur = prev;
        ctx->gpr[31] = cur;
        guest_call(ctx, PSO3_TCardPsoText2_Reset, cur);
        mem_write32(ctx, cur + TCPE_KEY, key);
    }
    ctx->gpr[31] = cur;
    /* unlink the entry and put it at the head of the list */
    const u32 prev_link = rd(ctx, cur + TCPE_PREV);
    if (prev_link) {
        mem_write32(ctx, prev_link + TCPE_NEXT, rd(ctx, cur + TCPE_NEXT));
        if (rd(ctx, cur + TCPE_NEXT)) mem_write32(ctx, rd(ctx, cur + TCPE_NEXT) + TCPE_PREV, rd(ctx, cur + TCPE_PREV));
        const u32 old_head = rd(ctx, cache + TCPT_ENTRIES);
        mem_write32(ctx, cache + TCPT_ENTRIES, cur);
        mem_write32(ctx, cur + TCPE_NEXT, old_head);
        mem_write32(ctx, cur + TCPE_PREV, 0);
        mem_write32(ctx, old_head + TCPE_PREV, cur);
    }
    lmw(ctx, 29, saved);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TCardPsoText2_Reset_Thunk(key) (original: 0x802C9244): the shared cache (GAME_PSO_TEXT_CACHE)
 * touched for `key` */
void port_TCardPsoText2_Reset_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 g = rd(ctx, GAME_PSO_TEXT_CACHE);
    ctx->gpr[4] = ctx->gpr[3];
    if (g) guest_call(ctx, PSO3_TCardPsoText2_ResetThunk, g, ctx->gpr[4]);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCardPsoText2_Reset_Thunk2(key, i) (original: 0x802C91DC): for i in 0..8 with a cache, `key`
 * touched and its item i looked up (List_FindByKeyAndProcess); else 0 */
void port_TCardPsoText2_Reset_Thunk2(CPUState* ctx) {
    const u32 key = ctx->gpr[3]; const s32 i = (s32)ctx->gpr[4];
    const u32 fp = port_frame_enter(ctx, 0x10);
    u32 saved[2];
    stmw(ctx, fp + 8, 30, saved);
    ctx->gpr[31] = (u32)i; ctx->gpr[30] = key;
    /* only for 0 <= i < 9 and with a cache: touch the key, then look the item up */
    u32 r = 0;
    if (i >= 0 && i < 9 && rd(ctx, GAME_PSO_TEXT_CACHE) != 0) {
        guest_call(ctx, PSO3_TCardPsoText2_Reset_Thunk, key);
        r = guest_call(ctx, PSO3_List_FindByKeyAndProcess, rd(ctx, GAME_PSO_TEXT_CACHE), key, (u32)i);
    }
    lmw(ctx, 30, saved);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* TextObj fields (named in readability round 3). */
enum {
    TEXTOBJ_ID = 0x1C,   /* s16 text id / key of the text object */
};

/* PSO3_TCardPsoText2_ResetViaThunk2(obj, i) (original: 0x802C937C): Reset_Thunk2 with the object's key (+0x1C) */
void port_TCardPsoText2_ResetViaThunk2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TCardPsoText2_Reset_Thunk2, rd(ctx, ctx->gpr[3] + TEXTOBJ_ID), ctx->gpr[4]);
    port_frame_leave(ctx, 0x10);
}
