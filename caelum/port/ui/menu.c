/* menu.c - ui: 31 port(s), split out of hand_scrb.c, hand_scrd.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "pso_build.h"
#include "port.h"

#include "layout.h"

 /* (list head) */
static const u32 K_scrb_TmpBuf_Alloc   = PSO3_TmpBuf_Alloc;

  /* (key string) -> buffer or 0 */
static const u32 K_scrb_TmpBuf_ReleaseByKey = PSO3_TmpBuf_ReleaseByKey;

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

static const u32 K_scrb_Gfx_CopyFrameAndWait = PSO3_Gfx_CopyFrameAndWait;

 /* (name, &buffer, id) */
static const u32 K_scrb_LoadPvmFileTls     = PSO3_LoadPvmFileTls;

  /* (name) -> texture list */
static const u32 K_scrb_Nj_SetTexListThunk = PSO3_Nj_SetTexList_Thunk2;

  /* () sets the texture list SMALL_DATA(-0x5A08) */
static const u32 K_scrb_Nj_SetTexSlot      = 0x80389650u;

  /* (slot, id) */
static const u32 K_scrb_SysState_Get5404   = PSO3_SysState_Get5404;

  /* () -> save-state pointer or 0 */
static const u32 K_scrb_State_MapResultCode = PSO3_State_MapResultCode;

static const u32 K_scrb_KEY_FontBuf        = G_KEY_FONT_BUF;

  /* tmp-buffer key of the font staging buffer */
static const u32 K_scrb_STR_FontBase       = G_STR_FONT_BASE;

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

static const u32 K_Vec2_Copy           = PSO3_Vec2_Copy_8002AE98;

static const u32 K_TLevelSelect_Get_AC = PSO3_TLevelSelect_Get_AC;

static const u32 K_SetCursorUvs        = PSO3_TAdSelectCurGC_SetCursorUvs;

static const u32 K_AdSelectCur_SetDepth = PSO3_TAdSelectCurGC_SetDepth;

static const u32 K_Pad_IsHeldWithStickAlt = PSO3_Pad_IsHeldWithStickAlt;

static const u32 K_Pad_IsPressedRepeatWithStick = PSO3_Pad_IsPressedRepeatWithStick;

static const u32 K_Pad_IsPressedRepeat = PSO3_Pad_IsPressedRepeat;

static const u32 K_Pad_IsPressed       = PSO3_Pad_IsPressed;

static const u32 K_Pad_IsPressedWithStick = PSO3_Pad_IsPressedWithStick;

static const u32 K_SE_Play             = PSO3_SE_Play_80130608;

static const u32 K_ResetGridMap        = PSO3_TAdChrSelPlyPlateGC_ResetGridMap;

static const u32 K_TObjPlayer_GetBySlot = PSO3_TObjPlayer_GetBySlot_800D7910;

static const u32 K_ItemTrade_CancelAndReset = PSO3_ItemTrade_CancelAndReset;

static const u32 K_Bits_TestGlobalBit2 = PSO3_Bits_TestGlobalBit2;

static const u32 K_MatchResult_SendAndResetTrade = PSO3_MatchResult_SendAndResetTrade;

static const u32 K_MemCard_OpenByName  = PSO3_MemCard_OpenByName;

static const u32 K_MemCard_FinishAndClose = PSO3_MemCard_FinishAndClose;

static const u32 K_MemCard_Probe       = PSO3_MemCard_Probe;

static const u32 K_MemCard_Mount       = PSO3_MemCard_Mount;

static const u32 K_MemCard_GetLastStatus = PSO3_MemCard_GetLastStatus;

static const u32 K_MemCard_MountAndCheck = PSO3_MemCard_MountAndCheck;

static const u32 K_MemCard_CloseAndVerifySystemFile = PSO3_MemCard_CloseAndVerifySystemFile;

static const u32 K_CharSave_LoadAndClearHandsWithClose = PSO3_CharSave_LoadAndClearHandsWithClose;

static const u32 K_CharFile_VerifyAndCloseGuildCard = PSO3_CharFile_VerifyAndCloseGuildCard;

static const u32 K_MemCard_IsSystemFileMissing = PSO3_MemCard_IsSystemFileMissing;

static const u32 K_MemCard_IsCharacterFileMissing = PSO3_MemCard_IsCharacterFileMissing;

static const u32 K_MemCard_IsGuildCardFileMissing = PSO3_MemCard_IsGuildCardFileMissing;

static const u32 K_MemCard_IsSystemFilePresent = PSO3_MemCard_IsSystemFilePresent;

static const u32 K_MemCard_IsCharacterFilePresent = PSO3_MemCard_IsCharacterFilePresent;

static const u32 K_MemCard_IsGuildCardFilePresent = PSO3_MemCard_IsGuildCardFilePresent;

static const u32 K_TAdTimeSetGC_ResetCache = PSO3_TAdTimeSetGC_ResetCache;

static const u32 K_TAdTimeSetGC_SetState = PSO3_TAdTimeSetGC_SetState;

static const u32 K_TAdTimeSetGC_Init   = PSO3_TAdTimeSetGC_Init;

static const u32 K_TAdTimeSetGC_CheckMemCardStatus = PSO3_TAdTimeSetGC_CheckMemCardStatus;

static const u32 K_Heap_AllocThunk16   = PSO3_Heap_AllocThunk16;

static const u32 K_Window_Close        = PSO3_Window_Close;

static const u32 K_Object_Clear1c3     = PSO3_Object_Clear1c3;

static const u32 K_Adx_StopAll         = PSO3_Adx_StopAll;

static const u32 K_Save_EncryptAndCreateEntry = PSO3_Save_EncryptAndCreateEntry;

static const u32 K_MemCard_WriteCharacterFile = PSO3_MemCard_WriteCharacterFile;

static const u32 K_Loader_GetState     = PSO3_TAdChrSelASlotGC_Loader_GetState;

static const u32 K_CardTrade_SaveResult = PSO3_CardTrade_SaveResult;

static const u32 K_AgreementBase_SetFlag30_4 = PSO3_TAdAgreementBaseGC_SetFlag30_4;

static const u32 K_TAdSelectCurGC_Ctor = PSO3_TAdSelectCurGC_Ctor;

static const u32 K_AdSelectMenu_AddButtonRect = PSO3_AdSelectMenu_AddButtonRect;

static const u32 K_Object_SetB8One     = PSO3_Object_SetB8One;

static const u32 K_Object_SetA4B       = PSO3_Object_SetA4B;

static const u32 K_Scene_SetSubMode0B  = PSO3_Scene_SetSubMode0B;

static const u32 K_Frame_End           = PSO3_Frame_End_800FC81C;

static const u32 K_TAdScrollWinGC_Ctor = PSO3_TAdScrollWinGC_Ctor;

static const u32 K_UIObject_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74;

static const u32 K_TAdAgreementBaseGC_Ctor = PSO3_TAdAgreementBaseGC_Ctor;

static const u32 K_TAdTrialAgreementGC_CheckSystemFile = PSO3_TAdTrialAgreementGC_CheckSystemFile;

static const u32 K_TAdTrialAgreementGC_WaitMemCardIdle = PSO3_TAdTrialAgreementGC_WaitMemCardIdle;

static const u32 K_TAdEnter_CloseSubWindows = PSO3_TAdEnter_CloseSubWindows;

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

/* =====================================================================================
 *  TInputMenu, title screen, option flags
 * ===================================================================================== */
static const u32 K_PadObj_A            = G_PAD_MAIN;

   /* pad state used by the menu ports (r3 of the Pad_ calls) */
static const u32 K_PadObj_B            = G_PAD_STATE;

static const u32 K_Object_GetSignedHalf2 = PSO3_Object_GetSignedHalf2;

static const u32 K_Object_GetSignedHalf4 = PSO3_Object_GetSignedHalf4;

static const u32 K_Counter_TickDownAndWrap = PSO3_Counter_TickDownAndWrap;

static const u32 K_Counter_TickAndWrap = PSO3_Counter_TickAndWrap;

static const u32 K_CardObj_SetXY18     = PSO3_CardObj_SetXY18_8024F2E0;

static const u32 K_CardObj_SetScale28  = PSO3_CardObj_SetScale28_8024F2CC;

static const u32 K_AeObj_UpdateParticleCtrl34 = PSO3_AeObj_UpdateParticleCtrl34_8024F2A0;

static const u32 K_CardObjFlags_Test80 = PSO3_CardObjFlags_Test80;

static const u32 K_AeFlags4_Clear161   = PSO3_AeFlags4_Clear161;

static const u32 K_TInputMenu_HandleInput = PSO3_TInputMenu_HandleInput;

static const u32 K_AePackage_CreateForLang = PSO3_AePackage_CreateForLang;

static const u32 K_Scene_SetReturnScene = PSO3_Scene_SetReturnScene;

static const u32 K_ChrSelPlate_ResetSlots = PSO3_ChrSelPlate_ResetSlots;

static const u32 K_Global_Clear4d08    = PSO3_Global_Clear4d08;

static const u32 K_Global_Clear4180    = PSO3_Global_Clear4180;

static const u32 K_Video_IsModeFlag    = PSO3_Video_IsModeFlag_8000E8D8;

static const u32 K_Obj8047f230_CreateWithAe = PSO3_Obj8047f230_CreateWithAe;

static const u32 K_Object_CtorThunk20  = PSO3_Object_CtorThunk20;

static const u32 K_Object_CtorThunk14  = PSO3_Object_CtorThunk14;

static const u32 K_Object_Set58        = PSO3_Object_Set58;

static const u32 K_TAdDrawLineTask_SetFlag4 = PSO3_TAdDrawLineTask_SetFlag4;

static const u32 K_BGM_PlayIfDifferent = PSO3_BGM_PlayIfDifferent;

static const u32 K_TCameraCtrl_SetViewParamsViaThunk = PSO3_TCameraCtrl_SetViewParamsViaThunk;

static const u32 K_Object_CtorThunk18_Thunk2 = PSO3_Object_CtorThunk18_Thunk2;

static const u32 K_TItemReverseTechCtrl_Create = PSO3_TItemReverseTechCtrl_Create;

static const u32 K_TAeLayer_Create     = PSO3_TAeLayer_Create;

static const u32 K_AePackage_Ctor      = PSO3_AePackage_Ctor;

static const u32 K_SaveImage_GetBaseViaThunk = PSO3_SaveImage_GetBaseViaThunk;

static const u32 K_OptionFlags_Test    = PSO3_OptionFlags_Test;

