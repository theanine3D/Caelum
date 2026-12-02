/* init.c - sys: 46 port(s), split out of hand_scra.c, hand_scrb.c, hand_scrc.c, hand_scrd.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"
/* TObject fields (named in readability round 3). */
enum {
    OBJ_VTABLE = 0x18,   /* vtable pointer */
};


/* (array, ctor, dtor, elemSize, count) */

/* r13 small-data globals (SMALL_DATA offsets) used in this file */
enum {
    SDA_GLOBAL5E60_CACHE = -0x5EB8,
    SDA_VIEW_FLOAT0 = -0x5DC0,
    SDA_VIEW_FLOAT1 = -0x5DBC,
    SDA_VIEW_FLAGS16 = -0x5DA0,
    MEMCARD_SAVE_BUF = -0x5414,
    MEMCARD_CHANNEL_BUF = -0x5400,
    SDA_WINDOW_CHILD_ROOT = -0x4FB8,
    SDA_WINDOW_SCREEN_OBJ = -0x4FB0,
    SDA_WINDOW_SUB_CTRL = -0x4FAC,
    SDA_WINDOW_CLIPOUT_OBJ = -0x4FA8,
    SDA_WINDOW_ROOT = -0x4FB4,
    SDA_CHRCR_BUFFER = -0x4EF0,
    SDA_ADPIC_TEXLIST = -0x4E68,
    SDA_BACKTEXT_TEXLIST = -0x4E60,
    SDA_RAY_TEXLIST = -0x4E58,
    SDA_ADTITLE_TEXLIST = -0x4E38,
    SDA_ADSELECTTXT_TEXLIST = -0x4E28,
    SDA_ADTITLEGC_TEXLIST = -0x4E18,
    SDA_ADSELECTCUR_TEX = -0x4DB8,
    SDA_SLOT_TEX = -0x4D60,
    SDA_CHRMAKE_MOTION_MODEL = -0x4D28,
    SDA_MULTIPLAY_TEX = -0x4D10,
    SDA_MULTICONFIRM_TEX = -0x4CF0,
    SDA_TITLE_BASE_FLAG = -0x4B50,
    SDA_TITLE_TEX = -0x4B48,
    SDA_PLAYERADENG_TEX = -0x4B00,
    SDA_PLAYERPLATE_TEX = -0x4988,
    SDA_MODEL_41D0 = -0x41D0,
    FILE_CACHE = -0x3CA0,
};

/* ---- sizes / objects ---- */
#define SC_SAVE_IMAGE_SIZE 0x194B0u   /* the 7-slot save image: lis 2, addi -0x6b50 */
#define SAVE_CHECKSUM_SIZE 0x12C      /* checksum buffer next to the save image (300 bytes) */
#define MOTION_MODEL_SIZE 0x444       /* TBinModel object of the character-making motion */
#define MOTION_MODEL_NAME G_MOTION_MODEL_NAME /* file name string of that motion model */
#define TITLE_INIT_TABLE G_TITLE_INIT_TABLE  /* init table the title base runs forward / in reverse */
#define TITLE_INIT_COUNT 0x20         /* entries in TITLE_INIT_TABLE */
#define TEXLIST_BUFFER_SIZE 0x60000   /* load buffer for the big title texture lists (384 KiB) */
#define VIEW_SCREEN_W 0x280           /* 640 */
#define VIEW_SCREEN_H 0x1E0           /* 480 */
#define VIEW_RECT_B G_CAM_LOOK_BLOCK       /* view block handed to the Nj calls */

/* Frame slots of the per-language texture-list loaders: two 5-entry (one per language) tables copied
 * from the data section; which table holds names and which holds texture lists varies per loader. */
enum { STK_LANG_TABLE_A = 0x1C, STK_LANG_TABLE_B = 0x08 };

/* Frame slots of the view-parameter block builders: the block itself and the two floats after it. */
enum { STK_VIEW_BLOCK = 0x08, STK_VIEW_FLOAT1 = 0x48, STK_VIEW_FLOAT0 = 0x4C };

/* ---- END OF PORTS (skipped functions are listed below) ---- */
/* SKIPPED (not ported):
 *   0x8000EE20 PSO3_GameMain             the forever game loop (scene state-table driver, per-state
 *                                        callbacks through ctr); a port would run the whole game inside one
 *                                        host guest call (dispatch budget, thread switches).
 *   0x8001C990 PSO3_TBinModel_LoadByName 385 instructions: reads whole model files through TGStream with
 *                                        Frame_RunForever / blocking sector reads, PRS decompress, GVR
 *                                        upload; reads callee-saved r21..r31 across blocking calls.
 *   0x8002B534 PSO3_Snapshot_CaptureAndSave  434 instructions: runs its own Frame_End render loop, memory
 *                                        card writes with blocking error screens and sends a network packet.
 *   0x8004C404 PSO3_Loader_WaitIdleFrames   loops Disc_DrawStatusScreen + Frame_End until the disc screen
 *                                        is done: a blocking per-frame wait that cannot run nested. */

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

  /* (channel, 0) */
static const u32 K_scrb_Kbd_ClearState     = PSO3_Kbd_ClearState;

static const u32 K_scrb_Kbd_ClearRaw       = PSO3_Kbd_ClearRaw;

static const u32 K_scrb_KbdState           = G_KBD_STATE;

 /* () -> language code */
static const u32 K_scrb_Lang_ReleaseTexture = PSO3_Texture_ReleaseAndFree2;

static const u32 K_scrb_Lang_ReleaseFileCache = PSO3_FileCache_ReleaseByOwner_Thunk2;

static const u32 K_scrb_Lang_ResolveFromSave = PSO3_Lang_ResolveFromSave;

