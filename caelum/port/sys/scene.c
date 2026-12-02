/* scene.c - sys: 31 port(s), split out of hand_drwa.c, hand_drwb.c, hand_scra.c, hand_scrb.c, hand_scrc.c, hand_scrd.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "pso_build.h"
#include "port.h"

#include "layout.h"

#define SCRB_ST_NAME      SMALL_DATA(-0x5C28)   /* name of the file being read */

#define MC_ACTIVE_SLOT G_MC_ACTIVE_SLOT  /* s8, -1 = none */

/* =====================================================================================
 *  Scene session: BGM choice, mode object creation, enter / tick / exit
 * ===================================================================================== */

#define SESSION_MODE     G_SESSION_MODE   /* current session sub-mode (screen id) */

#define SESSION_STATE    G_SESSION_STATE   /* 1 = delete the mode object, 2 = create a new one on the next tick */

#define SESSION_OBJECT   SMALL_DATA(-0x4FEC)   /* the live mode object (or 0) */

#define SESSION_NOPAD    G_MPCS_ACTIVE_FLAG   /* s8, set: skip the disc-error check */

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))


/* ---- Phase 3 names (scene.c) ---- */

/* object sizes of the heap allocations (PSO3_Heap_Alloc) */
enum {
    CAMCTRL_SIZE   = 0x1D4,   /* TCameraCtrl */
    TLOGO_SIZE     = 0x3C,    /* TLogo */
    WINCTRL_SIZE   = 0x1C,    /* TWindowCtrlMain */
    TMOVIE_SIZE    = 0x24,    /* TMovie */
    BUF13EC_SIZE   = 0x13EC   /* Buf13ec data block */
};

/* entry counts of the static init tables (PSO3_InitTable_RunForward / RunReverse) */
enum { LOGO_INIT_COUNT = 0x38, SESSION_INITTAB_A_COUNT = 0x38, SESSION_INITTAB_B_COUNT = 0xC0 };

/* stack slots of the light set-up: two vec3 (direction, colour) passed to Light_SetDirAndColor */
enum { STK_LIGHT_COLOR = 0x08, STK_LIGHT_DIR = 0x14 };

/* word-triples of the logo scene (light direction / colour sources) */
#define LOGO_TICK_COLOR   G_LOGO_TICK_COLOR
#define LOGO_ENTER_COLOR  G_LOGO_ENTER_COLOR

/* session scene tables and constants */
#define SESSION_INITTAB_A   G_SESSION_INITTAB_A   /* 0x38 entries */
#define SESSION_INITTAB_B   G_SESSION_INITTAB_B   /* 0xC0 entries */
#define SESSION_AREA_LIGHT  G_SESSION_AREA_LIGHT   /* area-light source record */
#define SESSION_LIGHT_DIR   G_SESSION_LIGHT_DIR   /* 3 words: light direction / camera snap vector 1 */
#define SESSION_LIGHT_COLOR G_SESSION_LIGHT_COLOR   /* 3 words: light colour / camera snap vector 2 */
#define CLIP_ASPECT_SETUP   0x80384A28u   /* guest function: clip / aspect setup, takes f1, f2 */

/* parent layer objects the session mode objects are created under */
#define LAYER_PARENT      G_TOBJECT_PARENT   /* normal screens */
#define LAYER_PARENT_NET  G_SD_TASK_PARENT_5068   /* the two network-entry screens */

/* stack slots of the session tick: calendar time record (PSO3_GetCalendarTime) */
enum { STK_CAL = 0x08, STK_CAL_FIRST_BYTE = 0x0A, STK_CAL_LAST_BYTE = 0x10 };

/* language-load scene flag bytes */
#define LANG_RESET_FLAG   SMALL_DATA(-0x4E30)   /* u8: 1 = reset the scene global on the next tick */
#define LANG_MODE         G_LANG_MODE   /* s8: 0 = back to menu, 1 = create a new character */

/* rumble tables (Table_Reset16x18) */
enum {
    RUMBLE_FIELD_COUNT = 16, RUMBLE_FIELD_SIZE = 0x18,
    RUMBLE_MOTOR_COUNT = 4,  RUMBLE_MOTOR_SIZE = 0xC,
    RUMBLE_MOTOR_STAGE = 0,  /* s16 */
    RUMBLE_MOTOR_ACC_A = 4,  /* f32 accumulators */
    RUMBLE_MOTOR_ACC_B = 8
};

/* chat-log scroll records (Table_IntegrateAndClamp) */
enum {
    CHATLOG_COUNT = 4, CHATLOG_SIZE = 0x1C,
    CHATLOG_SCROLL = 8,   /* f32 position being integrated */
    CHATLOG_TARGET = 0xC  /* f32 compared with the threshold to choose the direction */
};

/* Buf13ec object fields */
enum { BUF13EC_F0 = 0, BUF13EC_F4 = 4, BUF13EC_F8 = 8, BUF13EC_DATA = 0xC };

/* stack slots of Render_SetLightAndCull */
enum {
    STK_LC_CHAN0_AMB = 0x10, STK_LC_CHAN2_AMB = 0x0C, STK_LC_CHAN4_MAT = 0x08,
    STK_LC_LIGHT_COLOR = 0x14, STK_LC_CLEAR = 0x18,   /* GXColor words handed to the GX calls */
    STK_LC_C1 = 0x1C, STK_LC_C2 = 0x20, STK_LC_C3 = 0x24
};
#define LC_POOL_C3     CONST_POOL(-0x8000)   /* u32 0x202020FF */
#define LC_POOL_C2     CONST_POOL(-0x7ffc)   /* u32 0xFFFFFFFF */
#define LC_POOL_C1     CONST_POOL(-0x7ff8)   /* u32 0xFFFFFFFF */
#define LC_POOL_C0     CONST_POOL(-0x1ce0)   /* u32 0 (zero-initialised) */
#define LC_POOL_LIGHT_X CONST_POOL(-0x7ff4)  /* f32 0.0: light position x and z */
#define LC_POOL_LIGHT_Y CONST_POOL(-0x7fe4)  /* f32 10000.0: light position y */

/* border quads: 16-bit angle of -90 degrees (0x4000 = 90) */
#define ANGLE_MINUS_90   0xFFFFC000u
enum {
    BDR_POS_X = 0x38, BDR_POS_Y = 0x3C, BDR_POS_Z = 0x40,   /* object position */
    BDR_YAW = 0x60,                                          /* rotation about Y */
    BDR_DIR = 0x248,                                         /* direction vector (3 floats) */
    STK_BDR_ANGLE_X = 0x0C, STK_BDR_ANGLE_Z = 0x08,          /* Vec3_ToAngles outputs (transformed variant) */
    STK_BDRR_ANGLE_X = 0x08, STK_BDRR_ANGLE_Z = 0x10         /* the same in the rotated variant */
};
#define BDR_POOL_RAISE   CONST_POOL(-0x7fb8)   /* f32 0.3: Y raise */
#define BDR_POOL_SCALE_Z CONST_POOL(-0x7fb4)   /* f32 1.0 */
#define BDRR_POOL_X      CONST_POOL(-0x7970)   /* f32 0.0: TranslateM x and z */
#define BDRR_POOL_Y      CONST_POOL(-0x796c)   /* f32 0.3 */

/* DrawBorderQuads: pool corner values and the sprite record on the stack */
#define BORDER_POOL_A   (GUEST_R2 - 0x76C8)   /* f32 -4.991 */
#define BORDER_POOL_B   (GUEST_R2 - 0x76C4)   /* f32 0.0 */
#define BORDER_POOL_C   (GUEST_R2 - 0x76C0)   /* f32 1.0 */
enum {
    STK_SPR_V0 = 0x08, STK_SPR_V1 = 0x0C, STK_SPR_V2 = 0x10, STK_SPR_V3 = 0x14, STK_SPR_V4 = 0x18,
    STK_SPR_ZERO = 0x1C, STK_SPR_TEXLIST = 0x20, STK_SPR_RECT = 0x24
};
enum { SPRITE_FLIP_CORNER0 = 0x20, SPRITE_FLIP_CORNER1 = 0x24, SPRITE_FLIP_CORNER2 = 0x28, SPRITE_FLIP_CORNER3 = 0x2C };

#include <stdlib.h>