static const u32 K_OptionFlags_Test_Thunk2 = PSO3_OptionFlags_Test_Thunk2;

static const u32 K_Table_GetPtr49B     = PSO3_Table_GetPtr49B;

static const u32 K_strcmp              = SDK_strcmp;

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

       /* lfs fD, -off(r2) */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

       /* a single result / argument */
static f64 fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static f64 fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

static f64 fmadds(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}

/* a signed int through the magic double 0x4330000080000000: words (0x43300000, v ^ 0x80000000) go to
 * `at`, the result is the int as a single */
static f64 bias_s(CPUState* c, u32 at, u32 v) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v ^ 0x80000000u);
    return (f64)(f32)(f64)(s32)v;
}

/* a CodeWarrior pointer-to-member call (the tail of __ptmf_scall, without the __ptmf_test): `obj` +
 * delta (+0) gets the function at +8, or - for a virtual one (+4 >= 0) - entry +4 of the vtable whose
 * pointer sits at that object + (+8) */
static void ptmf_call(CPUState* ctx, u32 obj, u32 pm) {
    const u32 d = g_u32(ctx, pm), v = g_u32(ctx, pm + 4), fn = g_u32(ctx, pm + 8);
    const u32 self = obj + d;
    ctx->gpr[12] = (s32)v < 0 ? fn : g_u32(ctx, g_u32(ctx, self + fn) + v);
    guest_call(ctx, ctx->gpr[12], self);
}

/* Constant-pool offsets (GUEST_R2 - x), the f32 value of each in the comment */
enum {
    POOL_F32_16_0 = 0x5280,     /* f32 16.0 */
    POOL_F32_32_0 = 0x527c,     /* f32 32.0 */
    POOL_F32_0_5556 = 0x5278,   /* f32 0.5555556 (= 1 / 1.8) */
    POOL_F32_1_0 = 0x4ee4,      /* f32 1.0 */
    POOL_F32_22_0 = 0x4ed4,     /* f32 22.0 */
    POOL_F32_0_5 = 0x4ec8,      /* f32 0.5 */
    POOL_F32_320 = 0x4ebc,      /* f32 320.0 */
    POOL_F32_200 = 0x4eb8,      /* f32 200.0 */
    POOL_F32_640 = 0x4eb4,      /* f32 640.0 */
    POOL_F32_480 = 0x4eb0,      /* f32 480.0 */
    POOL_F32_0_0 = 0x4eac,      /* f32 0.0 */
    POOL_F32_20 = 0x4ea8,       /* f32 20.0 */
    POOL_F32_15 = 0x4ea4,       /* f32 15.0 */
    POOL_F32_1_0_B = 0x4ea0,    /* f32 1.0 (a second copy in the pool) */
    POOL_F32_0_85 = 0x4e9c,     /* f32 0.85 */
};
/* Texture slot ids of the font textures (Lang_LoadFontTextures) */
enum { TEXSLOT_FONT_FIXED = 0x44, TEXSLOT_FONT_A = 0x45 };

/* PSO3_Lang_LoadFontTextures (original: 0x8008D798, 144 instructions, frame 0x20).
 * Loads the font textures of language r3 (0 / 2 / 3 / 4, anything else uses the last set): stages a
 * tmp buffer, copies three files of the set into texture slots 0x45, 2, 3 (and the fixed one into
 * 0x44) through CopyFrameAndWait, then loads the .pvm list into SMALL_DATA(-0x5A08), selects it and binds
 * the four slots. Args: r3 = language code.
 * Host effect: Gfx_CopyFrameAndWait copies the frame buffer and waits for the GPU. */