static const u32 K_scrb_Lang_LoadTextArchive = PSO3_Lang_LoadTextArchive;

static const u32 K_scrb_Lang_LoadFontTextures = PSO3_Lang_LoadFontTextures;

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

/* ---- libc / heap ---- */
static const u32 K_scrc_memset       = SDK_memset;

static const u32 K_scrc_SysAlloc     = PSO3_SysAlloc_8002C654;

  /* (size) -> block */
static const u32 K_scrc_SysFree      = PSO3_SysFree_8002C634;

/* SE record flag bits (word at +0 of a 0x28-byte record) */
enum {
    SE_F_PLAYING_BIT = 0x00000200,    /* cleared at the start of each update */
    SE_F_KEYED       = 0x00000400,    /* the channel has been started */
    SE_F_RETRIGGER   = 0x00001000,    /* kick it again while the countdown runs */
    SE_COUNTDOWN     = 0x18,          /* s16 frames left */
    SE_HANDLE        = 0x08           /* the voice handle / pointer */
};

   /* (size) -> block */
static const u32 K_scrc_SysFreeIfNotNull = PSO3_SysFreeIfNotNull_8002C674;

/* (p) */
static const u32 K_scrc_SysAlloc2     = PSO3_SysAlloc2_8002C6BC;

/* TObject field offsets (the common object header) */
enum {
    TOBJ_FLAGS  = 0x04,   /* u16: 0x20 = being destroyed */
    TOBJ_PREV   = 0x08,   /* previous sibling; the first child's PREV is the LAST child (circular back link) */
    TOBJ_NEXT   = 0x0C,   /* next sibling, 0 at the end */
    TOBJ_PARENT = 0x10,
    TOBJ_CHILD  = 0x14,   /* first child */
    TOBJ_VTABLE = 0x18
};

/* () */
static const u32 K_scrc_ChatLogLists     = G_CHAT_LOG_LISTS;

/* =====================================================================================
 *  Title / advertise screen textures, language scene, effect controller
 * ===================================================================================== */

static const u32 K_scrc_Nj_ReleaseTexture = PSO3_Nj_ReleaseTexture_803887F4;

   /* (texture list) */
static const u32 K_scrc_TexList_LoadNamedPvm   = PSO3_TexList_LoadNamedPvm;

   /* (name, texlist) */
static const u32 K_scrc_TexList_LoadNamedPvmEx = PSO3_TexList_LoadNamedPvmEx;

   /* (name, texlist, size) */
static const u32 K_scrc_Lang_ResolveFromSave   = PSO3_Lang_ResolveFromSave;

static const u32 K_Heap_Alloc          = PSO3_Heap_Alloc_80134514;

static const u32 K_SysAlloc            = PSO3_SysAlloc_8002C654;

   /* (dst, src): 2 words */
static const u32 K_Nj_ReleaseTexture   = PSO3_Nj_ReleaseTexture_803887F4;

static const u32 K_TexList_LoadNamedPvm = PSO3_TexList_LoadNamedPvm;

  /* (name, holder) */
static const u32 K_Lang_ResolveFromSave = PSO3_Lang_ResolveFromSave;

static const u32 K_TBinModel_Release   = PSO3_TBinModel_Release;

static const u32 K_TBinModel_LoadByName = PSO3_TBinModel_LoadByName_8001C990;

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

static const u32 K_InitTable_RunReverse = PSO3_InitTable_RunReverse;

static const u32 K_InitTable_RunForward = PSO3_InitTable_RunForward;

static const u32 K_CardBattle_InitObjects = PSO3_CardBattle_InitObjects;

static const u32 K_Scene_SetCurrent    = PSO3_Scene_SetCurrent;

static const u32 K_TCardModTex_Ctor    = PSO3_TCardModTex_Ctor;

static const u32 K_Object_Store4Floats = PSO3_Object_Store4Floats;

static const u32 K_TCardTextMan_Create = PSO3_TCardTextMan_Create;

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

static const u32 K_Buf13ec_Dtor        = PSO3_Buf13ec_Dtor;

static const u32 K_Buf13ec_Ctor        = PSO3_Buf13ec_Ctor;

/* ---- float helpers ---- */
static f64 sc_lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void sc_stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void sc_setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

/* The 4x3 view-parameter block both SysInit_View_Init and _Term build at sp+8 (sp+0x10.. = the
 * constants f9, f8, f7, f6, f5, f4, f4, f3, f2 and, in Init, f1 / f0 at +0x48 / +0x4C); the
 * constants are the float pool entries below. Returns f1..f9 through `f` for the callee's float regs. */
static void sc_view_constants(CPUState* ctx, u32 sp, f64* f) {
    f[4] = sc_lfs(ctx, G_F32_ZERO_7E40);
    f[9] = sc_lfs(ctx, G_F32_320_0_F510);
    f[8] = sc_lfs(ctx, G_F32_240_0_F514);
    f[7] = sc_lfs(ctx, G_F32_640_0_8057F508);
    f[6] = sc_lfs(ctx, G_F32_480_0_8057F50C);
    f[5] = sc_lfs(ctx, G_F32_250_0);
    f[3] = sc_lfs(ctx, G_F32_20_0_F520);
    f[2] = sc_lfs(ctx, G_F32_15_0);
    f[1] = sc_lfs(ctx, G_F32_ONE_7E3C);
    f[0] = sc_lfs(ctx, G_F32_0_85);
    sc_stfs(ctx, sp + 0x10, f[9]);
    sc_stfs(ctx, sp + 0x14, f[8]);
    sc_stfs(ctx, sp + 0x30, f[7]);
    sc_stfs(ctx, sp + 0x34, f[6]);
    sc_stfs(ctx, sp + 0x20, f[5]);
    sc_stfs(ctx, sp + 0x38, f[4]);
    sc_stfs(ctx, sp + 0x3C, f[4]);
    sc_stfs(ctx, sp + 0x40, f[3]);
    sc_stfs(ctx, sp + 0x44, f[2]);
}