#include <stdio.h>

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

static const u32 K_scrb_Heap_Alloc     = PSO3_Heap_Alloc_80134514;

/* () -> 1 while a read is active or queued */
static const u32 K_scrb_FileServer_AsyncReadUpdate = PSO3_FileServer_AsyncReadUpdate_8004DBB0;

static const u32 K_scrb_SceneInit_IsAborted = PSO3_SceneInit_IsAborted;

static const u32 K_scrb_TGStream_LoadAt = PSO3_TGStream_LoadAt;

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

/* light state record at K_scrb_LightState */
enum {
    TLIGHT_DIR = 0x00,        /* normalised direction vector (3 floats) */
    TLIGHT_DIR2 = 0x0C,       /* direction vector used for the GX / Nj light (3 floats) */
    TLIGHT_B = 0x18,          /* 3 floats copied from source +0x18 */
    TLIGHT_COLOR = 0x28,      /* light colour r,g,b (3 floats) */
    TLIGHT_C = 0x38,          /* 3 floats copied from source +0x38 */
};

 /* (name) */
static const u32 K_scrb_ObjLayers_DeleteAllChildren = PSO3_ObjLayers_DeleteAllChildren;

static const u32 K_scrb_Frame_End          = PSO3_Frame_End_800FC81C;

static const u32 K_scrb_Nj_ApplyViewport   = PSO3_Nj_ApplyViewport_8038B558;

static const u32 K_scrb_TCameraCtrl_RequestMode = PSO3_TCameraCtrl_RequestMode;

 /* (mode) */
static const u32 K_scrb_TCameraCtrl_SetModeSnap = PSO3_TCameraCtrl_SetModeSnap;

 /* (mode) */
static const u32 K_scrb_TCameraCtrl_Ctor   = PSO3_TCameraCtrl_Ctor;

  /* (this, parent) */
static const u32 K_scrb_Light_SetDirAndColor = PSO3_Light_SetDirAndColor;

 /* (dir vec3, colour vec3) */
static const u32 K_scrb_Pad_Update         = PSO3_Pad_Update_800C97E8;

static const u32 K_scrb_Input_UpdateFrame  = PSO3_Input_UpdateFrame_800C9790;

static const u32 K_scrb_ObjList_PreUpdate  = PSO3_ObjList_PreUpdate_Stub_80133498;

static const u32 K_scrb_Task_UpdateWithLayerMask = PSO3_Task_UpdateWithLayerMask_80133E70;

static const u32 K_scrb_ObjList_Draw       = PSO3_ObjList_Draw_80133834;

static const u32 K_scrb_ObjList_Present    = PSO3_ObjList_Present_80133440;

static const u32 K_scrb_Sound_FrameUpdate  = PSO3_Sound_FrameUpdate_80130860;

static const u32 K_scrb_Disc_PollError     = PSO3_Disc_PollError_800C96DC;

static const u32 K_scrb_Stub_Nop_EM        = PSO3_Stub_Nop_EM;

static const u32 K_scrb_Scene_ReturnToSaved = PSO3_Scene_ReturnToSaved;

static const u32 K_scrb_Scene_Request      = PSO3_Scene_Request_8000EA98;

  /* (scene) */
static const u32 K_scrb_Scene_SetReturnScene = PSO3_Scene_SetReturnScene;

 /* (scene) */
static const u32 K_scrb_Disc_SetResumeCallbackForScene = PSO3_Disc_SetResumeCallbackForScene;

static const u32 K_scrb_CallHook5C10       = PSO3_CallHook5c10;

static const u32 K_scrb_Scene_Reset4C0D8   = PSO3_Scene_Reset4c0d8AndCall8fec;

static const u32 K_scrb_SceneInit_ClearAbort = PSO3_SceneInit_ClearAbort;

static const u32 K_scrb_QuadSprites_Init   = PSO3_QuadSprites_Init;

static const u32 K_scrb_TWindowCtrlMain_Ctor = PSO3_TWindowCtrlMain_Ctor;

static const u32 K_scrb_Gx_SetCopyClearRGBA = PSO3_Gx_SetCopyClearRGBA;

  /* (r, g, b) */
static const u32 K_scrb_PadState_ResetAll  = PSO3_PadState_ResetAll;

static const u32 K_scrb_Light_SetAreaLight = PSO3_Light_SetAreaLight;

   /* (record) */
static const u32 K_scrb_TLogo_Ctor         = PSO3_TLogo_Ctor;

static const u32 K_scrb_ObjLayers          = G_GAME_SPECIALCAM_OBJ;

   /* the scene object list */
static const u32 K_scrb_LogoInitTable      = G_LOGO_INIT_TABLE;

static const u32 K_scrb_Logo_AreaLight     = G_LOGO_AREA_LIGHT;

   /* area-light source record of the logo scene */
static const u32 K_scrb_Logo_TickLight     = G_LOGO_TICK_LIGHT;

   /* direction (+0) / colour (+0xC at 0x803EB31C) triples of Tick */
static const u32 K_scrb_Logo_EnterLight    = G_LOGO_ENTER_LIGHT;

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

/* SE record flag bits (word at +0 of a 0x28-byte record) */
enum {
    SE_F_PLAYING_BIT = 0x00000200,    /* cleared at the start of each update */
    SE_F_KEYED       = 0x00000400,    /* the channel has been started */
    SE_F_RETRIGGER   = 0x00001000,    /* kick it again while the countdown runs */
    SE_COUNTDOWN     = 0x18,          /* s16 frames left */
    SE_HANDLE        = 0x08           /* the voice handle / pointer */
};

/* =====================================================================================
 *  Object layers, task update / render, object destructor
 * ===================================================================================== */

static const u32 K_scrc_ObjLayerList  = G_GAME_SPECIALCAM_OBJ;

   /* the root task list (+0x14 = first layer object, +0xC = next) */
static const u32 K_scrc_TObject_DeleteChildren = PSO3_TObject_DeleteChildren_801348F0;

   /* (list head) */
static const u32 K_scrc_Heap_Alloc    = PSO3_Heap_Alloc_80134514;

  /* (gvr data, texture list) */
static const u32 K_scrc_Frame_End     = PSO3_Frame_End_800FC81C;

/* TObject field offsets (the common object header) */
enum {
    TOBJ_FLAGS  = 0x04,   /* u16: 0x20 = being destroyed */
    TOBJ_PREV   = 0x08,   /* previous sibling; the first child's PREV is the LAST child (circular back link) */
    TOBJ_NEXT   = 0x0C,   /* next sibling, 0 at the end */
    TOBJ_PARENT = 0x10,
    TOBJ_CHILD  = 0x14,   /* first child */
    TOBJ_VTABLE = 0x18
};

/* the BGM chosen per session mode: 0 = none, 1 = the title music name, 2 = the menu music name
 * (the table at 0x80459E4C has 31 entries; modes above 30 use the menu music) */
static const u8 kSessionBgm[31] = {
    0, 2, 2, 1, 2, 2, 2, 2, 2, 2, 2, 0, 0, 2, 2, 2,
    2, 2, 2, 2, 2, 0, 0, 2, 0, 0, 0, 2, 2, 2, 0
};

static const u32 K_scrc_BgmTitleName = G_BGM_TITLE_NAME;

static const u32 K_scrc_BgmMenuName  = G_BGM_MENU_NAME;

/* =====================================================================================
 *  Pad rumble timers
 * ===================================================================================== */

static const u32 K_scrc_RumbleFields = G_RUMBLE_FIELDS;

   /* 16 countdown records of 0x18 bytes (PSO3_Struct18) */
static const u32 K_scrc_RumbleMotors = G_RUMBLE_MOTORS;

/* (channel, command) */
static const u32 K_scrc_Struct18_Init = PSO3_Struct18_Init;

/* () */
static const u32 K_scrc_ChatLogLists     = G_CHAT_LOG_LISTS;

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

static const u32 K_OperatorNew         = PSO3_OperatorNew_800A5494;

static const u32 K_Scene_GetCurrent    = PSO3_Scene_GetCurrent_8000E9C8;

static const u32 K_SysFree             = PSO3_SysFree_8002C634;

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

static const u32 K_Nj_PushMatrix       = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix        = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Nj_TranslateM       = PSO3_Nj_TranslateM_80387CA8;