void port_Lang_LoadFontTextures(CPUState* ctx) {
    const s32 lang = (s32)ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* the stack slot that receives the staged buffer pointer */
    const u32 slot = sp + 8;
    g_w32(ctx, slot, guest_call(ctx, K_scrb_TmpBuf_Alloc, K_scrb_KEY_FontBuf));
    guest_call(ctx, K_scrb_Gfx_CopyFrameAndWait, K_scrb_STR_FontBase, slot, TEXSLOT_FONT_FIXED);
    guest_call(ctx, K_scrb_TmpBuf_ReleaseByKey, K_scrb_KEY_FontBuf);
    /* pick the file names (guest string addresses) of the language's font set */
    u32 f45, f2, f3, pvm;
    switch (lang) {
    case 0:  f45 = G_STR_F256_SYMBOLSETUMEI_JPN_GVP; f2 = G_STR_F128_KEYJPN_GVP; f3 = G_STR_F064_WORDMOJITEX_JPN_GVP; pvm = G_STR_TEXTURE_JAPANESE_GVM; break;
    case 2:  f45 = G_STR_F256_SYMBOLSETUMEI_GER_GVP; f2 = G_STR_F128_KEYENG_GVP; f3 = G_STR_F064_WORDMOJITEX_GER_GVP; pvm = G_STR_TEXTURE_GERMAN_GVM; break;
    case 3:  f45 = G_STR_F256_SYMBOLSETUMEI_FRE_GVP; f2 = G_STR_F128_KEYENG_GVP; f3 = G_STR_F064_WORDMOJITEX_FRE_GVP; pvm = G_STR_TEXTURE_FRENCH_GVM; break;
    case 4:  f45 = G_STR_F256_SYMBOLSETUMEI_SPA_GVP; f2 = G_STR_F128_KEYENG_GVP; f3 = G_STR_F064_WORDMOJITEX_SPA_GVP; pvm = G_STR_TEXTURE_SPANISH_GVM; break;
    default: f45 = G_STR_F256_SYMBOLSETUMEI_ENG_GVP; f2 = G_STR_F128_KEYENG_GVP; f3 = G_STR_F064_WORDMOJITEX_ENG_GVP; pvm = G_STR_TEXTURE_ENGLISH_GVM; break;
    }
    /* copy the three font files of the set into their texture slots */
    guest_call(ctx, K_scrb_Gfx_CopyFrameAndWait, f45, slot, TEXSLOT_FONT_A);
    guest_call(ctx, K_scrb_Gfx_CopyFrameAndWait, f2, slot, 2);
    guest_call(ctx, K_scrb_Gfx_CopyFrameAndWait, f3, slot, 3);
    /* load the .pvm texture list and bind the four font slots to texture units 0..3 */
    g_w32(ctx, G_LANG_FONT_PVM_TEXLIST, guest_call(ctx, K_scrb_LoadPvmFileTls, pvm));
    guest_call(ctx, K_scrb_Nj_SetTexListThunk);
    guest_call(ctx, K_scrb_Nj_SetTexSlot, 0, TEXSLOT_FONT_FIXED);
    guest_call(ctx, K_scrb_Nj_SetTexSlot, 1, TEXSLOT_FONT_A);
    guest_call(ctx, K_scrb_Nj_SetTexSlot, 2, 2);
    guest_call(ctx, K_scrb_Nj_SetTexSlot, 3, 3);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Lang_LoadTextArchive (original: 0x8008D9D8, 46 instructions).
 * Loads the pr2/pr3 text archive of language r3 (0 / 2 / 3 / 4, anything else the last one) into
 * SMALL_DATA(-0x5A10) and publishes its first two words in SMALL_DATA(-0x5A00) / SMALL_DATA(-0x5A0C). */
void port_Lang_LoadTextArchive(CPUState* ctx) {
    const s32 lang = (s32)ctx->gpr[3];
    /* guest address of the archive file name of the language */
    u32 name;
    switch (lang) {
    case 0:  name = G_STR_TEXT_JAPANESE; break;
    case 2:  name = G_STR_TEXT_GERMAN; break;
    case 3:  name = G_STR_TEXT_FRENCH; break;
    case 4:  name = G_STR_TEXT_SPANISH; break;
    default: name = G_STR_TEXT_ENGLISH; break;
    }
    g_w32(ctx, SMALL_DATA(-0x5A10), guest_call(ctx, PSO3_LoadPr2Pr3Archive, name));
    /* publish the archive's first two words */
    const u32 arc = g_u32(ctx, SMALL_DATA(-0x5A10));
    g_w32(ctx, G_LANG_TEXT_ARCHIVE, g_u32(ctx, arc));
    g_w32(ctx, G_LANG_TEXT_ARCHIVE_WORD1, g_u32(ctx, arc + 4));
}

/* PSO3_Lang_ResolveFromSave (original: 0x8008DB80, 23 instructions).
 * Picks the display language into SMALL_DATA(-0x5A04): from the system-state mapper when there is no
 * save-state record, else the signed byte at +7 of it (a value >= 5 is first reset to 1). */
void port_Lang_ResolveFromSave(CPUState* ctx) {
    const u32 st = guest_call(ctx, K_scrb_SysState_Get5404);
    if (st == 0) {
        const u32 code = guest_call(ctx, K_scrb_State_MapResultCode);
        g_w32(ctx, G_GAME_FONT_SINGLE_BYTE_OK, (u32)(s32)(s8)code);
    } else {
        if (g_s8(ctx, st + 7) >= 5) g_w8(ctx, st + 7, 1);
        g_w32(ctx, G_GAME_FONT_SINGLE_BYTE_OK, (u32)g_s8(ctx, st + 7));
    }
}

/* TAdSelectCurGC (cursor menu) object fields */
enum {
    SELCUR_POS = 0x1c,          /* vec2 per entry (8 bytes each, 16 max) */
    SELCUR_SIZE = 0x9c,         /* vec2 size of one button */
    SELCUR_CURSOR = 0xa4,       /* s32 selected entry */
    SELCUR_COUNT = 0xa8,        /* s32 number of entries (max 0x10) */
    SELCUR_CONFIRMED = 0xac,    /* s32 1 once a choice is confirmed */
    SELCUR_BUSY = 0xb0,         /* s32 1 while the menu ignores the pad */
    SELCUR_NO_CONFIRM = 0xb4,   /* s32 non-zero: the confirm button is ignored */
    SELCUR_HELD_LOCK = 0xb8,    /* s32 non-zero: cursor moves only when up / down are not held */
    SELCUR_RECT_A = 0xbc,       /* 4-float rect per entry (0x20 bytes each), first of three rect strips */
    SELCUR_UV_A = 0xcc,         /* 4-float cursor UV strip per entry, first of three */
    SELCUR_RECT_B = 0x2bc,
    SELCUR_UV_B = 0x2cc,
    SELCUR_RECT_C = 0x4bc,
    SELCUR_UV_C = 0x4cc,
    SELCUR_HIGHLIGHT = 0x6bc,   /* s32 per entry, 0xFF = cursor, decays by 0x19 per frame */
    SELCUR_FRAME = 0x6fc,       /* frame counter (starts at -1) */
    SELCUR_REQUEST = 0x700,     /* 1..4: pending request (clear / set confirmed, clear / set busy) */
    SELCUR_SIZEOF = 0x708,
};
enum { SELCUR_MAX_ENTRIES = 0x10, SELCUR_ENTRY_STRIDE = 0x20, SELCUR_HIGHLIGHT_DECAY = 0x19, SELCUR_HIGHLIGHT_MAX = 0xFF };
/* pad button masks used by the menus */
enum { MBTN_CANCEL = 2, MBTN_CONFIRM = 4, MBTN_UP = 0x10, MBTN_DOWN = 0x20 };
/* sound effect ids */
enum { SE_MENU_MOVE = 0x51433, SE_MENU_CONFIRM = 0x51424 };
/* object field common to all TObject-derived objects */
enum { OBJ_VTABLE = 0x18, UIOBJ_CLASS_WORD = 0x00 /* class pointer from the small data area */ };

/* PSO3_TAdSelectCurGC_SetCursorUvs(menu) (original: 0x801996C4, 65 ins): for each of the menu's
 * entries (count at +0xA8) rewrites the three 4-float cursor strips (offsets +0xCC, +0x2CC, +0x4CC,
 * 0x20 bytes per entry) with one of two constant UV sets, picked by TLevelSelect_Get_AC(menu)
 * (0 or 1; any other value leaves the entry alone). */
void port_TAdSelectCurGC_SetCursorUvs(CPUState* ctx) {
    static const u32 setA[6] = { 0x52a8, 0x52a4, 0x52a0, 0x529c, 0x5298, 0x5294 };
    static const u32 setB[6] = { 0x5290, 0x52a4, 0x528c, 0x529c, 0x5288, 0x5284 };
    const u32 menu = ctx->gpr[3];
    u32 off = 0;
    for (s32 i = 0; i < g_s32(ctx, menu + SELCUR_COUNT); i++, off += SELCUR_ENTRY_STRIDE) {
        const s32 sel = (s32)guest_call(ctx, K_TLevelSelect_Get_AC, menu);
        if (sel != 0 && sel != 1) continue;
        /* choose the UV set (pool offsets) for the strips and rewrite the entry */
        const u32* c = sel == 0 ? setA : setB;
        const u32 e = menu + off;
        u32 v[6];
        for (int k = 0; k < 6; k++) v[k] = g_u32(ctx, GUEST_R2 - c[k]);
        g_w32(ctx, e + SELCUR_UV_A, v[0]); g_w32(ctx, e + SELCUR_UV_A + 4, v[1]); g_w32(ctx, e + SELCUR_UV_A + 8, v[2]); g_w32(ctx, e + SELCUR_UV_A + 0xc, v[3]);
        g_w32(ctx, e + SELCUR_UV_B, v[4]); g_w32(ctx, e + SELCUR_UV_B + 4, v[1]); g_w32(ctx, e + SELCUR_UV_B + 8, v[0]); g_w32(ctx, e + SELCUR_UV_B + 0xc, v[3]);
        g_w32(ctx, e + SELCUR_UV_C, v[2]); g_w32(ctx, e + SELCUR_UV_C + 4, v[1]); g_w32(ctx, e + SELCUR_UV_C + 8, v[5]); g_w32(ctx, e + SELCUR_UV_C + 0xc, v[3]);
    }
}

/* PSO3_AdSelectMenu_AddButtonRect(menu, pos) (original: 0x80199804, 109 ins): appends a button to the
 * menu (entry count at +0xA8, at most 0x10): the position vec2 is copied to menu+0x1C+n*8, and three
 * 4-float rects (at +0xBC, +0x2BC, +0x4BC; 0x20 bytes per entry) are built from it, the menu's
 * size vec2 (+0x9C, +0xA0) and two float constants. Then the count is incremented. */
void port_AdSelectMenu_AddButtonRect(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    /* append the position, then build the three rects of the new entry from it, the size and two pool floats (A = 16.0, B = 32.0) */
    const u32 n = g_u32(ctx, menu + SELCUR_COUNT);
    if (n >= SELCUR_MAX_ENTRIES) return;
    guest_call(ctx, K_Vec2_Copy, menu + SELCUR_POS + n * 8, ctx->gpr[4]);
    const f64 A = pl(ctx, POOL_F32_16_0), B = pl(ctx, POOL_F32_32_0);
    const u32 p = menu + n * 8, q = menu + n * SELCUR_ENTRY_STRIDE;
    const f64 px = lfs(ctx, p + SELCUR_POS), py = lfs(ctx, p + SELCUR_POS + 4);
    const f64 W = lfs(ctx, menu + SELCUR_SIZE), H = lfs(ctx, menu + SELCUR_SIZE + 4);
    stfs(ctx, q + SELCUR_RECT_A, fadds(A, px));
    stfs(ctx, q + SELCUR_RECT_A + 4, py);
    stfs(ctx, q + SELCUR_RECT_A + 8, fadds(lfs(ctx, q + SELCUR_RECT_A), fsubs(W, B)));
    stfs(ctx, q + SELCUR_RECT_A + 0xc, fadds(lfs(ctx, q + SELCUR_RECT_A + 4), H));
    stfs(ctx, q + SELCUR_RECT_B, px);
    stfs(ctx, q + SELCUR_RECT_B + 4, py);
    stfs(ctx, q + SELCUR_RECT_B + 8, fadds(A, lfs(ctx, q + SELCUR_RECT_B)));
    stfs(ctx, q + SELCUR_RECT_B + 0xc, fadds(lfs(ctx, q + SELCUR_RECT_B + 4), H));
    stfs(ctx, q + SELCUR_RECT_C, fadds(px, fsubs(W, A)));
    stfs(ctx, q + SELCUR_RECT_C + 4, py);
    stfs(ctx, q + SELCUR_RECT_C + 8, fadds(A, lfs(ctx, q + SELCUR_RECT_C)));
    stfs(ctx, q + SELCUR_RECT_C + 0xc, fadds(lfs(ctx, q + SELCUR_RECT_C + 4), H));
    g_w32(ctx, menu + SELCUR_COUNT, g_u32(ctx, menu + SELCUR_COUNT) + 1);
}

/* PSO3_TAdSelectCurGC_Update(menu) (original: 0x801999B8, 188 ins): per-frame update of the cursor
 * menu: bumps the frame counter (+0x6FC), refreshes the UVs, then - unless busy (+0xB0), confirmed
 * (+0xAC) or empty (+0xA8) - moves the cursor (+0xA4) up / down on the pad (with a click sound), wraps
 * it, and confirms on a button press.  Every entry's highlight value (+0x6BC + i*4) decays by 0x19;
 * the cursor's entry is set to 0xFF.  Finally a pending request (+0x700: 1..4) sets / clears the
 * confirm (+0xAC) / busy (+0xB0) flags.  Plays sounds. */
void port_TAdSelectCurGC_Update(CPUState* ctx) {
    enum { PAD_A = G_PAD_STATE, PAD_A_SECOND = G_PAD_RECORD_COPY, PAD_B = G_PAD_MAIN };
    const u32 m = ctx->gpr[3];
    /* count the frame and refresh the cursor UVs */
    g_w32(ctx, m + SELCUR_FRAME, g_u32(ctx, m + SELCUR_FRAME) + 1);
    guest_call(ctx, K_SetCursorUvs, m);
    if (g_s32(ctx, m + SELCUR_BUSY) == 0 && g_s32(ctx, m + SELCUR_CONFIRMED) == 0 && g_s32(ctx, m + SELCUR_COUNT) != 0) {
        /* with the held-lock set, the cursor only moves while up / down are not held */
        u32 active;
        if (g_s32(ctx, m + SELCUR_HELD_LOCK) != 0) {
            u32 free_ = 0;
            if (guest_call(ctx, K_Pad_IsHeldWithStickAlt, PAD_A, MBTN_UP) == 0 &&
                guest_call(ctx, K_Pad_IsHeldWithStickAlt, PAD_A, MBTN_DOWN) == 0) free_ = 1;
            active = free_;
        } else {
            active = 1;
        }
        /* up / down (with repeat): play the move sound and step the cursor */
        if (active != 0) {
            if (guest_call(ctx, K_Pad_IsPressedRepeatWithStick, PAD_A, MBTN_UP, 6, 1) != 0 ||
                guest_call(ctx, K_Pad_IsPressedRepeat, PAD_A_SECOND, MBTN_UP, 6, 1) != 0) {
                guest_call(ctx, K_SE_Play, SE_MENU_MOVE, 0, 0, 0);
                g_w32(ctx, m + SELCUR_CURSOR, g_u32(ctx, m + SELCUR_CURSOR) - 1);
            }
            if (guest_call(ctx, K_Pad_IsPressedRepeatWithStick, PAD_A, MBTN_DOWN, 6, 1) != 0 ||
                guest_call(ctx, K_Pad_IsPressedRepeat, PAD_A_SECOND, MBTN_DOWN, 6, 1) != 0) {
                guest_call(ctx, K_SE_Play, SE_MENU_MOVE, 0, 0, 0);
                g_w32(ctx, m + SELCUR_CURSOR, g_u32(ctx, m + SELCUR_CURSOR) + 1);
            }
        }
        /* wrap the cursor into 0 .. count-1 */
        if (g_s32(ctx, m + SELCUR_CURSOR) > g_s32(ctx, m + SELCUR_COUNT) - 1) g_w32(ctx, m + SELCUR_CURSOR, 0);
        if (g_s32(ctx, m + SELCUR_CURSOR) < 0) g_w32(ctx, m + SELCUR_CURSOR, g_u32(ctx, m + SELCUR_COUNT) - 1);
        /* the confirm button: sound and confirmed flag */
        if (g_s32(ctx, m + SELCUR_NO_CONFIRM) == 0) {
            if (guest_call(ctx, K_Pad_IsPressed, PAD_B, MBTN_CONFIRM) != 0 ||
                guest_call(ctx, K_Pad_IsPressedWithStick, PAD_A_SECOND, MBTN_CONFIRM) != 0) {
                guest_call(ctx, K_SE_Play, SE_MENU_CONFIRM, 0, 0, 0);
                g_w32(ctx, m + SELCUR_CONFIRMED, 1);
            }
        }
    }
    /* the highlight values decay by 0x19 (not below 0) */
    for (u32 i = 0; i < g_u32(ctx, m + SELCUR_COUNT); i++) {
        const u32 a = m + SELCUR_HIGHLIGHT + i * 4;
        g_w32(ctx, a, g_u32(ctx, a) - SELCUR_HIGHLIGHT_DECAY);
        if (g_s32(ctx, a) < 0) g_w32(ctx, a, 0);
    }
    g_w32(ctx, m + SELCUR_HIGHLIGHT + g_u32(ctx, m + SELCUR_CURSOR) * 4, SELCUR_HIGHLIGHT_MAX);
    /* a pending request clears / sets the confirmed or busy flag */
    switch (g_s32(ctx, m + SELCUR_REQUEST)) {
    case 1: g_w32(ctx, m + SELCUR_CONFIRMED, 0); g_w32(ctx, m + SELCUR_REQUEST, 0); break;
    case 2: g_w32(ctx, m + SELCUR_CONFIRMED, 1); g_w32(ctx, m + SELCUR_REQUEST, 0); break;
    case 3: g_w32(ctx, m + SELCUR_BUSY, 0); g_w32(ctx, m + SELCUR_REQUEST, 0); break;
    case 4: g_w32(ctx, m + SELCUR_BUSY, 1); g_w32(ctx, m + SELCUR_REQUEST, 0); break;
    default: break;
    }
}

/* PSO3_TAdSelectCurGC_Ctor(this, _, pos, size) (original: 0x80199D00, 46 ins): TObject_Ctor, vtable
 * 0x804668E0, copies the position vec2 (arg r5) to +0x1C and the size vec2 (r6) to +0x9C, clears the
 * cursor / count / flags, sets the frame counter to -1, the depth float (SetDepth) and zeroes the
 * 16 highlight values at +0x6BC.  Returns `this`. */
void port_TAdSelectCurGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pos = ctx->gpr[5], size = ctx->gpr[6];
    /* base constructor, vtable, position and size, then clear the state */
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdSelectCurGC);
    g_w32(ctx, self + UIOBJ_CLASS_WORD, g_u32(ctx, G_CLASSNAME_TADSELECTCURGC));
    guest_call(ctx, K_Vec2_Copy, self + SELCUR_POS, pos);
    guest_call(ctx, K_Vec2_Copy, self + SELCUR_SIZE, size);
    g_w32(ctx, self + SELCUR_CURSOR, 0);
    g_w32(ctx, self + SELCUR_COUNT, 0);
    g_w32(ctx, self + SELCUR_CONFIRMED, 0);
    g_w32(ctx, self + SELCUR_FRAME, 0xFFFFFFFFu);
    g_w32(ctx, self + SELCUR_BUSY, 0);
    g_w32(ctx, self + SELCUR_HELD_LOCK, 0);
    g_w32(ctx, self + SELCUR_NO_CONFIRM, 0);
    g_w32(ctx, self + SELCUR_REQUEST, 0);
    /* depth float (f1) for SetDepth, and clear the highlight values */
    setf(ctx, 1, pl(ctx, POOL_F32_0_5556));
    guest_call(ctx, K_AdSelectCur_SetDepth, self);
    for (u32 i = 0; i < SELCUR_MAX_ENTRIES; i++) g_w32(ctx, self + SELCUR_HIGHLIGHT + i * 4, 0);
    ctx->gpr[3] = self;
}