/* 30 block pointers of the window sub-heap */

/* run a virtual destructor (vtable at +0x18, slot +8, argument 1) on `obj` */
static void scrc_delete_object(CPUState* ctx, u32 obj) {
    const u32 vtable = g_u32(ctx, obj + OBJ_VTABLE);
    guest_call(ctx, g_u32(ctx, vtable + 8), obj, 1);
}

   /* () sets r13-0x5A04 = language 0..4 */

/* the texture "term" shared by the screen texture pairs: when the texture list pointer at `off(r13)` is
 * set, releases the texture and clears the pointer */
static void scrc_tex_term(CPUState* ctx, s32 off) {
    const u32 tex = g_u32(ctx, SMALL_DATA(off));
    if (tex != 0) {
        guest_call(ctx, K_scrc_Nj_ReleaseTexture, tex);
        g_w32(ctx, SMALL_DATA(off), 0);
    }
}

/* the texture "init" of a fixed texture: remembers `texlist` at `off(r13)` and loads `name` into it */
static void scrc_tex_init(CPUState* ctx, s32 off, u32 name, u32 texlist) {
    g_w32(ctx, SMALL_DATA(off), texlist);
    guest_call(ctx, K_scrc_TexList_LoadNamedPvm, name, texlist);
}

/* copy five consecutive words (the language tables) from `src` into the frame at `dst` */
static void scrc_copy5(CPUState* ctx, u32 src, u32 dst) {
    for (u32 i = 0; i < 5; i++)
        g_w32(ctx, dst + i * 4, g_u32(ctx, src + i * 4));
}

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

/* ---- texture-list init / term pairs (the same shapes) ---- */

/* the Term half: release the texture-list holder at the global `slot` and clear it */
static void tex_term(CPUState* ctx, u32 slot) {
    const u32 tex = g_u32(ctx, slot);
    if (tex != 0) {
        guest_call(ctx, K_Nj_ReleaseTexture, tex);
        g_w32(ctx, slot, 0);
    }
}

/* the language-selected Init half: Lang_ResolveFromSave, then two 5-entry pointer tables (names at
 * `names`, texture holders at `holders`) are copied into the frame (names at sp+0x1C, holders at sp+8
 * - the original's layout; a language index outside 0..4 reads the neighbouring frame words), the
 * holder for the current language (r13-0x5A04) is stored in the global `slot` and the named PVM is
 * loaded into it. */
static void tex_init_lang(CPUState* ctx, u32 names, u32 holders, u32 slot) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    guest_call(ctx, K_Lang_ResolveFromSave);
    for (u32 i = 0; i < 5; i++) g_w32(ctx, sp + STK_LANG_TABLE_A + i * 4, g_u32(ctx, names + i * 4));
    for (u32 i = 0; i < 5; i++) g_w32(ctx, sp + STK_LANG_TABLE_B + i * 4, g_u32(ctx, holders + i * 4));
    const u32 off = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) << 2;
    const u32 holder = g_u32(ctx, sp + STK_LANG_TABLE_B + off);
    const u32 name = g_u32(ctx, sp + STK_LANG_TABLE_A + off);
    g_w32(ctx, slot, holder);
    ctx->gpr[3] = guest_call(ctx, K_TexList_LoadNamedPvm, name, holder);
    port_frame_leave(ctx, 0x30);
}

/* the fixed Init half: store `holder` in the global `slot` and load the named PVM `name` into it */
static void tex_init_fixed(CPUState* ctx, u32 name, u32 holder, u32 slot) {
    g_w32(ctx, slot, holder);
    ctx->gpr[3] = guest_call(ctx, K_TexList_LoadNamedPvm, name, holder);
}

/* 0x80017B88 PSO3_SysInit_17bac_Init (9 instructions): cache the result of Global5e60_Get in r13-0x5EB8. */
void port_SysInit_17bac_Init(CPUState* ctx) {
    const u32 value = guest_call(ctx, PSO3_Global5e60_Get);
    g_w32(ctx, SMALL_DATA(SDA_GLOBAL5E60_CACHE), value);
}

/* 0x8001E9F8 PSO3_SysInit_View_Term (55 instructions): reset the screen rect to (0,0,640,480), the
 * full viewport / scissor and the view rect, hand the view block 0x80496568 to two Nj calls, build
 * the default view-parameter block in the frame, and set the two view floats at r13-0x5DC0 / -0x5DBC. */
void port_SysInit_View_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x50);
    g_w16(ctx, SMALL_DATA(SDA_VIEW_FLAGS16), 0);
    guest_call(ctx, PSO3_Global_Set5dae, 0, 0);                  /* Global_Set5dae(0, 0) */
    guest_call(ctx, PSO3_Global_Set7fd0, VIEW_SCREEN_W, VIEW_SCREEN_H);          /* Global_Set7fd0(640, 480) */
    guest_call(ctx, PSO3_Gx_SetFullViewportScissor);                        /* Gx_SetFullViewportScissor */
    guest_call(ctx, PSO3_TCameraCtrl_ResetViewRect);                        /* TCameraCtrl_ResetViewRect */
    guest_call(ctx, 0x803847B8u, VIEW_RECT_B);
    guest_call(ctx, PSO3_Stub_Nop_CC, VIEW_RECT_B, 0x3555);   /* Stub_Nop_CC */
    f64 f[10];
    f[1] = sc_lfs(ctx, G_F32_ZERO_7E40);
    sc_setf(ctx, 1, f[1]); sc_setf(ctx, 2, f[1]); sc_setf(ctx, 3, f[1]);
    guest_call(ctx, 0x80384870u);
    sc_setf(ctx, 1, sc_lfs(ctx, G_F32_ZERO_7E40));
    sc_setf(ctx, 3, sc_lfs(ctx, G_F32_MINUS_1));
    sc_setf(ctx, 2, sc_lfs(ctx, G_F32_ZERO_7E40));
    guest_call(ctx, 0x80384890u);
    sc_view_constants(ctx, sp + 0, f);
    sc_stfs(ctx, SMALL_DATA(SDA_VIEW_FLOAT0), f[1]);
    sc_stfs(ctx, SMALL_DATA(SDA_VIEW_FLOAT1), f[0]);
    for (u32 i = 1; i <= 9; i++) sc_setf(ctx, i, f[i]);
    guest_call(ctx, 0x80384B24u, sp + STK_VIEW_BLOCK);
    port_frame_leave(ctx, 0x50);
}

