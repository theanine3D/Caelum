/* ae.c - ui: 58 port(s), split out of hand_scrd.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "pso_build.h"
#include "port.h"

#include "layout.h"

#include <stdlib.h>

#include <stdio.h>

/* register-level float ops, lanes as the recompiler sets them (single ops: both; fmr / fneg: ps0) */
#define R_LFS(d, a)        set_both(ctx, d, (f64)g_f32(ctx, a))

#define R_STFS(s, a)       st_f32(ctx, a, (f32)ctx->fpr[s])

#define R_FMR(d, s)        (ctx->fpr[d] = ctx->fpr[s])

#define R_FNEG(d, s)       (ctx->fpr[d] = fneg_x(ctx->fpr[s]))

#define R_FMULS(d, a, b)   set_both(ctx, d, (f64)fm(ctx->fpr[a], ctx->fpr[b]))

#define R_FADDS(d, a, b)   set_both(ctx, d, (f64)fa(ctx->fpr[a], ctx->fpr[b]))

#define R_FSUBS(d, a, b)   set_both(ctx, d, (f64)fs(ctx->fpr[a], ctx->fpr[b]))

#define R_FDIVS(d, a, b)   set_both(ctx, d, (f64)fd(ctx->fpr[a], ctx->fpr[b]))

#define R_FMADDS(d, a, c, b) set_both(ctx, d, fmadds_x(ctx, ctx->fpr[a], ctx->fpr[c], ctx->fpr[b]))

/* ---- callee addresses ---- */
static const u32 K_TObject_Ctor        = PSO3_TObject_Ctor_80134A60;

static const u32 K_Heap_Alloc          = PSO3_Heap_Alloc_80134514;

   /* (dst, src): 2 words */
static const u32 K_Nj_ReleaseTexture   = PSO3_Nj_ReleaseTexture_803887F4;

static const u32 K_memmove             = SDK_memmove;

static const u32 K_File_GetSize        = PSO3_File_GetSize_8004D4B4;

static const u32 K_File_Read           = PSO3_File_Read_8004D528;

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

/* the action pool (battle/action.c), as read by AnimCtl_IsPlaying */
enum { AQ_PENDING = 0x10, AQ_RECORDS = 0x24, AQ_COUNT = 0x28, AQ_LIST_COUNT = 0x3120 };

#define GLYPH_NUMBER 0x227   /* glyph set of plain stat numbers */
enum { NAME_GUILDCARD = G_STR_CARD_GUILD_FALLBACK, NAME_CHARACTER = G_CF_FILE_REC, NAME_SYSTEM = G_STR_CARD_SYSTEM };

static const u32 K_CardObjFlags_Test80 = PSO3_CardObjFlags_Test80;

static const u32 K_LayoutElem_SetDrawCallback = PSO3_LayoutElem_SetDrawCallback_8024EF14;

static const u32 K_memset              = SDK_memset;

/* =====================================================================================
 *  AE (animation) layers, clip players, objects
 * ===================================================================================== */
static const u32 K_TAeAnimClipPlayer_Dtor = PSO3_TAeAnimClipPlayer_Dtor;

static const u32 K_TAeAnimClipPlayer_Ctor2 = PSO3_TAeAnimClipPlayer_Ctor2_8024F838;

static const u32 K_TObject_Dtor        = PSO3_TObject_Dtor;

static const u32 K_Heap_Free           = PSO3_Heap_Free;

static const u32 K_Counter_Dec1c       = PSO3_Counter_Dec1c;

static const u32 K_Object_Inc1c        = PSO3_Object_Inc1c;

static const u32 K_AeTimeline_GetTimeRange_Thunk = PSO3_AeTimeline_GetTimeRange_Thunk;

static const u32 K_AeAnim_CollectHooks = PSO3_AeAnim_CollectHooks;

static const u32 K_SysFreeIfNotNull    = PSO3_SysFreeIfNotNull_8002C674;

static const u32 K_SysAlloc2           = PSO3_SysAlloc2_8002C6BC;

static const u32 K_SysFree             = PSO3_SysFree_8002C634;

static const u32 K_AeAnimPlayer_SetClip = PSO3_AeAnimPlayer_SetClip;

static const u32 K_Field28_Bit1        = PSO3_Field28_Bit1_8024F884;

static const u32 K_List_MarkByKey      = PSO3_List_MarkByKey_8004D720;

static const u32 K_TAeLayer_Ctor       = PSO3_TAeLayer_Ctor;

static const u32 K_TAeObject_CancelIfNotLoaded = PSO3_TAeObject_CancelIfNotLoaded;

static const u32 K_TAeObject_Get_1C    = PSO3_TAeObject_Get_1C;

static const u32 K_OSReport            = SDK_OSReport;

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

/* =====================================================================================
 *  AE package loading, timelines, camera shake, trade server
 * ===================================================================================== */
static const u32 K_AeAnim_Relocate     = PSO3_AeAnim_Relocate;

static const u32 K_AeTexTable_Relocate = PSO3_AeTexTable_Relocate;

static const u32 K_PRS_Decompress      = PSO3_PRS_Decompress;

static const u32 K_Gvr_UploadToGX      = PSO3_Gvr_UploadToGX_8038C7E0;

static const u32 K_Gvr_Unknown38d018   = 0x8038D018u;

   /* (out1, out2): OSCheckHeap(r13-0x3174), *out2 = 0 */
static const u32 K_Gvr_Unknown388e74   = 0x80388E74u;

   /* (0) */
static const u32 K_AePackage_Parse     = PSO3_AePackage_Parse_8024FEE0;

static const u32 K_AePackage_LoadFile  = PSO3_AePackage_LoadFile;

static const u32 K_GetGlobal5DDC       = PSO3_GetGlobal5DDC_8001B7E0;

static const u32 K_TmpBuf_Alloc        = PSO3_TmpBuf_Alloc;

static const u32 K_TmpBuf_ReleaseByKey = PSO3_TmpBuf_ReleaseByKey;

static const u32 K_Object_InitFields2c = PSO3_Object_InitFields2c;

static const u32 K_sprintf             = SDK_sprintf;

static const u32 K_Str_Copy_Thunk6     = PSO3_Str_Copy_Thunk6;

static const u32 K_AeTimeline_GetTimeRange = PSO3_AeTimeline_GetTimeRange;

static const u32 K_TCCMenuSeqBase_RequestClose = PSO3_TCCMenuSeqBase_RequestClose;

static const u32 K_TCCMenuSeqBase_IsStateJustChanged = PSO3_TCCMenuSeqBase_IsStateJustChanged;

static const u32 K_TCCMenuSeqBase_SetState = PSO3_TCCMenuSeqBase_SetState;

static const u32 K_TAdChrSelBSlotGC_GetParentScene = PSO3_TAdChrSelBSlotGC_GetParentScene;

static const u32 K_Object_CheckStateRange2 = PSO3_Object_CheckStateRange2;

static const u32 K_SaveSlot_GetCharInfo = PSO3_SaveSlot_GetCharInfo;

static const u32 K_SaveSlot_IsUsed_Thunk5 = PSO3_SaveSlot_IsUsed_Thunk5;

static const u32 K_Object_GetAt1390    = PSO3_Object_GetAt1390;

static const u32 K_WinRating_Get_Thunk = PSO3_WinRating_Get_Thunk;

static const u32 K_LossRating_GetDisplay = PSO3_LossRating_GetDisplay;

static const u32 K_strncpy             = SDK_strncpy;

static const u32 K_Text_GetString      = PSO3_Text_GetString_8008DBDC;

static const u32 K_snprintf            = SDK_snprintf;

static const u32 K_FileSelect_ClearNames = PSO3_TCCAdAeSinglePlyFileSelect_ClearNames;

static const u32 K_LayoutElem_SetTextWrapped = PSO3_LayoutElem_SetTextWrapped;

static const u32 K_FileSelect_BuildLayout_Narrow = PSO3_TCCAdAeSinglePlyFileSelect_BuildLayout_Narrow;

static const u32 K_FileSelect_AreLayersMissing = PSO3_TCCAdAeSinglePlyFileSelect_AreLayersMissing;

static const u32 K_FileSelect_RefreshSlotTexts = PSO3_TCCAdAeSinglePlyFileSelect_RefreshSlotTexts;

static const u32 K_FileSelect_State1_Update = PSO3_TCCAdAeSinglePlyFileSelect_State1_Update;

static const u32 K_FileSelect_State2_Update = PSO3_TCCAdAeSinglePlyFileSelect_State2_Update;

static const u32 K_Lang_GetFileSuffix  = PSO3_Lang_GetFileSuffix;

static const u32 K_BuildAssetFileName  = PSO3_BuildAssetFileName;

/* ---- skipped functions ----
 * none: all 120 functions of the list are ported above (see hand_scrd.rows).
 * Items worth a second look when proving: 0x801AE1E8 (frame leftovers of the table copy), 0x80250E38 (FPR
 * spill words via port_save_fpr; ps1 of f29..f31 is not re-quantised), 0x802A5C40 (large state machine),
 * 0x803167DC (PRS core: per-byte guest calls, ends only on the stream's end flag). */

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

       /* lfs fD, -off(r2) */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

       /* a single result / argument */
static f64 fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static f64 fdivs(f64 a, f64 b) { return (f64)(f32)(a / b); }

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

/* open a 0x10 frame saving r31 at +0xC; r31 = v while the callees run */
static u32 frame31(CPUState* ctx, u32 v) {
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = v;
    return s31;
}

static void leave31(CPUState* ctx, u32 s31) { ctx->gpr[31] = s31; port_frame_leave(ctx, 0x10); }

/* ---- full-screen overlays, the flipped sprite quad, the scissor from a
 * rectangle, the RGBA colour strip, the frame copy, the Ninja state record ---- */

static f32 pool(CPUState* ctx, u32 off) { return g_f32(ctx, GUEST_R2 - off); }

static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

static void st_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

/* the fsubs / fmuls / fadds of the recompiler: the double result rounded to single */
static f32 fs(f64 a, f64 b) { return (f32)(a - b); }

static f32 fm(f64 a, f64 b) { return (f32)(a * b); }

static f32 fa(f64 a, f64 b) { return (f32)(a + b); }

/* ---- the equipped item's model draw, the 2D animation timeline ---- */

static f32 fd(f64 a, f64 b) { return (f32)(a / b); }

/* ---- the animation-element tracks and transform, element lookups, the colour lerp ---- */

/* fmadds through the recompiler's own fused multiply-add (single rounding, as the original) */
static f64 fmadds_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, false, false, &r)) r = (f64)(f32)(a * c + b);
    return r;
}

static f64 fneg_x(f64 v) { union { f64 d; u64 u; } x = { v }; x.u ^= 0x8000000000000000ull; return x.d; }

/* ---- names for the AE (2D animation) objects, offsets as the game code uses them ---- */

/* float constant pool (r2 - x) */
#define POOL_F32_0_0        0x3ff8   /* f32 0.0 */
#define POOL_F32_0_98       0x3fd8   /* f32 0.98 */
#define POOL_F32_1_0        0x3fec   /* f32 1.0 */
#define POOL_F32_TIME_0     0x3fc8   /* f32 0.0: start time of a time-range query */
#define POOL_F32_65536      0x3fb8   /* f32 65536.0: initial range minimum (any time is below it) */
#define POOL_F32_M65536     0x3fb4   /* f32 -65536.0: initial range maximum */
#define POOL_F32_END_KEY    0x3fbc   /* f32 -0.5: a key time below this ends a track */

/* TAeLayer (a TObject; the clip player is embedded at +0x1C) */
enum { AELAYER_VTABLE = 0x18, AELAYER_CLIP_PLAYER = 0x1c, AELAYER_SIZE = 0xa4 };

/* TAeAnimClipPlayer: plays one clip of an AE object */
enum {
    CLIP_FLAGS        = 0x04,    /* low five bits play mode (1 when 0), bits 5..7 extra flags */
    CLIP_START        = 0x08,    /* start time argument */
    CLIP_TIME         = 0x0c,    /* current time (f32, starts at 0.0) */
    CLIP_RANGE_MIN    = 0x10,    /* f32 time range of the clip (AeTimeline_GetTimeRange) */
    CLIP_RANGE_MAX    = 0x14,
    CLIP_HOOK_COUNT   = 0x78,    /* number of hooks collected from the animation */
    CLIP_HOOK_TABLE   = 0x7c,    /* hook table, CLIP_HOOK_ENTRY bytes per hook */
    CLIP_COUNT_REFS   = 0x80,    /* non-zero: the player counts its reference on the clip */
    CLIP_CLIP         = 0x84,    /* the TAeObject (package) being played */
    CLIP_HOOK_ENTRY   = 0x18,
    CLIP_MAX_HOOKS    = 0x96,
    STK_HOOK_IDS      = 8        /* SetClip frame: halfword list of hook ids */
};

/* TAeLayer / clip player, more fields (the base names are CLIP_* above) */
enum {
    CLIP_POS_X       = 0x18,     /* f32 translation of the layer */
    CLIP_POS_Y       = 0x1c,
    CLIP_DEPTH       = 0x20,     /* f32 depth, copied to AEST_DEPTH (Ae_SetF20 sets it) */
    CLIP_ROT         = 0x24,     /* f32 rotation in degrees */
    CLIP_SCALE_X     = 0x28,
    CLIP_SCALE_Y     = 0x2c,
    CLIP_SPEED       = 0x30,     /* f32 frame speed factor */
    CLIP_COLOR       = 0x34,     /* RGBA colour block */
    CLIP_VEC_COUNT   = 0x44,     /* number of corner vectors (0 or 4) */
    CLIP_VECS        = 0x48      /* 4 vec3 (0xC bytes each) */
};

/* TAeObject / AePackage (an AE file): animation block, texture table, load state */
enum {
    AEOBJ_VTABLE      = 0x18,
    AEOBJ_LAYER_COUNT = 0x1c,    /* layers created from the object */
    AEOBJ_ANIM        = 0x20,    /* relocated animation block */
    AEOBJ_TEX         = 0x24,    /* relocated texture table */
    AEOBJ_FLAGS       = 0x28,    /* AEOBJ_F_* */
    AEOBJ_STATE       = 0x2c,
    AEOBJ_PENDING     = 0x30,    /* pending load list entry */
    AEOBJ_PENDING2    = 0x34,
    AEOBJ_LOADING     = 0x38,    /* byte */
    AEOBJ_BUFFER      = 0x58
};
#define AEOBJ_F_LOADED   1u      /* animation and textures are present */
#define AEOBJ_F_LOADING  2u      /* the file is being loaded */
#define AEOBJ_WARN_MSG   G_AEOBJ_WARN_MSG   /* OSReport text: the object still has layers */
#define AE_FMT_PAE       G_AE_FMT_PAE   /* "%s.pae" file name format */
#define AE_TMPBUF_MAX_SIZE 0x37000     /* largest file read through the shared temporary buffer */

/* animation block: base[0] and base[1] are offsets (relocated to pointers) */
enum { AEANIM_ENTRIES = 4 };         /* base[1]: the timeline entries (also the clip's "timeline") */
enum { AEANIM_TIMELINE = 4, TEXTAB_COUNT = 4, TEXTAB_ENTRY_SIZE = 0xc };

/* timeline node (0x3C bytes): halfword type at +0 (0 ends the list) */
enum {
    AE_NODE_SIZE = 0x3c,
    AE_NODE_SUB = 2,             /* halfword: sub-timeline index (type 2) */
    AE_NODE_DENOM = 0x10,        /* f32 time divisor */
    AE_NODE_T_START = 0x14,      /* f32 start (in divisor units) */
    AE_NODE_T_END_LO = 0x18,
    AE_NODE_T_END_HI = 0x1c,
    AE_NODE_PTR_FIRST = 0x20,    /* words +0x20..+0x38 are pointers (relocated) */
    AE_NODE_PTR_LAST = 0x38,
    AE_NODE_SUBTIMELINE = 2,     /* type: refers to another timeline */
    AE_NODE_HOOK = 3             /* type: a hook (index collected by CollectHooks) */
};

/* AE package file header */
enum {
    PKG_FLAGS = 2,               /* halfword, bit 0: payload is PRS-compressed */
    PKG_RAW_SIZE = 4,
    PKG_ANIM_OFS = 0xc, PKG_ANIM_SIZE = 0x10,
    PKG_TEX_OFS = 0x14, PKG_TEX_SIZE = 0x18,
    PKG_GVR_OFS = 0x1c,
    PKG_PAYLOAD = 0x20           /* payload (animation, textures, GVR) starts here */
};

/* TCCAdAeSinglePlyFileSelect: four save-slot name / record texts */
enum {
    FILESEL_MODE = 0x34, FILESEL_ROOT = 0x60, FILESEL_LAYER = 0x64, FILESEL_LAYOUT = 0x6c,
    FILESEL_NAME = 0x7c,         /* slot 0 name text; slot i: + i * FILESEL_SLOT_STRIDE */
    FILESEL_WINLOSS = 0x90,      /* the slot's "wins / losses" line */
    FILESEL_HAS_RECORD = 0xbc,   /* non-zero: the win / loss line is shown */
    FILESEL_SLOT_STRIDE = 0x44,
    FILESEL_SLOTS_SIZE = 0x110,
    FILESEL_NAME_MAX = 0x13,
    FILESEL_LINE_MAX = 0x28
};
#define FILESEL_ELEM_TABLE  G_FILESEL_ELEM_TABLE   /* layout element ids, 8 bytes per slot, 0x20 per mode */
#define FILESEL_FMT_RECORD  G_FILESEL_FMT_RECORD   /* "%s %4d      %s %4d" */

/* An animation track: keys of `stride` bytes {f32 time, f32 value...}, ended by a time below the
 * pool's r2-0x3FBC. At time t: past the last key = the last key's values (none written for an
 * empty track); at or before the first key = the first key's; else the two keys around t,
 * linearly (u = (t - t0) / (t1 - t0), v0 + u x (v1 - v0) with fmadds). */