static const u32 K_Nj_RotateX          = PSO3_Nj_RotateX_80387D2C;

static const u32 K_Nj_RotateY          = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_RotateZ          = PSO3_Nj_RotateZ_80387920;

static const u32 K_Nj_Scale            = PSO3_Nj_Scale_803871E0;

static const u32 K_Vec3_ToAngles       = PSO3_Vec3_ToAngles_8009F874;

static const u32 K_Screen_DrawBorderQuads = PSO3_Screen_DrawBorderQuads;

static const u32 K_GXSetCopyClear      = SDK_GXSetCopyClear;

static const u32 K_GXInitLightPos      = SDK_GXInitLightPos;

static const u32 K_GXInitLightColor    = SDK_GXInitLightColor;

static const u32 K_GXLoadLightObjImm   = SDK_GXLoadLightObjImm;

static const u32 K_GXSetChanAmbColor   = SDK_GXSetChanAmbColor;

static const u32 K_GXSetChanMatColor   = SDK_GXSetChanMatColor;

static const u32 K_Render_CullOff      = PSO3_Render_CullOff_8009EBBC;

static const u32 K_Nj_Translate        = PSO3_Nj_Translate_80388288;

static const u32 K_Nj_ScaleV           = PSO3_Nj_ScaleV_80388228;

static f64 sc_pl(CPUState* c, s32 off) { return (f64)g_f32(c, GUEST_R2 + (u32)off); }

   /* lfs fD, off(r2) */
static f64 sc_lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void sc_stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

      /* a single result / argument */
static f64 sc_fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static f64 sc_fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

/* allocate `size` bytes and construct a mode object with `ctor(obj, parent [, extra])`; stores the
 * result (0 when the allocation failed) in the session object slot */
static void session_make(CPUState* ctx, u32 size, u32 ctor, u32 parent, int extra_count, u32 extra) {
    u32 obj = guest_call(ctx, K_scrc_Heap_Alloc, size);
    if (obj != 0) {
        if (extra_count == 0) obj = guest_call(ctx, ctor, obj, parent);
        else                  obj = guest_call(ctx, ctor, obj, parent, extra);
    }
    g_w32(ctx, SESSION_OBJECT, obj);
}

/* the same for a constructor taking only the object */
static void session_make0(CPUState* ctx, u32 size, u32 ctor) {
    u32 obj = guest_call(ctx, K_scrc_Heap_Alloc, size);
    if (obj != 0) obj = guest_call(ctx, ctor, obj);
    g_w32(ctx, SESSION_OBJECT, obj);
}

/* the three calls a failed (aborted) scene init is followed by */
static void session_abort_tail(CPUState* ctx) {
    guest_call(ctx, PSO3_CallHook5c10);
    guest_call(ctx, PSO3_Scene_Reset4c0d8AndCall8fec);
    guest_call(ctx, PSO3_SceneInit_ClearAbort);
}

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

       /* a single result / argument */
static f64 fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

/* 0x8002C69C PSO3_Global_InvokeSlot2_Thunk (8 instructions): tail thunk to 0x8038CFC0 with the
 * caller's registers untouched. */
void port_Global_InvokeSlot2_Thunk(CPUState* ctx) { guest_call(ctx, 0x8038CFC0u); }

/* 0x8004BF5C PSO3_SceneInit_ClearAbort (10 instructions): clear the abort byte r13-0x5C06 and call
 * Global_Clear55cf. */
void port_SceneInit_ClearAbort(CPUState* ctx) {
    g_w8(ctx, G_SCENE_ABORT_FLAG, 0);
    guest_call(ctx, PSO3_Global_Clear55cf);
}

/* 0x8004BFAC PSO3_Scene_Reset4c0d8AndCall8fec (10 instructions): Global_Set5c10(0), Global_Clear55cf(). */
void port_Scene_Reset4c0d8AndCall8fec(CPUState* ctx) {
    guest_call(ctx, PSO3_Global_Set5c10, 0);
    guest_call(ctx, PSO3_Global_Clear55cf);
}

/* PSO3_SetGlobal5C28_Call59138 (original: 0x8004D46C, 9 instructions).
 * Remembers the file name being read and loads it whole (TGStream_LoadAt).
 * Args: r3 = name. Result r3 = buffer or 0. */
void port_SetGlobal5C28_Call59138(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    g_w32(ctx, SCRB_ST_NAME, name);
    ctx->gpr[3] = guest_call(ctx, K_scrb_TGStream_LoadAt, name);
}

/* PSO3_Scene01_Logo_Exit (original: 0x8009DCF0, 15 instructions).
 * Leaves the logo scene: deletes all objects of the scene list, runs the scene's static
 * destructor table backwards, ends the frame. */
void port_Scene01_Logo_Exit(CPUState* ctx) {
    guest_call(ctx, K_scrb_ObjLayers_DeleteAllChildren, K_scrb_ObjLayers);
    guest_call(ctx, PSO3_InitTable_RunReverse, K_scrb_LogoInitTable, LOGO_INIT_COUNT);
    guest_call(ctx, K_scrb_Frame_End);
}

/* PSO3_Scene01_Logo_Tick (original: 0x8009DD2C, 56 instructions, frame 0x20).
 * One frame of the logo scene: viewport, camera mode 9 and light (two float triples copied to the
 * frame), pad / input update, object list update + draw + present, file server and sound update.
 * A disc error returns to the saved scene; a ready loader requests scene 0.
 * Host effect: draws, reads the pad, updates sound, may change scene. */
void port_Scene01_Logo_Tick(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_scrb_Nj_ApplyViewport);
    g_w32(ctx, sp + STK_LIGHT_DIR, g_u32(ctx, K_scrb_Logo_TickLight));
    g_w32(ctx, sp + STK_LIGHT_DIR + 4, g_u32(ctx, K_scrb_Logo_TickLight + 4));
    g_w32(ctx, sp + STK_LIGHT_DIR + 8, g_u32(ctx, K_scrb_Logo_TickLight + 8));
    g_w32(ctx, sp + STK_LIGHT_COLOR, g_u32(ctx, LOGO_TICK_COLOR));
    g_w32(ctx, sp + STK_LIGHT_COLOR + 4, g_u32(ctx, LOGO_TICK_COLOR + 4));
    g_w32(ctx, sp + STK_LIGHT_COLOR + 8, g_u32(ctx, LOGO_TICK_COLOR + 8));
    guest_call(ctx, K_scrb_TCameraCtrl_RequestMode, 9);
    guest_call(ctx, K_scrb_Light_SetDirAndColor, sp + STK_LIGHT_DIR, sp + STK_LIGHT_COLOR);
    guest_call(ctx, K_scrb_Pad_Update);
    guest_call(ctx, K_scrb_Input_UpdateFrame);
    guest_call(ctx, K_scrb_ObjList_PreUpdate, K_scrb_ObjLayers);
    guest_call(ctx, K_scrb_Task_UpdateWithLayerMask, K_scrb_ObjLayers);
    guest_call(ctx, K_scrb_ObjList_Draw, K_scrb_ObjLayers);
    guest_call(ctx, K_scrb_ObjList_Present, K_scrb_ObjLayers);
    guest_call(ctx, K_scrb_FileServer_AsyncReadUpdate);
    guest_call(ctx, K_scrb_Sound_FrameUpdate);
    if ((s8)guest_call(ctx, K_scrb_Disc_PollError) != 0) {
        guest_call(ctx, K_scrb_Stub_Nop_EM);
        guest_call(ctx, K_scrb_Scene_ReturnToSaved);
    }
    if (guest_call(ctx, PSO3_Loader_WaitIdleThenIsReady_8004D418) != 0) guest_call(ctx, K_scrb_Scene_Request, 0);
    guest_call(ctx, K_scrb_Frame_End);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Scene01_Logo_Enter (original: 0x8009DE10, 73 instructions, frame 0x20).
 * Enters the logo scene: clear colour black, pad state reset, area light, camera controller
 * (0x1D4 bytes), camera mode 9 snap + light triples, return scene 1, resume callback, then the
 * scene's static init table; on abort the abort hooks run, else the quad sprites are initialised
 * and the logo object (0x3C) and the window controller (0x1C) are created.
 * Host effect: GX clear colour, creates scene objects. */