/* 0x8001EAD4 PSO3_SysInit_View_Init (45 instructions): like View_Term's tail: screen rect
 * (0,0,640,480), default view-parameter block -> TCameraCtrl_SetViewParams(block), a second Nj call
 * on 0x804965B4, and the two view floats at r13-0x5DC0 / -0x5DBC. */
void port_SysInit_View_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x50);
    g_w16(ctx, SMALL_DATA(SDA_VIEW_FLAGS16), 0);
    guest_call(ctx, PSO3_Global_Set5dae, 0, 0);
    guest_call(ctx, PSO3_Global_Set7fd0, VIEW_SCREEN_W, VIEW_SCREEN_H);
    f64 f[10];
    sc_view_constants(ctx, sp + 0, f);
    sc_stfs(ctx, sp + STK_VIEW_FLOAT1, f[1]);
    sc_stfs(ctx, sp + STK_VIEW_FLOAT0, f[0]);
    for (u32 i = 1; i <= 9; i++) sc_setf(ctx, i, f[i]);
    guest_call(ctx, PSO3_TCameraCtrl_SetViewParams, sp + STK_VIEW_BLOCK);                /* TCameraCtrl_SetViewParams(block) */
    guest_call(ctx, 0x80384B24u, G_GAME_VIEW);
    sc_stfs(ctx, SMALL_DATA(SDA_VIEW_FLOAT0), sc_lfs(ctx, G_F32_ONE_7E3C));
    sc_stfs(ctx, SMALL_DATA(SDA_VIEW_FLOAT1), sc_lfs(ctx, G_F32_0_85));
    port_frame_leave(ctx, 0x50);
}

/* PSO3_SysInit_TechEff_Term (original: 0x8008D5C8, 13 instructions).
 * Clears the keyboard state record at 0x8049AA10 (state, then raw buffer). */
void port_SysInit_TechEff_Term(CPUState* ctx) {
    guest_call(ctx, K_scrb_Kbd_ClearState, K_scrb_KbdState);
    guest_call(ctx, K_scrb_Kbd_ClearRaw, K_scrb_KbdState);
}

/* PSO3_SysInit_TechEff_Init (original: 0x8008D5FC, 13 instructions). Same body as the Term above. */
void port_SysInit_TechEff_Init(CPUState* ctx) {
    guest_call(ctx, K_scrb_Kbd_ClearState, K_scrb_KbdState);
    guest_call(ctx, K_scrb_Kbd_ClearRaw, K_scrb_KbdState);
}

/* PSO3_SysInit_LangText_Term (original: 0x8008DBF4, 9 instructions). Releases the font textures
 * and the text archive. */
void port_SysInit_LangText_Term(CPUState* ctx) {
    guest_call(ctx, K_scrb_Lang_ReleaseTexture);
    guest_call(ctx, K_scrb_Lang_ReleaseFileCache);
}

/* PSO3_SysInit_LangText_Init (original: 0x8008DC40, 12 instructions).
 * Resolves the language, then loads its text archive and font textures. */
void port_SysInit_LangText_Init(CPUState* ctx) {
    guest_call(ctx, K_scrb_Lang_ResolveFromSave);
    guest_call(ctx, K_scrb_Lang_LoadTextArchive, g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK));
    guest_call(ctx, K_scrb_Lang_LoadFontTextures, g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK));
}

/* PSO3_SysInit_SaveBuffers_Term (original: 0x8011B408, 20 ins).
 * Destroys the 7-slot save image (r13-0x5414) and frees the 0x12C-byte checksum buffer (r13-0x5400). */
void port_SysInit_SaveBuffers_Term(CPUState* ctx) {
    u32 object = g_u32(ctx, SMALL_DATA(MEMCARD_SAVE_BUF));
    if (object != 0) {
        guest_call(ctx, PSO3_SaveSlotArray7_Dtor, object, 1);                     /* PSO3_SaveSlotArray7_Dtor(image, free) */
        g_w32(ctx, SMALL_DATA(MEMCARD_SAVE_BUF), 0);
    }
    object = g_u32(ctx, SMALL_DATA(MEMCARD_CHANNEL_BUF));
    if (object != 0) {
        guest_call(ctx, K_scrc_SysFree, object);
        g_w32(ctx, SMALL_DATA(MEMCARD_CHANNEL_BUF), 0);
    }
}

/* PSO3_SysInit_SaveBuffers_Init (original: 0x8011B458, 27 ins).
 * Allocates and initialises the 7-slot save image (r13-0x5414), allocates the 0x12C-byte checksum buffer
 * (r13-0x5400) and zeroes both. */