#define CHRSEL_GRIDMAP_DEFAULT G_CHRSEL_GRIDMAP_DEFAULT   /* default 6x5-word grid map */
#define CHRSEL_GRIDMAP_LIVE    G_PLATE_GRID_TABLE   /* live grid map */
#define CHRSEL_SLOTS_A         G_CHRSEL_SLOTS_A   /* 4-word slot table */
#define CHRSEL_SLOTS_B         G_CHRSEL_TABLE4   /* 4-word slot table */

/* PSO3_TAdChrSelPlyPlateGC_ResetGridMap() (original: 0x8019EC04, 20 ins): copies the default 6x5-word
 * grid map (0x80411FC0) over the live one (0x80466B58). */
void port_TAdChrSelPlyPlateGC_ResetGridMap(CPUState* ctx) {
    for (u32 i = 0; i < 30; i++) g_w32(ctx, CHRSEL_GRIDMAP_LIVE + i * 4, g_u32(ctx, CHRSEL_GRIDMAP_DEFAULT + i * 4));
}

/* PSO3_ChrSelPlate_ResetSlots() (original: 0x8019FA20, 22 ins): sets the two 4-word slot tables
 * (0x80466B38 and 0x80466B48) to -1, resets the grid map and clears r13-0x4D70. */
void port_ChrSelPlate_ResetSlots(CPUState* ctx) {
    for (u32 i = 0; i < 4; i++) {
        g_w32(ctx, CHRSEL_SLOTS_A + i * 4, 0xFFFFFFFFu);
        g_w32(ctx, CHRSEL_SLOTS_B + i * 4, 0xFFFFFFFFu);
    }
    guest_call(ctx, K_ResetGridMap);
    g_w32(ctx, G_PLATE_SEL_SLOT_ADDR, 0);
}

/* PSO3_MatchResult_SendForPlayerAndResetAlt() (original: 0x801A19F8, 22 ins): with a trade running
 * (state != 0): when the player in slot r13-0x5BB8 does not exist the trade is cancelled, else if the
 * global bit for that slot is clear the match result is sent and the trade reset. Network packets. */
void port_MatchResult_SendForPlayerAndResetAlt(CPUState* ctx) {
    if (g_s8(ctx, SMALL_DATA(TRADE_STATE)) == 0) return;
    const u32 slot = g_u32(ctx, G_GAME_HUD_SEAT);
    if (guest_call(ctx, K_TObjPlayer_GetBySlot, slot) == 0) {
        guest_call(ctx, K_ItemTrade_CancelAndReset);
    } else if (guest_call(ctx, K_Bits_TestGlobalBit2, g_u32(ctx, G_GAME_HUD_SEAT)) == 0) {
        guest_call(ctx, K_MatchResult_SendAndResetTrade, g_u32(ctx, G_GAME_HUD_SEAT));
    }
}

/* PSO3_MatchResult_SendForPlayerAndReset() (original: 0x801A1A50, 27 ins): the same for the peer slot
 * (s8 at r13-0x4D4E) unless it is 4. Network packets. */
void port_MatchResult_SendForPlayerAndReset(CPUState* ctx) {
    if (g_s8(ctx, SMALL_DATA(TRADE_STATE)) == 0) return;
    const s32 slot = g_s8(ctx, SMALL_DATA(TRADE_PEER));
    if (slot == 4) return;
    if (guest_call(ctx, K_TObjPlayer_GetBySlot, (u32)slot) == 0) {
        guest_call(ctx, K_ItemTrade_CancelAndReset);
    } else {
        const u32 s = (u32)g_s8(ctx, SMALL_DATA(TRADE_PEER));
        if (guest_call(ctx, K_Bits_TestGlobalBit2, s) == 0)
            guest_call(ctx, K_MatchResult_SendAndResetTrade, (u32)g_s8(ctx, SMALL_DATA(TRADE_PEER)));
    }
}

/* TAdTimeSetGC object fields (TAdEnter_CloseSubWindows uses the same layout) */
enum {
    TIMESET_STATE = 0x1c,         /* s32 screen state, -1 = none yet */
    TIMESET_SYSFILE_BAD = 0x24,   /* cached check: -1 unknown, 0 fine, 1 system file unusable */
    TIMESET_CHARFILE_BAD = 0x28,  /* cached check: character file */
    TIMESET_GCFILE_BAD = 0x2c,    /* cached check: guild-card file */
    TIMESET_BUSY_COUNT = 0x40,    /* frames the card has been busy */
    TIMESET_CARD_STATUS = 0x44,   /* CheckMemCardStatus result */
    TIMESET_WINDOW_48 = 0x48,     /* window pointers cleared by Init */
    TIMESET_WINDOW_4C = 0x4c,
    TIMESET_WINDOW_50 = 0x50,
    TIMESET_SUBWIN_A = 0x54,      /* sub-window pointer */
    TIMESET_SUBWIN_B = 0x58,      /* sub-window pointer */
    TIMESET_HELPER = 0x5c,        /* helper object (its +0x1C is cleared on close) */
    TIMESET_WIN_STATE = 0x64,     /* set to 7 when a sub-window is closed */
};
/* TAdTimeSetGC_CheckMemCardStatus result bits / codes */
enum {
    MCS_OK = 0, MCS_NO_CARD = 1, MCS_BUSY = 2,
    MCS_ERR_7D = 4, MCS_ERR_7F = 8, MCS_ERR_DF = 0x10, MCS_ERR_OTHER = 0x20,
    MCS_MOUNT_CHECK_FAILED = 0x40, MCS_SYSTEM_BAD = 0x80,
    MCS_CHAR_BAD = 0x100, MCS_GC_BAD = 0x200,
    MCS_SYSTEM_ABSENT = 0x400, MCS_CHAR_ABSENT = 0x800, MCS_GC_ABSENT = 0x1000,
};
/* the table of member-function pointers (0x18 bytes per state) the screen runs */
#define TIMESET_STATE_TABLE G_TIMESET_STATE_TABLE

/* PSO3_TAdTimeSetGC_CheckMemCardStatus(this) (original: 0x801A5FF8, 140 ins): returns a status code
 * for the memory card in slot A: 2 = still busy (counter this+0x40 incremented); 1 = no card (cache
 * reset); 4 / 8 / 0x10 / 0x20 = mount error classes (last status -0x7D / -0x7F / -0xDF / other);
 * 0x40 = mount-check failed; 0x80 = system file missing or unusable; 0x100 | 0x200 = character /
 * guild-card file missing or damaged (the verification results are cached at this+0x24/0x28/0x2C,
 * -1 = unknown); 0x400 | 0x800 | 0x1000 = system / character / guild-card file not present; 0 = fine.
 * Touches the memory card (host-side I/O). */