static u32 ae_track_find(CPUState* ctx, u32 keys, u32 stride, f64 t, u32* prev) {
    const f64 end = (f64)pool(ctx, POOL_F32_END_KEY);
    u32 p = 0;
    for (;; p = keys, keys += stride) {
        const f64 kt = (f64)g_f32(ctx, keys);
        if (kt < end) { *prev = p; return 0; }       /* past the end: the last key (p), if any */
        if (t <= kt) { *prev = p; return keys; }
    }
}

static void ae_track_eval(CPUState* ctx, const u32* out, u32 n, u32 keys, u32 stride) {
    if (!keys) return;
    const f64 t = ctx->fpr[1];
    u32 p;
    const u32 k = ae_track_find(ctx, keys, stride, t, &p);
    if (!k) {
        if (p) for (u32 i = 0; i < n; i++) mem_write32(ctx, out[i], mem_read32(ctx, p + 4 + 4 * i));
        return;
    }
    if (!p) {
        for (u32 i = 0; i < n; i++) mem_write32(ctx, out[i], mem_read32(ctx, k + 4 + 4 * i));
        return;
    }
    const f64 pt = (f64)g_f32(ctx, p);
    const f64 u = (f64)fd((f64)fs(t, pt), (f64)fs((f64)g_f32(ctx, k), pt));
    for (u32 i = 0; i < n; i++) {
        const f64 pv = (f64)g_f32(ctx, p + 4 + 4 * i);
        st_f32(ctx, out[i], (f32)fmadds_x(ctx, u, (f64)fs((f64)g_f32(ctx, k + 4 + 4 * i), pv), pv));
    }
}

/* ---- the projected-shadow setup ---- */

static f64 lfd_at(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } m = { ((u64)rd(ctx, a) << 32) | rd(ctx, a + 4) };
    return m.d;
}

/* ---- sprite clipping, light colours, the SJIS glyph map, layout number / sprite callbacks ---- */

/* fnmsubs through the recompiler's fused multiply-add: -(a x c - b), single rounding */
static f64 fnmsubs_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, true, true, &r)) r = (f64)(f32)-(a * c - b);
    return r;
}

/* the two card-sprite callback setters: (arg << 16) | clamp(f1 x r2-0x41E4 as an int, 0..0xFFFF) */
static void card_sprite_callback(CPUState* ctx, u32 cb) {
    const u32 f = port_frame_enter(ctx, 0x10);
    R_LFS(0, GUEST_R2 - 0x41E4); R_FMULS(0, 0, 1);
    u64 r = 0;
    if (!ppc_fctiw(ctx, ctx->fpr[0], true, &r)) port_branch("card sprite callback: float conversion refused");
    { union { u64 u; f64 d; } x = { r }; ctx->fpr[0] = x.d; }
    mem_write32(ctx, f + 8, (u32)(r >> 32)); mem_write32(ctx, f + 0xC, (u32)r);
    s32 v = (s32)(u32)r;
    if (v > 0xFFFF) v = 0xFFFF;
    if (v < 0) v = 0;
    ctx->gpr[0] = (ctx->gpr[5] << 16) & 0xFFFF0000u;
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback, ctx->gpr[3], ctx->gpr[4], cb, ctx->gpr[0] | (u32)v);
    port_frame_leave(ctx, 0x10);
}

/* ---- the first particle element's step ---- */

/* fctiwz fpr[r] in place (ps0 only), the double stored at `at`; the low word */
static u32 fctiwz_to(CPUState* ctx, u32 r, u32 at) {
    u64 v = 0;
    if (!ppc_fctiw(ctx, ctx->fpr[r], true, &v)) port_branch("fctiwz_to: float conversion refused");
    mem_write32(ctx, at, (u32)(v >> 32)); mem_write32(ctx, at + 4, (u32)v);
    return (u32)v;
}

/* ---- boxed / wrapped layout text ---- */

/* one line of `*p` into the line buffer (f+0x3C): characters (two-byte SJIS ones while f+8 is set) and
 * escape codes (TNECFontEORFunction_ParseEscapeCodes, colour into f+0xC) until a newline or the end, or
 * - unless the spec scrolls (flag 4) - until the measured width (Font_MeasureWidth, f31 the int-to-float
 * magic) passes the box width (f29): the last character is then taken back. `*start` follows the line
 * end; `fit` keeps the last width that fitted in f27 */
static void tb_line(CPUState* ctx, u32 f, u32 sp, u32* p, u32* start, int fit) {
    u32 b = f + 0x3C;
    while (mem_read8(ctx, *p) != 0) {
        *p = guest_call(ctx, PSO3_TNECFontEORFunction_ParseEscapeCodes, *p, f + 8, f + 0xC, b);
        const u8 c = mem_read8(ctx, b);
        if (c == 0 && mem_read8(ctx, *p) == 0xA) {
            *p += 1;
            mem_write8(ctx, b, 0);
            *start = *p;
            return;
        }
        if (c == 0) {
            const u32 lead = mem_read8(ctx, *p) & 0xE0;
            if (rd(ctx, f + 8) != 0 && (lead == 0x80 || lead == 0xE0) && mem_read8(ctx, *p + 1) != 0) {
                mem_write8(ctx, b, mem_read8(ctx, *p)); *p += 1; b++;
            }
            mem_write8(ctx, b, mem_read8(ctx, *p)); *p += 1; b++;
            mem_write8(ctx, b, 0);
        }
        mem_write32(ctx, f + 0x394, guest_call(ctx, PSO3_Font_MeasureWidth, f + 0x3C));
        mem_write32(ctx, f + 0x390, 0x43300000u);
        ctx->fpr[0] = lfd_at(ctx, f + 0x390);
        R_FSUBS(0, 0, 31);
        if (ctx->fpr[0] > ctx->fpr[29] && !(rd(ctx, sp + 8) & 4)) {
            mem_write8(ctx, b - (*p - *start), 0);
            *p = *start;
            return;
        }
        if (fit) R_FMR(27, 0);
        *start = *p;
    }
}

/* the scrolling offset of a line `w` wide (f`wr`) in the box (f29): box width - (t mod (w + box)), t the
 * time x 4 (divwu: a zero divisor gives 0); the integer at `iat`, the double at `dat`, result in f`out` */
static void tb_scroll(CPUState* ctx, u32 wr, u32 t, u32 iat, u32 dat, u32 out) {
    R_FADDS(0, wr, 29);
    ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_S32_M);
    const u32 n = fctiwz_to(ctx, 0, iat);
    const u32 m = t - (n ? t / n : 0) * n;
    mem_write32(ctx, dat, 0x43300000u); mem_write32(ctx, dat + 4, m ^ 0x80000000u);
    ctx->fpr[0] = lfd_at(ctx, dat);
    R_FSUBS(0, 0, 1); R_FSUBS(out, 29, 0);
}

/* the text drawn (Font_DrawString, mode `mode`) at (f27, f`yr`, z at `zat`), after its shadow for flag
 * 0x10 (offset r2-0x41FC, nearer by r2-0x41F8, colour RGB inverted) */
static void tb_draw(CPUState* ctx, u32 f, u32 flags, u32 s, u32 yr, u32 zat, u32 mode) {
    if (flags & 0x10) {
        R_LFS(2, GUEST_R2 - 0x41FC); R_LFS(3, zat); R_LFS(0, GUEST_R2 - 0x41F8);
        R_FADDS(1, 2, 27); R_FADDS(2, 2, yr); R_FSUBS(3, 3, 0);
        const u32 c = rd(ctx, f + 0xC);
        guest_call(ctx, PSO3_Font_DrawString, s, (c & 0xFF000000u) | (~c & 0xFFFFFFu), mode);
    }
    R_FMR(1, 27); R_FMR(2, yr); R_LFS(3, zat);
    guest_call(ctx, PSO3_Font_DrawString, s, rd(ctx, f + 0xC), mode);
}

/* ---- layout digits ---- */

/* glyph `g` appended to the run at f+0x54 (count `*n`): its size (CardGlyph_GetSize, sheet 0xE) widens
 * the run (f31) and raises its height (f30) */
static void dg_push(CPUState* ctx, u32 f, s32* n, u32 g) {
    mem_write32(ctx, f + 0x54 + 4 * (u32)*n, g);
    *n += 1;
    guest_call(ctx, PSO3_CardGlyph_GetSize, 0xE, g, f + 0x1C, f + 0x18);
    R_LFS(0, f + 0x1C); R_LFS(1, f + 0x18);
    R_FADDS(31, 31, 0);
    if (ctx->fpr[1] > ctx->fpr[30]) R_FMR(30, 1);
}

/* PSO3_LayoutElem_SetTextWrapped(layout, id, arg) (original: 0x80224DBC, 11 ins): sets the draw
 * callback of layout element `id` to the text-wrapping routine at 0x80223B60 with `arg` as its
 * argument. */
void port_LayoutElem_SetTextWrapped(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_LayoutElem_SetDrawCallback, ctx->gpr[3], ctx->gpr[4], PSO3_LayoutElem_DrawTextWrapped, ctx->gpr[5]);
}

/* PSO3_TAeLayer_Dtor(this, flags) (original: 0x8024EB0C, 28 ins): for a non-null object: vtable,
 * +0x1C = vtable + 0x18 (secondary base), destroys the clip player at +0x1C (flags 0), TObject_Dtor
 * (flags 0) and frees the memory when (s16)flags > 0.  Returns `this`. */
void port_TAeLayer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + AELAYER_VTABLE, AE_LAYER_VTABLE);
        g_w32(ctx, self + AELAYER_CLIP_PLAYER, AE_LAYER_VTABLE + 0x18);
        guest_call(ctx, K_TAeAnimClipPlayer_Dtor, self + AELAYER_CLIP_PLAYER, 0);
        guest_call(ctx, K_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TAeLayer_Ctor(this, _, package, clip, flags) (original: 0x8024EB7C, 28 ins): TObject_Ctor,
 * constructs the clip player at +0x1C (Ctor2(this+0x1C, package, clip, flags, 0)), vtable 0x8047B890,
 * +0x1C = vtable + 0x18, +0 = r13-0x6CA4.  Returns `this`. */
void port_TAeLayer_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7];
    guest_call(ctx, K_TObject_Ctor, self);
    guest_call(ctx, K_TAeAnimClipPlayer_Ctor2, self + AELAYER_CLIP_PLAYER, a5, a6, a7, 0);
    g_w32(ctx, self + AELAYER_VTABLE, AE_LAYER_VTABLE);
    g_w32(ctx, self + AELAYER_CLIP_PLAYER, AE_LAYER_VTABLE + 0x18);
    g_w32(ctx, self + 0x00, g_u32(ctx, G_VTABLE_PTR_TAELAYER));
    ctx->gpr[3] = self;
}

/* PSO3_AeAnimPlayer_SetClip(this, clip, startTime, flags) (original: 0x8024F614, 101 ins): detaches
 * from the previous clip (+0x84; its use counter, +0x1C, is decremented when the player counts
 * references: +0x80), attaches the new one (counter incremented), sets the play flags (+4: low five bits
 * of `flags`, or 1 when zero, plus bits 5..7), the start / time range (+8 = startTime, +0xC =
 * pool -0x3FF8, +0x10 / +0x14 from AeTimeline_GetTimeRange), resets the playback floats (+0x18..+0x44),
 * collects the animation's hook list (up to 0x96 halfwords in the 0x150-byte frame at sp+8; count
 * +0x78) and builds the 0x18-byte-per-entry hook table at +0x7C (halfword hook id, halfword 0). */
void port_AeAnimPlayer_SetClip(CPUState* ctx) {
    enum { FRAME = 0x150 };
    const u32 self = ctx->gpr[3], clip = ctx->gpr[4], start = ctx->gpr[5], flags = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* detach from the previous clip */
    const u32 old = g_u32(ctx, self + CLIP_CLIP);
    if (old != 0) {
        if (g_s32(ctx, self + CLIP_COUNT_REFS) != 0) guest_call(ctx, K_Counter_Dec1c, old, self);
        g_w32(ctx, self + CLIP_CLIP, 0);
    }
    if (clip != 0 && g_s32(ctx, self + CLIP_COUNT_REFS) != 0) guest_call(ctx, K_Object_Inc1c, clip, self);
    /* attach the new clip and set play flags, start time and time range */
    u32 low = flags & 0x1f;
    if (low == 0) low = 1;
    g_w32(ctx, self + CLIP_CLIP, clip);
    g_w32(ctx, self + CLIP_FLAGS, low | (flags & 0xE0));
    const f64 f0 = pl(ctx, POOL_F32_0_0);
    g_w32(ctx, self + CLIP_START, start);
    stfs(ctx, self + CLIP_TIME, f0);
    {
        const u32 tl = g_u32(ctx, g_u32(ctx, g_u32(ctx, self + CLIP_CLIP) + AEOBJ_ANIM) + AEANIM_TIMELINE);
        guest_call(ctx, K_AeTimeline_GetTimeRange_Thunk, tl, start & 0xFFFF, self + CLIP_RANGE_MIN, self + CLIP_RANGE_MAX);
    }
    /* reset the playback floats: 0.0, 0.98 (+0x20) and 1.0 (+0x28..+0x40) */
    const f64 f2 = pl(ctx, POOL_F32_0_0), f1 = pl(ctx, POOL_F32_0_98), fz = pl(ctx, POOL_F32_1_0);
    stfs(ctx, self + CLIP_POS_X, f2);
    stfs(ctx, self + CLIP_POS_Y, f2);
    stfs(ctx, self + CLIP_DEPTH, f1);
    stfs(ctx, self + CLIP_ROT, f2);
    for (u32 o = CLIP_SCALE_X; o <= 0x40; o += 4) stfs(ctx, self + o, fz);
    g_w32(ctx, self + CLIP_VEC_COUNT, 0);
    g_w32(ctx, self + CLIP_HOOK_COUNT, 0);
    g_w32(ctx, self + CLIP_HOOK_TABLE, 0);
    {
        const u32 tl = g_u32(ctx, g_u32(ctx, g_u32(ctx, self + CLIP_CLIP) + AEOBJ_ANIM) + AEANIM_TIMELINE);
        guest_call(ctx, K_AeAnim_CollectHooks, tl, (u32)(s32)(s16)start, sp + STK_HOOK_IDS, CLIP_MAX_HOOKS, self + CLIP_HOOK_COUNT);
    }
    /* collect the animation's hooks and rebuild the hook table */
    const u32 tab = g_u32(ctx, self + CLIP_HOOK_TABLE);
    if (tab != 0) {
        guest_call(ctx, K_SysFreeIfNotNull, tab);
        g_w32(ctx, self + CLIP_HOOK_TABLE, 0);
    }
    const s32 n = g_s32(ctx, self + CLIP_HOOK_COUNT);
    if (n > 0) {
        g_w32(ctx, self + CLIP_HOOK_TABLE, guest_call(ctx, K_SysAlloc2, (u32)n * CLIP_HOOK_ENTRY));
        u32 dst = g_u32(ctx, self + CLIP_HOOK_TABLE);
        for (s32 i = 0; i < g_s32(ctx, self + CLIP_HOOK_COUNT); i++) {
            g_w16(ctx, dst, (u32)g_s16(ctx, sp + STK_HOOK_IDS + (u32)i * 2));
            g_w16(ctx, dst + 2, 0);
            dst += CLIP_HOOK_ENTRY;
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TAeAnimClipPlayer_Dtor(this, flags) (original: 0x8024F7A8, 36 ins): for a non-null object:
 * vtable 0x8047B8C4, detaches the clip (+0x84; counter decremented when +0x80 is set), frees the hook
 * table (+0x7C) and the object itself when (s16)flags > 0 (SysFree).  Returns `this`. */
void port_TAeAnimClipPlayer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self, AE_CLIP_VTABLE);
        const u32 clip = g_u32(ctx, self + CLIP_CLIP);
        if (clip != 0) {
            if (g_s32(ctx, self + CLIP_COUNT_REFS) != 0) guest_call(ctx, K_Counter_Dec1c, clip, self);
            g_w32(ctx, self + CLIP_CLIP, 0);
        }
        const u32 tab = g_u32(ctx, self + CLIP_HOOK_TABLE);
        if (tab != 0) {
            guest_call(ctx, K_SysFreeIfNotNull, tab);
            g_w32(ctx, self + CLIP_HOOK_TABLE, 0);
        }
        if ((s16)flags > 0) guest_call(ctx, K_SysFree, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TAeAnimClipPlayer_Ctor2(this, clip, start, flags, countRefs) (original: 0x8024F838, 19 ins):
 * vtable 0x8047B8C4, no hook table, +0x80 = countRefs, no clip; then SetClip(this, clip, start,
 * flags).  Returns `this`. */
void port_TAeAnimClipPlayer_Ctor2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    g_w32(ctx, self, AE_CLIP_VTABLE);
    g_w32(ctx, self + CLIP_HOOK_TABLE, 0);
    g_w32(ctx, self + CLIP_COUNT_REFS, ctx->gpr[7]);
    g_w32(ctx, self + CLIP_CLIP, 0);
    guest_call(ctx, K_AeAnimPlayer_SetClip, self, ctx->gpr[4], ctx->gpr[5], ctx->gpr[6]);
    ctx->gpr[3] = self;
}

/* PSO3_TAeObject_CancelIfNotLoaded(this) (original: 0x8024F974, 30 ins): when bit 0 of +0x28 is clear:
 * state +0x2C = 4, byte +0x38 = 0, the pending list entry (+0x30, marked through List_MarkByKey, then
 * +0x30 / +0x34 cleared) and the buffer at +0x58 (SysFreeIfNotNull, cleared) are dropped. */
void port_TAeObject_CancelIfNotLoaded(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_Field28_Bit1, self) != 0) return;
    g_w32(ctx, self + AEOBJ_STATE, 4);
    g_w8(ctx, self + AEOBJ_LOADING, 0);
    const u32 entry = g_u32(ctx, self + AEOBJ_PENDING);
    if (entry != 0) {
        guest_call(ctx, K_List_MarkByKey, entry);
        g_w32(ctx, self + AEOBJ_PENDING, 0);
        g_w32(ctx, self + AEOBJ_PENDING2, 0);
    }
    const u32 buf = g_u32(ctx, self + AEOBJ_BUFFER);
    if (buf != 0) {
        guest_call(ctx, K_SysFreeIfNotNull, buf);
        g_w32(ctx, self + AEOBJ_BUFFER, 0);
    }
}