void port_SysInit_SaveBuffers_Init(CPUState* ctx) {
    u32 save_image = guest_call(ctx, K_scrc_SysAlloc, SC_SAVE_IMAGE_SIZE);
    if (save_image != 0) save_image = guest_call(ctx, PSO3_InitAllSlots, save_image);
    g_w32(ctx, SMALL_DATA(MEMCARD_SAVE_BUF), save_image);
    g_w32(ctx, SMALL_DATA(MEMCARD_CHANNEL_BUF), guest_call(ctx, K_scrc_SysAlloc, SAVE_CHECKSUM_SIZE));
    guest_call(ctx, K_scrc_memset, g_u32(ctx, SMALL_DATA(MEMCARD_SAVE_BUF)), 0, SC_SAVE_IMAGE_SIZE);
    guest_call(ctx, K_scrc_memset, g_u32(ctx, SMALL_DATA(MEMCARD_CHANNEL_BUF)), 0, SAVE_CHECKSUM_SIZE);
}

/* PSO3_SysInit_WindowSys_Term (original: 0x80157C38, 76 ins, frame 0x20).
 * Tears the window system down: clears r13-0x4FB4 (keeping the old pointer), deletes the clip-out
 * object (-0x4FA8), the sub controller (-0x4FAC) and the screen object (-0x4FB0), releases the six
 * chat-log list roots (records at 0x804AC9B0, last first), deletes the child root (-0x4FB8) and the
 * old sub root, frees the window parts buffer (PSO3_SysFree_Thunk35) and the window texture. */
void port_SysInit_WindowSys_Term(CPUState* ctx) {
    const u32 old_root = g_u32(ctx, SMALL_DATA(SDA_WINDOW_ROOT));
    g_w32(ctx, SMALL_DATA(SDA_WINDOW_ROOT), 0);
    static const s32 kSlots[3] = { SDA_WINDOW_CLIPOUT_OBJ, SDA_WINDOW_SUB_CTRL, SDA_WINDOW_SCREEN_OBJ };
    for (int i = 0; i < 3; i++) {
        const u32 obj = g_u32(ctx, SMALL_DATA(kSlots[i]));
        if (obj != 0) {
            scrc_delete_object(ctx, obj);
            g_w32(ctx, SMALL_DATA(kSlots[i]), 0);
        }
    }
    for (s32 i = 5; i >= 0; i--)
        guest_call(ctx, PSO3_Object_ReleaseAt0, K_scrc_ChatLogLists + (u32)i * 0x1C);
    const u32 child = g_u32(ctx, SMALL_DATA(SDA_WINDOW_CHILD_ROOT));
    if (child != 0) {
        scrc_delete_object(ctx, child);
        g_w32(ctx, SMALL_DATA(SDA_WINDOW_CHILD_ROOT), 0);
    }
    if (old_root != 0)
        scrc_delete_object(ctx, old_root);
    guest_call(ctx, PSO3_SysFree_Thunk35);
    guest_call(ctx, PSO3_Nj_ReleaseTexture_Thunk);
}

/* PSO3_SysInit_WindowSys_Init (original: 0x80157E18, 9 ins). Runs PSO3_WindowSys_Reset(0). */
void port_SysInit_WindowSys_Init(CPUState* ctx) {
    guest_call(ctx, PSO3_WindowSys_Reset, 0);
}

/* PSO3_SysInit_ChrCrBuffer_Term (original: 0x801860D4, 13 ins). Frees the buffer at r13-0x4EF0. */
void port_SysInit_ChrCrBuffer_Term(CPUState* ctx) {
    const u32 buf = g_u32(ctx, SMALL_DATA(SDA_CHRCR_BUFFER));
    if (buf != 0) {
        guest_call(ctx, K_scrc_SysFreeIfNotNull, buf);
        g_w32(ctx, SMALL_DATA(SDA_CHRCR_BUFFER), 0);
    }
}

/* PSO3_SysInit_ChrCrBuffer_Init (original: 0x80186108, 15 ins). Allocates the 0x28000-byte buffer
 * (PSO3_SysAlloc2) at r13-0x4EF0 unless it exists. */
void port_SysInit_ChrCrBuffer_Init(CPUState* ctx) {
    if (g_u32(ctx, SMALL_DATA(SDA_CHRCR_BUFFER)) == 0)
        g_w32(ctx, SMALL_DATA(SDA_CHRCR_BUFFER), guest_call(ctx, K_scrc_SysAlloc2, 0x28000));
}

/* PSO3_SysInit_AdPicTex_Term (original: 0x801900F8, 13 ins). Releases the texture list at r13-0x4E68. */
void port_SysInit_AdPicTex_Term(CPUState* ctx) { scrc_tex_term(ctx, SDA_ADPIC_TEXLIST); }

/* PSO3_SysInit_AdPicTex_Init (original: 0x8019012C, 13 ins). Loads the pvm named at 0x80407EFC into the
 * texture list 0x80465860 (remembered at r13-0x4E68). */
void port_SysInit_AdPicTex_Init(CPUState* ctx) { scrc_tex_init(ctx, SDA_ADPIC_TEXLIST, G_STR_F256_AD_PIC_2, G_PTR_PTR_S_F256_ADPIC01); }

/* PSO3_SysInit_BackTextTex_Term (original: 0x80190618, 13 ins). Releases the texture list at r13-0x4E60. */
void port_SysInit_BackTextTex_Term(CPUState* ctx) { scrc_tex_term(ctx, SDA_BACKTEXT_TEXLIST); }

/* PSO3_SysInit_BackTextTex_Init (original: 0x8019064C, 13 ins). Loads the pvm named at 0x80407FB8 into
 * the texture list 0x804658D4 (remembered at r13-0x4E60). */