void port_Scene01_Logo_Enter(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_scrb_Gx_SetCopyClearRGBA, 0, 0, 0);
    guest_call(ctx, K_scrb_PadState_ResetAll);
    guest_call(ctx, K_scrb_Light_SetAreaLight, K_scrb_Logo_AreaLight, 4);
    u32 obj = guest_call(ctx, K_scrb_Heap_Alloc, CAMCTRL_SIZE);
    if (obj != 0) guest_call(ctx, K_scrb_TCameraCtrl_Ctor, obj, g_u32(ctx, G_GAME_OBJ_ROOT_B));
    g_w32(ctx, sp + STK_LIGHT_DIR, g_u32(ctx, K_scrb_Logo_EnterLight));
    g_w32(ctx, sp + STK_LIGHT_DIR + 4, g_u32(ctx, K_scrb_Logo_EnterLight + 4));
    g_w32(ctx, sp + STK_LIGHT_DIR + 8, g_u32(ctx, K_scrb_Logo_EnterLight + 8));
    g_w32(ctx, sp + STK_LIGHT_COLOR, g_u32(ctx, LOGO_ENTER_COLOR));
    g_w32(ctx, sp + STK_LIGHT_COLOR + 4, g_u32(ctx, LOGO_ENTER_COLOR + 4));
    g_w32(ctx, sp + STK_LIGHT_COLOR + 8, g_u32(ctx, LOGO_ENTER_COLOR + 8));
    guest_call(ctx, K_scrb_TCameraCtrl_SetModeSnap, 9);
    guest_call(ctx, K_scrb_Light_SetDirAndColor, sp + STK_LIGHT_DIR, sp + STK_LIGHT_COLOR);
    guest_call(ctx, K_scrb_Scene_SetReturnScene, 1);
    guest_call(ctx, K_scrb_Disc_SetResumeCallbackForScene);
    guest_call(ctx, PSO3_InitTable_RunForward, K_scrb_LogoInitTable, LOGO_INIT_COUNT);
    if (guest_call(ctx, K_scrb_SceneInit_IsAborted) != 0) {
        guest_call(ctx, K_scrb_CallHook5C10);
        guest_call(ctx, K_scrb_Scene_Reset4C0D8);
        guest_call(ctx, K_scrb_SceneInit_ClearAbort);
    } else {
        guest_call(ctx, K_scrb_Scene_Reset4C0D8);
        guest_call(ctx, K_scrb_QuadSprites_Init);
        obj = guest_call(ctx, K_scrb_Heap_Alloc, TLOGO_SIZE);
        if (obj != 0) guest_call(ctx, K_scrb_TLogo_Ctor, obj, g_u32(ctx, LAYER_PARENT));
        obj = guest_call(ctx, K_scrb_Heap_Alloc, WINCTRL_SIZE);
        if (obj != 0) guest_call(ctx, K_scrb_TWindowCtrlMain_Ctor, obj);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_GetGlobal5404_Field118_Thunk (original: 0x8011B4C4, 14 ins).
 * With an active save slot (r13-0x5420 >= 0) returns the word at +0x128 of the object at r13-0x5404,
 * otherwise whatever PSO3_GetGlobal5404_Field118 (0x8011B508) returns. Result r3. */
void port_GetGlobal5404_Field118_Thunk(CPUState* ctx) {
    if (g_s8(ctx, MC_ACTIVE_SLOT) >= 0)
        ctx->gpr[3] = g_u32(ctx, g_u32(ctx, G_MC_CARD_OBJ) + 0x128);
    else
        ctx->gpr[3] = guest_call(ctx, PSO3_GetGlobal5404_Field118);
}

/* PSO3_Scene_SetCurrent (original: 0x8011BA78, 14 ins, frame 0x20).
 * Stores the scene id (r3) at r13-0x53A0, asks the scene table (0x8011FE30) for its triple and, when it
 * answers 1, stores the first word of the answer at r13-0x539C. */
void port_Scene_SetCurrent(CPUState* ctx) {
    const u32 scene = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    g_w32(ctx, G_STAGE_MAP_ID, scene);
    if (guest_call(ctx, PSO3_TableA7d38_GetTriple, scene, sp + 8) == 1)       /* PSO3_TableA7d38_GetTriple(id, out) */
        g_w32(ctx, G_CURRENT_SUB_SCENE, g_u32(ctx, sp + 8));
    port_frame_leave(ctx, 0x20);
}

   /* the "%s" style file-name format of the pvm loaders */

/* PSO3_ObjLayers_DeleteAllChildren (original: 0x801335FC, 45 ins).
 * Deletes the children of each of the 19 layer objects whose pointers sit in r13-0x5074 .. r13-0x502C
 * (one word each, in that order). */
void port_ObjLayers_DeleteAllChildren(CPUState* ctx) {
    for (s32 off = -0x5074; off <= -0x502C; off += 4)
        guest_call(ctx, K_scrc_TObject_DeleteChildren, g_u32(ctx, SMALL_DATA(off)));
}

/* PSO3_Scene_SetSubMode0B (original: 0x8014A69C, 12 ins). The same with mode 0x0B. */
void port_Scene_SetSubMode0B(CPUState* ctx) {
    guest_call(ctx, PSO3_Copy77E0To77DC);
    g_w32(ctx, SESSION_MODE, 0x0B);
    g_w32(ctx, SESSION_STATE, 1);
}

/* PSO3_Session_CreateModeObject (original: 0x8014A7F4, 296 ins, jump tables 0x80459E4C / 0x80459DC8).
 * Picks the music for the current session mode (r13-0x77E0; none / title / menu name) and starts it
 * when it differs from the playing one, then creates the screen object of that mode (title, deck
 * select, option scene, ad / agreement screens...) into r13-0x4FEC. Each case allocates the object
 * (PSO3_Heap_Alloc) and runs its constructor with the parent layer (r13-0x506C, or r13-0x5068 for the
 * two network-entry screens); modes 2 / 30 / 32 and above 32 create nothing. */
void port_Session_CreateModeObject(CPUState* ctx) {
    const u32 mode = g_u32(ctx, SESSION_MODE);
    u32 bgm = K_scrc_BgmMenuName;
    if (mode <= 0x1E) {
        const u32 pick = kSessionBgm[mode];
        bgm = (pick == 1) ? K_scrc_BgmTitleName : (pick == 2) ? K_scrc_BgmMenuName : 0;
    }
    if (bgm != 0) guest_call(ctx, PSO3_BGM_PlayIfDifferent, bgm);

    const u32 mode2 = g_u32(ctx, SESSION_MODE);
    if (mode2 > 0x20) return;
    switch (mode2) {
    case 0:  session_make(ctx, 0x54,  PSO3_Title_Setup, g_u32(ctx, LAYER_PARENT), 0, 0); break;
    case 1:  session_make0(ctx, 0x28, PSO3_TLevelSelect_Ctor); break;
    case 2:  break;
    case 3:  session_make0(ctx, 0x30, PSO3_TOptionScene_Ctor); break;
    case 4: {   /* PSO3_TCardDeckSelect_Ctor(obj, parent, flag): flag = (r13 global 4b4c != 1) */
        const u32 g = guest_call(ctx, PSO3_Global_Get4b4c);
        const u32 flag = ((1u - g) != 0) ? 1u : 0u;
        u32 obj = guest_call(ctx, K_scrc_Heap_Alloc, 0x30);
        if (obj != 0) obj = guest_call(ctx, PSO3_TCardDeckSelect_Ctor, obj, g_u32(ctx, LAYER_PARENT), flag);
        g_w32(ctx, SESSION_OBJECT, obj);
        break;
    }
    case 5:  session_make(ctx, 0xF8,  PSO3_TCCTitleSelPlayerSide_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TCCTitleSelPlayerSide */
    case 6:  session_make(ctx, 0x43C, PSO3_TAdConnectAgreementGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdConnectAgreementGC */
    case 7:  session_make(ctx, 0x24,  PSO3_TAdStorySelectGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdStorySelectGC */
    case 8:  session_make(ctx, 0x24,  PSO3_TAdSelectGameModeGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdSelectGameModeGC */
    case 9:  session_make(ctx, 0x68,  PSO3_TAdSinglePlyChrSelectGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdSinglePlyChrSelectGC */
    case 10: g_w32(ctx, SESSION_OBJECT, guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_Create, g_u32(ctx, LAYER_PARENT), 0)); break;  /* TCCAdMultiPlyChrSelect_Create */
    case 11: session_make(ctx, 0x46C, PSO3_TAdTimeSetGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdTimeSetGC */
    case 12: session_make(ctx, 0x34,  PSO3_TAdMultiSaveGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdMultiSaveGC */
    case 13: session_make(ctx, 0x50,  PSO3_TAdMultiConfirmGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdMultiConfirmGC */
    case 14: session_make(ctx, 0x30,  PSO3_TAdMultiChgGameModeGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdMultiChgGameModeGC */
    case 15: session_make(ctx, 0x44,  PSO3_TAdMultiSelGameModeGC_Ctor, g_u32(ctx, LAYER_PARENT), 1, 0); break;  /* TAdMultiSelGameModeGC(0) */
    case 16: session_make(ctx, 0x44,  PSO3_TAdMultiSelGameModeGC_Ctor, g_u32(ctx, LAYER_PARENT), 1, 1); break;  /* TAdMultiSelGameModeGC(1) */
    case 17: g_w32(ctx, SESSION_OBJECT, guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_Create, g_u32(ctx, LAYER_PARENT), 1)); break;
    case 18: session_make(ctx, 0x6C,  PSO3_TAdEnterSerialAccessGC_Ctor, g_u32(ctx, LAYER_PARENT_NET), 0, 0); break;  /* TAdEnterSerialAccessGC */
    case 19: session_make(ctx, 0x44,  PSO3_TAdEnterPasswordGC_Ctor, g_u32(ctx, LAYER_PARENT_NET), 0, 0); break;  /* TAdEnterPasswordGC */
    case 20: session_make(ctx, 0x3C,  PSO3_TAdLicAgreementGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdLicAgreementGC */
    case 21: session_make(ctx, 0x4C,  PSO3_TAdVIConfigGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdVIConfigGC */
    case 22: session_make(ctx, 0x3C,  PSO3_TLogo_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TLogo */
    case 23: session_make(ctx, 0x4C,  PSO3_TAdSnAkPassConfirmGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdSnAkPassConfirmGC */
    case 24: session_make(ctx, 0x30,  PSO3_TAdExNetConfirmGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdExNetConfirmGC */
    case 25: session_make(ctx, 0x30,  PSO3_TAdTrialModemChkGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdTrialModemChkGC */
    case 26: session_make(ctx, 0x3C,  PSO3_TAdTrialAgreementGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdTrialAgreementGC */
    case 27: g_w32(ctx, SESSION_OBJECT, guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_Create, g_u32(ctx, LAYER_PARENT), 2)); break;
    case 28: session_make(ctx, 0x44,  PSO3_TAdEnterPPPPassGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdEnterPPPPassGC */
    case 29: session_make(ctx, 0x48,  PSO3_TAdPsoPassSaveGC_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdPsoPassSaveGC */
    case 31: session_make(ctx, 0x38,  PSO3_TAdEp3Exist_Ctor, g_u32(ctx, LAYER_PARENT), 0, 0); break;  /* TAdEp3Exist */
    default: break;   /* 30, 32: nothing */
    }
}

/* PSO3_Scene_SessionExit (original: 0x8014ACEC, 29 ins).
 * Ends the frame the movie way, stops all BGM, marks the mode object for deletion, deletes the layer
 * objects' children, runs the init tables backwards (0x38 entries at 0x80459D90, 0xC0 at 0x80459CD0),
 * destroys the sub-heap, the rel-file list and ends the frame. HOST EFFECTS: ends frames, stops sound. */
void port_Scene_SessionExit(CPUState* ctx) {
    guest_call(ctx, PSO3_Movie_StopAndEndFrame);
    guest_call(ctx, PSO3_Adx_StopAll);
    const u32 obj = g_u32(ctx, SESSION_OBJECT);
    if (obj != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        g_w32(ctx, SESSION_OBJECT, 0);
    }
    guest_call(ctx, PSO3_ObjLayers_DeleteAllChildren, K_scrc_ObjLayerList);
    guest_call(ctx, PSO3_InitTable_RunReverse, SESSION_INITTAB_A, SESSION_INITTAB_A_COUNT);
    guest_call(ctx, PSO3_InitTable_RunReverse, SESSION_INITTAB_B, SESSION_INITTAB_B_COUNT);
    guest_call(ctx, PSO3_SubHeap_Dtor_Thunk);
    guest_call(ctx, PSO3_RelFileList_DeleteAll);
    guest_call(ctx, K_scrc_Frame_End);
}

/* PSO3_Session_CommonEnter (original: 0x8014AD60, 91 ins, frame 0x20).
 * Common scene entry: loads the card screen package, sets the clip floats, clears the copy-clear
 * colour, waits a short spin loop (128 iterations of nothing), resets the pad state and rel-file list,
 * runs the two init tables forward (aborting through PSO3_CallHook5c10 when one reports an abort),
 * then builds the scene: 1 MB sub-heap, area light, camera controller (mode snap with the two
 * 3-word constants at 0x803F236C / 0x803F2378 passed in registers and as light direction / colour),
 * quad sprites, the window controller, clears the mode object and plays the blocking movie -2.
 * HOST EFFECTS: GX state, sound, runs a blocking movie, creates objects. */
void port_Session_CommonEnter(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, PSO3_CardLoadScreen_LoadPackage);
    const f64 clip = sc_pl(ctx, -0x62E8);
    g_w8(ctx, SESSION_NOPAD, 0);
    ctx->fpr[1] = clip; ctx->ps1[1] = clip;
    ctx->fpr[2] = clip;                                         /* fmr f2, f1 */
    guest_call(ctx, CLIP_ASPECT_SETUP);                               /* clip / aspect setup (f1, f2) */
    guest_call(ctx, PSO3_Gx_SetCopyClearRGBA, 0, 0, 0);
    guest_call(ctx, PSO3_PadState_ResetAll);
    guest_call(ctx, PSO3_RelFileList_DeleteAll);
    guest_call(ctx, PSO3_SceneInit_ClearAbort);
    guest_call(ctx, PSO3_Disc_SetResumeCallbackForScene);
    guest_call(ctx, PSO3_InitTable_RunForward, SESSION_INITTAB_B, SESSION_INITTAB_B_COUNT);
    if (guest_call(ctx, PSO3_SceneInit_IsAborted) != 0) {
        session_abort_tail(ctx);
    } else {
        guest_call(ctx, PSO3_InitTable_RunForward, SESSION_INITTAB_A, SESSION_INITTAB_A_COUNT);
        if (guest_call(ctx, PSO3_SceneInit_IsAborted) != 0) {
            session_abort_tail(ctx);
        } else {
            guest_call(ctx, PSO3_Scene_Reset4c0d8AndCall8fec);
            guest_call(ctx, PSO3_SubHeap_Create, 0x100000);
            guest_call(ctx, PSO3_Light_SetAreaLight, SESSION_AREA_LIGHT, 4);
            const u32 cam = guest_call(ctx, K_scrc_Heap_Alloc, CAMCTRL_SIZE);
            if (cam != 0)
                guest_call(ctx, PSO3_TCameraCtrl_Ctor, cam, g_u32(ctx, G_GAME_OBJ_ROOT_B));
            const u32 light_dir_src = SESSION_LIGHT_DIR, light_color_src = SESSION_LIGHT_COLOR;
            const u32 w1_0 = g_u32(ctx, light_dir_src), w1_1 = g_u32(ctx, light_dir_src + 4), w1_2 = g_u32(ctx, light_dir_src + 8);
            const u32 w2_0 = g_u32(ctx, light_color_src), w2_1 = g_u32(ctx, light_color_src + 4), w2_2 = g_u32(ctx, light_color_src + 8);
            g_w32(ctx, sp + STK_LIGHT_DIR, w1_0);
            g_w32(ctx, sp + STK_LIGHT_DIR + 4, w1_1);
            g_w32(ctx, sp + STK_LIGHT_DIR + 8, w1_2);
            g_w32(ctx, sp + STK_LIGHT_COLOR, w2_0);
            g_w32(ctx, sp + STK_LIGHT_COLOR + 4, w2_1);
            g_w32(ctx, sp + STK_LIGHT_COLOR + 8, w2_2);
            /* PSO3_TCameraCtrl_SetModeSnap(9, light_color_src[1], light_color_src[0], light_color_src (address), light_dir_src[2], light_dir_src[1], light_dir_src[0]) */
            guest_call(ctx, PSO3_TCameraCtrl_SetModeSnap, 9, w2_1, w2_0, light_color_src, w1_2, w1_1, w1_0);
            guest_call(ctx, PSO3_Light_SetDirAndColor, sp + STK_LIGHT_DIR, sp + STK_LIGHT_COLOR);    /* PSO3_Light_SetDirAndColor(dir, colour) */
            guest_call(ctx, PSO3_QuadSprites_Init);
            const u32 win = guest_call(ctx, K_scrc_Heap_Alloc, WINCTRL_SIZE);
            if (win != 0)
                guest_call(ctx, PSO3_TWindowCtrlMain_Ctor, win);
            g_w32(ctx, SESSION_OBJECT, 0);
            guest_call(ctx, PSO3_Movie_PlayBlocking, 0xFFFFFFFEu);          /* PSO3_Movie_PlayBlocking(-2) */
            guest_call(ctx, PSO3_Object_ReleaseIfFlag);
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Scene_SessionTick (original: 0x8014AECC, 81 ins, frame 0x20).
 * One frame of the session scene: handles the rebuild request (state 1 deletes the mode object and
 * goes to 2; state 2 clears the state and creates the new mode object), updates the viewport, pad and
 * input, runs the task list (pre-update, update with layer mask, draw, present), mixes the calendar
 * time into the random sequence (PSO3_Rand_Skip on year-low halfword and 7 bytes), serves the file
 * loader, sound and memory-card state machines, and handles disc errors (return to the saved scene)
 * and a finished load (scene request 0). HOST EFFECTS: draws, reads pad, memory card, sound. */
void port_Scene_SessionTick(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    const s32 state = g_s32(ctx, SESSION_STATE);
    if (state == 1) {
        const u32 obj = g_u32(ctx, SESSION_OBJECT);
        if (obj != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
            g_w32(ctx, SESSION_OBJECT, 0);
        }
        g_w32(ctx, SESSION_STATE, 2);
    } else if (state == 2) {
        g_w32(ctx, SESSION_STATE, 0);
        guest_call(ctx, PSO3_Session_CreateModeObject);
    }
    guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);
    guest_call(ctx, PSO3_Pad_Update_800C97E8);
    guest_call(ctx, PSO3_Input_UpdateFrame_800C9790);
    guest_call(ctx, PSO3_ObjList_PreUpdate_Stub_80133498, K_scrc_ObjLayerList);
    guest_call(ctx, PSO3_Task_UpdateWithLayerMask_80133E70, K_scrc_ObjLayerList);
    guest_call(ctx, PSO3_ObjList_Draw_80133834, K_scrc_ObjLayerList);
    guest_call(ctx, PSO3_ObjList_Present_80133440, K_scrc_ObjLayerList);
    guest_call(ctx, PSO3_GetCalendarTime, sp + STK_CAL);                       /* PSO3_GetCalendarTime(&time) */
    guest_call(ctx, PSO3_Rand_Skip, g_u16(ctx, sp + STK_CAL));
    for (u32 off = STK_CAL_FIRST_BYTE; off <= STK_CAL_LAST_BYTE; off++)
        guest_call(ctx, PSO3_Rand_Skip, g_u8(ctx, sp + off));
    guest_call(ctx, PSO3_FileServer_AsyncReadUpdate_8004DBB0);
    guest_call(ctx, PSO3_Sound_FrameUpdate_80130860);
    guest_call(ctx, PSO3_MemCard_OpStateMachine_8011A13C);
    guest_call(ctx, PSO3_Stub_Nop_AV_801BE3E0);
    if (guest_call(ctx, PSO3_MemCard_GetOpState) == 0) {
        const u32 err = guest_call(ctx, PSO3_Disc_PollError_800C96DC);
        if ((s8)err != 0 && g_s8(ctx, SESSION_NOPAD) == 0) {
#if PSO_THIS_BUILD != PSO_BUILD_NTSC
            guest_call(ctx, PSO3_Stub_Nop_EM);                       /* PSO3_Stub_Nop_EM (no such stub call in the NTSC-U body) */
#endif
            guest_call(ctx, PSO3_Scene_ReturnToSaved);
        }
        if (guest_call(ctx, PSO3_Loader_WaitIdleThenIsReady_8004D418) != 0)
            guest_call(ctx, PSO3_Scene_Request_8000EA98, 0);                    /* PSO3_Scene_Request(0) */
    }
    guest_call(ctx, K_scrc_Frame_End);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Scene10_TrialAgreement_Enter (original: 0x8014B0B8, 10 ins).
 * Common session entry, then mode 0x1A, then ends the frame. */
void port_Scene10_TrialAgreement_Enter(CPUState* ctx) {
    guest_call(ctx, PSO3_Session_CommonEnter);
    guest_call(ctx, PSO3_Window_CopyLayoutSlotK);
    guest_call(ctx, K_scrc_Frame_End);
}

/* PSO3_Scene_IsInBattleStage_Thunk (original: 0x8014E094, 35 ins).
 * Arg r3 = player index. In the story / battle game mode (r13-0x440C == 1) while in a battle stage:
 * the participating player object of the index (PSO3_Battle_GetParticipatingPlayerObj2), or 0xFFFF
 * when there is none or when that player's game data has flag 8 (PSO3_GameData_TestFlags10(.., 8)).
 * 0xFFFF in every other case. Returns r3. */
void port_Scene_IsInBattleStage_Thunk(CPUState* ctx) {
    u32 player = ctx->gpr[3];
    if (g_u32(ctx, G_STORY_MODE_WORD_EZ) == 1 && guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0) {
        player = guest_call(ctx, PSO3_Battle_GetParticipatingPlayerObj2, player);
        if (player != 0xFFFFu) {
            if (guest_call(ctx, PSO3_GameData_TestFlags10_ThunkE, player) == 0) {
                ctx->gpr[3] = player;
                return;
            }
        }
    }
    ctx->gpr[3] = 0xFFFFu;
}

/* PSO3_Table_Reset16x18 (original: 0x8014E258, 30 ins, frame 0x20).
 * Arg r3 = value. Resets the 16 countdown records at 0x804AC800 (PSO3_Struct18_Init) and sets the 4
 * rumble timers at 0x804AC980 to stage = arg and both accumulators = the r2-0x629C float. */
void port_Table_Reset16x18(CPUState* ctx) {
    const u32 stage = ctx->gpr[3];
    for (u32 i = 0; i < RUMBLE_FIELD_COUNT; i++)
        guest_call(ctx, K_scrc_Struct18_Init, K_scrc_RumbleFields + i * RUMBLE_FIELD_SIZE);
    const f64 zero = sc_pl(ctx, -0x629C);
    for (u32 i = 0; i < RUMBLE_MOTOR_COUNT; i++) {
        const u32 motor = K_scrc_RumbleMotors + i * RUMBLE_MOTOR_SIZE;
        g_w16(ctx, motor + RUMBLE_MOTOR_STAGE, stage);
        sc_stfs(ctx, motor + RUMBLE_MOTOR_ACC_A, zero);
        sc_stfs(ctx, motor + RUMBLE_MOTOR_ACC_B, zero);
    }
}

/* PSO3_Table_IntegrateAndClamp (original: 0x80157518, 32 ins, leaf).
 * For each of the 4 six-float records of the chat-log table (0x804AC9B0, 0x1C bytes apart): adds the
 * step (r2-0x60E8) to the float at +8 when the float at +0xC is >= the threshold (r2-0x60EC), else
 * subtracts it, then clamps the +8 float to at most r2-0x60E4 and at least r2-0x60F8. */
void port_Table_IntegrateAndClamp(CPUState* ctx) {
    const f64 threshold = sc_pl(ctx, -0x60EC), upper = sc_pl(ctx, -0x60E4);
    const f64 lower = sc_pl(ctx, -0x60F8), step = sc_pl(ctx, -0x60E8);
    for (u32 i = 0; i < CHATLOG_COUNT; i++) {
        const u32 rec = K_scrc_ChatLogLists + i * CHATLOG_SIZE;
        if (sc_lfs(ctx, rec + CHATLOG_TARGET) >= threshold)
            sc_stfs(ctx, rec + CHATLOG_SCROLL, sc_fadds(sc_lfs(ctx, rec + CHATLOG_SCROLL), step));
        else
            sc_stfs(ctx, rec + CHATLOG_SCROLL, sc_fsubs(sc_lfs(ctx, rec + CHATLOG_SCROLL), step));
        if (sc_lfs(ctx, rec + CHATLOG_SCROLL) > upper)
            sc_stfs(ctx, rec + CHATLOG_SCROLL, upper);
        if (sc_lfs(ctx, rec + CHATLOG_SCROLL) < lower)
            sc_stfs(ctx, rec + CHATLOG_SCROLL, lower);
    }
}

/* PSO3_Scene03_LoadLanguage_Exit (original: 0x80193238, 11 ins).
 * Deletes the children of all layer objects and ends the frame. */
void port_Scene03_LoadLanguage_Exit(CPUState* ctx) {
    guest_call(ctx, PSO3_ObjLayers_DeleteAllChildren, K_scrc_ObjLayerList);
    guest_call(ctx, K_scrc_Frame_End);
}

/* PSO3_Scene03_LoadLanguage_Tick (original: 0x80193264, 38 ins).
 * One frame of the language-load scene: pad / input update, task list pre-update / update / draw /
 * present, file server and sound frame; when the byte at r13-0x4E30 is 1 resets the scene global
 * (PSO3_Global_Reset66520); a disc error returns to the saved scene; a finished load requests scene 0;
 * ends the frame. HOST EFFECTS: draws, pad, sound. */
void port_Scene03_LoadLanguage_Tick(CPUState* ctx) {
    guest_call(ctx, PSO3_Pad_Update_800C97E8);
    guest_call(ctx, PSO3_Input_UpdateFrame_800C9790);
    guest_call(ctx, PSO3_ObjList_PreUpdate_Stub_80133498, K_scrc_ObjLayerList);
    guest_call(ctx, PSO3_Task_UpdateWithLayerMask_80133E70, K_scrc_ObjLayerList);
    guest_call(ctx, PSO3_ObjList_Draw_80133834, K_scrc_ObjLayerList);
    guest_call(ctx, PSO3_ObjList_Present_80133440, K_scrc_ObjLayerList);
    guest_call(ctx, PSO3_FileServer_AsyncReadUpdate_8004DBB0);
    guest_call(ctx, PSO3_Sound_FrameUpdate_80130860);
    guest_call(ctx, PSO3_Stub_Nop_AV_801BE3E0);
    if (g_u8(ctx, LANG_RESET_FLAG) == 1)
        guest_call(ctx, PSO3_Global_Reset66520);
    if ((s8)guest_call(ctx, PSO3_Disc_PollError_800C96DC) != 0)
        guest_call(ctx, PSO3_Scene_ReturnToSaved);
    if (guest_call(ctx, PSO3_Loader_WaitIdleThenIsReady_8004D418) != 0)
        guest_call(ctx, PSO3_Scene_Request_8000EA98, 0);                        /* PSO3_Scene_Request(0) */
    guest_call(ctx, K_scrc_Frame_End);
}

/* PSO3_Scene03_LoadLanguage_Enter (original: 0x801932FC, 42 ins).
 * Scene entry: copy-clear colour 0, pad reset, return scene 2; by the byte at r13-0x4E2F: 0 = exit
 * reason 1 and return scene 9; 1 = creates a new character (LangText init, PSO3_NewCharacter, term)
 * and exit reason 5. Clears the byte at r13-0x4E30, creates the 0x24-byte movie object
 * (PSO3_TMovie_Create) and ends the frame. HOST EFFECT: character creation, frame end. */
void port_Scene03_LoadLanguage_Enter(CPUState* ctx) {
    guest_call(ctx, PSO3_Gx_SetCopyClearRGBA, 0, 0, 0);
    guest_call(ctx, PSO3_PadState_ResetAll);
    guest_call(ctx, PSO3_Scene_SetReturnScene, 2);                            /* PSO3_Scene_SetReturnScene(2) */
    const s32 mode = g_s8(ctx, LANG_MODE);
    if (mode == 1) {
        guest_call(ctx, PSO3_SysInit_LangText_Init);
        guest_call(ctx, PSO3_NewCharacter);
        guest_call(ctx, PSO3_SysInit_LangText_Term);
        guest_call(ctx, PSO3_ExitReason_Set, 5);                        /* PSO3_ExitReason_Set(5) */
    } else if (mode == 0) {
        guest_call(ctx, PSO3_ExitReason_Set, 1);
        guest_call(ctx, PSO3_Scene_SetReturnScene, 9);
    }
    g_w8(ctx, LANG_RESET_FLAG, 0);
    const u32 obj = guest_call(ctx, K_scrc_Heap_Alloc, TMOVIE_SIZE);
    if (obj != 0)
        guest_call(ctx, PSO3_TMovie_Create, obj);
    guest_call(ctx, K_scrc_Frame_End);
}

/* PSO3_Scene_IsCardBattle() (original: 0x8022D79C, 11 ins): 1 when the current scene is 0xF. */
void port_Scene_IsCardBattle(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Scene_GetCurrent) == 0xf ? 1 : 0;
}

/* PSO3_Buf13ec_Dtor(this, flags) (original: 0x802E5A04, 21 ins): for a non-null object: SysFree of
 * the buffer at +0xC (when set) and of the object itself when (s16)flags > 0.  Returns `this`. */
void port_Buf13ec_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        const u32 buf = g_u32(ctx, self + BUF13EC_DATA);
        if (buf != 0) guest_call(ctx, K_SysFree, buf);
        if ((s16)flags > 0) guest_call(ctx, K_SysFree, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_Buf13ec_Ctor(this) (original: 0x802E5A58, 18 ins): allocates the 0x13EC-byte buffer (+0xC) and
 * clears +4 / +0 / +8.  Returns `this`. */
void port_Buf13ec_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    g_w32(ctx, self + BUF13EC_DATA, guest_call(ctx, K_OperatorNew, BUF13EC_SIZE));
    g_w32(ctx, self + BUF13EC_F4, 0);
    g_w32(ctx, self + BUF13EC_F0, 0);
    g_w32(ctx, self + BUF13EC_F8, 0);
    ctx->gpr[3] = self;
}

/* PSO3_Render_SetLightAndCull() (original: 0x8000EACC, 51 ins): the standard scene lighting set-up.
 * Clears the copy colour (the colour words come from the float pool), places light object
 * 0x80496420 at the pool position, gives it the colour word C1, loads it, sets channel 0 ambient
 * to C3, channel 2 ambient to C1, channel 4 material to C2, then turns culling off.
 * Host-side effect: GX pipe writes. */
void port_Render_SetLightAndCull(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 LIGHT = G_LIGHT;
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 c3 = g_u32(ctx, LC_POOL_C3);
    const u32 c2 = g_u32(ctx, LC_POOL_C2);
    const u32 c1 = g_u32(ctx, LC_POOL_C1);
    const u32 c0 = g_u32(ctx, LC_POOL_C0);
    g_w32(ctx, sp + STK_LC_C3, c3);
    g_w32(ctx, sp + STK_LC_C2, c2);
    g_w32(ctx, sp + STK_LC_C1, c1);
    g_w32(ctx, sp + STK_LC_CLEAR, c0);
    guest_call(ctx, K_GXSetCopyClear, sp + STK_LC_CLEAR, 0x00FFFFFFu);
    {
        const f64 x = lfs(ctx, LC_POOL_LIGHT_X);
        setf(ctx, 1, x);
        setf(ctx, 2, lfs(ctx, LC_POOL_LIGHT_Y));
        setf(ctx, 3, x);
        guest_call(ctx, K_GXInitLightPos, LIGHT);
    }
    g_w32(ctx, sp + STK_LC_LIGHT_COLOR, g_u32(ctx, sp + STK_LC_C1));
    guest_call(ctx, K_GXInitLightColor, LIGHT, sp + STK_LC_LIGHT_COLOR);
    guest_call(ctx, K_GXLoadLightObjImm, LIGHT, 1);
    g_w32(ctx, sp + STK_LC_CHAN0_AMB, g_u32(ctx, sp + STK_LC_C3));
    guest_call(ctx, K_GXSetChanAmbColor, 0, sp + STK_LC_CHAN0_AMB);
    g_w32(ctx, sp + STK_LC_CHAN2_AMB, g_u32(ctx, sp + STK_LC_C1));
    guest_call(ctx, K_GXSetChanAmbColor, 2, sp + STK_LC_CHAN2_AMB);
    g_w32(ctx, sp + STK_LC_CHAN4_MAT, g_u32(ctx, sp + STK_LC_C2));
    guest_call(ctx, K_GXSetChanMatColor, 4, sp + STK_LC_CHAN4_MAT);
    guest_call(ctx, K_Render_CullOff);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Screen_DrawTransformedBorderQuads(this, scale, quads) (original: 0x80010198, 46 ins): pushes
 * a matrix, translates to the object position (+0x38.. with the Y raised by the pool constant),
 * rotates by the angles of the direction vector at +0x248 (Z, X), then Y by the field at +0x60 and
 * X by -0x4000, scales by (scale[0], scale[2], pool const) when `scale` is non-null, draws the
 * border quads and pops the matrix.  Host-side effect: draws. */
void port_Screen_DrawTransformedBorderQuads(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3], scale = ctx->gpr[4], quads = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Vec3_ToAngles, self + BDR_DIR, sp + STK_BDR_ANGLE_X, sp + STK_BDR_ANGLE_Z);
    {
        const f64 y = fadds(lfs(ctx, BDR_POOL_RAISE), lfs(ctx, self + BDR_POS_Y));
        setf(ctx, 1, lfs(ctx, self + BDR_POS_X));
        setf(ctx, 2, y);
        setf(ctx, 3, lfs(ctx, self + BDR_POS_Z));
        guest_call(ctx, K_Nj_TranslateM, 0);
    }
    guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, sp + STK_BDR_ANGLE_Z));
    guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, sp + STK_BDR_ANGLE_X));
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + BDR_YAW));
    guest_call(ctx, K_Nj_RotateX, 0, ANGLE_MINUS_90);
    if (scale != 0) {
        setf(ctx, 1, lfs(ctx, scale + 0));
        setf(ctx, 2, lfs(ctx, scale + 8));
        setf(ctx, 3, lfs(ctx, BDR_POOL_SCALE_Z));
        guest_call(ctx, K_Nj_Scale, 0);
    }
    guest_call(ctx, K_Screen_DrawBorderQuads, quads);
    guest_call(ctx, K_Nj_PopMatrix);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Screen_DrawRotatedBorderQuads(pos, dir, angleY, scale) (original: 0x8003CF0C, 44 ins): like
 * the transformed variant: angles of the vector `dir` (Z, X) into the frame, PushMatrix,
 * Translate(pos), TranslateM(0, pool -0x7970, -0x796c, -0x7970), RotateZ, RotateX, RotateY(angleY),
 * ScaleV(scale) when non-null, RotateX(-0x4000), DrawBorderQuads(0), PopMatrix.
 * Host-side effect: draws. */
void port_Screen_DrawRotatedBorderQuads(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 pos = ctx->gpr[3], dir = ctx->gpr[4], angy = ctx->gpr[5], scale = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Vec3_ToAngles, dir, sp + STK_BDRR_ANGLE_X, sp + STK_BDRR_ANGLE_Z);
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, pos);
    {
        const f64 x = lfs(ctx, BDRR_POOL_X);
        setf(ctx, 1, x);
        setf(ctx, 2, lfs(ctx, BDRR_POOL_Y));
        setf(ctx, 3, x);
        guest_call(ctx, K_Nj_TranslateM, 0);
    }
    guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, sp + STK_BDRR_ANGLE_Z));
    guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, sp + STK_BDRR_ANGLE_X));
    guest_call(ctx, K_Nj_RotateY, 0, angy);
    if (scale != 0) guest_call(ctx, K_Nj_ScaleV, scale);
    guest_call(ctx, K_Nj_RotateX, 0, ANGLE_MINUS_90);
    guest_call(ctx, K_Screen_DrawBorderQuads, 0);
    guest_call(ctx, K_Nj_PopMatrix);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Table_DispatchByByte1(p) (original: 0x80060A94, 22 ins): for non-null p whose byte at +1 is
 * below 4, calls the function in the 4-entry table at 0x803F... (LISADDI(-0x7fbc,-0x19d8)) with
 * (p, table); returns its r3, or 0 when p is null, the index is out of range or the entry is 0. */
void port_Table_DispatchByByte1(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    u32 result = 0;
    if (p != 0) {
        const u32 idx = g_u8(ctx, p + 1);
        if (idx < 4) {
            const u32 table = LISADDI(-0x7fbc, -0x19d8);
            const u32 fn = g_u32(ctx, table + idx * 4);
            if (fn != 0) {
                ctx->gpr[12] = fn;
                result = guest_call(ctx, fn, p, table);
            }
        }
    }
    ctx->gpr[3] = result;
}

/* PSO3_Screen_DrawBorderQuads(force) (original: 0x80049298): unless forced, only when
 * PSO3_Stub_Return0ViaThunk says so: four sprite quads (Sprite_DrawUVFlip with flags 0x20, 0x24,
 * 0x28, 0x2C: the four corners' UV flips) of the border texture (GAME_BORDER_TEXLIST, rectangle
 * GAME_BORDER_RECT) at the pool's corner positions, with the reset Z state, the default blend, fog
 * off; then fog on and the recorded alpha / Z state back */
void port_Screen_DrawBorderQuads(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x30);
    if (ctx->gpr[3] == 0 && guest_call(ctx, PSO3_Stub_Return0ViaThunk) == 0) { port_frame_leave(ctx, 0x30); return; }
    const u32 a = mem_read32(ctx, BORDER_POOL_A), b = mem_read32(ctx, BORDER_POOL_B), c = mem_read32(ctx, BORDER_POOL_C);
    mem_write32(ctx, f + STK_SPR_V0, a); mem_write32(ctx, f + STK_SPR_V1, b); mem_write32(ctx, f + STK_SPR_V2, b);
    mem_write32(ctx, f + STK_SPR_V3, c); mem_write32(ctx, f + STK_SPR_V4, c);
    mem_write32(ctx, f + STK_SPR_ZERO, 0);
    mem_write32(ctx, f + STK_SPR_TEXLIST, mem_read32(ctx, GAME_BORDER_TEXLIST));
    mem_write32(ctx, f + STK_SPR_RECT, GAME_BORDER_RECT);
    guest_call(ctx, PSO3_Gfx_ResetZState);
    guest_call(ctx, PSO3_Nj_ColorBlendingMode, 0, 8);
    guest_call(ctx, PSO3_Nj_ColorBlendingMode, 1, 6);
    guest_call(ctx, PSO3_Fog_Disable);
    guest_call(ctx, PSO3_Sprite_DrawUVFlip, f + STK_SPR_V0, 0, SPRITE_FLIP_CORNER0);
    mem_write32(ctx, f + STK_SPR_V0, b); mem_write32(ctx, f + STK_SPR_V1, b);
    guest_call(ctx, PSO3_Sprite_DrawUVFlip, f + STK_SPR_V0, 0, SPRITE_FLIP_CORNER1);
    mem_write32(ctx, f + STK_SPR_V0, a); mem_write32(ctx, f + STK_SPR_V1, a);
    guest_call(ctx, PSO3_Sprite_DrawUVFlip, f + STK_SPR_V0, 0, SPRITE_FLIP_CORNER2);
    mem_write32(ctx, f + STK_SPR_V0, b); mem_write32(ctx, f + STK_SPR_V1, a);
    guest_call(ctx, PSO3_Sprite_DrawUVFlip, f + STK_SPR_V0, 0, SPRITE_FLIP_CORNER3);
    guest_call(ctx, PSO3_Fog_Enable);
    guest_call(ctx, PSO3_Gx_ApplyAlphaZState);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Global_Get44a0() (original: 0x8021DA78): GAME_AE_LAYOUT */
void port_Global_Get44a0(CPUState* ctx) { ctx->gpr[3] = rd(ctx, GAME_AE_LAYOUT); }