/* PSO3_TAeLayer_Create(package, clipId, flags) (original: 0x8024FAF0, 28 ins): 0 unless bit 0 of
 * package+0x28 is set; else allocates 0xA4 bytes and constructs a TAeLayer on it (Ctor(p, package,
 * package, clipId, flags)); returns it (0 when the allocation failed). */
void port_TAeLayer_Create(CPUState* ctx) {
    const u32 pkg = ctx->gpr[3], id = ctx->gpr[4], fl = ctx->gpr[5];
    if (guest_call(ctx, K_Field28_Bit1, pkg) == 0) { ctx->gpr[3] = 0; return; }
    u32 p = guest_call(ctx, K_Heap_Alloc, AELAYER_SIZE);
    if (p != 0) p = guest_call(ctx, K_TAeLayer_Ctor, p, pkg, pkg, id, fl);
    ctx->gpr[3] = p;
}

/* PSO3_TAeObject_Dtor(this, flags) (original: 0x8024FD00, 52 ins): for a non-null object: vtable
 * 0x8047B8DC, CancelIfNotLoaded, releases the texture (+0x24: Nj_ReleaseTexture, then freed when
 * flag +0x28 bit 0 is set, pointer cleared), frees +0x20 under the same flag, warns through OSReport
 * when the object still has layers (+0x1C > 0), TObject_Dtor(this, 0) and frees the memory when
 * (s16)flags > 0.  Returns `this`.  Logs (host side). */
void port_TAeObject_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + AEOBJ_VTABLE, AE_OBJ_VTABLE);
        guest_call(ctx, K_TAeObject_CancelIfNotLoaded, self);
        u32 p = g_u32(ctx, self + AEOBJ_TEX);
        if (p != 0) {
            guest_call(ctx, K_Nj_ReleaseTexture, p);
            if (g_u32(ctx, self + AEOBJ_FLAGS) & AEOBJ_F_LOADED) guest_call(ctx, K_SysFreeIfNotNull, g_u32(ctx, self + AEOBJ_TEX));
            g_w32(ctx, self + AEOBJ_TEX, 0);
        }
        p = g_u32(ctx, self + AEOBJ_ANIM);
        if (p != 0 && (g_u32(ctx, self + AEOBJ_FLAGS) & AEOBJ_F_LOADED) != 0) {
            guest_call(ctx, K_SysFreeIfNotNull, p);
            g_w32(ctx, self + AEOBJ_ANIM, 0);
        }
        if ((s32)guest_call(ctx, K_TAeObject_Get_1C, self) > 0) guest_call(ctx, K_OSReport, AEOBJ_WARN_MSG);
        guest_call(ctx, K_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_AeTexTable_Relocate(table) (original: 0x8024FDD0, 15 ins): makes the table's pointers
 * absolute: table[0] (the entry array offset) += table, then for each of table[1] entries of 0xC bytes
 * the first word += table. */
void port_AeTexTable_Relocate(CPUState* ctx) {
    const u32 t = ctx->gpr[3];
    g_w32(ctx, t, g_u32(ctx, t) + t);
    u32 p = g_u32(ctx, t);
    for (u32 i = 0; i < g_u32(ctx, t + TEXTAB_COUNT); i++, p += TEXTAB_ENTRY_SIZE) g_w32(ctx, p, g_u32(ctx, p) + t);
}

/* PSO3_AeAnim_Relocate(base) (original: 0x8024FE0C, 53 ins): makes an AE animation block absolute:
 * base[0] += base, base[1] += base; then walks the 0x3C-byte entries at base[1] (groups ended by a
 * zero-halfword entry; two zero entries in a row end the table) and adds `base` to each non-zero
 * pointer among the words at +0x20 .. +0x38. */
void port_AeAnim_Relocate(CPUState* ctx) {
    const u32 base = ctx->gpr[3];
    g_w32(ctx, base, g_u32(ctx, base) + base);
    g_w32(ctx, base + AEANIM_ENTRIES, g_u32(ctx, base + AEANIM_ENTRIES) + base);
    u32 p = g_u32(ctx, base + AEANIM_ENTRIES);
    while (g_u16(ctx, p) != 0) {
        do {
            for (u32 o = AE_NODE_PTR_FIRST; o <= AE_NODE_PTR_LAST; o += 4) {
                const u32 v = g_u32(ctx, p + o);
                if (v != 0) g_w32(ctx, p + o, v + base);
            }
            p += AE_NODE_SIZE;
        } while (g_u16(ctx, p) != 0);
        p += AE_NODE_SIZE;
    }
}

/* PSO3_AePackage_Parse(this, file) (original: 0x8024FEE0, 74 ins): parses an AE package file image:
 * when the header flag (halfword +2, bit 0) says the payload is PRS-compressed, it is decompressed
 * into a temporary buffer (size at +4); the animation block (offset +0xC, size +0x10) and the texture
 * table (offset +0x14, size +0x18) are copied to fresh allocations and relocated; they become
 * this+0x20 / +0x24 and bit 0 of +0x28 is set; the GVR texture data (offset +0x1C) is uploaded -
 * on failure the texture table pointer is cleared again; the temporary buffer is freed. */
void port_AePackage_Parse(CPUState* ctx) {
    const u32 self = ctx->gpr[3], hdr = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 tmp = 0;
    if (g_u16(ctx, hdr + PKG_FLAGS) & 1) {
        tmp = guest_call(ctx, K_SysAlloc2, g_u32(ctx, hdr + PKG_RAW_SIZE));
        guest_call(ctx, K_PRS_Decompress, hdr + PKG_PAYLOAD, tmp);
    }
    /* the payload follows the header, or is the decompressed copy */
    const u32 base = (g_u16(ctx, hdr + PKG_FLAGS) & 1) ? tmp : hdr + PKG_PAYLOAD;
    const u32 animSrc = base + g_u32(ctx, hdr + PKG_ANIM_OFS);
    const u32 texSrc = base + g_u32(ctx, hdr + PKG_TEX_OFS);
    const u32 gvr = base + g_u32(ctx, hdr + PKG_GVR_OFS);
    const u32 anim = guest_call(ctx, K_SysAlloc2, g_u32(ctx, hdr + PKG_ANIM_SIZE));
    guest_call(ctx, K_memmove, anim, animSrc, g_u32(ctx, hdr + PKG_ANIM_SIZE));
    const u32 tex = guest_call(ctx, K_SysAlloc2, g_u32(ctx, hdr + PKG_TEX_SIZE));
    guest_call(ctx, K_memmove, tex, texSrc, g_u32(ctx, hdr + PKG_TEX_SIZE));
    guest_call(ctx, K_AeAnim_Relocate, anim);
    guest_call(ctx, K_AeTexTable_Relocate, tex);
    g_w32(ctx, self + AEOBJ_FLAGS, g_u32(ctx, self + AEOBJ_FLAGS) | AEOBJ_F_LOADED);
    g_w32(ctx, self + AEOBJ_ANIM, anim);
    g_w32(ctx, self + AEOBJ_TEX, tex);
    /* upload the textures; on failure drop the texture table */
    const s32 r = (s32)guest_call(ctx, K_Gvr_UploadToGX, gvr, g_u32(ctx, self + AEOBJ_TEX));
    if (r < 0) {
        g_w32(ctx, sp + 0xc, 0);
        g_w32(ctx, sp + 8, 0);
        guest_call(ctx, K_Gvr_Unknown38d018, sp + 0xc, sp + 8);
        guest_call(ctx, K_Gvr_Unknown388e74, 0);
        g_w32(ctx, self + AEOBJ_TEX, 0);
    }
    if (tmp != 0) guest_call(ctx, K_SysFreeIfNotNull, tmp);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_AePackage_LoadFile(this, name) (original: 0x80250008, 59 ins): sets bit 1 of +0x28 (loading),
 * asks the file size; for an empty / missing file clears the bit again.  Otherwise the file is read
 * into a temporary buffer - the shared one ("TAeObject" key, TmpBuf_Alloc) when it is free
 * (GetGlobal5DDC != 0) and the file is at most 0x37000 bytes, else a fresh allocation - and parsed
 * (AePackage_Parse); the buffer is released.  Reads a file (host-side I/O). */
void port_AePackage_LoadFile(CPUState* ctx) {
    const u32 self = ctx->gpr[3], name = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    g_w32(ctx, self + AEOBJ_FLAGS, g_u32(ctx, self + AEOBJ_FLAGS) | AEOBJ_F_LOADING);
    s32 size = (s32)guest_call(ctx, K_File_GetSize, name);
    if (size <= 0) {
        g_w32(ctx, self + AEOBJ_FLAGS, g_u32(ctx, self + AEOBJ_FLAGS) & ~AEOBJ_F_LOADING);
        port_frame_leave(ctx, 0x30);
        return;
    }
    u32 viaTmp = 0, buf;
    g_w32(ctx, sp + 8, g_u32(ctx, G_STR_TAE_OBJECT));
    g_w32(ctx, sp + 0xc, g_u32(ctx, G_STR_BJECT));
    g_w16(ctx, sp + 0x10, g_u16(ctx, 0x8041AB6Cu));
    if (guest_call(ctx, K_GetGlobal5DDC) != 0 && size <= AE_TMPBUF_MAX_SIZE) {
        buf = guest_call(ctx, K_TmpBuf_Alloc, sp + 8);
        viaTmp = 1;
    } else {
        buf = guest_call(ctx, K_SysAlloc2, (u32)size);
    }
    guest_call(ctx, K_File_Read, name, buf);
    guest_call(ctx, K_AePackage_Parse, self, buf);
    if (viaTmp != 0) guest_call(ctx, K_TmpBuf_ReleaseByKey, sp + 8);
    else guest_call(ctx, K_SysFreeIfNotNull, buf);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_AePackage_Ctor(this, _, nameId, fromFile) (original: 0x80250130, 42 ins): TObject_Ctor, vtable
 * 0x8047B8DC, +0 = r13-0x6CB0, +0x1C / +0x28 / +0x20 / +0x24 = 0, InitFields2c(this), then formats
 * the file name "%s.pae" (sprintf into the 0xA0-byte frame at sp+8, arg nameId) and loads it
 * (LoadFile when `fromFile` != 0, else Str_Copy_Thunk6).  Returns `this`. */
void port_AePackage_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], nameId = ctx->gpr[5], fromFile = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + AEOBJ_VTABLE, VTABLE_TAeObject);
    g_w32(ctx, self + 0x00, g_u32(ctx, G_VTABLE_PTR_AEPACKAGE));
    g_w32(ctx, self + AEOBJ_LAYER_COUNT, 0);
    g_w32(ctx, self + AEOBJ_FLAGS, 0);
    guest_call(ctx, K_Object_InitFields2c, self);
    g_w32(ctx, self + AEOBJ_ANIM, 0);
    g_w32(ctx, self + AEOBJ_TEX, 0);
    guest_call(ctx, K_sprintf, sp + 8, AE_FMT_PAE, nameId);
    if ((s32)fromFile != 0) guest_call(ctx, K_AePackage_LoadFile, self, sp + 8);
    else guest_call(ctx, K_Str_Copy_Thunk6, self, sp + 8);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0xA0);
}

/* PSO3_AeAnim_CollectHooks(base, index, out, max, count) (original: 0x80250290, 57 ins): walks the
 * 0x3C-byte timeline entries starting at base + (s16)index * 0x3C until the first with type 0:
 * a type-2 entry recurses into the sub-timeline (its halfword +2); a type-3 entry appends its
 * index to the halfword list `out` (count word at *count) unless already present.  `max` is
 * unused by the original.  Calls itself recursively. */
void port_AeAnim_CollectHooks(CPUState* ctx) {
    const u32 base = ctx->gpr[3], out = ctx->gpr[5], max = ctx->gpr[6], cnt = ctx->gpr[7];
    u32 idx = ctx->gpr[4];
    u32 p = base + (u32)((s32)(s16)idx * AE_NODE_SIZE);
    while (g_u16(ctx, p) != 0) {
        const u32 type = g_u16(ctx, p);
        if (type == AE_NODE_SUBTIMELINE) {
            guest_call(ctx, K_AeAnim_CollectHooks, base, (u32)(s32)(s16)g_u16(ctx, p + AE_NODE_SUB), out, max, cnt);
        } else if (type == AE_NODE_HOOK) {
            const s32 n = g_s32(ctx, cnt);
            const s32 want = (s16)idx;
            s32 i = 0;
            if (n > 0) {
                for (; i < n; i++)
                    if (want == g_s16(ctx, out + (u32)i * 2)) break;
            }
            if (i == n) {
                g_w16(ctx, out + (u32)n * 2, idx);
                g_w32(ctx, cnt, g_u32(ctx, cnt) + 1);
            }
        }
        p += AE_NODE_SIZE;
        idx++;
    }
}

/* PSO3_AeTimeline_GetTimeRange_Thunk(base, index, outMin, outMax) (original: 0x80250E00, 14 ins):
 * preloads *outMin / *outMax with float-pool constants (-0x3FB8 / -0x3FB4) and calls GetTimeRange with
 * start time -0x3FC8, window (-0x3FC8, -0x3FB8). */
void port_AeTimeline_GetTimeRange_Thunk(CPUState* ctx) {
    const u32 pMin = ctx->gpr[5], pMax = ctx->gpr[6];
    const f64 f1 = pl(ctx, POOL_F32_TIME_0), f3 = pl(ctx, POOL_F32_65536), f0 = pl(ctx, POOL_F32_M65536);
    stfs(ctx, pMin, f3);
    stfs(ctx, pMax, f0);
    setf(ctx, 1, f1); setf(ctx, 2, f1); setf(ctx, 3, f3);
    guest_call(ctx, K_AeTimeline_GetTimeRange, ctx->gpr[3], ctx->gpr[4], pMin, pMax);
}

/* PSO3_AeTimeline_GetTimeRange(base, index, outMin, outMax; f1 = time, f2 = lo, f3 = hi)
 * (original: 0x80250E38, 73 ins): walks the timeline entries from base + (index & 0xFFFF) * 0x3C until
 * a type-0 entry.  Per entry: start = time + e[+0x14] / e[+0x10], end-lo = start + e[+0x18] / e[+0x10],
 * end-hi = start + e[+0x1C] / e[+0x10], clamped to [lo, hi]; a type-2 entry recurses into its
 * sub-timeline (halfword +2) with (start, lo', hi'); types 1 and 3 widen *outMin / *outMax.
 * Uses (and so preserves) f29..f31 (frame 0x50, spilled with port_save_fpr). */
void port_AeTimeline_GetTimeRange(CPUState* ctx) {
    const u32 base = ctx->gpr[3], idx = ctx->gpr[4], pMin = ctx->gpr[5], pMax = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x50);
    port_save_fpr(ctx, sp + 0x40, 31);
    port_save_fpr(ctx, sp + 0x30, 30);
    port_save_fpr(ctx, sp + 0x20, 29);
    const f64 t0 = ctx->fpr[1], lo = ctx->fpr[2], hi = ctx->fpr[3];
    u32 p = base + (idx & 0xFFFF) * AE_NODE_SIZE;
    while (g_u16(ctx, p) != 0) {
        const u32 type = g_u16(ctx, p);
        const f64 den = lfs(ctx, p + AE_NODE_DENOM);
        const f64 q1 = fdivs(lfs(ctx, p + AE_NODE_T_START), den);
        const f64 q2 = fdivs(lfs(ctx, p + AE_NODE_T_END_LO), den);
        const f64 q3 = fdivs(lfs(ctx, p + AE_NODE_T_END_HI), den);
        const f64 start = fadds(t0, q1);
        f64 e0 = fadds(start, q2), e1 = fadds(start, q3);
        if (e0 < lo) e0 = lo;
        if (e1 > hi) e1 = hi;
        if (type == AE_NODE_SUBTIMELINE) {
            setf(ctx, 1, start); setf(ctx, 2, e0); setf(ctx, 3, e1);
            guest_call(ctx, K_AeTimeline_GetTimeRange, base, g_u16(ctx, p + AE_NODE_SUB), pMin, pMax);
        } else if (type == 1 || type == AE_NODE_HOOK) {
            if (e0 < lfs(ctx, pMin)) stfs(ctx, pMin, e0);
            if (e1 > lfs(ctx, pMax)) stfs(ctx, pMax, e1);
        }
        p += AE_NODE_SIZE;
    }
    port_frame_leave(ctx, 0x50);
}

/* PSO3_TCCAdAeSinglePlyFileSelect_RefreshSlotTexts(this) (original: 0x802DC2F8, 127 ins): when the
 * layout mode (+0x34) is 1 or 2: clears the 0x110-byte name block at +0x7C and, for the four save
 * slots (0x44 bytes of text each), fills the slot's name (strncpy 0x13 from the character info) and
 * its "wins / losses" line (snprintf "%s %4d      %s %4d" with the win / loss ratings +1 and the two
 * text strings (0x26, 5 / 6)) - or an empty slot's text (0xE, 0x1C) when the slot is unused or the
 * parent scene is not in a name-entry state - then sets each slot's two layout elements (table at
 * 0x80423A58 + (mode == 2) * 0x20, 8 bytes per slot) through SetTextWrapped; without the scene state
 * the names are cleared (ClearNames). */