void port_SysInit_BackTextTex_Init(CPUState* ctx) { scrc_tex_init(ctx, SDA_BACKTEXT_TEXLIST, G_STR_F256_BACKTEXT, G_PTR_PTR_S_F256_BACKTEXT01); }

/* PSO3_SysInit_RayTex_Term (original: 0x80190994, 13 ins). Releases the texture list at r13-0x4E58. */
void port_SysInit_RayTex_Term(CPUState* ctx) { scrc_tex_term(ctx, SDA_RAY_TEXLIST); }

/* PSO3_SysInit_RayTex_Init (original: 0x801909C8, 13 ins). Loads the pvm named at 0x804082A4 into the
 * texture list 0x80465AD8 (remembered at r13-0x4E58). */
void port_SysInit_RayTex_Init(CPUState* ctx) { scrc_tex_init(ctx, SDA_RAY_TEXLIST, G_STR_F128_RAY, G_PTR_PTR_S_F128_RAY_LEFT01); }

/* PSO3_SysInit_AdTitleTex_Term (original: 0x80193138, 13 ins). Releases the texture list at r13-0x4E38. */
void port_SysInit_AdTitleTex_Term(CPUState* ctx) { scrc_tex_term(ctx, SDA_ADTITLE_TEXLIST); }

/* PSO3_SysInit_AdTitleTex_Init (original: 0x8019316C, 43 ins, frame 0x30).
 * Resolves the language (PSO3_Lang_ResolveFromSave), copies the two 5-entry per-language tables
 * (names at 0x804086E4 -> frame +0x1C, texture lists at 0x804086F8 -> frame +8), remembers the
 * language's texture list at r13-0x4E38 and loads the name into it with a 0x60000-byte buffer
 * (PSO3_TexList_LoadNamedPvmEx). */
void port_SysInit_AdTitleTex_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    guest_call(ctx, K_scrc_Lang_ResolveFromSave);
    scrc_copy5(ctx, G_PTR_STR_F512_MIDASHI, sp + STK_LANG_TABLE_A);
    scrc_copy5(ctx, G_PTR_PTR, sp + STK_LANG_TABLE_B);
    const u32 lang = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
    const u32 texlist = g_u32(ctx, sp + STK_LANG_TABLE_B + lang * 4);
    const u32 name = g_u32(ctx, sp + STK_LANG_TABLE_A + lang * 4);
    g_w32(ctx, SMALL_DATA(SDA_ADTITLE_TEXLIST), texlist);
    guest_call(ctx, K_scrc_TexList_LoadNamedPvmEx, name, texlist, TEXLIST_BUFFER_SIZE);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_SysInit_AdSelectTxtTex_Term (original: 0x80193A2C, 13 ins). Releases the texture list at
 * r13-0x4E28. */
void port_SysInit_AdSelectTxtTex_Term(CPUState* ctx) { scrc_tex_term(ctx, SDA_ADSELECTTXT_TEXLIST); }

/* PSO3_SysInit_AdSelectTxtTex_Init (original: 0x80193A60, 42 ins, frame 0x30).
 * As PSO3_SysInit_AdTitleTex_Init for the select text: names at 0x80408878, texture lists at
 * 0x8040888C, texture list remembered at r13-0x4E28, loaded with PSO3_TexList_LoadNamedPvm. */
void port_SysInit_AdSelectTxtTex_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    guest_call(ctx, K_scrc_Lang_ResolveFromSave);
    scrc_copy5(ctx, G_PTR_STR_F256_SELECTGAMEN_A, sp + STK_LANG_TABLE_A);
    scrc_copy5(ctx, G_PTR_PTR_888C, sp + STK_LANG_TABLE_B);
    const u32 lang = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
    const u32 texlist = g_u32(ctx, sp + STK_LANG_TABLE_B + lang * 4);
    const u32 name = g_u32(ctx, sp + STK_LANG_TABLE_A + lang * 4);
    g_w32(ctx, SMALL_DATA(SDA_ADSELECTTXT_TEXLIST), texlist);
    guest_call(ctx, K_scrc_TexList_LoadNamedPvm, name, texlist);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_SysInit_AdTitleTexGC_Term (original: 0x801942B8, 13 ins). Releases the texture list at
 * r13-0x4E18. */
void port_SysInit_AdTitleTexGC_Term(CPUState* ctx) { scrc_tex_term(ctx, SDA_ADTITLEGC_TEXLIST); }

/* PSO3_SysInit_AdTitleTexGC_Init (original: 0x801942EC, 46 ins, frame 0x30).
 * When r13-0x4E18 is unset: resolves the language, copies the two 5-entry tables (texture lists at
 * 0x804088F4 -> frame +0x1C, names at 0x80408908 -> frame +8), remembers the language's texture list
 * (first table) at r13-0x4E18 and loads the name (second table) with PSO3_TexList_LoadNamedPvmEx and a
 * 0x60000-byte buffer. */
void port_SysInit_AdTitleTexGC_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    if (g_u32(ctx, SMALL_DATA(SDA_ADTITLEGC_TEXLIST)) == 0) {
        guest_call(ctx, K_scrc_Lang_ResolveFromSave);
        scrc_copy5(ctx, G_PTR_PTR_88F4, sp + STK_LANG_TABLE_A);
        scrc_copy5(ctx, G_PTR_STR_F256_PLAYER_TEX, sp + STK_LANG_TABLE_B);
        const u32 lang = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
        const u32 texlist = g_u32(ctx, sp + STK_LANG_TABLE_A + lang * 4);
        g_w32(ctx, SMALL_DATA(SDA_ADTITLEGC_TEXLIST), texlist);
        const u32 name = g_u32(ctx, sp + STK_LANG_TABLE_B + lang * 4);
        guest_call(ctx, K_scrc_TexList_LoadNamedPvmEx, name, texlist, TEXLIST_BUFFER_SIZE);
    }
    port_frame_leave(ctx, 0x30);
}