void port_TAdTimeSetGC_CheckMemCardStatus(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 r;
    /* still busy: count the frame and report busy */
    if (guest_call(ctx, K_MemCard_FinishAndClose, 0) != 0) {
        g_w32(ctx, self + TIMESET_BUSY_COUNT, g_u32(ctx, self + TIMESET_BUSY_COUNT) + 1);
        ctx->gpr[3] = MCS_BUSY;
        return;
    }
    g_w32(ctx, self + TIMESET_BUSY_COUNT, 0);
    /* no card in slot A */
    if (guest_call(ctx, K_MemCard_Probe, 0) == 0) {
        guest_call(ctx, K_TAdTimeSetGC_ResetCache, self);
        ctx->gpr[3] = MCS_NO_CARD;
        return;
    }
    /* mount failed: classify by the last status */
    if (guest_call(ctx, K_MemCard_Mount, 0) == 0) {
        const s32 st = (s32)guest_call(ctx, K_MemCard_GetLastStatus, 0);
        if (st == -0x7f) r = MCS_ERR_7F;
        else if (st == -0xdf) r = MCS_ERR_DF;
        else if (st == -0x7d) r = MCS_ERR_7D;
        else r = MCS_ERR_OTHER;
        ctx->gpr[3] = r;
        return;
    }
    if (guest_call(ctx, K_MemCard_MountAndCheck, 0) != 0) { ctx->gpr[3] = MCS_MOUNT_CHECK_FAILED; return; }
    if (guest_call(ctx, K_MemCard_IsSystemFileMissing) != 0) { ctx->gpr[3] = MCS_SYSTEM_BAD; return; }
    /* character / guild-card file missing */
    r = 0;
    if (guest_call(ctx, K_MemCard_IsCharacterFileMissing) != 0) r |= MCS_CHAR_BAD;
    if (guest_call(ctx, K_MemCard_IsGuildCardFileMissing) != 0) r |= MCS_GC_BAD;
    if (r != 0) { ctx->gpr[3] = r; return; }
    /* verify the system file once (cached) */
    if (g_s32(ctx, self + TIMESET_SYSFILE_BAD) == -1) {
        g_w32(ctx, self + TIMESET_SYSFILE_BAD, 0);
        if (guest_call(ctx, K_MemCard_CloseAndVerifySystemFile) != 0) g_w32(ctx, self + TIMESET_SYSFILE_BAD, 1);
    }
    if (g_s32(ctx, self + TIMESET_SYSFILE_BAD) == 1) { ctx->gpr[3] = MCS_SYSTEM_BAD; return; }
    if (guest_call(ctx, K_MemCard_IsSystemFilePresent) != 0) {
        if (g_s32(ctx, self + TIMESET_CHARFILE_BAD) == -1) {
            g_w32(ctx, self + TIMESET_CHARFILE_BAD, 0);
            if (guest_call(ctx, K_CharSave_LoadAndClearHandsWithClose) != 0) g_w32(ctx, self + TIMESET_CHARFILE_BAD, 1);
        }
        if (g_s32(ctx, self + TIMESET_GCFILE_BAD) == -1) {
            g_w32(ctx, self + TIMESET_GCFILE_BAD, 0);
            if (guest_call(ctx, K_CharFile_VerifyAndCloseGuildCard) != 0) g_w32(ctx, self + TIMESET_GCFILE_BAD, 1);
        }
        r = 0;
        if (g_s32(ctx, self + TIMESET_CHARFILE_BAD) == 1) r |= MCS_CHAR_BAD;
        if (g_s32(ctx, self + TIMESET_GCFILE_BAD) == 1) r |= MCS_GC_BAD;
        if (r != 0) { ctx->gpr[3] = r; return; }
    }
    /* files not present at all */
    r = 0;
    if (guest_call(ctx, K_MemCard_IsSystemFilePresent) == 0) r |= MCS_SYSTEM_ABSENT;
    if (guest_call(ctx, K_MemCard_IsCharacterFilePresent) == 0) r |= MCS_CHAR_ABSENT;
    if (guest_call(ctx, K_MemCard_IsGuildCardFilePresent) == 0) r |= MCS_GC_ABSENT;
    ctx->gpr[3] = r;
}

/* PSO3_TAdEnter_CloseSubWindows(this) (original: 0x801A65B4, 30 ins): closes the sub-windows at +0x54
 * and +0x58 (Window_Close, pointer cleared, +0x64 = 7) and clears the field at +0x1C of the object at
 * +0x5C. */
void port_TAdEnter_CloseSubWindows(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 w = g_u32(ctx, self + TIMESET_SUBWIN_A);
    if (w != 0) {
        guest_call(ctx, K_Window_Close, w);
        g_w32(ctx, self + TIMESET_SUBWIN_A, 0);
        g_w32(ctx, self + TIMESET_WIN_STATE, 7);
    }
    w = g_u32(ctx, self + TIMESET_SUBWIN_B);
    if (w != 0) {
        guest_call(ctx, K_Window_Close, w);
        g_w32(ctx, self + TIMESET_SUBWIN_B, 0);
        g_w32(ctx, self + TIMESET_WIN_STATE, 7);
    }
    w = g_u32(ctx, self + TIMESET_HELPER);
    if (w != 0) ctx->gpr[3] = guest_call(ctx, K_Object_Clear1c3, w);
}

/* PSO3_TAdTimeSetGC_SetState(this, state) (original: 0x801A67A4, 33 ins): when the state (+0x1C)
 * changes, stores it, copies the 12-byte member-function pointer at 0x80467EA4 + state*0x18 into the
 * frame (0x20-byte frame, copy at sp+8) and, unless that pointer is empty, calls it on `this`. */
void port_TAdTimeSetGC_SetState(CPUState* ctx) {
    const u32 self = ctx->gpr[3], state = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_s32(ctx, self + TIMESET_STATE) != (s32)state) {
        g_w32(ctx, self + TIMESET_STATE, state);
        /* copy the state's member-function pointer into the frame and call it */
        const u32 ent = TIMESET_STATE_TABLE + g_u32(ctx, self + TIMESET_STATE) * 0x18;
        g_w32(ctx, sp + 8, g_u32(ctx, ent));
        g_w32(ctx, sp + 0xc, g_u32(ctx, ent + 4));
        g_w32(ctx, sp + 0x10, g_u32(ctx, ent + 8));
        const u32 a = g_u32(ctx, sp + 8), b = g_u32(ctx, sp + 0xc), c = g_u32(ctx, sp + 0x10);
        if (a != 0 || b != 0 || c != 0) ptmf_call(ctx, self, sp + 8);
    }
    port_frame_leave(ctx, 0x20);
}

/* TAdTimeSetGC fields (named in readability round 3). */
enum {
    TIMESET_CARD_CHECKED = 0x20,   /* s32 1 once the memory card operation finished (0 at Init) */
    TIMESET_FIRST_ENTRY_CHOSEN = 0x60,   /* s32 set to 1 when menu entry 0 is chosen (then state 0x18) */
};

/* PSO3_TAdTimeSetGC_Init(this) (original: 0x801A6828, 39 ins): resets the verification cache,
 * clears the window pointers (+0x4C/0x50/0x48/0x54/0x58), allocates the helper object into +0x5C,
 * clears +0x20/0x60/0x64/0x40, stores the memory-card status (+0x44), sets state -1 and then state 1
 * (card fine) or 0. */
void port_TAdTimeSetGC_Init(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TAdTimeSetGC_ResetCache, self);
    g_w32(ctx, self + TIMESET_WINDOW_4C, 0);
    g_w32(ctx, self + TIMESET_WINDOW_50, 0);
    g_w32(ctx, self + TIMESET_WINDOW_48, 0);
    g_w32(ctx, self + TIMESET_SUBWIN_A, 0);
    g_w32(ctx, self + TIMESET_SUBWIN_B, 0);
    g_w32(ctx, self + TIMESET_HELPER, guest_call(ctx, K_Heap_AllocThunk16));
    g_w32(ctx, self + TIMESET_CARD_CHECKED, 0);
    g_w32(ctx, self + TIMESET_FIRST_ENTRY_CHOSEN, 0);
    g_w32(ctx, self + TIMESET_WIN_STATE, 0);
    g_w32(ctx, self + TIMESET_BUSY_COUNT, 0);
    g_w32(ctx, self + TIMESET_CARD_STATUS, guest_call(ctx, K_TAdTimeSetGC_CheckMemCardStatus, self));
    g_w32(ctx, self + TIMESET_STATE, 0xFFFFFFFFu);
    ctx->gpr[3] = guest_call(ctx, K_TAdTimeSetGC_SetState, self, g_u32(ctx, self + TIMESET_CARD_STATUS) == 0 ? 1u : 0u);
}

/* PSO3_TAdEnter_CloseSubWindows_Thunk5(this) (original: 0x801A7AFC, 8 ins): CloseSubWindows(this). */
void port_TAdEnter_CloseSubWindows_Thunk5(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TAdEnter_CloseSubWindows, ctx->gpr[3]);
}

/* PSO3_TAdTimeSetGC_Ctor(this) (original: 0x801A7F18, 20 ins): TObject_Ctor, vtable 0x80468114,
 * +0 = r13-0x7360, Init(this), Adx_StopAll(). Returns `this`. */
void port_TAdTimeSetGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdTimeSetGC);
    g_w32(ctx, self + UIOBJ_CLASS_WORD, g_u32(ctx, G_CLASSNAME_TADTIMESETGC));
    guest_call(ctx, K_TAdTimeSetGC_Init, self);
    guest_call(ctx, K_Adx_StopAll);
    ctx->gpr[3] = self;
}

/* TAdChrSelASlotGC object fields and its state table */
enum {
    SLOT_FRAME = 0x1c,         /* frames in the current state */
    SLOT_STATE = 0x24,         /* screen state 0..0x14 */
    SLOT_PREV_STATE = 0x28,    /* state at the start of this update */
    SLOT_LOADER = 0x30,        /* loader object */
};
enum { SLOT_STATE_COUNT = 0x15, SLOT_TABLE_ENTRY = 0xC, SLOT_TABLE_BYTES = 0xFC };
#define SLOT_STATE_TABLE G_SLOT_STATE_TABLE   /* static table: 21 pointer-to-member entries */

/* PSO3_TAdChrSelASlotGC_SaveAndWrite0(this) (original: 0x801AD2EC, 14 ins): encrypts the save and
 * creates its file entry, writes the character file to the memory card (host-side I/O) and sets the
 * screen state (+0x24) to 0x10. */
void port_TAdChrSelASlotGC_SaveAndWrite0(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Save_EncryptAndCreateEntry);
    guest_call(ctx, K_MemCard_WriteCharacterFile);
    g_w32(ctx, self + SLOT_STATE, 0x10);
}