void port_TCCAdAeSinglePlyFileSelect_RefreshSlotTexts(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 inScene = 0;
    {
        const u32 sc = guest_call(ctx, K_TAdChrSelBSlotGC_GetParentScene, self);
        if (sc != 0 && guest_call(ctx, K_Object_CheckStateRange2, sc) != 0) inScene = 1;
    }
    const s32 mode = g_s32(ctx, self + FILESEL_MODE);
    if (mode != 1 && mode != 2) return;
    const u32 which = mode == 2 ? 1u : 0u;
    guest_call(ctx, K_memset, self + FILESEL_NAME, 0, FILESEL_SLOTS_SIZE);
    const u32 table = FILESEL_ELEM_TABLE + (which << 5);
    /* per slot: name, win / loss line, then the two layout elements */
    for (u32 i = 0; i < 4; i++) {
        const u32 e = self + i * FILESEL_SLOT_STRIDE, tab = table + i * 8;
        const u32 info = guest_call(ctx, K_SaveSlot_GetCharInfo, i);
        u32 loss = 0, win = 0;
        const u32 used = guest_call(ctx, K_SaveSlot_IsUsed_Thunk5, i);
        if (used != 0) {
            const u32 obj = guest_call(ctx, K_Object_GetAt1390, used);
            if (obj != 0) {
                win = guest_call(ctx, K_WinRating_Get_Thunk, obj);
                loss = guest_call(ctx, K_LossRating_GetDisplay, obj);
            }
        }
        if (info != 0 && inScene != 0) {
            guest_call(ctx, K_strncpy, e + FILESEL_NAME, g_u32(ctx, info), FILESEL_NAME_MAX);
            const u32 s6 = guest_call(ctx, K_Text_GetString, 0x26, 6);
            const u32 s5 = guest_call(ctx, K_Text_GetString, 0x26, 5);
            guest_call(ctx, K_snprintf, e + FILESEL_WINLOSS, FILESEL_LINE_MAX, FILESEL_FMT_RECORD, s5, win + 1, s6, loss + 1);
            g_w32(ctx, e + FILESEL_HAS_RECORD, 1);
        } else {
            const u32 s = guest_call(ctx, K_Text_GetString, 0xe, 0x1c);
            guest_call(ctx, K_strncpy, e + FILESEL_NAME, s, FILESEL_NAME_MAX);
            guest_call(ctx, K_strncpy, e + FILESEL_WINLOSS, 0x80584070u, FILESEL_LINE_MAX);
            g_w32(ctx, e + FILESEL_HAS_RECORD, 0);
        }
        u32 lay = g_u32(ctx, self + FILESEL_LAYOUT);
        if (lay != 0) lay += 0x1c;
        guest_call(ctx, K_LayoutElem_SetTextWrapped, lay, g_u32(ctx, tab), e + FILESEL_NAME);
        if (g_s32(ctx, e + FILESEL_HAS_RECORD) != 0) {
            lay = g_u32(ctx, self + FILESEL_LAYOUT);
            if (lay != 0) lay += 0x1c;
            guest_call(ctx, K_LayoutElem_SetTextWrapped, lay, g_u32(ctx, tab + 4), e + FILESEL_WINLOSS);
        }
    }
    if (inScene == 0) guest_call(ctx, K_FileSelect_ClearNames, self);
}

/* PSO3_TCCAdAeSinglePlyFileSelect_State1_Update(this) (original: 0x802DCE90, 40 ins): on a state
 * change clears the update counter (r13-0x3DAC) and builds the narrow layout; with missing layers
 * goes to state 2; otherwise counts the update, refreshes the slot texts and goes to state 2 once the
 * layer object (+0x64) is absent or has its flag 0x80 set. */
void port_TCCAdAeSinglePlyFileSelect_State1_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TCCMenuSeqBase_IsStateJustChanged, self) != 0) {
        g_w32(ctx, G_AE_SINGLE_FILE_SELECT_UPDATE_COUNT, 0);
        guest_call(ctx, K_FileSelect_BuildLayout_Narrow, self);
    }
    if (guest_call(ctx, K_FileSelect_AreLayersMissing, self) != 0) {
        guest_call(ctx, K_TCCMenuSeqBase_SetState, self, 2);
        return;
    }
    g_w32(ctx, G_AE_SINGLE_FILE_SELECT_UPDATE_COUNT, g_u32(ctx, G_AE_SINGLE_FILE_SELECT_UPDATE_COUNT) + 1);
    guest_call(ctx, K_FileSelect_RefreshSlotTexts, self);
    const u32 layer = g_u32(ctx, self + FILESEL_LAYER);
    if (layer == 0 || guest_call(ctx, K_CardObjFlags_Test80, layer + AELAYER_CLIP_PLAYER) != 0)
        guest_call(ctx, K_TCCMenuSeqBase_SetState, self, 2);
}

/* PSO3_TCCAdAeSinglePlyFileSelect_UpdateStates(this) (original: 0x802DCF30, 34 ins): without the
 * root object (+0x60) forces state 3; then runs the handler of the current layout mode (+0x34): 1 ->
 * State1_Update, 2 -> State2_Update, 3 -> RequestClose. */
void port_TCCAdAeSinglePlyFileSelect_UpdateStates(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, self + FILESEL_ROOT) == 0) guest_call(ctx, K_TCCMenuSeqBase_SetState, self, 3);
    const s32 st = g_s32(ctx, self + FILESEL_MODE);
    if (st == 2) guest_call(ctx, K_FileSelect_State2_Update, self);
    else if (st == 3) guest_call(ctx, K_TCCMenuSeqBase_RequestClose, self);
    else if (st == 1) guest_call(ctx, K_FileSelect_State1_Update, self);
}

/* ---- names for the layer / animation-state / element / hook fields used from here on ---- */

/* float constant pool entries (r2 - x), see tools/port_peek.py */
#define POOL_F32_ANGLE_UNITS   0x3ff4   /* f32 182.0444 = 65536 / 360: Ninja angle units per degree */
#define POOL_F32_FRAME_EPS     0x3fe4   /* f32 1e-4: slack of the frame range tests */
#define POOL_F32_M1_0          0x3fe0   /* f32 -1.0: the bounce flips the speed */
#define POOL_F32_M2_0          0x3fdc   /* f32 -2.0: and moves the frame back two steps */
#define POOL_F32_LIVE_EPS      0x3fd0   /* f32 1e-4: added to the local time of an element */
#define POOL_F32_0_5           0x3fcc   /* f32 0.5: pivot = half the element size */
#define POOL_F32_ANGLE_UNITS_B 0x3fc4   /* f32 182.0444: the same factor, second copy */
#define POOL_F32_1_0_B         0x3fc0   /* f32 1.0: scale z, second copy */
#define POOL_F32_TXT_0_0       0x4210   /* f32 0.0 */
#define POOL_F32_TXT_0_5       0x420c   /* f32 0.5 */
#define POOL_F32_TXT_LINE      0x4200   /* f32 20.0: text line height */
#define POOL_F32_TXT_255       0x4204   /* f32 255.0: colour channel scale */
#define POOL_F32_DIG_0_5       0x4264   /* f32 0.5 */
#define POOL_F32_DIG_0_0       0x4260   /* f32 0.0 */
#define POOL_F32_DIG_1_0       0x425c   /* f32 1.0 */
#define POOL_F32_DIG_255       0x4258   /* f32 255.0: colour channel scale */

/* CLIP_FLAGS bits: the low bits are the end-of-range mode */
enum {
    CLIPF_MODE_HOLD    = 0x01,   /* stop at the start, ended */
    CLIPF_MODE_BOUNCE  = 0x02,   /* reverse the speed */
    CLIPF_MODE_ONESHOT = 0x04,   /* ended, CardObjFlags_Set20 */
    CLIPF_MODE_BACK    = 0x18,   /* one step back, ended, Object_Set4Bit6 */
    CLIPF_PAUSED_20    = 0x20,   /* no advance, no draw */
    CLIPF_PAUSED_40    = 0x40,   /* no advance */
    CLIPF_HIDDEN       = 0x80,   /* no draw */
    CLIPF_ENDED        = 0x100,
    CLIPF_EXCLUSIVE_END = 0x200  /* the end frame is one step earlier */
};

/* the 0x60-byte animation state (TAeLayer_GetDrawParams fills it; Struct60_Copy copies it) */
enum {
    AEST_BASE0       = 0x00,     /* animation block word 0 */
    AEST_ELEMS       = 0x04,     /* animation block word 1: the AE_NODE_SIZE elements */
    AEST_TIME        = 0x08,     /* f32 current time */
    AEST_DEPTH       = 0x0c,     /* f32, the clip's CLIP_DEPTH */
    AEST_FLAGS16     = 0x10,     /* halfword, the element flags are or'ed in */
    AEST_RGBA_R      = 0x14,     /* f32 channels, RGBA order (x 255 for the colour) */
    AEST_RGBA_G      = 0x18,
    AEST_RGBA_B      = 0x1c,
    AEST_RGBA_A      = 0x20,
    AEST_QUAD_COUNT  = 0x24,     /* corner vectors; non-zero once the corners are known */
    AEST_QUAD_PTS    = 0x28,     /* 4 vec3 */
    AEST_HOOK_COUNT  = 0x58,
    AEST_HOOK_TABLE  = 0x5c
};

/* timeline element (AE_NODE_*, 0x3C bytes), more fields */
enum {
    AE_NODE_TYPE     = 0x00,     /* halfword: 0 ends the list, 1 sprite, 2 sub-timeline, 3 hook */
    AE_NODE_FLAGS    = 0x04,     /* halfword, or'ed into AEST_FLAGS16 */
    AE_NODE_PIVOT_X  = 0x08,     /* f32 size x (pivot = half), also the box width of text */
    AE_NODE_PIVOT_Y  = 0x0c,
    AE_NODE_TRK_BACK = 0x20,     /* track (2 values): translation applied after the rotation */
    AE_NODE_TRK_POS  = 0x24,     /* track (2 values): translation */
    AE_NODE_TRK_SCALE = 0x28,    /* track (2 values) */
    AE_NODE_TRK_ROT  = 0x2c,     /* track (1 value) */
    AE_NODE_TRK_CH0  = 0x30,     /* track (1 value) multiplying AEST_RGBA_R */
    AE_NODE_TRK_CH123 = 0x34,    /* track (3 values) multiplying AEST_RGBA_G / B / A */
    AE_NODE_TRK_QUAD = 0x38,     /* track of 4 corners */
    AE_NODE_SPRITE   = 1
};

/* layout element / hook record (CLIP_HOOK_ENTRY bytes at CLIP_HOOK_TABLE) */
enum {
    LELEM_ID         = 0x00,     /* halfword */
    LELEM_KIND       = 0x02,     /* halfword, LELEM_K_* */
    LELEM_DATA       = 0x04,     /* the kind's data: text record (16 bytes), callback, timeline index */
    LELEM_ARG        = 0x08,
    LELEM_TEX        = 0x14,     /* texture list of a text / sprite element */
    LELEM_K_NONE     = 0,
    LELEM_K_SPRITE   = 1,        /* also: a text record */
    LELEM_K_TIMELINE = 2,
    LELEM_K_LAYER    = 4,
    LELEM_K_CALLBACK = 5
};

/* hook callback record: (fn)(state, index, arg) */
enum { HOOKCB_FN = 0, HOOKCB_INDEX = 4, HOOKCB_ARG = 8 };

/* frames of the functions below */
enum {
    STK_TRAV_ARG0 = 0x08, STK_TRAV_A = 0x0c, STK_TRAV_B = 0x10,   /* DrawTransformed: traverse argument */
    STK_PARAMS    = 0x14,                                           /* DrawTransformed: the 0x60 state */
    STK_NODE_COPY = 0x68,                                           /* DrawNode: state copy */
    STK_NODE_TMP  = 0x08,                                           /* DrawNode: state of a layer hook */
    STK_TRAV_COPY = 0x08,                                           /* Traverse: state copy */
    STK_XF_COL_A  = 0x10, STK_XF_COL_B = 0x0c, STK_XF_COL_C = 0x08, /* BuildElementXform: colour track out */
    STK_XF_ALPHA  = 0x14, STK_XF_ANGLE = 0x18, STK_XF_Y = 0x1c, STK_XF_X = 0x20,
    STK_XF_QUAD   = 0x24, STK_XF_MATRIX = 0x54,
    STK_DRAW_PARAMS = 0x08                                          /* DrawFrame: the state */
};

/* PSO3_AePackage_CreateForLang(owner, name, flag, lang) (original: 0x802E6CE0, 35 ins): builds the
 * language-specific asset file name (BuildAssetFileName(sp+8, name, Lang_GetFileSuffix(lang)); an
 * out-of-range language (not 0..4) is replaced by 1 when r13-0x5A04 is non-zero, else 0), allocates
 * 0x5C bytes and constructs an AePackage (AePackage_Ctor(p, owner, nameBuf, flag)).  Returns it
 * (0 on allocation failure).  The 0x40-byte frame holds the name buffer (sp+8). */
void port_AePackage_CreateForLang(CPUState* ctx) {
    /* the arguments, kept in locals */
    const u32 owner = ctx->gpr[3], name = ctx->gpr[4], flag = ctx->gpr[5];
    s32 lang = (s32)ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x40);
#if PSO_THIS_BUILD != PSO_BUILD_NTSC
    if (lang < 0 || lang >= 5) lang = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) != 0 ? 1 : 0;      /* PAL: out-of-range language -> English / default */
#endif
    /* file name = name + the language suffix, built in the frame */
    const u32 suffix = guest_call(ctx, K_Lang_GetFileSuffix, (u32)lang);
    guest_call(ctx, K_BuildAssetFileName, sp + 8, name, suffix);
    /* allocate the 0x5C-byte package and construct it; stays 0 when the allocation failed */
    u32 p = guest_call(ctx, K_Heap_Alloc, 0x5c);
    if (p != 0) p = guest_call(ctx, PSO3_AePackage_Ctor, p, owner, sp + 8, flag);
    ctx->gpr[3] = p;
    port_frame_leave(ctx, 0x40);
}

/* ---- the 2D animation layer draw ---- */

/* PSO3_TAeLayer_DrawTransformed(layer, a, b) (original: 0x8024ED4C) -> AeAnim_Traverse's result:
 * the layer's draw parameters (TAeLayer_GetDrawParams into the frame), then under a pushed identity
 * matrix: translate (+0x18, +0x1C, the pool's z), rotate Z by (pool factor x +0x24) truncated to
 * Ninja units, scale (+0x28, +0x2C, the pool's z); the traverse gets {GAME_AE_TRAVERSE_ARG0, a, b},
 * the parameters and the layer's (s16) +8; the matrix popped */
void port_TAeLayer_DrawTransformed(CPUState* ctx) {
    const u32 layer = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x90);
    u32 s[3];
    stmw(ctx, f + 0x84, 29, s);
    ctx->gpr[29] = layer; ctx->gpr[30] = a; ctx->gpr[31] = b;
    /* gather the layer's draw state into the frame */
    guest_call(ctx, PSO3_TAeLayer_GetDrawParams, layer, f + STK_PARAMS);
    ctx->gpr[0] = 0;
    mem_write32(ctx, f + 0x6C, 0); mem_write32(ctx, f + 0x70, 0);   /* two frame words zeroed (never read here) */
    /* push a fresh matrix: translate, rotate Z, scale */
    guest_call(ctx, PSO3_Nj_PushMatrixFrom, 0);
    guest_call(ctx, PSO3_Nj_UnitMatrix, 0);
    set_both(ctx, 1, g_f32(ctx, layer + CLIP_POS_X)); set_both(ctx, 2, g_f32(ctx, layer + CLIP_POS_Y)); set_both(ctx, 3, pool(ctx, POOL_F32_0_0));
    guest_call(ctx, PSO3_Nj_TranslateM, 0);
    const f32 ang = fm(pool(ctx, POOL_F32_ANGLE_UNITS), g_f32(ctx, layer + CLIP_ROT));
    u64 iv = 0;
    if (!ppc_fctiw(ctx, (f64)ang, true, &iv)) port_branch("RenderDraw: float conversion refused");
    mem_write32(ctx, f + 0x78, (u32)(iv >> 32)); mem_write32(ctx, f + 0x7C, (u32)iv);
    set_both(ctx, 1, pool(ctx, POOL_F32_ANGLE_UNITS));
    guest_call(ctx, PSO3_Nj_RotateZ, 0, (u32)iv);
    set_both(ctx, 1, g_f32(ctx, layer + CLIP_SCALE_X)); set_both(ctx, 2, g_f32(ctx, layer + CLIP_SCALE_Y)); set_both(ctx, 3, pool(ctx, POOL_F32_1_0));
    guest_call(ctx, PSO3_Nj_Scale, 0);
    /* the traverse argument {template word, a, b} */
    mem_write32(ctx, f + STK_TRAV_ARG0, mem_read32(ctx, GAME_AE_TRAVERSE_ARG0));
    mem_write32(ctx, f + STK_TRAV_A, a);
    mem_write32(ctx, f + STK_TRAV_B, b);
    /* walk the layer's timeline from its start element */
    const u32 r = guest_call(ctx, PSO3_AeAnim_Traverse, f + STK_PARAMS, (u32)(s32)(s16)mem_read32(ctx, layer + CLIP_START), f + STK_TRAV_ARG0);
    ctx->gpr[31] = r;
    /* pop the matrix, return the traverse result */
    guest_call(ctx, PSO3_Nj_PopMatrixN, 1);
    ctx->gpr[3] = r;
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x90);
}