/* PSO3_SysInit_AdSelectCurTex_Term() (original: 0x80199DC0, 13 ins): release the cursor texture
 * (global r13-0x4DB8). */
void port_SysInit_AdSelectCurTex_Term(CPUState* ctx) { tex_term(ctx, SMALL_DATA(SDA_ADSELECTCUR_TEX)); }

/* PSO3_SysInit_AdSelectCurTex_Init() (original: 0x80199DF4, 42 ins): load the per-language cursor
 * texture list (tables at 0x80411AA4 / 0x80411AB8) into r13-0x4DB8. */
void port_SysInit_AdSelectCurTex_Init(CPUState* ctx) { tex_init_lang(ctx, G_PTR_STR_F256_AD, G_PTR_PTR_1AB8, SMALL_DATA(SDA_ADSELECTCUR_TEX)); }

/* PSO3_SysInit_SlotTex_Term() (original: 0x801A00F0, 13 ins): release the slot texture (r13-0x4D60). */
void port_SysInit_SlotTex_Term(CPUState* ctx) { tex_term(ctx, SMALL_DATA(SDA_SLOT_TEX)); }

/* PSO3_SysInit_SlotTex_Init() (original: 0x801A0124, 42 ins): per-language slot texture list
 * (tables 0x8041225C / 0x80412270) into r13-0x4D60. */
void port_SysInit_SlotTex_Init(CPUState* ctx) { tex_init_lang(ctx, G_PTR_STR_F256_SLOT, G_PTR_PTR_2270, SMALL_DATA(SDA_SLOT_TEX)); }

/* =====================================================================================
 *  Character-making motion, memory-card file checks, TAdTimeSetGC
 * ===================================================================================== */

/* PSO3_SysInit_CharaMakingMotA_Term() (original: 0x801A5AD8, 14 ins): release the motion model (global
 * r13-0x4D28) with TBinModel_Release(model, 1) and clear it. */
void port_SysInit_CharaMakingMotA_Term(CPUState* ctx) {
    const u32 model = g_u32(ctx, SMALL_DATA(SDA_CHRMAKE_MOTION_MODEL));
    if (model != 0) {
        guest_call(ctx, K_TBinModel_Release, model, 1);
        g_w32(ctx, SMALL_DATA(SDA_CHRMAKE_MOTION_MODEL), 0);
    }
}

/* PSO3_SysInit_CharaMakingMotA_Init() (original: 0x801A5B10, 21 ins): allocate a 0x444-byte model
 * object and load the named model (string 0x8045D430) into it; the result (0 when the allocation
 * failed) goes to r13-0x4D28. */
void port_SysInit_CharaMakingMotA_Init(CPUState* ctx) {
    u32 model = guest_call(ctx, K_SysAlloc, MOTION_MODEL_SIZE);
    if (model != 0) model = guest_call(ctx, K_TBinModel_LoadByName, model, 1, MOTION_MODEL_NAME, 0, 0, 0, 0);
    g_w32(ctx, SMALL_DATA(SDA_CHRMAKE_MOTION_MODEL), model);
}

/* PSO3_SysInit_MultiplayTex_Term() (original: 0x801A9650, 13 ins): release r13-0x4D10. */
void port_SysInit_MultiplayTex_Term(CPUState* ctx) { tex_term(ctx, SMALL_DATA(SDA_MULTIPLAY_TEX)); }

/* PSO3_SysInit_MultiplayTex_Init() (original: 0x801A9684, 13 ins): holder 0x80468184, name list
 * 0x80412468. */
void port_SysInit_MultiplayTex_Init(CPUState* ctx) { tex_init_fixed(ctx, G_STR_F512_MULTIPLAY, G_PTR_PTR_S_F512_MULTIPLAY, SMALL_DATA(SDA_MULTIPLAY_TEX)); }

/* PSO3_SysInit_MultiConfirmTex_Term() (original: 0x801AB238, 13 ins): release r13-0x4CF0. */
void port_SysInit_MultiConfirmTex_Term(CPUState* ctx) { tex_term(ctx, SMALL_DATA(SDA_MULTICONFIRM_TEX)); }

/* PSO3_SysInit_MultiConfirmTex_Init() (original: 0x801AB26C, 13 ins): holder 0x80468354, name list
 * 0x804125F8. */
void port_SysInit_MultiConfirmTex_Init(CPUState* ctx) { tex_init_fixed(ctx, G_STR_F064_MULTICONFIRM, G_PTR_PTR_S_F064_MULTICONFIRM, SMALL_DATA(SDA_MULTICONFIRM_TEX)); }

/* PSO3_SysInit_TitleBase_Term() (original: 0x801BB7F8, 17 ins): runs the 0x20-entry init table at
 * 0x80469C08 in reverse and releases the title texture (r13-0x4B48). */
void port_SysInit_TitleBase_Term(CPUState* ctx) {
    guest_call(ctx, K_InitTable_RunReverse, TITLE_INIT_TABLE, TITLE_INIT_COUNT);
    tex_term(ctx, SMALL_DATA(SDA_TITLE_TEX));
}

/* PSO3_SysInit_TitleBase_Init() (original: 0x801BB83C, 17 ins): clears r13-0x4B50, resolves the
 * language, initialises the card-battle objects, runs the 0x20-entry init table forward and sets the
 * current scene to 0. */