/* PSO3_TAdChrSelASlotGC_Update(this) (original: 0x801AE1E8, 218 ins): per-frame update of the
 * character-select slot screen: the state (+0x24) is forced into 0..0x14 (anything else -> 1) and
 * copied to +0x28; with no loader state (+0x30 object's +0x1C == 0) a state above 1 drops to 1.
 * The first time (byte r13-0x4CE4 == 0) the static table of 21 pointer-to-member entries at
 * 0x80468690 (0xFC bytes) is copied to the live table at 0x8046878C - through the frame, whose words
 * (sp+8.. = source +0x68.., sp+0x50 = +0xB0, sp+0x54 = +0x64) stay as the original left them - and the
 * byte is set. Then the member function of the current state (live table + state*0xC) is called on
 * `this`; a state change resets the frame counter (+0x1C); the counter is incremented. */
void port_TAdChrSelASlotGC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    const u32 srcT = SLOT_STATE_TABLE, dstT = srcT + SLOT_TABLE_BYTES;
    /* force the state into range and remember it */
    s32 st = g_s32(ctx, self + SLOT_STATE);
    if (st < 0 || st >= SLOT_STATE_COUNT) g_w32(ctx, self + SLOT_STATE, 1);
    g_w32(ctx, self + SLOT_PREV_STATE, g_u32(ctx, self + SLOT_STATE));
    if (guest_call(ctx, K_Loader_GetState, g_u32(ctx, self + SLOT_LOADER)) == 0 && g_s32(ctx, self + SLOT_STATE) > 1)
        g_w32(ctx, self + SLOT_STATE, 1);
    /* first run: copy the static state table to the live one */
    if (g_s8(ctx, G_CHRSEL_SLOT_TABLE_COPIED) == 0) {
        /* frame leftovers of the original's register-pressured copy loop */
        g_w32(ctx, sp + 0x54, g_u32(ctx, srcT + 0x64));
        for (u32 k = 0; k < 0x12; k++) g_w32(ctx, sp + 8 + k * 4, g_u32(ctx, srcT + 0x68 + k * 4));
        g_w32(ctx, sp + 0x50, g_u32(ctx, srcT + 0xb0));
        for (u32 o = 0; o < SLOT_TABLE_BYTES; o += 4) g_w32(ctx, dstT + o, g_u32(ctx, srcT + o));
        g_w8(ctx, G_CHRSEL_SLOT_TABLE_COPIED, 1);
    }
    /* run the current state's handler, restart the frame count on a state change */
    ptmf_call(ctx, self, dstT + g_u32(ctx, self + SLOT_STATE) * SLOT_TABLE_ENTRY);
    if (g_s32(ctx, self + SLOT_STATE) != g_s32(ctx, self + SLOT_PREV_STATE)) g_w32(ctx, self + SLOT_FRAME, 0);
    g_w32(ctx, self + SLOT_FRAME, g_u32(ctx, self + SLOT_FRAME) + 1);
    port_frame_leave(ctx, 0xA0);
}

/* TAdAgreementBaseGC / TAdTrialAgreementGC object fields */
enum { AG_STATE = 0x1c, AG_NEXT_STATE = 0x24, AG_TIMER = 0x28, AG_WINDOW = 0x2c, AGREE_MENU = 0x30, TRIALAGR_SCROLLWIN = 0x38 };
#define AGREE_MENU_POS    G_AGREE_MENU_POS   /* vec2 position of the menu / first button */
#define AGREE_BUTTON_B    G_AGREE_BUTTON_B   /* vec2 position of the second button */
#define AGREE_MENU_SIZE   G_AGREE_MENU_SIZE   /* vec2 size */

/* PSO3_TAdAgreementBaseGC_Ctor(this, _, withMenu) (original: 0x801B59EC, 68 ins): TObject_Ctor,
 * vtable 0x80469770, +0 = r13-0x72E8, zeroes the fields +0x1C..+0x34; allocates a 0x34-byte result
 * object (CardTrade_SaveResult(p, this, 1, 5)) and sets its flag 4 (+0x30); clears r13-0x4BC0; with
 * `withMenu` (r5) non-zero builds the AdSelectCur menu (0x708 bytes, +0x30) with two button rects
 * (0x804131D8 and +8), sets its flags and cursor 1.  Returns `this`. */
void port_TAdAgreementBaseGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], withMenu = ctx->gpr[5];
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdAgreementBaseGC);
    g_w32(ctx, self + UIOBJ_CLASS_WORD, g_u32(ctx, G_CLASSDESC_TADAGREEMENTBASEGC));
    g_w32(ctx, self + AG_TIMER, 0);
    g_w32(ctx, self + AG_STATE, 0);
    g_w32(ctx, self + AG_NEXT_STATE, 0);
    g_w32(ctx, self + 0x34, 0);
    g_w32(ctx, self + AG_WINDOW, 0);
    g_w32(ctx, self + AGREE_MENU, 0);
    /* the 0x34-byte result object */
    u32 p = guest_call(ctx, K_Heap_Alloc, 0x34);
    if (p != 0) p = guest_call(ctx, K_CardTrade_SaveResult, p, self, 1, 5);
    if (p != 0) guest_call(ctx, K_AgreementBase_SetFlag30_4, p);
    g_w32(ctx, SMALL_DATA(-0x4bc0), 0);
    /* optional cursor menu with two button rects */
    if ((s32)withMenu != 0) {
        u32 m = guest_call(ctx, K_Heap_Alloc, SELCUR_SIZEOF);
        if (m != 0) m = guest_call(ctx, K_TAdSelectCurGC_Ctor, m, g_u32(ctx, G_PARTICLE_PARENT_ALT), AGREE_MENU_POS, AGREE_MENU_SIZE);
        g_w32(ctx, self + AGREE_MENU, m);
        guest_call(ctx, K_AdSelectMenu_AddButtonRect, g_u32(ctx, self + AGREE_MENU), AGREE_MENU_POS);
        guest_call(ctx, K_AdSelectMenu_AddButtonRect, g_u32(ctx, self + AGREE_MENU), AGREE_BUTTON_B);
        guest_call(ctx, K_Object_SetB8One, g_u32(ctx, self + AGREE_MENU));
        guest_call(ctx, K_Object_SetA4B, g_u32(ctx, self + AGREE_MENU), 1);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TAdTrialAgreementGC_OnAccept() (original: 0x801B9B54, 8 ins): switch the scene to sub-mode 0xB. */
void port_TAdTrialAgreementGC_OnAccept(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Scene_SetSubMode0B);
}

/* PSO3_TAdTrialAgreementGC_WaitMemCardIdle() (original: 0x801B9BB4, 17 ins): while a card is present
 * (Probe(0)) and an operation is still busy (FinishAndClose(0)), ends the frame (Frame_End) and
 * retries - it ends only when the card goes idle (may not terminate on garbage input). */
void port_TAdTrialAgreementGC_WaitMemCardIdle(CPUState* ctx) {
    for (;;) {
        if (guest_call(ctx, K_MemCard_Probe, 0) == 0) break;
        if (guest_call(ctx, K_MemCard_FinishAndClose, 0) == 0) break;
        guest_call(ctx, K_Frame_End);
    }
}

/* PSO3_TAdTrialAgreementGC_CheckSystemFile(this) (original: 0x801B9BF8, 45 ins): 1 when the memory
 * card is mounted and the system file is either found or reported as not found (-0xBF); 0 when
 * there is no card, mounting / checking fails or opening gives another error. Waits for the card
 * to go idle twice (WaitMemCardIdle). */
void port_TAdTrialAgreementGC_CheckSystemFile(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_MemCard_Probe, 0) == 0) { ctx->gpr[3] = 0; return; }
    if (guest_call(ctx, K_MemCard_Mount, 0) == 0) { ctx->gpr[3] = 0; return; }
    guest_call(ctx, K_TAdTrialAgreementGC_WaitMemCardIdle, self);
    if (guest_call(ctx, K_MemCard_MountAndCheck, 0) != 0) { ctx->gpr[3] = 0; return; }
    guest_call(ctx, K_TAdTrialAgreementGC_WaitMemCardIdle, self);
    const u32 r = guest_call(ctx, K_MemCard_OpenByName, 0, NAME_SYSTEM, 1);
    ctx->gpr[3] = (r == 0 || r == 0xFFFFFF41u) ? 1 : 0;
}

/* PSO3_TAdTrialAgreementGC_Ctor(this, a) (original: 0x801B9D30, 43 ins): the agreement base
 * constructor (with menu), vtable 0x80469B88, +0 = r13-0x7290, +0x38 = 0; when the memory card system
 * file check passes the object destroys itself (virtual slot +0x1C, then UIObject_MarkForDelete);
 * otherwise a 0x54-byte scroll window is constructed into +0x38.  Returns `this`. */
void port_TAdTrialAgreementGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4];
    guest_call(ctx, K_TAdAgreementBaseGC_Ctor, self, a4, 1);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdTrialAgreementGC);
    g_w32(ctx, self + UIOBJ_CLASS_WORD, g_u32(ctx, G_CLASSDESC_TADTRIALAGREEMENTGC));
    g_w32(ctx, self + TRIALAGR_SCROLLWIN, 0);
    /* system file already fine: destroy ourselves through virtual slot +0x1C */
    if (guest_call(ctx, K_TAdTrialAgreementGC_CheckSystemFile, self) != 0) {
        const u32 fn = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + 0x1c);
        ctx->gpr[12] = fn;
        guest_call(ctx, fn, self);
        guest_call(ctx, K_UIObject_MarkForDelete, self);
        ctx->gpr[3] = self;
        return;
    }
    /* otherwise create the scroll window */
    u32 w = guest_call(ctx, K_Heap_Alloc, 0x54);
    if (w != 0) w = guest_call(ctx, K_TAdScrollWinGC_Ctor, w, self, 1, 0);
    g_w32(ctx, self + TRIALAGR_SCROLLWIN, w);
    ctx->gpr[3] = self;
}

/* TInputMenu object fields */
enum {
    INPUTMENU_AE_A = 0x20,        /* the four AE objects (each: +0x1C = its layer) */
    INPUTMENU_AE_B = 0x24,
    INPUTMENU_AE_C = 0x28,
    INPUTMENU_AE_D = 0x2c,
    INPUTMENU_CHOSEN = 0x30,      /* s32 1 once confirmed */
    INPUTMENU_CANCELLED = 0x34,   /* s32 1 once cancelled */
    INPUTMENU_LOCKED = 0x38,      /* s32 non-zero: input ignored */
    INPUTMENU_NO_CANCEL = 0x3c,   /* s32 non-zero: cancel button ignored */
    INPUTMENU_CURSOR = 0x40,      /* wrapping counter (halfwords) */
    INPUTMENU_ENTRY_VALUES = 0x2cc, /* s32 per entry */
    INPUTMENU_STATE = 0x2f4,      /* 1..4 */
    INPUTMENU_COUNTDOWN = 0x2f8,  /* frames to wait in state 3 */
    INPUTMENU_POS_X = 0x2fc,      /* f32 base position */
    INPUTMENU_POS_Y = 0x300,
};
enum { AE_LAYER = 0x1c };   /* offset of the layer inside an AE object */
/* stack slots of TInputMenu_Update */
enum { STK_COLOR = 8, STK_MAGIC_A = 0x18, STK_MAGIC_B = 0x20, STK_MAGIC_C = 0x28 };
#define INPUTMENU_COLORS G_INPUTMENU_COLORS   /* 16-byte colour block (4 f32 = 1.0) */