/* PSO3_AeTimeline_DrawNode(state, first) (original: 0x80250564): the 2D animation elements from
 * index `first` (0x3C bytes each in state +4) up to a type-0 one. An element is live while
 * t = (state +8 - start / rate) x rate (start +0x14, rate +0x10) satisfies [+0x18, +0x1C) after
 * the pool's offset (NaN counts as live). A live one copies the state (Struct60_Copy into the frame),
 * stores t (+8 of the copy), ors its flags (+4) into the copy's +0x10 halfword, pushes a matrix,
 * builds its transform (AeAnim_BuildElementXform), then by type: 1 = a sprite (the copy's +0 moves
 * on 16 x element +2; AeSprite_DrawQuad), 2 = a sub-timeline (element +2), 3 = a hook
 * (AeAnim_FindHook): hook kind 1 = a sprite from its own texture list, 2 = a sub-timeline, 4 = a
 * layer (its draw parameters, a texture list from Object_ProcessSub84, the timeline TCAeFrm_Get8),
 * 5 = a callback (fn +4)(copy, index, +8) then Gx_SetupScreenQuadState; the current texture list is
 * put back after each. Then the matrix popped. */
void port_AeTimeline_DrawNode(CPUState* ctx) {
    const u32 st = ctx->gpr[3];
    u32 idx = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x100);
    port_save_fpr(ctx, f + 0xF0, 31); port_save_fpr(ctx, f + 0xE0, 30);
    const f64 s30 = ctx->fpr[30], s31 = ctx->fpr[31];
    u32 s[6];
    stmw(ctx, f + 0xC8, 26, s);
    const u32 copy = f + STK_NODE_COPY;
    ctx->gpr[30] = idx; ctx->gpr[29] = st; ctx->gpr[31] = copy;
    set_both(ctx, 31, pool(ctx, POOL_F32_LIVE_EPS));
    u32 el = mem_read32(ctx, st + AEST_ELEMS) + (u32)(s32)(s16)idx * AE_NODE_SIZE;
    ctx->gpr[28] = el;
    while (mem_read16(ctx, el) != 0) {
        const f32 rate = g_f32(ctx, el + AE_NODE_DENOM);
        const f32 t = fm(fs(g_f32(ctx, st + AEST_TIME), fd(g_f32(ctx, el + AE_NODE_T_START), rate)), rate);
        set_both(ctx, 30, t);
        const f64 at = (f64)fa(ctx->fpr[31], t);
        const f64 lo = (f64)g_f32(ctx, el + AE_NODE_T_END_LO), hi = (f64)g_f32(ctx, el + AE_NODE_T_END_HI);
        if (at < lo || at > hi || at == hi) {                           /* not live: no matrix pushed */
            idx++; ctx->gpr[30] = idx;
            el = mem_read32(ctx, st + AEST_ELEMS) + (u32)(s32)(s16)idx * AE_NODE_SIZE;
            ctx->gpr[28] = el;
            continue;
        }
        /* live: a copy of the state with the local time and the element's flags */
        guest_call(ctx, PSO3_Struct60_Copy, copy, st);
        st_f32(ctx, f + STK_NODE_COPY + AEST_TIME, t);
        mem_write16(ctx, f + STK_NODE_COPY + AEST_FLAGS16, (u16)(mem_read16(ctx, f + STK_NODE_COPY + AEST_FLAGS16) | mem_read16(ctx, el + AE_NODE_FLAGS)));
        guest_call(ctx, PSO3_Nj_PushMatrixFrom, 0);
        guest_call(ctx, PSO3_AeAnim_BuildElementXform, copy, (u32)(s32)(s16)idx);
        /* by type: draw the sprite, descend into a sub-timeline, or run a hook */
        const u32 type = mem_read16(ctx, el + AE_NODE_TYPE);
        if (type == AE_NODE_SPRITE) {
            mem_write32(ctx, copy, mem_read32(ctx, copy) + (mem_read16(ctx, el + AE_NODE_SUB) << 4));
            guest_call(ctx, PSO3_AeSprite_DrawQuad, copy);
        } else if (type == AE_NODE_SUBTIMELINE) {
            guest_call(ctx, PSO3_AeTimeline_DrawNode, copy, (u32)(s32)(s16)mem_read16(ctx, el + AE_NODE_SUB));
        } else if (type == AE_NODE_HOOK) {
            const u32 h = guest_call(ctx, PSO3_AeAnim_FindHook, copy, (u32)(s32)(s16)idx);
            ctx->gpr[28] = h;
            if (h) {
                const u32 kind = mem_read16(ctx, h + LELEM_KIND);
                if (kind == LELEM_K_SPRITE) {
                    const u32 saved = guest_call(ctx, NJ_FN_TEX_CURRENT_LIST);
                    ctx->gpr[27] = saved;
                    guest_call(ctx, PSO3_Nj_SetTexList, mem_read32(ctx, h + LELEM_TEX));
                    mem_write32(ctx, copy, h + LELEM_DATA);
                    guest_call(ctx, PSO3_AeSprite_DrawQuad, copy);
                    guest_call(ctx, PSO3_Nj_SetTexList, saved);
                } else if (kind == LELEM_K_TIMELINE) {
                    guest_call(ctx, PSO3_AeTimeline_DrawNode, copy, (u32)(s32)(s16)mem_read16(ctx, h + LELEM_DATA));
                } else if (kind == LELEM_K_LAYER) {
                    const u32 layer = mem_read32(ctx, h + LELEM_ARG);
                    ctx->gpr[27] = layer;
                    const u32 saved = guest_call(ctx, NJ_FN_TEX_CURRENT_LIST);
                    ctx->gpr[26] = saved;
                    guest_call(ctx, PSO3_TAeLayer_GetDrawParams, layer, f + STK_NODE_TMP);
                    mem_write32(ctx, copy, mem_read32(ctx, f + STK_NODE_TMP)); mem_write32(ctx, f + STK_NODE_COPY + AEST_ELEMS, mem_read32(ctx, f + STK_NODE_TMP + AEST_ELEMS));
                    mem_write32(ctx, f + STK_NODE_COPY + AEST_HOOK_COUNT, mem_read32(ctx, f + STK_NODE_TMP + AEST_HOOK_COUNT)); mem_write32(ctx, f + STK_NODE_COPY + AEST_HOOK_TABLE, mem_read32(ctx, f + STK_NODE_TMP + AEST_HOOK_TABLE));
                    if (mem_read32(ctx, h + LELEM_DATA) == 0) mem_write32(ctx, f + STK_NODE_COPY + AEST_TIME, mem_read32(ctx, f + STK_NODE_TMP + AEST_TIME));
                    guest_call(ctx, PSO3_Nj_SetTexList, guest_call(ctx, PSO3_Object_ProcessSub84, layer));
                    const u32 sub = guest_call(ctx, PSO3_TCAeFrm_Get8, layer);
                    guest_call(ctx, PSO3_AeTimeline_DrawNode, copy, (u32)(s32)(s16)sub);
                    guest_call(ctx, PSO3_Nj_SetTexList, saved);
                } else if (kind == LELEM_K_CALLBACK) {
                    const u32 saved = guest_call(ctx, NJ_FN_TEX_CURRENT_LIST);
                    ctx->gpr[26] = saved;
                    ctx->gpr[12] = mem_read32(ctx, h + LELEM_DATA);
                    guest_call(ctx, ctx->gpr[12], copy, (u32)(s32)(s16)idx, mem_read32(ctx, h + LELEM_ARG));
                    guest_call(ctx, PSO3_Nj_SetTexList, saved);
                    guest_call(ctx, PSO3_Gx_SetupScreenQuadState);
                }
            }
        }
        /* next element, matrix popped */
        idx++; ctx->gpr[30] = idx;
        el = mem_read32(ctx, st + AEST_ELEMS) + (u32)(s32)(s16)idx * AE_NODE_SIZE;
        ctx->gpr[28] = el;
        guest_call(ctx, PSO3_Nj_PopMatrixN, 1);
    }
    ctx->ps1[31] = g_f32(ctx, f + 0xFC); ctx->fpr[31] = s31;
    ctx->ps1[30] = g_f32(ctx, f + 0xEC); ctx->fpr[30] = s30;
    lmw(ctx, 26, s);
    port_frame_leave(ctx, 0x100);
}

/* PSO3_AeTrack_Eval1(out, keys, f1 time) (original: 0x80250BFC): one value, keys of 8 bytes {time, value} */
void port_AeTrack_Eval1(CPUState* ctx) {
    const u32 out[1] = { ctx->gpr[3] };
    ae_track_eval(ctx, out, 1, ctx->gpr[4], 8);
}

/* PSO3_AeTrack_Eval2(out a, out b, keys, f1 time) (original: 0x80250C84): two values, keys of 12 */
void port_AeTrack_Eval2(CPUState* ctx) {
    const u32 out[2] = { ctx->gpr[3], ctx->gpr[4] };
    ae_track_eval(ctx, out, 2, ctx->gpr[5], 0xC);
}

/* PSO3_AeTrack_Eval3(out a, out b, out c, keys, f1 time) (original: 0x80250D30): three values,
 * keys of 16 */
void port_AeTrack_Eval3(CPUState* ctx) {
    const u32 out[3] = { ctx->gpr[3], ctx->gpr[4], ctx->gpr[5] };
    ae_track_eval(ctx, out, 3, ctx->gpr[6], 0x10);
}

/* PSO3_AeTrack_EvalQuad(out, keys, f1 time) (original: 0x80250ABC): a quad's four corners, keys of
 * 0x24 bytes {time, 4 x (x, y)}, written as four {x, y, z} with z = the pool's r2-0x3FC8. Returns
 * 0 for no track, else 1 (also when an empty track wrote nothing). */
void port_AeTrack_EvalQuad(CPUState* ctx) {
    const u32 out = ctx->gpr[3], keys = ctx->gpr[4];
    if (!keys) { ctx->gpr[3] = 0; return; }
    /* the key pair around the time (f1) */
    const f64 t = ctx->fpr[1];
    u32 p;
    const u32 k = ae_track_find(ctx, keys, 0x24, t, &p);
    const u32 z = mem_read32(ctx, GUEST_R2 - POOL_F32_TIME_0);   /* f32 0.0: the corners' z */
    const u32 src = k ? (p ? 0 : k) : p;               /* a key copied as is, or 0 = interpolate */
    if (!k && !p) { ctx->gpr[3] = 1; return; }
    if (src) {
        for (u32 i = 0; i < 4; i++) {
            mem_write32(ctx, out + 0xC * i, mem_read32(ctx, src + 4 + 8 * i));
            mem_write32(ctx, out + 0xC * i + 4, mem_read32(ctx, src + 8 + 8 * i));
            mem_write32(ctx, out + 0xC * i + 8, z);
        }
    } else {
        const f64 pt = (f64)g_f32(ctx, p);
        const f64 u = (f64)fd((f64)fs(t, pt), (f64)fs((f64)g_f32(ctx, k), pt));
        for (u32 i = 0; i < 4; i++) {
            for (u32 j = 0; j < 2; j++) {
                const f64 pv = (f64)g_f32(ctx, p + 4 + 8 * i + 4 * j);
                st_f32(ctx, out + 0xC * i + 4 * j, (f32)fmadds_x(ctx, u, (f64)fs((f64)g_f32(ctx, k + 4 + 8 * i + 4 * j), pv), pv));
            }
            mem_write32(ctx, out + 0xC * i + 8, z);
        }
    }
    ctx->gpr[3] = 1;
}

/* PSO3_AeAnim_FindHook(anim, id) (original: 0x802507F8): the hook record (0x18 bytes, +0 u16 id,
 * +2 u16 enabled) with that id among anim +0x58 (count) / +0x5C (table) - 0 when absent or
 * disabled. A negative count (FLAGGED: never seen) tests the first record, as the original. */
void port_AeAnim_FindHook(CPUState* ctx) {
    const u32 anim = ctx->gpr[3], id = ctx->gpr[4];
    u32 e = rd(ctx, anim + AEST_HOOK_TABLE);
    if (!e) { ctx->gpr[3] = 0; return; }
    /* scan the table for the id */
    const s32 n = (s32)rd(ctx, anim + AEST_HOOK_COUNT);
    s32 i = 0;
    if (n > 0)
        for (u32 ctr = (u32)n; (u32)mem_read16(ctx, e) != id; ) {
            e += CLIP_HOOK_ENTRY; i++;
            if (--ctr == 0) break;
        }
    ctx->gpr[3] = (i == n || mem_read16(ctx, e + LELEM_KIND) == 0) ? 0 : e;
}

/* PSO3_LayoutElem_Find(layout, id) (original: 0x8024F0E0): the element (0x18 bytes, +0 u16 id)
 * with that id among layout +0x78 (count) / +0x7C (table), or 0 */
void port_LayoutElem_Find(CPUState* ctx) {
    const u32 lay = ctx->gpr[3];
    const s32 id = (s32)ctx->gpr[4];
    u32 e = rd(ctx, lay + CLIP_HOOK_TABLE);
    if (!e) { ctx->gpr[3] = 0; return; }
    /* scan the table for the id */
    const s32 n = (s32)rd(ctx, lay + CLIP_HOOK_COUNT);
    s32 i = 0;
    if (n > 0)
        for (u32 ctr = (u32)n; (s32)mem_read16(ctx, e) != id; ) {
            e += CLIP_HOOK_ENTRY; i++;
            if (--ctr == 0) break;
        }
    ctx->gpr[3] = i == n ? 0 : e;
}

/* PSO3_AeLayer_GetElement10(layer, index, out, out_tex) (original: 0x8024FC64): when the layer's
 * flag (Field28_Bit1) is set and its element table (*(layer +0x20)) exists, copy the 16-byte
 * element `index` to out and the layer's +0x24 to *out_tex: 1; else 0 */