void port_SysInit_TitleBase_Init(CPUState* ctx) {
    g_w32(ctx, SMALL_DATA(SDA_TITLE_BASE_FLAG), 0);
    guest_call(ctx, K_Lang_ResolveFromSave);
    guest_call(ctx, K_CardBattle_InitObjects);
    guest_call(ctx, K_InitTable_RunForward, TITLE_INIT_TABLE, TITLE_INIT_COUNT);
    ctx->gpr[3] = guest_call(ctx, K_Scene_SetCurrent, 0);
}

/* PSO3_SysInit_PlayerAdEngTex_Term() (original: 0x801BE2CC, 13 ins): release r13-0x4B00. */
void port_SysInit_PlayerAdEngTex_Term(CPUState* ctx) { tex_term(ctx, SMALL_DATA(SDA_PLAYERADENG_TEX)); }

/* PSO3_SysInit_PlayerAdEngTex_Init() (original: 0x801BE300, 42 ins): per-language lists (0x804136AC /
 * 0x804136C0) into r13-0x4B00. */
void port_SysInit_PlayerAdEngTex_Init(CPUState* ctx) { tex_init_lang(ctx, G_PTR_STR_F128_PLAYER_AD, G_PTR_PTR_36C0, SMALL_DATA(SDA_PLAYERADENG_TEX)); }

/* PSO3_SysInit_PlayerPlateTex_Term() (original: 0x801D2E18, 13 ins): release r13-0x4988. */
void port_SysInit_PlayerPlateTex_Term(CPUState* ctx) { tex_term(ctx, SMALL_DATA(SDA_PLAYERPLATE_TEX)); }

/* PSO3_SysInit_PlayerPlateTex_Init() (original: 0x801D2E4C, 13 ins): holder 0x8046BBCC, list
 * 0x80413FB8. */
void port_SysInit_PlayerPlateTex_Init(CPUState* ctx) { tex_init_fixed(ctx, G_STR_F256_PLAYER_PRATE, G_PTR_PTR_S_F256_PLAYER_PRATE, SMALL_DATA(SDA_PLAYERPLATE_TEX)); }

/* PSO3_SysInit_CardModTexTitle_Init() (original: 0x8022716C, 27 ins): when no TCardModTex exists yet
 * (r13-0x4488 == 0): allocates 0x15C bytes and constructs one (mode 2, owner r13-0x5044), stores the
 * float pool -0x4208 into its four colour floats and creates the card text manager. */
void port_SysInit_CardModTexTitle_Init(CPUState* ctx) {
    if (g_u32(ctx, G_GAME_SPRITE_VIEW) != 0) return;
    u32 tex = guest_call(ctx, K_Heap_Alloc, 0x15c);
    if (tex != 0) tex = guest_call(ctx, K_TCardModTex_Ctor, tex, g_u32(ctx, G_OBJ_LAYER_UI_MAIN), 2);
    if (tex != 0) {
        const f64 colour = pl(ctx, 0x4208);
        setf(ctx, 1, colour); setf(ctx, 2, colour); setf(ctx, 3, colour); setf(ctx, 4, colour);
        guest_call(ctx, K_Object_Store4Floats, tex);
    }
    ctx->gpr[3] = guest_call(ctx, K_TCardTextMan_Create);
}

/* PSO3_SysInit_CharaMakingMotB_Term() (original: 0x802A67B4, 14 ins): release the motion model (global
 * r13-0x41D0) with TBinModel_Release(model, 1) and clear it. */
void port_SysInit_CharaMakingMotB_Term(CPUState* ctx) {
    const u32 model = g_u32(ctx, SMALL_DATA(SDA_MODEL_41D0));
    if (model != 0) {
        guest_call(ctx, K_TBinModel_Release, model, 1);
        g_w32(ctx, SMALL_DATA(SDA_MODEL_41D0), 0);
    }
}

/* PSO3_SysInit_CharaMakingMotB_Init() (original: 0x802A67EC, 21 ins): the same load as MotA (named
 * model 0x8045D430, 0x444-byte object) into r13-0x41D0. */
void port_SysInit_CharaMakingMotB_Init(CPUState* ctx) {
    u32 model = guest_call(ctx, K_SysAlloc, MOTION_MODEL_SIZE);
    if (model != 0) model = guest_call(ctx, K_TBinModel_LoadByName, model, 1, MOTION_MODEL_NAME, 0, 0, 0, 0);
    g_w32(ctx, SMALL_DATA(SDA_MODEL_41D0), model);
}

/* PSO3_SysInit_Obj2e5a58_Term() (original: 0x802E5AD0, 14 ins): destroys the global buffer object
 * (r13-0x3CA0) with Buf13ec_Dtor(p, 1) and clears it. */
void port_SysInit_Obj2e5a58_Term(CPUState* ctx) {
    const u32 buffer = g_u32(ctx, SMALL_DATA(FILE_CACHE));
    if (buffer != 0) {
        guest_call(ctx, K_Buf13ec_Dtor, buffer, 1);
        g_w32(ctx, SMALL_DATA(FILE_CACHE), 0);
    }
}

/* PSO3_SysInit_Obj2e5a58_Init() (original: 0x802E5B08, 19 ins): destroys an existing global buffer
 * object (the pointer is overwritten below), allocates 0x10 bytes and constructs a Buf13ec in them into
 * r13-0x3CA0 (0 when the allocation failed). */
void port_SysInit_Obj2e5a58_Init(CPUState* ctx) {
    const u32 old_buffer = g_u32(ctx, SMALL_DATA(FILE_CACHE));
    if (old_buffer != 0) guest_call(ctx, K_Buf13ec_Dtor, old_buffer, 1);
    u32 buffer = guest_call(ctx, K_SysAlloc, 0x10);
    if (buffer != 0) buffer = guest_call(ctx, K_Buf13ec_Ctor, buffer);
    g_w32(ctx, SMALL_DATA(FILE_CACHE), buffer);
}