/* PSO3_TInputMenu_HandleInput(menu) (original: 0x801BA4A8, 126 ins): the input menu's pad handling.
 * Reads the up / down repeat presses and the two button presses; returns 1 when a choice is already
 * made (+0x30 / +0x34 set), 0 while it is locked (+0x38).  A confirm press (button 4) sets +0x30 and
 * plays a sound chosen by the value of the selected entry (menu+0x2CC + 4*cursor: 1 / 0,2,3 / other);
 * a cancel press (button 2, +0x3C clear) sets +0x34; up / down move the cursor (Counter_Tick*AndWrap on
 * menu+0x40) with a move sound.  Plays sounds. */
void port_TInputMenu_HandleInput(CPUState* ctx) {
    const u32 m = ctx->gpr[3];
    const u32 up = guest_call(ctx, K_Pad_IsPressedRepeatWithStick, K_PadObj_A, MBTN_UP, 6, 1);
    const u32 down = guest_call(ctx, K_Pad_IsPressedRepeatWithStick, K_PadObj_A, MBTN_DOWN, 6, 1);
    const u32 confirm = guest_call(ctx, K_Pad_IsPressed, K_PadObj_B, MBTN_CONFIRM);
    const u32 cancel = guest_call(ctx, K_Pad_IsPressed, K_PadObj_B, MBTN_CANCEL);
    /* already decided -> 1, locked -> 0 */
    if (g_s32(ctx, m + INPUTMENU_CHOSEN) != 0 || g_s32(ctx, m + INPUTMENU_CANCELLED) != 0) { ctx->gpr[3] = 1; return; }
    if (g_s32(ctx, m + INPUTMENU_LOCKED) != 0) { ctx->gpr[3] = 0; return; }
    /* confirm: the sound depends on the selected entry's value */
    if (confirm != 0) {
        g_w32(ctx, m + INPUTMENU_CHOSEN, 1);
        const u32 cur = (u32)(s32)guest_call(ctx, K_Object_GetSignedHalf2, m + INPUTMENU_CURSOR);
        const s32 v = g_s32(ctx, m + cur * 4 + INPUTMENU_ENTRY_VALUES);
        if (v == 1) guest_call(ctx, K_SE_Play, 0x51901, 0, 0, 0);
        else if (v == 0 || v == 2 || v == 3) guest_call(ctx, K_SE_Play, 0x5147e, 0, 0, 0);
        else guest_call(ctx, K_SE_Play, 0x51421, 0, 0, 0);
    /* cancel */
    } else if (cancel != 0 && g_s32(ctx, m + INPUTMENU_NO_CANCEL) == 0) {
        g_w32(ctx, m + INPUTMENU_CANCELLED, 1);
        guest_call(ctx, K_SE_Play, 0x51b16, 0, 0, 0);
    /* up / down move the cursor with a sound */
    } else {
        if (up != 0 && guest_call(ctx, K_Counter_TickDownAndWrap, m + INPUTMENU_CURSOR) != 0) {
            guest_call(ctx, K_SE_Play, 0x52d00, 0, 0, 0);
        } else if (down != 0 && guest_call(ctx, K_Counter_TickAndWrap, m + INPUTMENU_CURSOR) != 0) {
            guest_call(ctx, K_SE_Play, 0x52d00, 0, 0, 0);
        }
    }
    ctx->gpr[3] = 0;
}

/* PSO3_TInputMenu_Update(menu) (original: 0x801BA6A0, 144 ins): positions the menu's four AE objects
 * (+0x20 / +0x24 / +0x28 / +0x2C, each +0x1C is the layer) from the base position (floats at +0x2FC /
 * +0x300), the cursor (+0x40 halfwords: +2 and +4) with scale / offset terms, and updates the
 * particle control colour block (16 bytes from 0x804134B8, or two floats pairs when +0x30 is set);
 * then runs the state machine in +0x2F4: 1 waits for the first object's flag 0x80 (clears flags
 * 0x161, state 2), 2 calls HandleInput (non-zero -> state 3, countdown +0x2F8 = 4), 3 counts +0x2F8
 * down (below 0 -> state 4).  The 0x40-byte frame holds the colour block (sp+8) and the magic-double
 * words of the int conversions (sp+0x18, +0x20, +0x28). */
void port_TInputMenu_Update(CPUState* ctx) {
    const u32 m = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* place the four AE objects from the base position and the cursor */
    if (g_u32(ctx, m + INPUTMENU_AE_A) != 0 && g_u32(ctx, m + INPUTMENU_AE_B) != 0 && g_u32(ctx, m + INPUTMENU_AE_C) != 0 &&
        g_u32(ctx, m + INPUTMENU_AE_D) != 0) {
        const u32 half4 = (u32)(s32)guest_call(ctx, K_Object_GetSignedHalf4, m + INPUTMENU_CURSOR);
        const u32 half2 = (u32)(s32)guest_call(ctx, K_Object_GetSignedHalf2, m + INPUTMENU_CURSOR);
        setf(ctx, 1, lfs(ctx, m + INPUTMENU_POS_X)); setf(ctx, 2, lfs(ctx, m + INPUTMENU_POS_Y));
        guest_call(ctx, K_CardObj_SetXY18, g_u32(ctx, m + INPUTMENU_AE_A) + AE_LAYER);
        setf(ctx, 1, lfs(ctx, m + INPUTMENU_POS_X)); setf(ctx, 2, lfs(ctx, m + INPUTMENU_POS_Y));
        guest_call(ctx, K_CardObj_SetXY18, g_u32(ctx, m + INPUTMENU_AE_B) + AE_LAYER);
        {
            const f64 f0 = bias_s(ctx, sp + STK_MAGIC_A, half4);
            setf(ctx, 1, pl(ctx, POOL_F32_1_0));
            setf(ctx, 2, f0);                                   /* fsubs(f0, magic) is the int itself */
            guest_call(ctx, K_CardObj_SetScale28, g_u32(ctx, m + INPUTMENU_AE_B) + AE_LAYER);
        }
        {
            const f64 f2 = bias_s(ctx, sp + STK_MAGIC_B, half4);
            const f64 f3 = pl(ctx, POOL_F32_22_0);
            const f64 f0 = lfs(ctx, m + INPUTMENU_POS_Y), f1 = lfs(ctx, m + INPUTMENU_POS_X);
            setf(ctx, 1, f1);
            setf(ctx, 2, fmadds(ctx, f3, f2, f0));
            guest_call(ctx, K_CardObj_SetXY18, g_u32(ctx, m + INPUTMENU_AE_C) + AE_LAYER);
        }
        {
            const f64 f2 = bias_s(ctx, sp + STK_MAGIC_C, half2);
            const f64 f3 = pl(ctx, POOL_F32_22_0);
            const f64 f0 = lfs(ctx, m + INPUTMENU_POS_Y), f1 = lfs(ctx, m + INPUTMENU_POS_X);
            setf(ctx, 1, f1);
            setf(ctx, 2, fmadds(ctx, f3, f2, f0));
            guest_call(ctx, K_CardObj_SetXY18, g_u32(ctx, m + INPUTMENU_AE_D) + AE_LAYER);
        }
        /* colour block: 1.0 x4, or (1.0, 1.0, 0.5, 0.5) once chosen */
        for (u32 i = 0; i < 4; i++) g_w32(ctx, sp + STK_COLOR + i * 4, g_u32(ctx, INPUTMENU_COLORS + i * 4));
        if (g_s32(ctx, m + INPUTMENU_CHOSEN) != 0) {
            const f64 f1 = pl(ctx, POOL_F32_1_0), f0 = pl(ctx, POOL_F32_0_5);
            stfs(ctx, sp + STK_COLOR, f1);
            stfs(ctx, sp + STK_COLOR + 4, f1);
            stfs(ctx, sp + STK_COLOR + 8, f0);
            stfs(ctx, sp + STK_COLOR + 0xc, f0);
        }
        guest_call(ctx, K_AeObj_UpdateParticleCtrl34, g_u32(ctx, m + INPUTMENU_AE_D) + AE_LAYER, sp + STK_COLOR);
    }
    /* the state machine */
    const s32 state = g_s32(ctx, m + INPUTMENU_STATE);
    if (state == 1) {
        const u32 o = g_u32(ctx, m + INPUTMENU_AE_A);
        if (o != 0 && guest_call(ctx, K_CardObjFlags_Test80, o + AE_LAYER) != 0) {
            guest_call(ctx, K_AeFlags4_Clear161, g_u32(ctx, m + INPUTMENU_AE_D) + AE_LAYER);
            g_w32(ctx, m + INPUTMENU_STATE, 2);
        }
    } else if (state == 2) {
        if (guest_call(ctx, K_TInputMenu_HandleInput, m) != 0) {
            g_w32(ctx, m + INPUTMENU_STATE, 3);
            g_w32(ctx, m + INPUTMENU_COUNTDOWN, 4);
        }
    } else if (state == 3) {
        const u32 v = g_u32(ctx, m + INPUTMENU_COUNTDOWN) - 1;
        g_w32(ctx, m + INPUTMENU_COUNTDOWN, v);
        if ((s32)v < 0) g_w32(ctx, m + INPUTMENU_STATE, 4);
    }
    port_frame_leave(ctx, 0x40);
}

/* TTitle object fields */
enum { TITLE_UI = 0x20, TITLE_AE_OBJ = 0x1c, TITLE_DRAWLINE = 0x24, TITLE_TIMEOUT = 0x38, TITLE_AE_PACKAGE = 0x4c };
#define TITLE_VTABLE        G_GMSELECT_VTABLE
#define TITLE_AE_NAME       G_TITLE_AE_NAME   /* "title_ae" */
#define TITLE_BGM_NAME      G_TITLE_BGM_NAME   /* "title.adx" */
#define TITLE_TIMEOUT_NORMAL 0x1c2u       /* 450 frames */
#define TITLE_TIMEOUT_ALT    0x12cu       /* 300 frames when Video_IsModeFlag */