void port_AeLayer_GetElement10(CPUState* ctx) {
    const u32 layer = ctx->gpr[3], idx = ctx->gpr[4], out = ctx->gpr[5], tex = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[4];
    stmw(ctx, f + 0x10, 28, s);
    ctx->gpr[28] = layer; ctx->gpr[29] = idx; ctx->gpr[30] = out; ctx->gpr[31] = tex;
    /* only for a loaded object: copy the element and report its texture table */
    u32 r = 0;
    if ((s32)guest_call(ctx, PSO3_Field28_Bit1, layer) != 0) {
        const u32 base = rd(ctx, rd(ctx, layer + AEOBJ_ANIM));
        if (base) {
            guest_call(ctx, PSO3_Copy16Bytes, out, base + (idx << 4));
            mem_write32(ctx, tex, rd(ctx, layer + AEOBJ_TEX));
            r = 1;
        }
    }
    lmw(ctx, 28, s);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/* PSO3_AeAnim_BuildElementXform(anim, index) (original: 0x80250864): element `index` (0x3C bytes
 * at anim +4) at the animation time (anim +8). Its pivot (+8 / +0xC x the pool's r2-0x3FCC):
 * the matrix at frame +0x54 = translate(pivot + the +0x24 track) - MTXTrans -, rotate Z by the
 * +0x2C track (x r2-0x3FC4, to an int angle), scale by the +0x28 track (z = r2-0x3FC0), translate
 * back (-pivot - the +0x20 track), multiplied into the current Ninja matrix. Then the +0x30 track
 * scales anim +0x14 (alpha), the +0x34 track anim +0x18..+0x20 (colour), and when anim +0x24 is 0
 * the +0x38 quad track gives the four corners, transformed by the matrix into anim +0x28. */
void port_AeAnim_BuildElementXform(CPUState* ctx) {
    const u32 anim = ctx->gpr[3], idx = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0xF0);
    f64 sf[5], sp1[5];
    for (u32 r = 31, at = 0xE0; r >= 27; r--, at -= 0x10) { port_save_fpr(ctx, f + at, r); sf[r - 27] = ctx->fpr[r]; sp1[r - 27] = ctx->ps1[r]; }
    u32 s[2];
    stmw(ctx, f + 0x98, 30, s);
    ctx->gpr[30] = anim;
    /* pivot = half the element size */
    const f64 k = (f64)pool(ctx, POOL_F32_0_5);
    set_both(ctx, 1, k);
    const u32 el = rd(ctx, anim + AEST_ELEMS) + idx * AE_NODE_SIZE;
    ctx->gpr[31] = el;
    set_both(ctx, 31, (f64)g_f32(ctx, anim + AEST_TIME));
    const f64 t = ctx->fpr[31];
    set_both(ctx, 28, (f64)fm((f64)g_f32(ctx, el + AE_NODE_PIVOT_X), k));
    set_both(ctx, 27, (f64)fm((f64)g_f32(ctx, el + AE_NODE_PIVOT_Y), k));
    ctx->fpr[29] = ctx->fpr[28]; ctx->fpr[30] = ctx->fpr[27];
    /* translate to the pivot plus the position track */
    if (rd(ctx, el + AE_NODE_TRK_POS)) {
        ctx->fpr[1] = t;
        guest_call(ctx, PSO3_AeTrack_Eval2, f + STK_XF_X, f + STK_XF_Y, rd(ctx, el + AE_NODE_TRK_POS));
        set_both(ctx, 29, (f64)fa(ctx->fpr[29], (f64)g_f32(ctx, f + STK_XF_X)));
        set_both(ctx, 30, (f64)fa(ctx->fpr[30], (f64)g_f32(ctx, f + STK_XF_Y)));
    }
    ctx->fpr[1] = ctx->fpr[29]; set_both(ctx, 3, (f64)pool(ctx, POOL_F32_TIME_0)); ctx->fpr[2] = ctx->fpr[30];
    guest_call(ctx, PSO3_MTXTrans, f + STK_XF_MATRIX);
    /* rotate Z by the rotation track */
    if (rd(ctx, el + AE_NODE_TRK_ROT)) {
        ctx->fpr[1] = t;
        guest_call(ctx, PSO3_AeTrack_Eval1, f + STK_XF_ANGLE, rd(ctx, el + AE_NODE_TRK_ROT));
        set_both(ctx, 1, (f64)pool(ctx, POOL_F32_ANGLE_UNITS_B));
        const f64 ang = (f64)fm(ctx->fpr[1], (f64)g_f32(ctx, f + STK_XF_ANGLE));
        u64 r = 0;
        if (!ppc_fctiw(ctx, ang, true, &r)) port_branch("AeAnim: float conversion refused");
        { union { u64 u; f64 d; } x = { r }; ctx->fpr[0] = x.d; }
        mem_write32(ctx, f + 0x88, (u32)(r >> 32)); mem_write32(ctx, f + 0x8C, (u32)r);
        guest_call(ctx, PSO3_Nj_RotateZ, f + STK_XF_MATRIX, (u32)r);
    }
    /* scale by the scale track */
    if (rd(ctx, el + AE_NODE_TRK_SCALE)) {
        ctx->fpr[1] = t;
        guest_call(ctx, PSO3_AeTrack_Eval2, f + STK_XF_X, f + STK_XF_Y, rd(ctx, el + AE_NODE_TRK_SCALE));
        set_both(ctx, 1, (f64)g_f32(ctx, f + STK_XF_X)); set_both(ctx, 2, (f64)g_f32(ctx, f + STK_XF_Y));
        set_both(ctx, 3, (f64)pool(ctx, POOL_F32_1_0_B));
        guest_call(ctx, PSO3_Nj_Scale, f + STK_XF_MATRIX);
    }
    /* translate back by -pivot less the back track, then multiply into the current matrix */
    ctx->fpr[30] = fneg_x(ctx->fpr[28]); ctx->fpr[29] = fneg_x(ctx->fpr[27]);
    if (rd(ctx, el + AE_NODE_TRK_BACK)) {
        ctx->fpr[1] = t;
        guest_call(ctx, PSO3_AeTrack_Eval2, f + STK_XF_X, f + STK_XF_Y, rd(ctx, el + AE_NODE_TRK_BACK));
        set_both(ctx, 30, (f64)fs(ctx->fpr[30], (f64)g_f32(ctx, f + STK_XF_X)));
        set_both(ctx, 29, (f64)fs(ctx->fpr[29], (f64)g_f32(ctx, f + STK_XF_Y)));
    }
    ctx->fpr[1] = ctx->fpr[30]; set_both(ctx, 3, (f64)pool(ctx, POOL_F32_TIME_0)); ctx->fpr[2] = ctx->fpr[29];
    guest_call(ctx, PSO3_Nj_TranslateM, f + STK_XF_MATRIX);
    guest_call(ctx, PSO3_Nj_MultiMatrix, 0, f + STK_XF_MATRIX);
    /* colour tracks scale the state's channels */
    if (rd(ctx, el + AE_NODE_TRK_CH0)) {
        ctx->fpr[1] = t;
        guest_call(ctx, PSO3_AeTrack_Eval1, f + STK_XF_ALPHA, rd(ctx, el + AE_NODE_TRK_CH0));
        st_f32(ctx, anim + AEST_RGBA_R, fm((f64)g_f32(ctx, anim + AEST_RGBA_R), (f64)g_f32(ctx, f + STK_XF_ALPHA)));
    }
    if (rd(ctx, el + AE_NODE_TRK_CH123)) {
        ctx->fpr[1] = t;
        guest_call(ctx, PSO3_AeTrack_Eval3, f + STK_XF_COL_A, f + STK_XF_COL_B, f + STK_XF_COL_C, rd(ctx, el + AE_NODE_TRK_CH123));
        st_f32(ctx, anim + AEST_RGBA_G, fm((f64)g_f32(ctx, anim + AEST_RGBA_G), (f64)g_f32(ctx, f + STK_XF_COL_A)));
        st_f32(ctx, anim + AEST_RGBA_B, fm((f64)g_f32(ctx, anim + AEST_RGBA_B), (f64)g_f32(ctx, f + STK_XF_COL_B)));
        st_f32(ctx, anim + AEST_RGBA_A, fm((f64)g_f32(ctx, anim + AEST_RGBA_A), (f64)g_f32(ctx, f + STK_XF_COL_C)));
    }
    /* corner track: evaluate once, transform the corners into the state */
    if (rd(ctx, anim + AEST_QUAD_COUNT) == 0) {
        ctx->fpr[1] = t;
        const u32 ok = guest_call(ctx, PSO3_AeTrack_EvalQuad, f + STK_XF_QUAD, rd(ctx, el + AE_NODE_TRK_QUAD));
        mem_write32(ctx, anim + AEST_QUAD_COUNT, ok);
        if (rd(ctx, anim + AEST_QUAD_COUNT) != 0) guest_call(ctx, PSO3_Nj_CalcPoints, 0, f + STK_XF_QUAD, anim + AEST_QUAD_PTS, 4);
    }
    for (u32 r = 31, at = 0xE0; r >= 27; r--, at -= 0x10) { ctx->ps1[r] = g_f32(ctx, f + at + 0xC); ctx->fpr[r] = sf[r - 27]; }
    (void)sp1;
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0xF0);
}

/* ---- layer element 0x3C, light parameter copy, item shadow transform, the glow node ---- */

/* PSO3_AeLayer_GetElement3C(layer, index, out) (original: 0x8024FB68): with the layer's flag
 * (Field28_Bit1) and its second table (*(layer +0x20) +4), element `index` (0x3C bytes) converted
 * into `out` (Struct3c_CopyU16Floats): 1; else 0 */
void port_AeLayer_GetElement3C(CPUState* ctx) {
    const u32 layer = ctx->gpr[3], idx = ctx->gpr[4], out = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[3];
    stmw(ctx, f + 0x14, 29, s);
    ctx->gpr[29] = layer; ctx->gpr[30] = idx; ctx->gpr[31] = out;
    /* only for a loaded object: convert the element */
    u32 r = 0;
    if ((s32)guest_call(ctx, PSO3_Field28_Bit1, layer) != 0) {
        const u32 base = rd(ctx, rd(ctx, layer + AEOBJ_ANIM) + AEANIM_ENTRIES);
        if (base) { guest_call(ctx, PSO3_Struct3c_CopyU16Floats, out, base + idx * AE_NODE_SIZE); r = 1; }
    }
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/* ---- layout element and Ae-frame helpers ---- */

/* A layout's elements (0x18 bytes: +0 u16 id, +2 u16 kind - 0 none, 1 text, 5 draw callback -,
 * +4..: the kind's data) are found by LayoutElem_Find. */

/* PSO3_LayoutElem_Clear(layout, id) (original: 0x8024EEE4): the element's kind = 0 */
void port_LayoutElem_Clear(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* find the element; if present its kind becomes none */
    const u32 e = guest_call(ctx, PSO3_LayoutElem_Find, ctx->gpr[3], ctx->gpr[4]);
    if (e) mem_write16(ctx, e + LELEM_KIND, LELEM_K_NONE);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_LayoutElem_SetDrawCallback(layout, id, fn, arg) (original: 0x8024EF14): kind 5, +4 fn, +8 arg */
void port_LayoutElem_SetDrawCallback(CPUState* ctx) {
    const u32 fn = ctx->gpr[5], arg = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = fn; ctx->gpr[31] = arg;
    /* find the element and store the callback */
    const u32 e = guest_call(ctx, PSO3_LayoutElem_Find, ctx->gpr[3], ctx->gpr[4]);
    if (e) { mem_write16(ctx, e + LELEM_KIND, LELEM_K_CALLBACK); mem_write32(ctx, e + LELEM_DATA, fn); mem_write32(ctx, e + LELEM_ARG, arg); }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_LayoutElem_SetText(layout, id, text16, tex) (original: 0x8024F038): kind 1, the 16-byte text
 * record copied to +4, +0x14 the texture (0: the layout resource's +0x84 -> +0x24) */
void port_LayoutElem_SetText(CPUState* ctx) {
    const u32 lay = ctx->gpr[3], src = ctx->gpr[5];
    u32 tex = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[4];
    stmw(ctx, f + 0x10, 28, s);
    ctx->gpr[28] = lay; ctx->gpr[29] = src; ctx->gpr[30] = tex;
    /* find the element: texture default, kind, text record, texture */
    const u32 e = guest_call(ctx, PSO3_LayoutElem_Find, lay, ctx->gpr[4]);
    ctx->gpr[31] = e;
    if (e) {
        if (!tex) { tex = rd(ctx, rd(ctx, lay + CLIP_CLIP) + AEOBJ_TEX); ctx->gpr[30] = tex; }
        mem_write16(ctx, e + LELEM_KIND, LELEM_K_SPRITE);
        guest_call(ctx, PSO3_Copy16Bytes, e + LELEM_DATA, src);
        mem_write32(ctx, e + LELEM_TEX, tex);
    }
    lmw(ctx, 28, s);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_LayoutElem_SetTextByIndex(layout, id, index) (original: 0x8024EFF0): text record `index` of
 * the layout resource's table (+0x84 -> +0x20 -> table, 16 bytes each); a negative index clears */
void port_LayoutElem_SetTextByIndex(CPUState* ctx) {
    const u32 lay = ctx->gpr[3], id = ctx->gpr[4];
    const s32 idx = (s32)ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    /* a negative index clears, else set the indexed text record */
    if (idx < 0) guest_call(ctx, PSO3_LayoutElem_Clear, lay, id);
    else {
        const u32 res = rd(ctx, lay + CLIP_CLIP);
        ctx->gpr[7] = res;
        guest_call(ctx, PSO3_LayoutElem_SetText, lay, id, rd(ctx, rd(ctx, res + AEOBJ_ANIM)) + ((u32)idx << 4), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_AeAnim_ResetChannelFrames(anim) (original: 0x8024EEAC): every element's kind (+2) = 0 */
void port_AeAnim_ResetChannelFrames(CPUState* ctx) {
    const u32 a = ctx->gpr[3], t = rd(ctx, a + CLIP_HOOK_TABLE);
    if (!t) return;
    for (s32 i = 0; i < (s32)rd(ctx, a + CLIP_HOOK_COUNT); i++) mem_write16(ctx, t + (u32)i * CLIP_HOOK_ENTRY + LELEM_KIND, 0);
}

/* PSO3_Ae_SetF20(obj, f1) (original: 0x8024F264): obj +0x20 = f1 */
void port_Ae_SetF20(CPUState* ctx) { st_f32(ctx, ctx->gpr[3] + 0x20, (f32)ctx->fpr[1]); }

/* ---- Ae layer frame advance, figure draw colour, texture group index, board fade ---- */

/* PSO3_TAeLayer_AdvanceFrame(layer) (original: 0x8024F4B4): unless paused (flags +4 bit 0x40 / 0x20)
 * the frame +0xC advances by GAME_AE_FRAME_STEP x the speed +0x30. When it leaves the range (frame +
 * pool r2-0x3FE4 below r2-0x3FF8, or at / past the end +0x14 - less one step for flag 0x200), by the
 * mode: 1 = held at the start (r2-0x3FF8), ended (0x100); 2 = bounce - ended once below the start,
 * the speed x r2-0x3FE0 and the frame moved by r2-0x3FDC steps (fmadds); 4 = ended,
 * CardObjFlags_Set20; 8 / 0x10 = one step back, ended, Object_Set4Bit6. */
void port_TAeLayer_AdvanceFrame(CPUState* ctx) {
    const u32 l = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    u32 fl = rd(ctx, l + CLIP_FLAGS);
    if (!(fl & CLIPF_PAUSED_40) && !(fl & CLIPF_PAUSED_20)) {
        /* advance the frame by step x speed */
        R_LFS(2, GAME_AE_FRAME_STEP); R_LFS(1, l + CLIP_SPEED); R_LFS(0, l + CLIP_TIME);
        R_FMULS(3, 2, 1); R_FADDS(0, 0, 3); R_STFS(0, l + CLIP_TIME);
        /* range test: below the start or at / past the end (f4) */
        fl = rd(ctx, l + CLIP_FLAGS);
        R_LFS(4, l + CLIP_RANGE_MAX);
        if (fl & CLIPF_EXCLUSIVE_END) R_FSUBS(4, 4, 3);
        R_LFS(1, GUEST_R2 - POOL_F32_FRAME_EPS); R_LFS(2, l + CLIP_TIME); R_LFS(0, GUEST_R2 - POOL_F32_0_0); R_FADDS(1, 1, 2);
        if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] >= ctx->fpr[4]) {
            /* out of range: act by the end mode */
            if (fl & CLIPF_MODE_HOLD) {
                R_LFS(0, GUEST_R2 - POOL_F32_0_0); R_STFS(0, l + CLIP_TIME);
                mem_write32(ctx, l + CLIP_FLAGS, rd(ctx, l + CLIP_FLAGS) | CLIPF_ENDED);
            } else if (fl & CLIPF_MODE_BOUNCE) {
                R_LFS(0, GUEST_R2 - POOL_F32_0_0);
                if (ctx->fpr[2] < ctx->fpr[0]) mem_write32(ctx, l + CLIP_FLAGS, rd(ctx, l + CLIP_FLAGS) | CLIPF_ENDED);
                R_LFS(2, l + CLIP_SPEED); R_LFS(0, GUEST_R2 - POOL_F32_M1_0); R_LFS(1, GUEST_R2 - POOL_F32_M2_0);
                R_FMULS(0, 2, 0); R_STFS(0, l + CLIP_SPEED);
                R_LFS(0, l + CLIP_TIME); R_FMADDS(0, 1, 3, 0); R_STFS(0, l + CLIP_TIME);
            } else if (fl & CLIPF_MODE_ONESHOT) {
                mem_write32(ctx, l + CLIP_FLAGS, rd(ctx, l + CLIP_FLAGS) | CLIPF_ENDED);
                guest_call(ctx, PSO3_CardObjFlags_Set20, l);
            } else if (fl & CLIPF_MODE_BACK) {
                R_LFS(0, l + CLIP_TIME); R_FSUBS(0, 0, 3); R_STFS(0, l + CLIP_TIME);
                mem_write32(ctx, l + CLIP_FLAGS, rd(ctx, l + CLIP_FLAGS) | CLIPF_ENDED);
                guest_call(ctx, PSO3_Object_Set4Bit6, l);
            }
        }
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_LayoutElem_SetPackedDrawCallback(layout, id, a, b, c) (original: 0x80224E6C): the element
 * drawn by CardDraw_DrawCardAtCalculatedPoint with ((a | c << 12) << 16) | (b & 0xFFFF) */
void port_LayoutElem_SetPackedDrawCallback(CPUState* ctx) {
    const u32 a = ctx->gpr[5], b = ctx->gpr[6], c = ctx->gpr[7];
    port_frame_enter(ctx, 0x10);
    /* pack the arguments into the callback argument word */
    const u32 packed = (((a | ((c << 12) & 0xFFFFF000u)) << 16) & 0xFFFF0000u) | (b & 0xFFFF);
    ctx->gpr[7] = 0x80220000u; ctx->gpr[8] = a | ((c << 12) & 0xFFFFF000u); ctx->gpr[0] = b;
    /* register the callback */
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback, ctx->gpr[3], ctx->gpr[4], PSO3_CardDraw_DrawCardAtCalculatedPoint, packed);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_LayoutElem_SetDrawCallback_Thunk4(layout, id, arg) (original: 0x80224E40): the element drawn by
 * CardDraw_DrawCardWithGlyph(arg) */
void port_LayoutElem_SetDrawCallback_Thunk4(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[7] = 0x80220000u;
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback, ctx->gpr[3], ctx->gpr[4], PSO3_CardDraw_DrawCardWithGlyph, ctx->gpr[5]);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_AnimCtl_IsPlaying(ctl, id) (original: 0x8021767C): 1 while the control is active (+0x10) with a
 * motion (+0x28) and, for id >= 0, that motion's id (+0x24 -> +0) is `id` */
void port_AnimCtl_IsPlaying(CPUState* ctx) {
    const u32 c = ctx->gpr[3]; const s32 id = (s32)ctx->gpr[4];
    /* not playing without the active flag and a motion */
    if (rd(ctx, c + AQ_PENDING) == 0 || rd(ctx, c + AQ_COUNT) == 0) { ctx->gpr[3] = 0; return; }
    /* any motion matches a negative id, else compare the motion id */
    if (id < 0) { ctx->gpr[3] = 1; return; }
    ctx->gpr[3] = (s32)rd(ctx, rd(ctx, c + AQ_RECORDS)) == id ? 1 : 0;
}

/* PSO3_Ae_Get4(ae) (original: 0x8024F2EC): its +4 */
void port_Ae_Get4(CPUState* ctx) { ctx->gpr[3] = rd(ctx, ctx->gpr[3] + 4); }

/* PSO3_TAeLayer_GetDrawParams(layer, out) (original: 0x8024F300): the draw parameter block: the
 * animation's (+0x84 -> +0x20) two words, the frame (+0xC) and +0x20, a zero half, the colour (+0x34),
 * +0x78 / +0x7C, and the count +0x44 with, when set, the four vectors from +0x48 */
void port_TAeLayer_GetDrawParams(CPUState* ctx) {
    const u32 L = ctx->gpr[3], o = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[4];
    stmw(ctx, f + 0x10, 28, s);
    ctx->gpr[29] = o; ctx->gpr[28] = L;
    /* animation block words, time, depth, colour, hooks */
    mem_write32(ctx, o + AEST_BASE0, rd(ctx, rd(ctx, rd(ctx, L + CLIP_CLIP) + AEOBJ_ANIM)));
    mem_write32(ctx, o + AEST_ELEMS, rd(ctx, rd(ctx, rd(ctx, L + CLIP_CLIP) + AEOBJ_ANIM) + AEANIM_ENTRIES));
    R_LFS(0, L + CLIP_TIME); R_STFS(0, o + AEST_TIME);
    R_LFS(0, L + CLIP_DEPTH); R_STFS(0, o + AEST_DEPTH);
    mem_write16(ctx, o + AEST_FLAGS16, 0);
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, o + AEST_RGBA_R, L + CLIP_COLOR);
    mem_write32(ctx, o + AEST_HOOK_COUNT, rd(ctx, L + CLIP_HOOK_COUNT));
    mem_write32(ctx, o + AEST_HOOK_TABLE, rd(ctx, L + CLIP_HOOK_TABLE));
    mem_write32(ctx, o + AEST_QUAD_COUNT, rd(ctx, L + CLIP_VEC_COUNT));
    /* the four corner vectors, when the layer has them */
    if (rd(ctx, L + CLIP_VEC_COUNT) != 0) {
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[30] = i; ctx->gpr[31] = i * 0xC;
            guest_call(ctx, PSO3_Vec3_Copy, o + AEST_QUAD_PTS + i * 0xC, L + CLIP_VECS + i * 0xC);
        }
    }
    lmw(ctx, 28, s);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TAeLayer_DrawFrame(layer) (original: 0x8024F3C0): unless hidden (flags +4 bit 0x20 or 0x80) or
 * the frame (+0xC plus r2-0x3FE4) lies outside [+0x10, +0x14): the draw parameters gathered, a fresh
 * matrix translated to +0x18 / +0x1C (z r2-0x3FF8), turned by +0x24 x r2-0x3FF4 (Ninja angle) and
 * scaled by +0x28 / +0x2C (z r2-0x3FEC), the animation's texture list (+0x84 -> +0x24) set, the
 * screen-quad state and the timeline node (+8) drawn */
void port_TAeLayer_DrawFrame(CPUState* ctx) {
    const u32 L = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x80);
    mem_write32(ctx, f + 0x7C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = L;
    /* skip when paused / hidden or the frame is outside the range */
    const u32 fl = rd(ctx, L + CLIP_FLAGS);
    if (!(fl & CLIPF_PAUSED_20) && !(fl & CLIPF_HIDDEN)) {
        R_LFS(2, GUEST_R2 - POOL_F32_FRAME_EPS); R_LFS(1, L + CLIP_TIME); R_LFS(0, L + CLIP_RANGE_MIN);
        R_FADDS(1, 2, 1);
        if (!(ctx->fpr[1] < ctx->fpr[0])) {
            R_LFS(0, L + CLIP_RANGE_MAX);
            if (!(ctx->fpr[1] >= ctx->fpr[0])) {
                /* draw state, then a fresh matrix: translate, rotate Z, scale */
                guest_call(ctx, PSO3_TAeLayer_GetDrawParams, L, f + STK_DRAW_PARAMS);
                guest_call(ctx, PSO3_Nj_PushMatrixFrom, 0);
                guest_call(ctx, PSO3_Nj_UnitMatrix, 0);
                R_LFS(1, L + CLIP_POS_X); R_LFS(2, L + CLIP_POS_Y); R_LFS(3, GUEST_R2 - POOL_F32_0_0);
                guest_call(ctx, PSO3_Nj_TranslateM, 0);
                R_LFS(1, GUEST_R2 - POOL_F32_ANGLE_UNITS); R_LFS(0, L + CLIP_ROT); R_FMULS(0, 1, 0);
                u64 r = 0;
                if (!ppc_fctiw(ctx, ctx->fpr[0], true, &r)) port_branch("TAeLayer_DrawFrame: float conversion refused");
                { union { u64 u; f64 d; } x = { r }; ctx->fpr[0] = x.d; }
                mem_write32(ctx, f + 0x68, (u32)(r >> 32)); mem_write32(ctx, f + 0x6C, (u32)r);
                guest_call(ctx, PSO3_Nj_RotateZ, 0, (u32)r);
                R_LFS(1, L + CLIP_SCALE_X); R_LFS(2, L + CLIP_SCALE_Y); R_LFS(3, GUEST_R2 - POOL_F32_1_0);
                guest_call(ctx, PSO3_Nj_Scale, 0);
                /* the animation's textures, then the timeline from its start element */
                guest_call(ctx, PSO3_Nj_SetTexList, rd(ctx, rd(ctx, L + CLIP_CLIP) + AEOBJ_TEX));
                guest_call(ctx, PSO3_Gx_SetupScreenQuadState);
                guest_call(ctx, PSO3_AeTimeline_DrawNode, f + STK_DRAW_PARAMS, (u32)(s32)(s16)rd(ctx, L + CLIP_START));
                guest_call(ctx, PSO3_Nj_PopMatrixN, 1);
            }
        }
    }
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x80);
}

/* ---- card digits and textures, the Ninja state save / restore, TEV stage B, shadow off ---- */

/* PSO3_LayoutElem_SetDigits(layout, id, rgba, value) (original: 0x8021E934): the element drawn by
 * LayoutElem_DrawDigits with (value << 16) | (rgba[3] << 8) | rgba[2] */
void port_LayoutElem_SetDigits(CPUState* ctx) {
    const u32 p = ctx->gpr[5], v = ctx->gpr[6];
    port_frame_enter(ctx, 0x10);
    /* pack the value and two colour bytes into the callback argument */
    const u32 b3 = (u32)(s32)(int8_t)mem_read8(ctx, p + 3), b2 = mem_read8(ctx, p + 2);
    const u32 packed = ((v << 16) & 0xFFFF0000u) | ((b3 << 8) & 0xFF00u) | b2;
    ctx->gpr[7] = b3; ctx->gpr[8] = v; ctx->gpr[0] = b2;
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback, ctx->gpr[3], ctx->gpr[4], PSO3_LayoutElem_DrawDigits, packed);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_LayoutElem_SetGlyphNumber(layout, id, a, value, b) (original: 0x80224B34): the element drawn by
 * LayoutElem_DrawGlyphNumber with ((s16)(a | b << 12) << 16) | value (clamped to -99..99, s16) */
void port_LayoutElem_SetGlyphNumber(CPUState* ctx) {
    s32 v = (s32)ctx->gpr[6];
    port_frame_enter(ctx, 0x10);
    /* clamp to -99..99 */
    if (v > 0x63) v = 0x63;
    if (v < -0x63) v = -0x63;
    /* pack the glyph word and the value into the callback argument */
    const u32 hi = (u32)(s32)(s16)((u32)(s32)(s16)ctx->gpr[5] | ((ctx->gpr[7] << 12) & 0xFFFFF000u));
    const u32 packed = (hi << 16) | ((u32)(s32)(s16)v & 0xFFFF);
    ctx->gpr[0] = hi;
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback, ctx->gpr[3], ctx->gpr[4], PSO3_LayoutElem_DrawGlyphNumber, packed);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_LayoutElem_SetDrawCallback_Thunk14(layout, id, arg, f1) (original: 0x80224A14): drawn by
 * CardDraw_DrawCardSpriteSimple2 */
void port_LayoutElem_SetDrawCallback_Thunk14(CPUState* ctx) { card_sprite_callback(ctx, PSO3_CardDraw_DrawCardSpriteSimple2); }

/* PSO3_LayoutElem_SetDrawCallback_Thunk15(layout, id, arg, f1) (original: 0x80224A78): drawn by
 * CardDraw_DrawCardSpriteSimple3 */
void port_LayoutElem_SetDrawCallback_Thunk15(CPUState* ctx) { card_sprite_callback(ctx, PSO3_CardDraw_DrawCardSpriteSimple3); }

/* PSO3_LayoutElem_SetKind2(layout, id, value) (original: 0x8024EFA4): a negative value clears the
 * element (LayoutElem_Clear); else the element found gets kind 2 (+2) and the value (+4), as halves */
void port_LayoutElem_SetKind2(CPUState* ctx) {
    const u32 v = ctx->gpr[5];
    const u32 s31 = frame31(ctx, v);
    /* a negative value clears the element, else it is set to kind 2 with the value */
    if ((s32)v < 0) guest_call(ctx, PSO3_LayoutElem_Clear, ctx->gpr[3], ctx->gpr[4], v);
    else {
        const u32 e = guest_call(ctx, PSO3_LayoutElem_Find, ctx->gpr[3], ctx->gpr[4], v);
        if (e) { mem_write16(ctx, e + LELEM_KIND, LELEM_K_TIMELINE); mem_write16(ctx, e + LELEM_DATA, (u16)v); }
    }
    leave31(ctx, s31);
}

/* PSO3_AeAnim_Traverse(anim, idx, hook) (original: 0x80250374): from element `idx` of the animation's
 * element list (+4, 0x3C each, ended by a zero kind) on, each element live at the animation's time
 * (+8; local time (t - start / rate) x rate plus r2-0x3FD0 inside [+0x18, +0x1C)) is entered: the
 * animation copied (Struct60_Copy) with that local time and the element's flags (+4) or'ed in, a
 * matrix pushed and the element's transform built; the hook's element (+4) calls the hook (+0, with
 * its +8) and ends the walk (1); kind 2 descends into its child (+2), kind 3 into the hooked child
 * (AeAnim_FindHook, its kind 2 / +4); a found hook ends the walk (1); else 0 */
void port_AeAnim_Traverse(CPUState* ctx) {
    const u32 a = ctx->gpr[3], hook = ctx->gpr[5];
    u32 idx = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0xA0);
    port_save_fpr(ctx, f + 0x90, 31);
    const f64 s31f = ctx->fpr[31];
    port_save_fpr(ctx, f + 0x80, 30);
    const f64 s30f = ctx->fpr[30];
    u32 s[6];
    stmw(ctx, f + 0x68, 26, s);
    ctx->gpr[29] = idx; ctx->gpr[28] = a; ctx->gpr[30] = hook; ctx->gpr[31] = f + STK_TRAV_COPY;
    R_LFS(31, GUEST_R2 - POOL_F32_LIVE_EPS);
    u32 e = rd(ctx, a + AEST_ELEMS) + (u32)((s32)(s16)idx * AE_NODE_SIZE);
    ctx->gpr[26] = e;
    u32 r = 0;
    while (mem_read16(ctx, e) != 0) {
        R_LFS(0, e + AE_NODE_T_START); R_LFS(3, e + AE_NODE_DENOM); R_LFS(2, a + AEST_TIME);
        R_FDIVS(1, 0, 3); R_LFS(0, e + AE_NODE_T_END_LO);
        R_FSUBS(30, 2, 1); R_FMULS(30, 30, 3); R_FADDS(1, 31, 30);
        int live = !(ctx->fpr[1] < ctx->fpr[0]);
        if (live) { R_LFS(0, e + AE_NODE_T_END_HI); live = !(ctx->fpr[1] >= ctx->fpr[0]); }
        if (!live) {
            idx++; ctx->gpr[29] = idx;
            e = rd(ctx, a + AEST_ELEMS) + (u32)((s32)(s16)idx * AE_NODE_SIZE); ctx->gpr[26] = e;
            continue;
        }
        /* live: copy the state with the local time and the element's flags, push a matrix, build the transform */
        guest_call(ctx, PSO3_Struct60_Copy, f + STK_TRAV_COPY, a);
        R_STFS(30, f + STK_TRAV_COPY + AEST_TIME);
        mem_write16(ctx, f + STK_TRAV_COPY + AEST_FLAGS16, (u16)(mem_read16(ctx, f + STK_TRAV_COPY + AEST_FLAGS16) | mem_read16(ctx, e + AE_NODE_FLAGS)));
        guest_call(ctx, PSO3_Nj_PushMatrixFrom, 0);
        const s32 i27 = (s32)(s16)idx;
        ctx->gpr[27] = (u32)i27;
        guest_call(ctx, PSO3_AeAnim_BuildElementXform, f + STK_TRAV_COPY, (u32)i27);
        /* the hook's own element: call it and end the walk */
        if (i27 == (s32)rd(ctx, hook + HOOKCB_INDEX)) {
            mem_write32(ctx, f + STK_TRAV_COPY + AEST_ELEMS, rd(ctx, f + STK_TRAV_COPY + AEST_ELEMS) + (u32)(i27 * AE_NODE_SIZE));
            ctx->gpr[12] = rd(ctx, hook + HOOKCB_FN);
            guest_call(ctx, ctx->gpr[12], f + STK_TRAV_COPY, rd(ctx, hook + HOOKCB_ARG));
            guest_call(ctx, PSO3_Nj_PopMatrixN, 1);
            r = 1;
            break;
        }
        /* descend into a sub-timeline or a hooked child */
        u32 found = 0;
        ctx->gpr[27] = 0;
        const u32 k = mem_read16(ctx, e + AE_NODE_TYPE);
        if (k == AE_NODE_HOOK) {
            const u32 h = guest_call(ctx, PSO3_AeAnim_FindHook, f + STK_TRAV_COPY, (u32)(s32)(s16)idx);
            if (h && mem_read16(ctx, h + LELEM_KIND) == LELEM_K_TIMELINE)
                found = guest_call(ctx, PSO3_AeAnim_Traverse, f + STK_TRAV_COPY, (u32)(s32)(s16)mem_read16(ctx, h + LELEM_DATA), hook);
        } else if (k == AE_NODE_SUBTIMELINE)
            found = guest_call(ctx, PSO3_AeAnim_Traverse, f + STK_TRAV_COPY, (u32)(s32)(s16)mem_read16(ctx, e + AE_NODE_SUB), hook);
        ctx->gpr[27] = found;
        if (found) {
            guest_call(ctx, PSO3_Nj_PopMatrixN, 1);
            r = 1;
            break;
        }
        idx++; ctx->gpr[29] = idx;
        e = rd(ctx, a + AEST_ELEMS) + (u32)((s32)(s16)idx * AE_NODE_SIZE); ctx->gpr[26] = e;
        guest_call(ctx, PSO3_Nj_PopMatrixN, 1);
    }
    ctx->ps1[31] = g_f32(ctx, f + 0x9C); ctx->fpr[31] = s31f;
    ctx->ps1[30] = g_f32(ctx, f + 0x8C); ctx->fpr[30] = s30f;
    lmw(ctx, 26, s);
    port_frame_leave(ctx, 0xA0);
    ctx->gpr[3] = r;
}

/* PSO3_AnimCtl_IsPlayingAndGetSub20(obj) (original: 0x8021CADC): 1 while its anim control plays or its
 * +0x3120 is set; else 0 */
void port_AnimCtl_IsPlayingAndGetSub20(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    const u32 s31 = frame31(ctx, o);
    u32 r = 1;
    if (guest_call(ctx, PSO3_AnimCtl_IsPlaying, guest_call(ctx, PSO3_Obj_GetSub20, o), (u32)-1) == 0) {
        const u32 c = guest_call(ctx, PSO3_Obj_GetSub20, o);
        r = (c && rd(ctx, c + AQ_LIST_COUNT) != 0) ? 1 : 0;
    }
    leave31(ctx, s31);
    ctx->gpr[3] = r;
}

/* ---- motion clips, creature-figure pose / time / hover / state, Ae object update ---- */

/* the playing motion clip object (GAME_MOTION_CLIP) and its descriptor */
enum { MOTCLIP_FRAME = 0x1c, MOTCLIP_DESC = 0x20, MOTCLIP_RESULT = 0x2c, MOTDESC_START = 0xc, MOTDESC_LENGTH = 0x10 };

/* PSO3_Motion_IsFrameInClip(id) (original: 0x802CF610): 1 while a clip plays (GAME_MOTION_CLIP) whose
 * descriptor (+0x20) has id `id` (s16 +0) and whose frame (+0x1C less the clip start +0xC less
 * GAME_MOTION_CLIP_OFFSET) lies in [0, length +0x10) */
void port_Motion_IsFrameInClip(CPUState* ctx) {
    const u32 g = rd(ctx, GAME_MOTION_CLIP);
    ctx->gpr[4] = g;
    if (g == 0) { ctx->gpr[3] = 0; return; }
    const u32 c = rd(ctx, g + MOTCLIP_DESC);
    ctx->gpr[6] = c;
    ctx->gpr[5] = rd(ctx, GAME_MOTION_CLIP_OFFSET);
    const s32 t = (s32)(rd(ctx, g + MOTCLIP_FRAME) - rd(ctx, c + MOTDESC_START) - ctx->gpr[5]);
    ctx->gpr[4] = (u32)t;
    ctx->gpr[3] = (t >= 0 && t < (s32)rd(ctx, c + MOTDESC_LENGTH) && (s16)mem_read16(ctx, c) == (s16)ctx->gpr[3]) ? 1 : 0;
}

/* PSO3_Motion_IsFrameInClipViaThunk(id) (original: 0x802CF580): the playing clip's +0x2C while
 * Motion_IsFrameInClip(id), else 0 */
void port_Motion_IsFrameInClipViaThunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (rd(ctx, GAME_MOTION_CLIP) != 0 && guest_call(ctx, PSO3_Motion_IsFrameInClip, ctx->gpr[3]) != 0)
        ctx->gpr[3] = rd(ctx, rd(ctx, GAME_MOTION_CLIP) + MOTCLIP_RESULT);
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TAeObject_Update(obj) (original: 0x8024FCE0): TAeObject_UpdateLoad */
void port_TAeObject_Update(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TAeObject_UpdateLoad, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/* ---- the Ae object loader, the battle board render ---- */

/* PSO3_TAeObject_UpdateLoad(obj) (original: 0x8024F890): the Ae package load, by state (+0x2C):
 * 0 - a buffer (+0x58) sized to the file (+0x38, rounded up to words) allocated; 1 - read through ADX
 * (ADXF_RegisterFile, done flag +0x30); 2 - once read (+0x34), parsed (AePackage_Parse), the buffer
 * freed and the object marked loaded (+0x28 bit 2), state 3 */
void port_TAeObject_UpdateLoad(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    const u32 s31 = frame31(ctx, o);
    const s32 st = (s32)rd(ctx, o + AEOBJ_STATE);
    /* state 0: size the buffer; 1: read; 2: parse once read */
    if (st == 0) {
        const s32 n = (s32)guest_call(ctx, PSO3_File_GetSize, o + AEOBJ_LOADING);
        mem_write32(ctx, o + AEOBJ_BUFFER, guest_call(ctx, PSO3_SysAlloc2, (u32)(port_div(n + 3, 4) << 2)));
        mem_write32(ctx, o + AEOBJ_STATE, 1);
    } else if (st == 1) {
        guest_call(ctx, PSO3_ADXF_RegisterFile, o + AEOBJ_LOADING, rd(ctx, o + AEOBJ_BUFFER), o + AEOBJ_PENDING2, o + AEOBJ_PENDING);
        if (rd(ctx, o + AEOBJ_PENDING) != 0) mem_write32(ctx, o + AEOBJ_STATE, 2);
    } else if (st == 2) {
        if (rd(ctx, o + AEOBJ_PENDING2) != 0) {
            guest_call(ctx, PSO3_AePackage_Parse, o, rd(ctx, o + AEOBJ_BUFFER));
            guest_call(ctx, PSO3_SysFreeIfNotNull, rd(ctx, o + AEOBJ_BUFFER));
            mem_write32(ctx, o + AEOBJ_BUFFER, 0); mem_write32(ctx, o + AEOBJ_PENDING, 0);
            mem_write32(ctx, o + AEOBJ_STATE, 3);
            mem_write32(ctx, o + AEOBJ_FLAGS, rd(ctx, o + AEOBJ_FLAGS) | 2);
        }
    }
    leave31(ctx, s31);
}

/* PSO3_LayoutElem_DrawTextBoxed(el, i, spec) (original: 0x8022341C): the text (spec +0) of layout point
 * i (+4, 0x3C each: box width +8, height +0xC) drawn clipped to the box (ScissorScope, flag 4 its
 * mode) at depth el+0xC. Colour: the element's (+0x14..+0x20 x r2-0x4204, RGBA) or white for flag 0x40,
 * modulated by GAME_TEXT_TINT and spec +4. Flags (spec +8): 0x80 centres the lines vertically (line
 * height r2-0x4200); 0x20 one unwrapped line, else lines wrapped to the box width; 2 centres each line
 * across; 4 scrolls (time spec +0xC for flag 8, else the sprite view's, Object_Get12c); 0x10 a shadow.
 * Two-byte characters unless GAME_FONT_SINGLE_BYTE_OK */
void port_LayoutElem_DrawTextBoxed(CPUState* ctx) {
    const u32 el = ctx->gpr[3], idx = ctx->gpr[4], sp = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x420);
    f64 sv[6];
    for (u32 i = 0; i < 6; i++) { port_save_fpr(ctx, f + 0x3C0 + 0x10 * i, 26 + i); sv[i] = ctx->fpr[26 + i]; }
    u32 s[7];
    stmw(ctx, f + 0x3A4, 25, s);
    ctx->gpr[28] = el; ctx->gpr[25] = idx; ctx->gpr[26] = sp;
    /* the text and the scroll time */
    const u32 text = rd(ctx, sp);
    ctx->gpr[27] = text;
    mem_write32(ctx, f + 8, 0);
    u32 tm;
    if (rd(ctx, sp + 8) & 8) tm = rd(ctx, sp + 0xC);
    else {
        const u32 g = rd(ctx, GAME_SPRITE_VIEW);
        tm = g ? guest_call(ctx, PSO3_Object_Get12c, g) : 0;
    }
    ctx->gpr[31] = tm;
    /* the box (width, height) from the layout point, clipped by a scissor scope */
    const u32 e = rd(ctx, el + AEST_ELEMS) + idx * AE_NODE_SIZE;
    R_LFS(29, e + AE_NODE_PIVOT_X); R_LFS(30, e + AE_NODE_PIVOT_Y);
    R_LFS(1, GUEST_R2 - POOL_F32_TXT_0_0); R_FMR(2, 1); R_FMR(3, 29); R_FMR(4, 30);
    guest_call(ctx, PSO3_ScissorScope_Ctor, f + 0x28, 1, (rd(ctx, sp + 8) >> 2) & 1);
    R_LFS(0, GUEST_R2 - POOL_F32_TXT_0_0);
    R_STFS(0, f + 0x1C); R_STFS(0, f + 0x20);
    R_LFS(0, el + AEST_DEPTH); R_STFS(0, f + 0x24);
    if (rd(ctx, GAME_FONT_SINGLE_BYTE_OK) == 0) mem_write32(ctx, f + 8, 1);
    /* the colour: the element's RGBA x 255, or white for flag 0x40; modulated by the tint and spec +4 */
    u32 rgba;
    if (rd(ctx, sp + 8) & 0x40) rgba = 0xFFFFFFFFu;
    else {
        R_LFS(4, GUEST_R2 - POOL_F32_TXT_255);
        R_LFS(1, el + AEST_RGBA_R); R_LFS(0, el + AEST_RGBA_G); R_LFS(2, el + AEST_RGBA_B); R_LFS(3, el + AEST_RGBA_A);
        R_FMULS(1, 4, 1); R_FMULS(0, 4, 0); R_FMULS(2, 4, 2); R_FMULS(3, 4, 3);
        const u32 cr = fctiwz_to(ctx, 1, f + 0x388);
        const u32 cg = fctiwz_to(ctx, 0, f + 0x390);
        const u32 cb = fctiwz_to(ctx, 2, f + 0x380);
        ctx->fpr[1] = ctx->fpr[3];
        const u32 ca = fctiwz_to(ctx, 1, f + 0x378);
        rgba = (cr << 24) | ((cg << 16) & 0xFFFF0000u) | ((cb << 8) & 0xFFFFFF00u) | ca;
    }
    mem_write32(ctx, f + 0xC, rgba);
    mem_write32(ctx, f + 0xC, guest_call(ctx, PSO3_Color_Modulate, rd(ctx, f + 0xC), rd(ctx, GAME_TEXT_TINT)));
    mem_write32(ctx, f + 0xC, guest_call(ctx, PSO3_Color_Modulate, rd(ctx, f + 0xC), rd(ctx, sp + 4)));
    R_LFS(27, GUEST_R2 - POOL_F32_TXT_0_0);
    guest_call(ctx, PSO3_Vec3_Copy, f + 0x10, f + 0x1C);
    /* start y: for flag 0x80 centred by a dry run counting the lines */
    u32 p = text, start = text;
    if (rd(ctx, sp + 8) & 0x80) {
        /* a dry run counting the lines: the start moves down by half the spare height */
        R_LFS(28, GUEST_R2 - POOL_F32_TXT_LINE);
        ctx->fpr[31] = lfd_at(ctx, GAME_MAGIC_U32_M);
        while (mem_read8(ctx, p) != 0) {
            tb_line(ctx, f, sp, &p, &start, 0);
            R_LFS(0, f + 0x14); R_FADDS(0, 0, 28); R_STFS(0, f + 0x14);
        }
        R_LFS(1, f + 0x14); R_LFS(0, f + 0x20); R_LFS(2, GUEST_R2 - POOL_F32_TXT_0_5);
        R_FSUBS(0, 1, 0); R_FSUBS(0, 30, 0); R_FMULS(27, 2, 0);
    }
    guest_call(ctx, PSO3_Vec3_Copy, f + 0x10, f + 0x1C);
    p = start = text;
    R_LFS(0, f + 0x14); R_FADDS(0, 0, 27); R_STFS(0, f + 0x14);
    /* draw: one unwrapped line (flag 0x20) or the wrapped lines */
    const u32 t = tm << 2;
    if (rd(ctx, sp + 8) & 0x20) {
        mem_write32(ctx, f + 0x394, guest_call(ctx, PSO3_Font_MeasureWidth, text));
        mem_write32(ctx, f + 0x390, 0x43300000u);
        ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_U32_M);
        ctx->fpr[0] = lfd_at(ctx, f + 0x390);
        R_FSUBS(2, 0, 1);
        const u32 fl = rd(ctx, sp + 8);
        if (fl & 4) tb_scroll(ctx, 2, t, f + 0x388, f + 0x380, 3);
        else R_LFS(3, GUEST_R2 - POOL_F32_TXT_0_0);
        R_LFS(0, f + 0x10); R_LFS(28, f + 0x14);
        if (fl & 2) {
            R_LFS(1, GUEST_R2 - POOL_F32_TXT_0_5);
            ctx->fpr[0] = fnmsubs_x(ctx, ctx->fpr[1], ctx->fpr[2], ctx->fpr[0]);
            ctx->fpr[0] = fmadds_x(ctx, ctx->fpr[1], ctx->fpr[29], ctx->fpr[0]);
            R_FADDS(27, 3, 0);
        } else R_FADDS(27, 0, 3);
        tb_draw(ctx, f, fl, text, 28, f + 0x24, 0xE);
    } else {
        R_LFS(0, GUEST_R2 - POOL_F32_TXT_0_5);
        R_LFS(28, GUEST_R2 - POOL_F32_TXT_LINE);
        R_FMULS(30, 0, 29);
        ctx->fpr[31] = lfd_at(ctx, GAME_MAGIC_U32_M);
        while (mem_read8(ctx, p) != 0) {
            R_LFS(27, GUEST_R2 - POOL_F32_TXT_0_0);
            tb_line(ctx, f, sp, &p, &start, 1);
            const u32 fl = rd(ctx, sp + 8);
            if (fl & 4) tb_scroll(ctx, 27, t, f + 0x390, f + 0x388, 2);
            else R_LFS(2, GUEST_R2 - POOL_F32_TXT_0_0);
            R_LFS(0, f + 0x10); R_LFS(26, f + 0x14);
            if (fl & 2) {
                R_LFS(1, GUEST_R2 - POOL_F32_TXT_0_5);
                ctx->fpr[0] = fnmsubs_x(ctx, ctx->fpr[1], ctx->fpr[27], ctx->fpr[0]);
                R_FADDS(0, 30, 0); R_FADDS(27, 2, 0);
            } else R_FADDS(27, 0, 2);
            tb_draw(ctx, f, fl, f + 0x3C, 26, f + 0x18, 6);
            R_LFS(0, f + 0x14); R_FADDS(0, 0, 28); R_STFS(0, f + 0x14);
        }
    }
    /* the scissor scope closed, the saved float registers restored */
    guest_call(ctx, PSO3_ScissorScope_Dtor, f + 0x28, 0xFFFFFFFFu);
    for (u32 i = 0; i < 6; i++) { ctx->ps1[26 + i] = g_f32(ctx, f + 0x3C0 + 0x10 * i + 0xC); ctx->fpr[26 + i] = sv[i]; }
    lmw(ctx, 25, s);
    port_frame_leave(ctx, 0x420);
}

/* PSO3_LayoutElem_DrawDigits(el, i, packed) (original: 0x8021E520): a number drawn with the card digit
 * glyphs at layout point i (+4, 0x3C each: width +8) of `el`. `packed`: value (s8, bits 8-15), colour
 * slot (s8, bits 16-23; a negative value moves a positive slot up one and is drawn as its magnitude),
 * suffix mode (s8, low byte): 2..5 one suffix glyph 0x231..0x234, 6..8 0x231..0x233 then 0x234, 0 with
 * a zero value the lone glyph 0x232 (mode 5). Modes below 5 draw the digits (0x227 + digit, least
 * significant first, at most 0x78), then the suffixes. Centred on the point (x r2-0x4264 of the width),
 * squeezed to the width when wider, coloured by the element's RGBA through the slot (Color_Modulate_Thunk),
 * drawn right to left from the run's start within one CardDraw state */
void port_LayoutElem_DrawDigits(CPUState* ctx) {
    const u32 el = ctx->gpr[3], idx = ctx->gpr[4], packed = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x2C0);
    f64 sv[2];
    for (u32 i = 0; i < 2; i++) { port_save_fpr(ctx, f + 0x2A0 + 0x10 * i, 30 + i); sv[i] = ctx->fpr[30 + i]; }
    u32 s[9];
    stmw(ctx, f + 0x27C, 23, s);
    ctx->gpr[27] = el; ctx->gpr[31] = idx * AE_NODE_SIZE;
    /* unpack value, suffix mode and colour slot */
    s32 v = (int8_t)(u8)(packed >> 8);
    s32 mode = (int8_t)(u8)packed;
    s32 slot = (int8_t)(u8)(packed >> 16);
    R_LFS(2, GUEST_R2 - POOL_F32_DIG_0_5); R_LFS(0, GUEST_R2 - POOL_F32_DIG_0_0);
    R_LFS(1, rd(ctx, el + AEST_ELEMS) + idx * AE_NODE_SIZE + AE_NODE_PIVOT_X);
    R_FMULS(1, 2, 1);
    R_STFS(0, f + 0x24); R_STFS(1, f + 0x20);
    R_LFS(0, el + AEST_DEPTH); R_STFS(0, f + 0x28);
    if (v < 0) {
        if (slot > 0) slot = (int8_t)(slot + 1);
        v = -v;
    }
    /* a negative value is drawn as its magnitude; the suffix glyphs by mode */
    s32 nsuf = 0;
    const u32 suf = f + 0x40;
    switch ((u32)mode) {
    case 0: if (v == 0) { mem_write32(ctx, suf, 0x232); mode = 5; nsuf = 1; } break;
    case 2: case 3: case 4: case 5: mem_write32(ctx, suf, 0x231 + (u32)(mode - 2)); nsuf = 1; break;
    case 6: case 7: case 8:
        mem_write32(ctx, suf, 0x231 + (u32)(mode - 6)); mem_write32(ctx, suf + 4, 0x234); nsuf = 2; break;
    default: break;
    }
    R_LFS(30, GUEST_R2 - POOL_F32_DIG_0_0); R_FMR(31, 30);
    /* the digits (least significant first), then the suffixes, measured into the run */
    s32 n = 0;
    if (mode < 5) {
        do {
            s32 d;
            if (v < 0) { v = -v; d = 10; }
            else { d = v - port_div(v, 10) * 10; v = port_div(v, 10); }
            dg_push(ctx, f, &n, (u32)(d + GLYPH_NUMBER));
        } while (v != 0 && n < 0x78);
    }
    while (nsuf-- != 0) dg_push(ctx, f, &n, rd(ctx, suf + 4 * (u32)nsuf));
    /* centre on the point, squeeze to the width when wider */
    ctx->gpr[29] = (u32)n;
    guest_call(ctx, PSO3_Nj_PushMatrix);
    R_LFS(1, f + 0x20); R_LFS(2, f + 0x24); R_LFS(3, GUEST_R2 - POOL_F32_DIG_0_0);
    guest_call(ctx, PSO3_Nj_TranslateM, 0);
    R_LFS(0, rd(ctx, el + AEST_ELEMS) + idx * AE_NODE_SIZE + AE_NODE_PIVOT_X);
    if (ctx->fpr[31] > ctx->fpr[0]) {
        R_FDIVS(1, 0, 31); R_LFS(2, GUEST_R2 - POOL_F32_DIG_1_0); R_FMR(3, 2);
        guest_call(ctx, PSO3_Nj_Scale, 0);
    }
    R_FNEG(1, 31); R_LFS(2, GUEST_R2 - POOL_F32_DIG_0_5); R_LFS(0, GUEST_R2 - POOL_F32_DIG_0_0);
    R_FMULS(1, 2, 1);
    R_STFS(0, f + 0x24); R_STFS(1, f + 0x20);
    guest_call(ctx, PSO3_Vec4i_Zero, f + 0x2C);
    R_LFS(4, GUEST_R2 - POOL_F32_DIG_255);
    R_LFS(1, el + AEST_RGBA_R); R_LFS(0, el + AEST_RGBA_G); R_LFS(2, el + AEST_RGBA_B); R_LFS(3, el + AEST_RGBA_A);
    R_FMULS(1, 4, 1); R_FMULS(0, 4, 0); R_FMULS(2, 4, 2); R_FMULS(3, 4, 3);
    /* the colour: the element's RGBA x 255 through the slot */
    const u32 cr = fctiwz_to(ctx, 1, f + 0x268);
    const u32 cg = fctiwz_to(ctx, 0, f + 0x270);
    const u32 cb = fctiwz_to(ctx, 2, f + 0x260);
    const u32 ca = fctiwz_to(ctx, 3, f + 0x258);
    const u32 rgba = (cr << 24) | ((cg << 16) & 0xFFFF0000u) | ((cb << 8) & 0xFFFFFF00u) | ca;
    const u32 col = guest_call(ctx, PSO3_Color_Modulate_Thunk, (u32)slot, rgba);
    ctx->gpr[24] = col;
    /* draw the glyphs right to left */
    R_LFS(31, GUEST_R2 - POOL_F32_DIG_0_0);
    for (s32 k = n - 1; k >= 0; k--) {
        const s32 g = (s32)rd(ctx, f + 0x54 + 4 * (u32)k);
        R_STFS(31, f + 0x1C);
        if (g >= 0) {
            mem_write32(ctx, f + 8, f + 0x2C); mem_write32(ctx, f + 0xC, 1); mem_write32(ctx, f + 0x10, 0);
            R_LFS(1, GUEST_R2 - POOL_F32_DIG_1_0); R_FMR(2, 1);
            guest_call(ctx, PSO3_TCardModTex_DrawCardSprite, f + 0x20, col, 0xE, (u32)g, 1, 1, f + 0x1C, f + 0x18);
        }
        R_LFS(1, f + 0x20); R_LFS(0, f + 0x1C); R_FADDS(0, 1, 0); R_STFS(0, f + 0x20);
    }
    guest_call(ctx, PSO3_Nj_PopMatrix);
    guest_call(ctx, PSO3_CardDraw_EndState, f + 0x2C);
    for (u32 i = 0; i < 2; i++) { ctx->ps1[30 + i] = g_f32(ctx, f + 0x2A0 + 0x10 * i + 0xC); ctx->fpr[30 + i] = sv[i]; }
    lmw(ctx, 23, s);
    port_frame_leave(ctx, 0x2C0);
}