/* PSO3_Title_Setup(this) (original: 0x801BB610, 119 ins): builds the title screen object: TObject_Ctor,
 * vtable 0x80469CDC, registers itself in r13-0x4B50, clears its state, creates the AE package
 * (AePackage_CreateForLang(this, 0x80413578, 1, language) -> +0x4C), sets the return scene, resets the
 * select-plate slots and two globals, clears four globals, picks the timeout (+0x38: 0x1C2, or 0x12C
 * when Video_IsModeFlag), creates the three child objects (+0x1C AE object, +0x24 draw-line task,
 * +0x20), links them (Set58), plays the title BGM and sets the camera view parameters from a frame
 * block (sp+8, floats from the pool at -0x4EBC .. -0x4E9C), allocates the 0x28-byte reverse-tech
 * helper and creates the TItemReverseTechCtrl.  Returns `this`.  Plays BGM. */
void port_Title_Setup(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);
    /* object base, vtable and self-registration, then clear the state */
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, TITLE_VTABLE);
    g_w32(ctx, G_TITLE_INSTANCE, self);
    g_w32(ctx, self + 0x30, 0);
    g_w32(ctx, self + 0x34, 0);
    g_w32(ctx, self + 0x2c, 0);
    g_w32(ctx, self + 0x3c, 0);
#if PSO_THIS_BUILD == PSO_BUILD_NTSC
    {   /* NTSC-U: no language-aware CreateForLang; the package object is allocated and constructed right here (0x8024F830) */
        u32 pkg = guest_call(ctx, K_Heap_Alloc, 0x5c);
        if (pkg != 0) pkg = guest_call(ctx, 0x8024F830u, pkg, self, G_STR_ENG, 1);
        g_w32(ctx, self + TITLE_AE_PACKAGE, pkg);
    }
#else
    g_w32(ctx, self + TITLE_AE_PACKAGE,
          guest_call(ctx, K_AePackage_CreateForLang, self, TITLE_AE_NAME, 1, g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK)));
#endif
    g_w32(ctx, self + 0x50, 0);
    guest_call(ctx, K_Scene_SetReturnScene, 1);
    guest_call(ctx, K_ChrSelPlate_ResetSlots);
    guest_call(ctx, K_Global_Clear4d08);
    guest_call(ctx, K_Global_Clear4180);
    g_w32(ctx, SMALL_DATA(-0x4d80), 0);
    g_w32(ctx, G_NPC_DIFFICULTY, 0);
    g_w32(ctx, G_STORY_SIDE_WORD, 0);
    g_w32(ctx, G_TITLE_LAYOUT_SLOT_SELECTOR, 0);
    /* the idle timeout in frames */
    g_w32(ctx, self + TITLE_TIMEOUT, guest_call(ctx, K_Video_IsModeFlag) == 0 ? TITLE_TIMEOUT_NORMAL : TITLE_TIMEOUT_ALT);
    /* the three child objects, then link them */
    u32 p = guest_call(ctx, K_Heap_Alloc, 0x5c);
    if (p != 0) p = guest_call(ctx, K_Obj8047f230_CreateWithAe, p, self);
    g_w32(ctx, self + TITLE_AE_OBJ, p);
    p = guest_call(ctx, K_Heap_Alloc, 0x44);
    if (p != 0) p = guest_call(ctx, K_Object_CtorThunk20, p, self);
    g_w32(ctx, self + TITLE_DRAWLINE, p);
    p = guest_call(ctx, K_Heap_Alloc, 0x20);
    if (p != 0) p = guest_call(ctx, K_Object_CtorThunk14, p, g_u32(ctx, G_PARTICLE_PARENT_ALT));
    g_w32(ctx, self + TITLE_UI, p);
    guest_call(ctx, K_Object_Set58, g_u32(ctx, self + TITLE_AE_OBJ), g_u32(ctx, self + TITLE_DRAWLINE));
    g_w32(ctx, self + 0x28, 0);
    if (g_u32(ctx, self + TITLE_DRAWLINE) != 0) guest_call(ctx, K_TAdDrawLineTask_SetFlag4, g_u32(ctx, self + TITLE_DRAWLINE));
    /* title BGM, then the camera view parameters from the frame block */
    guest_call(ctx, K_BGM_PlayIfDifferent, TITLE_BGM_NAME);
    const f64 f4 = pl(ctx, POOL_F32_0_0), f8 = pl(ctx, POOL_F32_320), f7 = pl(ctx, POOL_F32_200), f6 = pl(ctx, POOL_F32_640);
    const f64 f5 = pl(ctx, POOL_F32_480), f3 = pl(ctx, POOL_F32_20), f2 = pl(ctx, POOL_F32_15), f1 = pl(ctx, POOL_F32_1_0_B);
    const f64 f0 = pl(ctx, POOL_F32_0_85);
    stfs(ctx, sp + 0x10, f8);
    stfs(ctx, sp + 0x14, f7);
    stfs(ctx, sp + 0x30, f6);
    stfs(ctx, sp + 0x34, f5);
    stfs(ctx, sp + 0x38, f4);
    stfs(ctx, sp + 0x3c, f4);
    stfs(ctx, sp + 0x40, f3);
    stfs(ctx, sp + 0x44, f2);
    stfs(ctx, sp + 0x48, f1);
    stfs(ctx, sp + 0x4c, f0);
    guest_call(ctx, K_TCameraCtrl_SetViewParamsViaThunk, sp + 8);
    g_w32(ctx, self + 0x40, 0);
    g_w32(ctx, self + 0x44, 0);
    g_w32(ctx, self + 0x48, 0);
    p = guest_call(ctx, K_Heap_Alloc, 0x28);
    if (p != 0) guest_call(ctx, K_Object_CtorThunk18_Thunk2, p, g_u32(ctx, G_GAME_OBJ_ROOT_E), PSO3_UIObject_MarkForDeleteAndClearBit1);
    guest_call(ctx, K_TItemReverseTechCtrl_Create, self);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x60);
}

enum { CARDLOAD_PACKAGE_LOADED = 2 };   /* bit of G_SCREEN_FLASH_FLAGS */
#define CARDLOAD_PACKAGE_NAME G_CARDLOAD_PACKAGE_NAME   /* "psocard_start_load" */

/* PSO3_CardLoadScreen_LoadPackage() (original: 0x801BC1C0, 29 ins): when bit 2 of r13-0x4B30 is
 * clear: allocates 0x5C bytes and constructs the AE package (AePackage_Ctor(p, 0, 0x80413590, 1)) into
 * r13-0x4B24 (0 when the allocation failed), creates layer 4 of it into r13-0x4B20 and sets bit 2. */
void port_CardLoadScreen_LoadPackage(CPUState* ctx) {
    if (g_u32(ctx, G_SCREEN_FLASH_FLAGS) & CARDLOAD_PACKAGE_LOADED) return;
    u32 p = guest_call(ctx, K_Heap_Alloc, 0x5c);
    if (p != 0) p = guest_call(ctx, K_AePackage_Ctor, p, 0, CARDLOAD_PACKAGE_NAME, 1);
    g_w32(ctx, G_CARDLOAD_OBJ_A, p);
    const u32 layer = guest_call(ctx, K_TAeLayer_Create, p, 4, 0);
    g_w32(ctx, G_CARDLOAD_OBJ_B, layer);
    g_w32(ctx, G_SCREEN_FLASH_FLAGS, g_u32(ctx, G_SCREEN_FLASH_FLAGS) | CARDLOAD_PACKAGE_LOADED);
    ctx->gpr[3] = layer;
}

enum { OPT_COUNT = 0x31 };   /* option flag indices 0..0x30 */
#define OPT_CHAIN_TABLE G_OPT_CHAIN_TABLE   /* {index, chained index} pairs, ended by -1 */
enum { STK_OPT_MASK = 8 };

/* PSO3_OptionFlags_Test(index) (original: 0x801D93F0, 27 ins): 1 when option flag `index` (0..0x30)
 * is set in the save image, else 0.  The mask goes through a local at sp+8 (0x10-byte frame). */
void port_OptionFlags_Test(CPUState* ctx) {
    const s32 idx = (s32)ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 r = 0;
    if (idx >= 0 && idx < OPT_COUNT) {
        const u32 word = guest_call(ctx, K_SaveImage_GetBaseViaThunk, (u32)idx, sp + STK_OPT_MASK);
        if (word != 0) r = (g_u32(ctx, word) & g_u32(ctx, sp + STK_OPT_MASK)) != 0 ? 1 : 0;
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_OptionFlags_Test_Thunk2(index) (original: 0x801D9350, 40 ins): sets option flag `index` in the
 * save image unless it is already set, then sets every option flag chained to it by the table at
 * 0x80414824 (pairs {index, chained index}, ended by -1) - recursively. 0x20-byte frame (mask at
 * sp+8). */
void port_OptionFlags_Test_Thunk2(CPUState* ctx) {
    const u32 idx = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (guest_call(ctx, K_OptionFlags_Test, idx) != 1 && (s32)idx >= 0 && (s32)idx < OPT_COUNT) {
        const u32 word = guest_call(ctx, K_SaveImage_GetBaseViaThunk, idx, sp + STK_OPT_MASK);
        if (word != 0) {
            g_w32(ctx, word, g_u32(ctx, word) | g_u32(ctx, sp + STK_OPT_MASK));
            const u32 tbl = OPT_CHAIN_TABLE;
            for (u32 off = 0; (s32)g_u32(ctx, tbl + off) != -1; off += 8) {
                if (g_u32(ctx, tbl + off) == idx)
                    guest_call(ctx, K_OptionFlags_Test_Thunk2, g_u32(ctx, tbl + off + 4));
            }
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_OptionFlags_TestAndCompare(name) (original: 0x801D92E8, 26 ins): for each option index 0..0x30
 * whose flag is not yet set, compares its name (Table_GetPtr49B(index)) with `name` (strcmp) and sets
 * the flag (Test_Thunk2) on a match. */
void port_OptionFlags_TestAndCompare(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    for (u32 i = 0; (s32)i < OPT_COUNT; i++) {
        if (guest_call(ctx, K_OptionFlags_Test, i) == 1) continue;
        const u32 s = guest_call(ctx, K_Table_GetPtr49B, i);
        if (guest_call(ctx, K_strcmp, s, name) == 0) guest_call(ctx, K_OptionFlags_Test_Thunk2, i);
    }
}
