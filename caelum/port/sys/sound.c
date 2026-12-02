/* sound.c - sys: 37 port(s), split out of hand_scra.c, hand_scrb.c, hand_scrc.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "pso_build.h"
#include "port.h"
#include <stdio.h>

#include "layout.h"

#define SCRB_STREAM_DONE  SMALL_DATA(-0x5B74)   /* bytes of the file already read */

/* ---- sound / disc globals (small-data area, r13 + offset) ---- */
#define DISC_READ_PENDING        SMALL_DATA(-0x5C14)  /* word: an asynchronous disc read is waiting to start */
#define DISC_READ_SIZE           SMALL_DATA(-0x5C18)  /* size of that read */
#define DISC_READ_DEST           SMALL_DATA(-0x5C1C)  /* destination of that read */
#define DISC_READ_HANDLE_PTR     SMALL_DATA(-0x5C20)  /* pointer to the ADXF handle of that read */
#define DISC_ERROR_SPRITE_MODE   SMALL_DATA(-0x5C24)  /* byte: non-zero = disc errors show the sprite, not the text row */
#define DISC_IGNORE_ERRORS       G_MPCS_ACTIVE_FLAG  /* byte: non-zero = the disc error checks are skipped */
#define DISC_RESET_REQUEST       G_PAD_RECAL_PENDING  /* byte: a system reset was requested */
#define BGM_VOLUME               SMALL_DATA(-0x5138)  /* requested BGM volume (the argument of SetBgmVolumeOffset) */
#define BGM_DUCK                 SMALL_DATA(-0x5134)  /* BGM duck amount added to the volume */
#define BGM_BASE_OFFSET          SMALL_DATA(-0x513C)  /* base volume offset (-0x32 in output mode 1) */
#define BGM_EFFECTIVE_VOL        SMALL_DATA(-0x5130)  /* volume + duck + base */
#define BGM_SCALED_VOL           SMALL_DATA(-0x512C)  /* (int)(effective volume * CP_BGM_VOL_SCALE) */
#define SND_OUTPUT_MODE_BYTE     SMALL_DATA(-0x7920)  /* s8 output mode: 0 mono, 1 stereo, 2 surround */
#define SND_SYSTEM_ON            G_SND_SYSTEM_ON  /* the sound system is running */
#define SND_SE_WALK_SKIP         SMALL_DATA(-0x513F)  /* s8: non-zero = skip the per-frame SE channel walk */
#define BGM_DUCK_REQUEST         SMALL_DATA(-0x5100)  /* non-zero = force the BGM volume down to -0x3E7 */
#define JINGLE_PLAYING           G_JINGLE_PLAYING_8057CE98  /* non-zero = a jingle plays (BGM maintenance skipped) */
#define BGM_FADE_FRAMES          G_BGM_FADE_FRAMES  /* cross-fade frames left */
#define BGM_XFADE_PENDING        G_BGM_XFADE_PENDING  /* a cross-fade is pending */
#define BGM_TRACK_ACTIVE         G_BGM_TRACK_ACTIVE  /* a BGM track is active */
#define BGM_CUR_VOICE            SMALL_DATA(-0x50D0)  /* current BGM voice, 0 or 1 */
#define BGM_FADE_STEP            SMALL_DATA(-0x5090)  /* float: per-frame cross-fade step */
#define BGM_REQ_FADE_LEN         SMALL_DATA(-0x7914)  /* requested cross-fade length in frames */
#define BGM_REQ_FADE_AMOUNT      SMALL_DATA(-0x7910)  /* float: requested cross-fade amount */
#define BGM_PLAYING_VOICE1       SMALL_DATA(-0x790C)  /* s16: voice number + 1 of the track being played */

/* ---- float constants from the constant pool (r2 + offset), values read with tools/port_peek.py ---- */
#define CP_BGM_VOL_SCALE   (-0x6564)   /* f32 0.3342: BGM volume scale */
#define CP_LISTENER_ZERO   (-0x655C)   /* f32 0.0: listener position fallback */
#define CP_BGM_FADE_ZERO   (-0x6544)   /* f32 0.0: fade level of a stopped voice */
#define CP_MOVIE_VOLUME    (-0x653C)   /* f32 0.0: sound-track volume while a movie plays */
#define CP_TIMER_ZERO      (-0x629C)   /* f32 0.0: timer accumulator reset value */
#define CP_TIMER_LIMIT     (-0x6298)   /* f32 256.0: timer accumulator limit */
#define CP_DISC_VIEW_1     (-0x7638)   /* f32 1.1333: disc screen view parameter */
#define CP_DISC_VIEW_2     (-0x764C)   /* f32 1.0: disc screen view parameter */
#define CP_DISC_VIEW_3     (-0x7634)   /* f32 21000.0: disc screen view parameter (far plane) */
#define CP_STRIP_ZERO      (-0x7650)   /* f32 0.0: strip left / top edge */
#define CP_SCREEN_W        (-0x7644)   /* f32 640.0: strip right edge */
#define CP_SCREEN_H        (-0x7640)   /* f32 480.0: strip bottom edge */
#define CP_DISC_DEPTH      (-0x763C)   /* f32 -0.9: depth of the strip */
#define CP_SE_FLAGS_KEEP   (GUEST_R2 - 0x6560u)   /* u32 1: the SE flag bits that survive a key-off */

/* ---- stack slots ---- */
enum {
    STK_FLOAT_BIAS = 0x08,     /* the magic-double words of sc_bias_s */
    STK_FLOAT_CONV = 0x10,     /* the fctiwz result of sc_ctiwz */
    /* Disc_DrawStatusScreen: the colour strip descriptor {xy array, colour array, 0, 4} */
    STK_STRIP_COLORS = 0x08,   /* 4 colour words */
    STK_STRIP_DESC = 0x18,     /* descriptor: +0 xy pointer */
    STK_STRIP_DESC_COLORS = 0x1C,  /* descriptor: colour array pointer */
    STK_STRIP_DESC_ZERO = 0x20,
    STK_STRIP_DESC_COUNT = 0x24,   /* vertex count (4) */
    STK_STRIP_XY = 0x28        /* the 4 x,y float pairs */
};

/* ADXT handle table (K_scrc_AdxTable) */
enum { ADX_VOICE_A = 0, ADX_VOICE_B = 4, ADX_JINGLE = 8 };

/* SE channel table: 0x28 records of 0x28 bytes */
enum { SE_COUNT = 0x28, SE_RECORD_SIZE = 0x28 };

/* TMovie object fields (the TObject header comes first) */
enum {
    MOVIE_REL = 0x1C,        /* the loaded movie.rel module */
    MOVIE_PLAYER = 0x20,     /* the player object (0xD0 bytes) */
    MOVIE_NAME = 0x24,       /* movie name, 0x20 chars */
    MOVIE_OPT44 = 0x44,
    MOVIE_OPT48 = 0x48
};

/* sound controller object (G_SOUND_OBJ) */
enum {
    SNDCTL_STATE = 0x288,        /* -1 = off */
    SNDCTL_FX_STATE = 0x298,     /* 1 = idle */
    SNDCTL_FX_ID = 0x29C,
    SNDCTL_OUTPUT_MODE = 0x2A0,
    SNDCTL_FX_REQ_A = 0x2B0,
    SNDCTL_FX_REQ_B = 0x2B4,
    SNDCTL_TRACK_COUNT = 0x2B8,  /* number of loaded tracks */
    SNDCTL_TRACK_IDS = 0x2BC,    /* + 4 * n: the track ids */
    SNDCTL_TRACK_RECORDS = 0,    /* records at + 0x24 * id ... */
    SNDTRK_RECORD_SIZE = 0x24,
    SNDTRK_BUF_FIRST = 0x310,    /* four heap buffers per track record */
    SNDTRK_BUF_LAST = 0x31C
};

/* TObject: vtable pointer; environment-sound (voice) table entries; the full-screen strip's xy / colour arrays */
enum {
    SE_VOICE_SIZE = 0xA0,
    SE_VOICE_COUNT = 0x20,
    SE_VOICE_FIELD_40 = 0x40,
    STRIP_COLOR_1 = 4,
    STRIP_COLOR_2 = 8,
    STRIP_COLOR_3 = 0xC
};

/* position vectors */
enum { PLAYER_POS = 0x38, CAMERA_POS = 0x178 };

/* rumble timer (Timer_AdvanceTwoStage) */
enum { TIMER_STAGE = 0, TIMER_ACC_A = 4, TIMER_ACC_B = 8 };

/* countdown record (Timer_UpdateCountdownField) */
enum {
    CD_FLAGS = 0, CD_VALUE = 0x10, CD_COUNTER = 0x12,
    CD_F_ACTIVE = 0x01, CD_F_TICK = 0x04, CD_F_DIVIDE = 0x08, CD_F_PENDING = 0x20, CD_F_SECOND = 0x40
};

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

static const u32 K_scrb_strncpy        = SDK_strncpy;

  /* (p) */
static const u32 K_scrb_TObject_Ctor   = PSO3_TObject_Ctor_80134A60;

  /* (handle) */
static const u32 K_scrb_ADXF_ReadNw    = SDK_ADXF_ReadNw;

  /* (handle) */
static const u32 K_scrb_ADXF_GetStat   = SDK_ADXF_GetStat;

  /* (a, name) -> done */
static const u32 K_scrb_Frame_UpdateAndRender = PSO3_Frame_UpdateAndRender;

static const u32 K_scrb_Global_StoreTripleB = PSO3_Global_StoreTripleB;

 /* (a, b, c) -> SMALL_DATA(-0x5C20..-0x5C18) */
static const u32 K_scrb_Globals5C20_Clear = PSO3_Globals5C20_Clear;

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

/* ======================================================================================
 * Section 4: vectors, movie object, battle / game-data helpers, keyboard text, pad state
 * (0x8009F624..0x800C9FE0)
 * ====================================================================================== */

static const u32 K_scrb_SysAlloc           = PSO3_SysAlloc_8002C654;

  /* (size) -> block */
static const u32 K_scrb_UIObject_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74;

 /* (obj) sets bit 0 of the u16 at +4 */
static const u32 K_scrb_Rel_LoadAndLink    = PSO3_Rel_LoadAndLink;

  /* (this, file name) */
static const u32 K_scrb_TMovie_Init        = PSO3_TMovie_Init;

static const u32 K_scrb_Vtbl_TMovie        = VTABLE_TMovie;

static const u32 K_scrb_STR_MovieRel       = G_STR_MOVIE_REL;

  /* (id) -> game data object or 0 */
static const u32 K_scrb_DVDCheckDisk       = SDK_DVDCheckDisk;

static const u32 K_scrb_Pad_RecalibrateOnReconnect = PSO3_Pad_RecalibrateOnReconnect_800C9074;

static const u32 K_scrb_System_ResetWithVideo = PSO3_System_ResetWithVideo;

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

static const u32 K_scrc_strncpy      = SDK_strncpy;

static const u32 K_scrc_AdxTable     = G_ADX_TABLE;

  /* three ADXT handles: +0 voice A, +4 voice B (BGM), +8 jingle */
static const u32 K_scrc_BgmPanTable  = G_BGM_PAN_TABLE;

  /* two floats (BGM fade volumes, one per voice) */
static const u32 K_scrc_BgmNameTable = G_BGM_NAME_TABLE;

  /* two 0x20-byte names of the file each voice plays */
static const u32 K_scrc_SeTable      = G_SE_TABLE;

  /* 0x28 sound-effect channel records of 0x28 bytes */
static const u32 K_scrc_ListenerPos  = G_LISTENER_POS;

  /* the listener position Vec3 */
static const u32 K_scrc_SoundObj     = G_SOUND_OBJ;

/* SE record flag bits (word at +0 of a 0x28-byte record) */
enum {
    SE_F_PLAYING_BIT = 0x00000200,    /* cleared at the start of each update */
    SE_F_KEYED       = 0x00000400,    /* the channel has been started */
    SE_F_RETRIGGER   = 0x00001000,    /* kick it again while the countdown runs */
    SE_COUNTDOWN     = 0x18,          /* s16 frames left */
    SE_HANDLE        = 0x08           /* the voice handle / pointer */
};

   /* (list head) */
static const u32 K_scrc_Heap_Alloc    = PSO3_Heap_Alloc_80134514;

   /* (size) -> block or 0 */
static const u32 K_scrc_SysHeap_Free  = PSO3_SysHeap_Free_8038CFEC;

/* TObject field offsets (the common object header) */
enum {
    TOBJ_FLAGS  = 0x04,   /* u16: 0x20 = being destroyed */
    TOBJ_PREV   = 0x08,   /* previous sibling; the first child's PREV is the LAST child (circular back link) */
    TOBJ_NEXT   = 0x0C,   /* next sibling, 0 at the end */
    TOBJ_PARENT = 0x10,
    TOBJ_CHILD  = 0x14,   /* first child */
    TOBJ_VTABLE = 0x18
};

/* (channel, command) */
static const u32 K_scrc_Struct18_Init = PSO3_Struct18_Init;

/* =====================================================================================
 *  Window controller (TWindowCtrl): HUD windows, trade request windows, chat log layout
 * ===================================================================================== */

static const u32 K_scrc_TObject_Ctor     = PSO3_TObject_Ctor_80134A60;

   /* (name, texlist, size) */
static const u32 K_scrc_Lang_ResolveFromSave   = PSO3_Lang_ResolveFromSave;

/* ---- float helpers ---- */
static f64 sc_lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void sc_stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void sc_setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

static void sc_copyf(CPUState* c, u32 dst, u32 src) { sc_stfs(c, dst, sc_lfs(c, src)); }

/* the disc screens' text: DrawStringDefaultScale(string = word at `entry`, x = float +4, y = float +8,
 * colour 0x8FFFFFFF) */
static void sc_disc_draw_string(CPUState* ctx, u32 entry) {
    sc_setf(ctx, 1, sc_lfs(ctx, entry + 4));
    sc_setf(ctx, 2, sc_lfs(ctx, entry + 8));
    guest_call(ctx, PSO3_Font_DrawStringDefaultScale, g_u32(ctx, entry), 0x8FFFFFFFu);
}

/* the viewport / camera set-up that precedes each disc message */
static void sc_disc_set_view(CPUState* ctx) {
    guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);                                       /* Nj_ApplyViewport */
    sc_setf(ctx, 1, sc_lfs(ctx, CONST_POOL(CP_DISC_VIEW_1)));
    sc_setf(ctx, 2, sc_lfs(ctx, CONST_POOL(CP_DISC_VIEW_2)));
    sc_setf(ctx, 3, sc_lfs(ctx, CONST_POOL(CP_DISC_VIEW_3)));
    guest_call(ctx, 0x80384BB4u, 0x3555);
}

/* the controller / disc error check run after a message: a reconnect or a disc error resets
 * the system; returns true when the hard reset was called */
static bool sc_disc_poll_hard_reset(CPUState* ctx) {
    if (guest_call(ctx, PSO3_Pad_RecalibrateOnReconnect_800C9074) != 0 || (s8)guest_call(ctx, PSO3_Disc_PollError_800C96DC) != 0) {
        guest_call(ctx, PSO3_System_HardReset_800FB6CC);                                   /* System_HardReset */
        return true;
    }
    return false;
}

static f64 sc_pl(CPUState* c, s32 off) { return (f64)g_f32(c, GUEST_R2 + (u32)off); }

      /* a single result / argument */
static f64 sc_fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static f64 sc_fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

static f64 sc_fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }

static f64 sc_fdivs(f64 a, f64 b) { return (f64)(f32)(a / b); }

/* a signed int through the magic double: words (0x43300000, v ^ 0x80000000) go to `at`; the result is the
 * int as a single (fsubs against 2^52 + 2^31) */
static f64 sc_bias_s(CPUState* c, u32 at, u32 v) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v ^ 0x80000000u);
    return (f64)(f32)(f64)(s32)v;
}

/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word */
static u32 sc_ctiwz(CPUState* c, f64 v, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("scrc: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* the sound-track controller: +0x288 state (-1 = off), +0x298 / +0x29C / +0x2B0 / +0x2B4 the FX
 * request, +0x2B8 number of loaded tracks, +0x2BC + 4 * n the track ids, +0x310 + 0x24 * id four
 * heap buffers per track (+0x310 .. +0x31C) */

/* free the four buffers of one loaded track record (order 0x31C, 0x318, 0x314, 0x310) */
static void soundtrack_free_track(CPUState* ctx, u32 track) {
    for (u32 off = SNDTRK_BUF_LAST; off >= SNDTRK_BUF_FIRST; off -= 4) {
        const u32 p = g_u32(ctx, track + off);
        if (p != 0) {
            guest_call(ctx, K_scrc_SysHeap_Free, p);
            g_w32(ctx, track + off, 0);
        }
    }
}

/* 0x8000E8D8 PSO3_Video_IsModeFlag (11 instructions): returns (video-mode query != 1). */
void port_Video_IsModeFlag(CPUState* ctx) {
#if PSO_THIS_BUILD == PSO_BUILD_NTSC
    ctx->gpr[3] = 0;                    /* the NTSC-U body is just `li r3, 0` (no EU RGB60 query) */
#else
    const u32 v = guest_call(ctx, 0x8031D0DCu);
    ctx->gpr[3] = (v != 1u) ? 1u : 0u;
#endif
}

/* 0x8004BFD4 PSO3_Disc_SetResumeCallbackForScene (44 instructions): pick the callback the disc
 * error screen runs when the disc is put back, by scene id (Scene_GetCurrent): the scene indexes
 * a 26-entry jump table at 0x8043BB9C; the cases are
 *   0x8004C004 (scene 15)       Global_Set5c10(GetGlobal54A8() ? 0x800C7384 : 0x800C73FC)
 *   0x8004C030 (scene 14)       Global_Set5c10(GetGlobal54A8() ? 0x800C6528 : 0x800C64F8)
 *   0x8004C05C (1, 2, 10, 22, 23, 25)  Global_Set5c10(0x8004C084)
 *   anything else (and scene > 25)     Global_Set5c10(0). */
void port_Disc_SetResumeCallbackForScene(CPUState* ctx) {
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8);                     /* Scene_GetCurrent */
    u32 target = 0x8004C06Cu;
    if (scene <= 0x19u) target = g_u32(ctx, G_SWITCHDATA_D + scene * 4u);
    if (target == 0x8004C004u) {
        if (guest_call(ctx, PSO3_GetGlobal54A8_8001FAA0) != 0) guest_call(ctx, PSO3_Global_Set5c10, PSO3_FieldScene_HandleDiscErrorExit);   /* GetGlobal54A8 */
        else guest_call(ctx, PSO3_Global_Set5c10, PSO3_LobbyScene_HandleDiscErrorExit);
    } else if (target == 0x8004C030u) {
        if (guest_call(ctx, PSO3_GetGlobal54A8_8001FAA0) != 0) guest_call(ctx, PSO3_Global_Set5c10, PSO3_Scene_ResetBattleState);
        else guest_call(ctx, PSO3_Global_Set5c10, PSO3_BattleScene_HandleDiscErrorExit_800C64F8);
    } else if (target == 0x8004C05Cu) {
        guest_call(ctx, PSO3_Global_Set5c10, PSO3_Scene_ReturnToSaved_Thunk);
    } else {
        guest_call(ctx, PSO3_Global_Set5c10, 0);
    }
}

/* 0x8004C0E0 PSO3_ADXF_ReadNw_Thunk3 (22 instructions): when the "read pending" word (r13-0x5C14) is
 * set: clear it and, with a size (r13-0x5C18) and a destination (r13-0x5C1C), start an asynchronous
 * ADXF_ReadNw(handle at **(r13-0x5C20), dest, size); then run ADXF_ReadNw_Thunk2. */
void port_ADXF_ReadNw_Thunk3(CPUState* ctx) {
    if (g_s32(ctx, DISC_READ_PENDING) == 0) return;
    const u32 size = g_u32(ctx, DISC_READ_SIZE);
    g_w32(ctx, DISC_READ_PENDING, 0);
    if (size != 0) {
        const u32 dest = g_u32(ctx, DISC_READ_DEST);
        if ((s32)dest != 0) {
            const u32 handle = g_u32(ctx, g_u32(ctx, DISC_READ_HANDLE_PTR));
            guest_call(ctx, SDK_ADXF_ReadNw, handle, dest, size);
        }
    }
    guest_call(ctx, PSO3_ADXF_ReadNw_Thunk2);                                       /* ADXF_ReadNw_Thunk2 */
}

/* 0x8004C470 PSO3_Disc_DrawStatusScreen (292 instructions): run once per frame while a disc error or a
 * load wait is shown. Copies the five message rows (string, x, y) of the current language
 * (index r13-0x5A04, tables 0x8043919C / 0x804391B0) to 0x804978E8 / 0x80497924, sets the
 * blend modes, builds the 4-vertex colour strip descriptor in the frame and draws it
 * (DrawColoredStrip2D), reads the DVD drive status and then, by status (-1 no disc, 1 ?, 4/5/6 cover
 * open / no disc / wrong disc, 11 retry), draws the matching message or error sprite and polls
 * the pad (a reconnect or disc error hard-resets the system). Returns 1 when the screen is still
 * wanted (the caller keeps looping), 0 for the statuses 4, 5, 6, -1 and 11. */
void port_Disc_DrawStatusScreen(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x50);
#if PSO_THIS_BUILD == PSO_BUILD_NTSC
    /* NTSC-U: no language tables to copy; the message rows are read straight from the data table at 0x80436C54 (the special one,
     * shown while scene 0xF is current, at 0x80436C90) */
    static const u32 ROWS = 0x80436C54u, ROW_F = 0x80436C90u;
#else
    static const u32 ROWS = 0x804978E8u, ROW_F = G_DISC_STATUS_ROW_F;
    const u32 lang4 = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) << 2;
    const u32 rows = g_u32(ctx, G_PTR_PTR_DAT + lang4);
    for (u32 i = 0; i < 5; i++) {
        g_w32(ctx, 0x804978E8u + 12 * i, g_u32(ctx, rows + 12 * i));
        sc_copyf(ctx, 0x804978E8u + 12 * i + 4, rows + 12 * i + 4);
        sc_copyf(ctx, 0x804978E8u + 12 * i + 8, rows + 12 * i + 8);
    }
    const u32 row = g_u32(ctx, G_PTR_PTR_DAT_91B0 + lang4);
    g_w32(ctx, G_DISC_STATUS_ROW_F, g_u32(ctx, row));
    sc_copyf(ctx, G_DISC_STATUS_ROW_F + 4, row + 4);
    sc_copyf(ctx, G_DISC_STATUS_ROW_F + 8, row + 8);
#endif
    /* blend modes for the full-screen strip */
    guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 0, 8);                                 /* Nj_ColorBlendingMode */
    guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 1, 6);
    /* the strip descriptor: {float xy array, colour array, 0, 4}: a white quad (0,0)-(640,480), drawn below as the backdrop */
    const f64 f2 = sc_lfs(ctx, CONST_POOL(CP_STRIP_ZERO)), f1 = sc_lfs(ctx, CONST_POOL(CP_SCREEN_W)), f0 = sc_lfs(ctx, CONST_POOL(CP_SCREEN_H));
    g_w32(ctx, sp + STK_STRIP_DESC, sp + STK_STRIP_XY);
    g_w32(ctx, sp + STK_STRIP_DESC_COLORS, sp + STK_STRIP_COLORS);
    g_w32(ctx, sp + STK_STRIP_DESC_ZERO, 0);
    g_w32(ctx, sp + STK_STRIP_DESC_COUNT, 4);
    sc_stfs(ctx, sp + STK_STRIP_XY, f2);
    sc_stfs(ctx, sp + STK_STRIP_XY + 4, f2);
    g_w32(ctx, g_u32(ctx, sp + STK_STRIP_DESC_COLORS) + 0, 0xFFFFFFFFu);
    sc_stfs(ctx, g_u32(ctx, sp + STK_STRIP_DESC) + 8, f1);
    sc_stfs(ctx, g_u32(ctx, sp + STK_STRIP_DESC) + 0xC, f2);
    g_w32(ctx, g_u32(ctx, sp + STK_STRIP_DESC_COLORS) + STRIP_COLOR_1, 0xFFFFFFFFu);
    sc_stfs(ctx, g_u32(ctx, sp + STK_STRIP_DESC) + 0x10, f1);
    sc_stfs(ctx, g_u32(ctx, sp + STK_STRIP_DESC) + 0x14, f0);
    g_w32(ctx, g_u32(ctx, sp + STK_STRIP_DESC_COLORS) + STRIP_COLOR_2, 0xFFFFFFFFu);
    sc_stfs(ctx, g_u32(ctx, sp + STK_STRIP_DESC) + 0x18, f2);
    sc_stfs(ctx, g_u32(ctx, sp + STK_STRIP_DESC) + 0x1C, f0);
    g_w32(ctx, g_u32(ctx, sp + STK_STRIP_DESC_COLORS) + STRIP_COLOR_3, 0xFFFFFFFFu);
    /* draw the backdrop strip, then read the drive status */
    guest_call(ctx, PSO3_Gfx_ResetZState_8009EFB0);                                       /* Gfx_ResetZState */
    sc_setf(ctx, 1, sc_lfs(ctx, CONST_POOL(CP_DISC_DEPTH)));
    guest_call(ctx, PSO3_Gfx_DrawColoredStrip2D_800FC024, sp + STK_STRIP_DESC, 4, 0x12);                   /* Gfx_DrawColoredStrip2D */
    const s32 status = (s32)guest_call(ctx, SDK_DVDGetDriveStatus);
    guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8);                                       /* Gx_ResetFullScreenView */
    /* error checks are switched off: nothing more to show, keep looping */
    if ((s8)g_u8(ctx, DISC_IGNORE_ERRORS) != 0) {
        ctx->gpr[3] = 1;
        port_frame_leave(ctx, 0x50);
        return;
    }
    if (guest_call(ctx, SDK_DVDCheckDisk) == 0) {
        if (guest_call(ctx, PSO3_Pad_RecalibrateOnReconnect_800C9074) != 0 || (s8)guest_call(ctx, PSO3_Disc_PollError_800C96DC) != 0)
            guest_call(ctx, PSO3_System_ResetWithVideo);                               /* System_ResetWithVideo */
    }
    /* draw the message (or error sprite) that matches the drive status and poll the pad */
    if ((u32)(status + 1) <= 12u) {
        switch (status) {
        case -1:
            sc_disc_set_view(ctx);
            if (g_u8(ctx, DISC_ERROR_SPRITE_MODE) != 0) guest_call(ctx, PSO3_Disc_DrawErrorSprite, 0);   /* Disc_DrawErrorSprite */
            else sc_disc_draw_string(ctx, ROWS + 0x00);
            break;
        case 1:
            guest_call(ctx, PSO3_Pad_Update_800C97E8);                               /* Pad_Update */
            if (g_s32(ctx, DISC_READ_PENDING) != 0) sc_disc_poll_hard_reset(ctx);
            break;
        case 4:
            sc_disc_set_view(ctx);
            guest_call(ctx, PSO3_Pad_Update_800C97E8);
            if (g_u8(ctx, DISC_ERROR_SPRITE_MODE) != 0) guest_call(ctx, PSO3_Disc_DrawErrorSprite, 1);
            else sc_disc_draw_string(ctx, ROWS + 0x0C);
            sc_disc_poll_hard_reset(ctx);
            break;
        case 5:
            sc_disc_set_view(ctx);
            guest_call(ctx, PSO3_Pad_Update_800C97E8);
            if (g_u8(ctx, DISC_ERROR_SPRITE_MODE) != 0) {
                guest_call(ctx, PSO3_Disc_DrawErrorSprite, 2);
            } else if (guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 0xF) {           /* Scene_GetCurrent */
                sc_disc_draw_string(ctx, ROW_F);
            } else {
                sc_disc_draw_string(ctx, ROWS + 0x18);
            }
            sc_disc_poll_hard_reset(ctx);
            break;
        case 6:
            sc_disc_set_view(ctx);
            guest_call(ctx, PSO3_Pad_Update_800C97E8);
            if (g_u8(ctx, DISC_ERROR_SPRITE_MODE) != 0) guest_call(ctx, PSO3_Disc_DrawErrorSprite, 3);
            else sc_disc_draw_string(ctx, ROWS + 0x24);
            if (!sc_disc_poll_hard_reset(ctx)) guest_call(ctx, PSO3_Global_Set5c14One);   /* Global_Set5c14One */
            break;
        case 11:
            sc_disc_set_view(ctx);
            if (g_u8(ctx, DISC_ERROR_SPRITE_MODE) != 0) guest_call(ctx, PSO3_Disc_DrawErrorSprite, 4);
            else sc_disc_draw_string(ctx, ROWS + 0x30);
            if (!sc_disc_poll_hard_reset(ctx)) guest_call(ctx, PSO3_Global_Set5c14One);
            break;
        default:
            break;
        }
    }
    guest_call(ctx, PSO3_Gx_ApplyAlphaZState_8009F09C);                                       /* Gx_ApplyAlphaZState */
    guest_call(ctx, PSO3_Gx_ApplyScreenShift_8001E674);                                       /* Gx_ApplyScreenShift */
    /* 0 = stop the screen (cover open, no disc, wrong disc, retry); else keep it and start a pending read */
    if ((u32)(status - 4) <= 2u || status == -1 || status == 0xB) {
        ctx->gpr[3] = 0;
    } else {
        if (status == 0) guest_call(ctx, PSO3_ADXF_ReadNw_Thunk3);                  /* ADXF_ReadNw_Thunk3 */
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x50);
}

/* PSO3_ADXF_ReadSectorsBlocking (original: 0x800593C8, 29 instructions, frame 0x20).
 * Starts a read of `count` sectors from the stream's handle into dest, records it in the
 * DISC_READ_HANDLE_PTR triple, renders frames until the read finishes, then adds count*2048 to the bytes
 * counter SMALL_DATA(-0x5B74).
 * Args: r3 = stream record, r4 = sector count, r5 = dest.
 * Host effect: renders frames; does not terminate if the read never completes. */
void port_ADXF_ReadSectorsBlocking(CPUState* ctx) {
    const u32 st = ctx->gpr[3], count = ctx->gpr[4], dest = ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_scrb_ADXF_ReadNw, g_u32(ctx, st + TGS_HANDLE), count, dest);
    guest_call(ctx, K_scrb_Global_StoreTripleB, st + TGS_HANDLE, count, dest);
    while (guest_call(ctx, K_scrb_ADXF_GetStat, g_u32(ctx, st + TGS_HANDLE)) != 3)
        guest_call(ctx, K_scrb_Frame_UpdateAndRender);
    guest_call(ctx, K_scrb_Globals5C20_Clear);
    g_w32(ctx, SCRB_STREAM_DONE, g_u32(ctx, SCRB_STREAM_DONE) + (count << 11));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TMovie_Ctor (original: 0x800A1E44, 63 instructions).
 * Movie player object: TObject ctor (parent r4), vtable, +0x44 / +0x48 from r6 / r7, the movie name
 * (r5, 0x20 chars at +0x24), loads the rel module (+0x1C); when it has a stream and a field 0 it
 * allocates the player (0xD0 bytes, +0x20), else marks the object for deletion.
 * Args: r3 = this, r4 = parent, r5 = name, r6, r7, r8 = player options. Result r3 = this. */
void port_TMovie_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 name = ctx->gpr[5], opt44 = ctx->gpr[6], opt48 = ctx->gpr[7], opt_init = ctx->gpr[8];
    /* base object, vtable and the fields that start empty */
    guest_call(ctx, K_scrb_TObject_Ctor, self, ctx->gpr[4]);
    g_w32(ctx, self + TOBJ_VTABLE, K_scrb_Vtbl_TMovie);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TMOVIE));
    g_w32(ctx, self + MOVIE_OPT44, opt44);
    g_w32(ctx, self + MOVIE_REL, 0);
    g_w32(ctx, self + MOVIE_OPT48, opt48);
    g_w32(ctx, self + MOVIE_PLAYER, 0);
    guest_call(ctx, K_scrb_strncpy, self + MOVIE_NAME, name, 0x20);
    /* load the movie.rel module */
    u32 rel = guest_call(ctx, K_scrb_SysAlloc, 8);
    /* the host's movie.rel hook (runtime/host.c) plays the movie of this object: with the original it finds the
     * object in r31, here it is named in g_movie_ctor_obj */
    extern u32 g_movie_ctor_obj;
    g_movie_ctor_obj = self;
    if (rel != 0) rel = guest_call(ctx, K_scrb_Rel_LoadAndLink, rel, K_scrb_STR_MovieRel);
    g_movie_ctor_obj = 0;
    g_w32(ctx, self + MOVIE_REL, rel);
    const u32 stream = guest_call(ctx, PSO3_TMovie_GetStream, g_u32(ctx, self + MOVIE_REL));
    if (stream == 0 || guest_call(ctx, PSO3_TMovie_GetField0, g_u32(ctx, self + MOVIE_REL)) == 0) {
        guest_call(ctx, K_scrb_UIObject_MarkForDelete, self);
        ctx->gpr[3] = self;
        return;
    }
    /* the module has a stream: create the player object */
    u32 player = guest_call(ctx, K_scrb_SysAlloc, 0xD0);
    if (player != 0) {
        const u32 o48 = g_u32(ctx, self + MOVIE_OPT48);
        player = guest_call(ctx, K_scrb_TMovie_Init, player, name, o48, o48 == 0, opt_init);
    }
    g_w32(ctx, self + MOVIE_PLAYER, player);
    ctx->gpr[3] = self;
}

/* PSO3_Disc_PollError (original: 0x800C96DC, 27 instructions).
 * Polls the disc: with the "ignore" byte DISC_IGNORE_ERRORS set returns 0. Otherwise, when
 * DVDCheckDisk() fails and a reset was requested (button reconnect or flag DISC_RESET_REQUEST), resets
 * the system through the video reset path. Result r3 = the flag byte DISC_RESET_REQUEST while the
 * word SMALL_DATA(-0x5ECC) is zero, else 0.
 * Host effect: may reset the system. */
void port_Disc_PollError(CPUState* ctx) {
    if (g_s8(ctx, DISC_IGNORE_ERRORS) != 0) { ctx->gpr[3] = 0; return; }
    if (guest_call(ctx, K_scrb_DVDCheckDisk) == 0) {
        const u32 recal = guest_call(ctx, K_scrb_Pad_RecalibrateOnReconnect);
        if (recal != 0 || g_s8(ctx, DISC_RESET_REQUEST) != 0) guest_call(ctx, K_scrb_System_ResetWithVideo);
    }
    const u32 flag = g_u8(ctx, DISC_RESET_REQUEST);
    ctx->gpr[3] = g_u32(ctx, G_QVM_G_WRITING) == 0 ? flag : 0;
}

/* PSO3_Sound_ClearDuck (original: 0x8012FF74, 11 ins).
 * Clears the BGM duck amount (r13-0x5134) and re-applies the BGM volume (r13-0x5138). */
void port_Sound_ClearDuck(CPUState* ctx) {
    const u32 vol = g_u32(ctx, BGM_VOLUME);
    g_w32(ctx, BGM_DUCK, 0);
    guest_call(ctx, PSO3_Sound_SetBgmVolumeOffset, vol);
}

/* PSO3_Sound_ResetVolumes (original: 0x8012FFA0, 20 ins).
 * Zeroes the base offsets (r13-0x513C, -0x5114); in output mode 1 the base offset becomes -0x32;
 * zeroes -0x5128, then clears the duck and re-applies the scroll-list position. */
void port_Sound_ResetVolumes(CPUState* ctx) {
    g_w32(ctx, BGM_BASE_OFFSET, 0);
    g_w32(ctx, G_VOL_OFFSET3, 0);
    if (guest_call(ctx, PSO3_Sound_ResolveOutputMode) == 1)
        g_w32(ctx, BGM_BASE_OFFSET, g_u32(ctx, BGM_BASE_OFFSET) - 0x32u);
    g_w32(ctx, G_VOL_OFFSET2, 0);
    guest_call(ctx, PSO3_Sound_ClearDuck);
    guest_call(ctx, PSO3_ScrollList_SetPosition_Thunk);
}

/* PSO3_Sound_SetBgmVolumeOffset (original: 0x8013008C, 29 ins, frame 0x20).
 * Stores the BGM volume r3 at r13-0x5138; the effective value = r3 + duck (r13-0x5134) + base
 * (r13-0x513C) goes to r13-0x5130, its scaled copy (int)(value * k), k = the float at r2-0x6564, to
 * r13-0x512C, and the effective value is pushed to the ADX output volume (PSO3_Adx_SetOutVol_Thunk). */
void port_Sound_SetBgmVolumeOffset(CPUState* ctx) {
    const u32 vol = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const f64 k = sc_pl(ctx, CP_BGM_VOL_SCALE);
    const u32 duck = g_u32(ctx, BGM_DUCK);
    const u32 base = g_u32(ctx, BGM_BASE_OFFSET);
    const u32 eff = base + (vol + duck);
    g_w32(ctx, BGM_VOLUME, vol);
    const f64 asf = sc_bias_s(ctx, sp + STK_FLOAT_BIAS, eff);
    g_w32(ctx, BGM_EFFECTIVE_VOL, eff);
    const f64 scaled = sc_fmuls(k, asf);
    g_w32(ctx, BGM_SCALED_VOL, sc_ctiwz(ctx, scaled, sp + STK_FLOAT_CONV));
    guest_call(ctx, PSO3_Adx_SetOutVol_Thunk, eff);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Sound_ResolveOutputMode_Thunk (original: 0x801301B4, 8 ins). Returns PSO3_Sound_ResolveOutputMode(). */
void port_Sound_ResolveOutputMode_Thunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_Sound_ResolveOutputMode);
}

/* The sound output mode byte (s8): 0 = mono/stereo-less, 1 = normal, 2 = surround (the system
 * setting says so). Stored at r13-0x7920. */

/* PSO3_Sound_ResolveOutputMode (original: 0x801301D4, 32 ins).
 * Asks the OS audio mode (0x8031CF4C): 0 selects mode 0 (byte 1 stored at r13-0x7920 first); non-zero
 * selects mode 1, byte 0, and mode 2 / byte 2 when the system-state object (r13-0x5404, via
 * PSO3_SysState_Get5404) has a non-zero halfword at +0xE. Each time PSO3_Sound_SetOutputMode is
 * called. Returns r3 = the byte (sign-extended). */
extern void host_sound_init_sram(CPUState* ctx);         /* runtime/host_audio.c */
void port_Sound_ResolveOutputMode(CPUState* ctx) {
    const u32 mode_byte = SND_OUTPUT_MODE_BYTE;
    /* SRAM sound-flag default/ini restore: see host_sound_init_sram (host_audio.c). */
    host_sound_init_sram(ctx);                              /* no-op after the first call (host.c also hooks OSGetSoundMode) */
    if (guest_call(ctx, 0x8031CF4Cu) == 0) {
        g_w8(ctx, mode_byte, 1);
        guest_call(ctx, PSO3_Sound_SetOutputMode, 0);
    } else {
        guest_call(ctx, PSO3_Sound_SetOutputMode, 1);
        g_w8(ctx, mode_byte, 0);
        const u32 state = guest_call(ctx, PSO3_SysState_Get5404);
        if (state != 0 && g_s16(ctx, state + 0xE) != 0) {
            g_w8(ctx, mode_byte, 2);
            guest_call(ctx, PSO3_Sound_SetOutputMode, 2);
        }
    }
    ctx->gpr[3] = (u32)g_s8(ctx, mode_byte);
}

/* PSO3_Sound_FXKeyOff_Thunk6 (original: 0x801302F8, 27 ins).
 * With the sound system on (r13-0x5108), key-off the effect channels (0x80131AE0), then for each of
 * the 0x28 SE records (0x28 bytes each at 0x804A8968): flags &= mask (the word at r2-0x6560, = 1),
 * halfword +0x18 = 0, word +8 = 0. Leaves r3 = 0x640. */
void port_Sound_FXKeyOff_Thunk6(CPUState* ctx) {
    if (g_u32(ctx, SND_SYSTEM_ON) != 0)
        guest_call(ctx, PSO3_Sound_FXKeyOff_Thunk4);
    const u32 mask = g_u32(ctx, CP_SE_FLAGS_KEEP);
    for (u32 i = 0; i < SE_COUNT; i++) {
        const u32 rec = K_scrc_SeTable + i * SE_RECORD_SIZE;
        g_w32(ctx, rec, g_u32(ctx, rec) & mask);
        g_w16(ctx, rec + SE_COUNTDOWN, 0);
        g_w32(ctx, rec + SE_HANDLE, 0);
    }
    ctx->gpr[3] = 0x28u * 0x28u;
}

/* PSO3_Adx_Stop_Thunk2 (original: 0x801307A0, 9 ins). Key-off the SE records, stop the jingle voice. */
void port_Adx_Stop_Thunk2(CPUState* ctx) {
    guest_call(ctx, PSO3_Sound_FXKeyOff_Thunk6);
    guest_call(ctx, PSO3_Adx_Stop_Thunk);
}

/* PSO3_Sound_FrameUpdate (original: 0x80130860, 108 ins, frame 0x20).
 * Per-frame sound update (runs only while the sound system is on, r13-0x5108): refreshes the listener
 * position (player-slot object +0x38, else the camera object r13-0x5DB8 +0x178, else zero), and unless
 * r13-0x513F (s8) is set walks the 0x28 SE channel records: for each one whose EnvSound field is -1 or
 * 1 it counts down the retrigger, kicks or resets the channel; for the others it ages the record.
 * Finally runs PSO3_BGM_Update (also when the SE walk is skipped). */
void port_Sound_FrameUpdate(CPUState* ctx) {
    port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, SND_SYSTEM_ON) != 0) {
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));   /* TObjPlayer_GetBySlot */
        if (player != 0) {
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, K_scrc_ListenerPos, player + PLAYER_POS);       /* Vec3_Copy(dst, src) */
        } else {
            const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
            if (cam != 0) {
                guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, K_scrc_ListenerPos, cam + CAMERA_POS);
            } else {
                const f64 zero = sc_pl(ctx, CP_LISTENER_ZERO);
                sc_stfs(ctx, K_scrc_ListenerPos + 8, zero);
                sc_stfs(ctx, K_scrc_ListenerPos + 4, zero);
                sc_stfs(ctx, K_scrc_ListenerPos + 0, zero);
            }
        }
        /* walk the SE channels: count down retriggers, reset finished channels */
        if (g_s8(ctx, SND_SE_WALK_SKIP) == 0) {
            for (u32 i = 0; i < SE_COUNT; i++) {
                const u32 rec = K_scrc_SeTable + i * SE_RECORD_SIZE;
                const u32 field = guest_call(ctx, PSO3_EnvSound_GetField, i);   /* PSO3_EnvSound_GetField(i) */
                if (field == 0xFFFFFFFFu || field == 1) {
                    g_w32(ctx, rec, g_u32(ctx, rec) & ~(u32)SE_F_PLAYING_BIT);
                    const s32 left = g_s16(ctx, rec + SE_COUNTDOWN);
                    if (left > 0) {
                        g_w16(ctx, rec + SE_COUNTDOWN, (u32)(left - 1));
                        if ((g_u32(ctx, rec) & SE_F_RETRIGGER) != 0 && g_u32(ctx, rec + SE_HANDLE) != 0) {
                            if (guest_call(ctx, PSO3_SE_ChannelKick, i, 1) == 0) {    /* PSO3_SE_ChannelKick(i, 1) */
                                g_w16(ctx, rec + SE_COUNTDOWN, 0);
                                guest_call(ctx, PSO3_SE_ResetSlot, i);              /* PSO3_SE_ResetSlot(i) */
                                g_w32(ctx, rec, g_u32(ctx, rec) & ~(u32)SE_F_KEYED);
                            }
                        }
                    } else {
                        guest_call(ctx, PSO3_SE_ResetSlot, i);
                        g_w32(ctx, rec, g_u32(ctx, rec) & ~(u32)SE_F_KEYED);
                    }
                } else {
                    const u32 flags = g_u32(ctx, rec);
                    if ((flags & SE_F_PLAYING_BIT) == 0) {
                        g_w32(ctx, rec, flags & ~(u32)SE_F_KEYED);
                    } else {
                        g_w16(ctx, rec + SE_COUNTDOWN, (u32)(g_s16(ctx, rec + SE_COUNTDOWN) - 1));
                        if (g_s16(ctx, rec + SE_COUNTDOWN) <= 0) {
                            g_w32(ctx, rec, g_u32(ctx, rec) & ~(u32)(SE_F_KEYED | SE_F_PLAYING_BIT));
                            guest_call(ctx, PSO3_SE_ResetSlot, i);
                        }
                    }
                }
            }
        }
        guest_call(ctx, PSO3_BGM_Update);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Sound_StopAndResetVolumes (original: 0x80130A10, 16 ins).
 * Stops the SE records and the jingle, resets the volumes, resolves the output mode, clears
 * r13-0x5104 / -0x5100 and turns the sound system on (r13-0x5108 = 1). Returns r3 = 0. */
void port_Sound_StopAndResetVolumes(CPUState* ctx) {
    guest_call(ctx, PSO3_Adx_Stop_Thunk2);
    guest_call(ctx, PSO3_Sound_ResetVolumes);
    guest_call(ctx, PSO3_Sound_ResolveOutputMode_Thunk);
    g_w32(ctx, SMALL_DATA(-0x5104), 0);
    g_w32(ctx, BGM_DUCK_REQUEST, 0);
    g_w32(ctx, SND_SYSTEM_ON, 1);
    ctx->gpr[3] = 0;
}

/* PSO3_Adx_SetOutVol_Thunk2 (original: 0x80130B5C, 17 ins).
 * Sets the output volume r3 of the jingle voice (ADXT handle at 0x80458CB8 + 8), when it exists;
 * values <= -0x140 are clamped to -0x3E7 (silence). */
void port_Adx_SetOutVol_Thunk2(CPUState* ctx) {
    s32 vol = (s32)ctx->gpr[3];
    if (vol <= -0x140) vol = -0x3E7;
    const u32 handle = g_u32(ctx, K_scrc_AdxTable + ADX_JINGLE);
    ctx->gpr[4] = (u32)vol;
    if (handle != 0)
        guest_call(ctx, SDK_ADXT_SetOutVol, handle, (u32)vol);         /* ADXT_SetOutVol(handle, volume) */
}

/* PSO3_Adx_SetOutVol_Thunk (original: 0x80130BA0, 26 ins).
 * Sets the output volume r3 (<= -0xFA becomes -0x3E7) of voice A (unless the jingle flag r13-0x5088 is
 * set) and of voice B. */
void port_Adx_SetOutVol_Thunk(CPUState* ctx) {
    s32 vol = (s32)ctx->gpr[3];
    if (vol <= -0xFA) vol = -0x3E7;
    if (g_u32(ctx, JINGLE_PLAYING) == 0)
        guest_call(ctx, SDK_ADXT_SetOutVol, g_u32(ctx, K_scrc_AdxTable + ADX_VOICE_A), (u32)vol);
    guest_call(ctx, SDK_ADXT_SetOutVol, g_u32(ctx, K_scrc_AdxTable + ADX_VOICE_B), (u32)vol);
}

/* PSO3_Adx_Stop_Thunk (original: 0x80130F8C, 13 ins). Stops the jingle voice (ADXT handle +8) if any. */
void port_Adx_Stop_Thunk(CPUState* ctx) {
    const u32 handle = g_u32(ctx, K_scrc_AdxTable + ADX_JINGLE);
    if (handle != 0)
        guest_call(ctx, SDK_ADXT_Stop, handle);
}

/* PSO3_Adx_StopAll (original: 0x801311E0, 31 ins, frame 0x30).
 * Stops both BGM voices, sets their two fade floats (0x804A9078) to the float at r2-0x6544 and clears
 * the fade counter (r13-0x508C) and the state words r13-0x50D8 / -0x50D4. */
void port_Adx_StopAll(CPUState* ctx) {
    const f64 f31 = sc_pl(ctx, CP_BGM_FADE_ZERO);
    for (u32 i = 0; i < 2; i++) {
        guest_call(ctx, SDK_ADXT_Stop, g_u32(ctx, K_scrc_AdxTable + 4 * i));
        sc_stfs(ctx, K_scrc_BgmPanTable + 4 * i, f31);
    }
    g_w32(ctx, BGM_FADE_FRAMES, 0);
    g_w32(ctx, BGM_XFADE_PENDING, 0);
    g_w32(ctx, BGM_TRACK_ACTIVE, 0);
}

/* the BGM state: r13-0x50D0 current voice (0/1), -0x50D4 a track is active, -0x50D8 cross-fade pending,
 * -0x508C fade frames left, -0x5090 (float) per-frame fade step, -0x7914 / -0x7910 the requested fade
 * length (int) and amount (float), -0x790C (s16) voice number + 1 of the track being played */

/* PSO3_BGM_PlayFile (original: 0x8013125C, 81 ins, frame 0x20).
 * Starts the BGM file r3 on the current voice. When a track is already active and no cross-fade is
 * pending, the new track goes on the other voice: the fade state is set up from r13-0x7914 / -0x7910
 * (voice A fades out by `amount`, the other starts at 0, step = amount / length); otherwise everything
 * is stopped (PSO3_Adx_StopAll) and voice 0 is used. Then ADXT_StartFname, pause off, duck cleared, the
 * file name remembered in the 0x20-byte slot of the voice. Calls PSO3_OptionFlags_TestAndCompare and
 * PSO3_Jingle_StopAndRestoreBgm first. */
void port_BGM_PlayFile(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, PSO3_OptionFlags_TestAndCompare, name);
    guest_call(ctx, PSO3_Jingle_StopAndRestoreBgm);
    /* with a track already active and no cross-fade pending, cross-fade to the other voice */
    bool restart = true;                                        /* r30 */
    if (g_u32(ctx, BGM_TRACK_ACTIVE) != 0) {
        if (g_u32(ctx, BGM_XFADE_PENDING) == 0) {
            const u32 length = g_u32(ctx, BGM_REQ_FADE_LEN);
            const f64 amount = sc_lfs(ctx, BGM_REQ_FADE_AMOUNT);
            const u32 other = 1u - g_u32(ctx, BGM_CUR_VOICE);     /* the voice to switch to */
            const u32 back = 1u - other;                        /* the voice playing now */
            const f64 lenf = sc_bias_s(ctx, sp + STK_FLOAT_BIAS, length);
            const f64 start = sc_pl(ctx, CP_BGM_FADE_ZERO);
            const f64 step = sc_fdivs(amount, lenf);
            sc_stfs(ctx, K_scrc_BgmPanTable + (other << 2), -amount);
            restart = false;
            g_w32(ctx, BGM_CUR_VOICE, other);
            g_w32(ctx, BGM_FADE_FRAMES, length);
            sc_stfs(ctx, K_scrc_BgmPanTable + (back << 2), start);
            sc_stfs(ctx, BGM_FADE_STEP, step);
        } else {
            guest_call(ctx, PSO3_Adx_StopAll);
        }
    }
    /* otherwise (everything stopped) start on voice 0, then start the file and remember its name */
    if (restart) g_w32(ctx, BGM_CUR_VOICE, 0);
    const u32 voice = g_u32(ctx, BGM_CUR_VOICE);
    g_w16(ctx, BGM_PLAYING_VOICE1, voice + 1);
    guest_call(ctx, SDK_ADXT_StartFname, g_u32(ctx, K_scrc_AdxTable + (voice << 2)), name);
    const u32 voice2 = g_u32(ctx, BGM_CUR_VOICE);
    guest_call(ctx, SDK_ADXT_Pause, g_u32(ctx, K_scrc_AdxTable + (voice2 << 2)), 0);     /* ADXT_Pause(h, 0) */
    guest_call(ctx, PSO3_Sound_ClearDuck);
    const u32 voice3 = g_u32(ctx, BGM_CUR_VOICE);
    g_w32(ctx, BGM_XFADE_PENDING, 0);
    g_w32(ctx, BGM_TRACK_ACTIVE, 1);
    guest_call(ctx, K_scrc_strncpy, K_scrc_BgmNameTable + (voice3 << 5), name, 0x20);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_BGM_Update (original: 0x801313A0, 92 ins, frame 0x30).
 * Per-frame BGM maintenance, skipped while a jingle plays (r13-0x5088). With the duck request
 * (r13-0x5100) set, drops the BGM volume to -0x3E7. While a cross-fade is running (r13-0x508C > 0) it
 * adds the step to the current voice's float and subtracts it from the other, pushes
 * (int)float + the base volume (r13-0x5130, clamped at -0x3E7) to both voices, counts the fade down and,
 * when it ends, stops the other voice and deactivates the track once it reports stopped / idle.
 * Finally, with the jingle voice playing (ADXT_GetStat == 3) it updates its pan / volume. */
void port_BGM_Update(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    if (g_u32(ctx, JINGLE_PLAYING) == 0) {
        if (g_u32(ctx, BGM_DUCK_REQUEST) != 0)
            guest_call(ctx, PSO3_Sound_SetBgmVolumeOffset_Thunk, 0xFFFFFC19u);          /* SetBgmVolumeOffset_Thunk(-0x3E7) */
        if (g_s32(ctx, BGM_FADE_FRAMES) > 0) {
            /* cross-fade running: move the fade levels one step and push them to both voices */
            const u32 cur = g_u32(ctx, BGM_CUR_VOICE);
            const f64 step = sc_lfs(ctx, BGM_FADE_STEP);
            const u32 a_cur = K_scrc_BgmPanTable + (cur << 2);
            const u32 a_oth = K_scrc_BgmPanTable + ((1u - cur) << 2);
            sc_stfs(ctx, a_cur, sc_fadds(sc_lfs(ctx, a_cur), step));
            sc_stfs(ctx, a_oth, sc_fsubs(sc_lfs(ctx, a_oth), step));
            for (u32 v = 0; v < 2; v++) {
                u32 base = guest_call(ctx, PSO3_Global_Get5130);
                u32 conv = sc_ctiwz(ctx, sc_lfs(ctx, K_scrc_BgmPanTable + 4 * v), sp + STK_FLOAT_BIAS);
                s32 vol;
                if ((s32)(conv + base) > -0x3E7) {
                    base = guest_call(ctx, PSO3_Global_Get5130);
                    conv = sc_ctiwz(ctx, sc_lfs(ctx, K_scrc_BgmPanTable + 4 * v), sp + STK_FLOAT_CONV);
                    vol = (s32)(conv + base);
                } else {
                    vol = -0x3E7;
                }
                guest_call(ctx, SDK_ADXT_SetOutVol, g_u32(ctx, K_scrc_AdxTable + 4 * v), (u32)vol);
            }
            const u32 left = g_u32(ctx, BGM_FADE_FRAMES) - 1u;
            g_w32(ctx, BGM_FADE_FRAMES, left);
            if ((s32)left <= 0) {
                guest_call(ctx, SDK_ADXT_Stop, g_u32(ctx, K_scrc_AdxTable + ((1u - g_u32(ctx, BGM_CUR_VOICE)) << 2)));
                const u32 stat = guest_call(ctx, SDK_ADXT_GetStat,
                                            g_u32(ctx, K_scrc_AdxTable + (g_u32(ctx, BGM_CUR_VOICE) << 2)));   /* ADXT_GetStat */
                if (stat == 0 || stat == 5)
                    g_w32(ctx, BGM_TRACK_ACTIVE, 0);
            }
        }
        /* keep a playing jingle voice up to date */
        const u32 jingle = g_u32(ctx, K_scrc_AdxTable + ADX_JINGLE);
        if (jingle != 0) {
            if (guest_call(ctx, SDK_ADXT_GetStat, jingle) == 3)
                guest_call(ctx, PSO3_AdxTrack_SetPanVolume_Thunk, g_u32(ctx, K_scrc_AdxTable + ADX_JINGLE));   /* AdxTrack_SetPanVolume_Thunk */
        }
    }
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Audio_SetVolume (original: 0x801318F0, 10 ins).
 * Clamps and stores the volume float f1 in the sound-track controller (0x804A92E4 +0x27C). */
void port_Audio_SetVolume(CPUState* ctx) {
    guest_call(ctx, PSO3_EnvSound_ClampFloat27c, K_scrc_SoundObj);              /* PSO3_EnvSound_ClampFloat27c(obj, f1) */
}

/* PSO3_Sound_SetOutputMode (original: 0x801319EC, 31 ins).
 * Arg r3 = mode (0 / 1 / 2). Tells the sound library (0x80376D38): mode 0 -> 1, mode 1 -> 0, mode 2 -> 0,
 * other values nothing; then stores the mode in the controller (PSO3_Sound_SetOutputMode_Thunk). */
void port_Sound_SetOutputMode(CPUState* ctx) {
    const s32 mode = (s32)ctx->gpr[3];
    if (mode == 1)      guest_call(ctx, 0x80376D38u, 0);
    else if (mode == 0) guest_call(ctx, 0x80376D38u, 1);
    else if (mode == 2) guest_call(ctx, 0x80376D38u, 0);
    guest_call(ctx, PSO3_Sound_SetOutputMode_Thunk, K_scrc_SoundObj, (u32)mode);
}

/* PSO3_Audio_PlayById (original: 0x80131A90, 11 ins). Stores the id r3 at +0x280 of the controller
 * (PSO3_Object_Set280). */
void port_Audio_PlayById(CPUState* ctx) {
    guest_call(ctx, PSO3_Object_Set280, K_scrc_SoundObj, ctx->gpr[3]);
}

/* PSO3_Sound_FXKeyOff_Thunk4 (original: 0x80131AE0, 9 ins). Calls PSO3_Sound_FXKeyOff_Thunk(0). */
void port_Sound_FXKeyOff_Thunk4(CPUState* ctx) {
    guest_call(ctx, PSO3_Sound_FXKeyOff_Thunk, 0);
}

/* PSO3_Movie_StopAndEndFrame (original: 0x80131D24, 14 ins).
 * Frees all sound tracks of the controller, sets the volume float to r2-0x653C and ends the frame
 * (PSO3_Frame_End). HOST EFFECT: ends the frame. */
void port_Movie_StopAndEndFrame(CPUState* ctx) {
    guest_call(ctx, PSO3_SoundTrack_FreeAll, K_scrc_SoundObj, 0);
    sc_setf(ctx, 1, sc_pl(ctx, CP_MOVIE_VOLUME));
    guest_call(ctx, PSO3_Audio_SetVolume);                               /* PSO3_Audio_SetVolume(f1) */
    guest_call(ctx, PSO3_Frame_End_800FC81C);
}

/* PSO3_Movie_PlayBlocking (original: 0x80131D5C, 29 ins).
 * Plays a movie and blocks until it finishes: resolves the movie index of r3
 * (PSO3_Movie_ResolveMovieIndex), and for a valid index sets the volume, starts the sound track, then
 * per frame draws the disc status screen, runs the frame (PSO3_Frame_UpdateAndRender) until the
 * controller reports done (PSO3_Object_Check298Is1), then stops and resets the volumes.
 * HOST EFFECTS: draws, runs whole frames; loops until the controller flag is set. */
void port_Movie_PlayBlocking(CPUState* ctx) {
    const s32 index = (s32)guest_call(ctx, PSO3_Movie_ResolveMovieIndex, ctx->gpr[3]);
    if (index >= 0) {
        sc_setf(ctx, 1, sc_pl(ctx, CP_MOVIE_VOLUME));
        guest_call(ctx, PSO3_Audio_SetVolume);
        guest_call(ctx, PSO3_SoundTrack_StartFX, K_scrc_SoundObj, (u32)index);
        do {
            guest_call(ctx, PSO3_Disc_DrawStatusScreen);
            guest_call(ctx, 0x80379914u);
            guest_call(ctx, PSO3_Frame_UpdateAndRender);
        } while (guest_call(ctx, PSO3_Object_Check298Is1, K_scrc_SoundObj) == 0);
        guest_call(ctx, PSO3_Sound_StopAndResetVolumes, 0);
    }
}

/* PSO3_Movie_ResolveMovieIndex (original: 0x80131DD0, 82 ins).
 * Maps a movie request r3 to the index of the movie sound track: -1 -> 1, -2 -> 6, 0..0x12 through the
 * jump table (0x80458CD8; anything else 1). When the game mode (r13-0x440C) is 2 and the result is 7,
 * the deck-check rule of the first three entries replaces it: for i = 1..3 the table lookup
 * (PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled_Thunk, PSO3_Table80422788_FindIndex) giving 0x24 / 0x25 /
 * 0x26 / 0x27 sets 0x11 / 0x13 / 0x12 / 0x14 (the last match wins). Returns r3. */
void port_Movie_ResolveMovieIndex(CPUState* ctx) {
    static const u8 kMovieMap[19] = { 2, 0xF, 0xE, 0xE, 3, 0xF, 0x10, 5, 1, 4, 1, 1, 7, 7, 0xD, 0x11, 1, 0xA, 1 };
    const s32 req = (s32)ctx->gpr[3];
    if (req == -1) { ctx->gpr[3] = 1; return; }
    if (req == -2) { ctx->gpr[3] = 6; return; }
    u32 result = 1;
    if ((u32)req <= 0x12u) result = kMovieMap[req];
    if (g_u32(ctx, G_STORY_MODE_WORD_EZ) == 2 && result == 7) {
        for (s32 i = 1; (s16)i < 4; i++) {
            const u32 a = guest_call(ctx, PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled_Thunk, (u32)(s32)(s16)i);
            const u32 idx = guest_call(ctx, PSO3_Table80422788_FindIndex, (u32)(s32)(s16)a);
            const s32 id = (s32)idx;
            if (id == 0x26) result = 0x12;
            else if (id == 0x24) result = 0x11;
            else if (id == 0x25) result = 0x13;
            else if (id == 0x27) result = 0x14;
        }
    }
    ctx->gpr[3] = result;
}

/* PSO3_BGM_PlayIfDifferent (original: 0x8014A354, 17 ins).
 * Arg r3 = BGM file name. Starts it unless the player already plays the same name. */
void port_BGM_PlayIfDifferent(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    const u32 current = guest_call(ctx, PSO3_Audio_GetCurrentPlayer);
    if (guest_call(ctx, SDK_strcmp, current, name) != 0)
        guest_call(ctx, PSO3_BGM_PlayFile_8013125C, name);
}

/* PSO3_Sound_SetOutputMode_Thunk (original: 0x8014B374, 31 ins).
 * Args: r3 = sound controller object, r4 = mode. Sets the sound library mode (0x80354C4C: mode 0 -> 0,
 * 1 -> 1, 2 -> 2) and stores the mode at +0x2A0; other modes do nothing. */
void port_Sound_SetOutputMode_Thunk(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const s32 mode = (s32)ctx->gpr[4];
    if (mode >= 0 && mode <= 2) {
        guest_call(ctx, SDK_sndOutputMode, (u32)mode);
        g_w32(ctx, obj + SNDCTL_OUTPUT_MODE, (u32)mode);
    }
}

/* PSO3_EnvSound_ResetEntries (original: 0x8014BAD0, 11 ins, leaf).
 * Sets the word at +0x40 of each of the 0x20 environment-sound entries (0xA0 bytes each at
 * 0x804AA56C) to -0x100. */
void port_EnvSound_ResetEntries(CPUState* ctx) {
    for (u32 i = 0; i < SE_VOICE_COUNT; i++)
        g_w32(ctx, G_ENVSOUND_TABLE + i * SE_VOICE_SIZE + SE_VOICE_FIELD_40, 0xFFFFFF00u);
}

/* PSO3_SoundTrack_FreeAll (original: 0x8014C150, 103 ins, frame 0x10).
 * Args: r3 = controller, r4 = flag. Key-off all effects, resets the env entries; when the controller
 * state (+0x288) is -1 returns 8. Then, newest first, frees the loaded tracks: with flag != 0 all of
 * them (state becomes -1 at the end), with flag == 0 only until it meets a track id < 4 (state becomes
 * 0). Each track is released through 0x80362560 and its four buffers freed. Returns r3 = 0 / 8. */
void port_SoundTrack_FreeAll(CPUState* ctx) {
    const u32 ctl = ctx->gpr[3], flag = ctx->gpr[4];
    guest_call(ctx, PSO3_Sound_FXKeyOff_Thunk, 0);                            /* PSO3_Sound_FXKeyOff_Thunk(0) */
    guest_call(ctx, PSO3_EnvSound_ResetEntries);
    if (g_s32(ctx, ctl + SNDCTL_STATE) == -1) {
        ctx->gpr[3] = 8;
        return;
    }
    if (flag != 0) {
        while (g_s32(ctx, ctl + SNDCTL_TRACK_COUNT) > 0) {
            const u32 id = g_u32(ctx, ctl + SNDCTL_TRACK_IDS + g_u32(ctx, ctl + SNDCTL_TRACK_COUNT) * 4);
            guest_call(ctx, 0x80362560u);
            soundtrack_free_track(ctx, ctl + id * SNDTRK_RECORD_SIZE);
            g_w32(ctx, ctl + SNDCTL_TRACK_COUNT, g_u32(ctx, ctl + SNDCTL_TRACK_COUNT) - 1);
        }
        g_w32(ctx, ctl + SNDCTL_STATE, 0xFFFFFFFFu);
    } else {
        while (g_s32(ctx, ctl + SNDCTL_TRACK_COUNT) > 0) {
            const s32 id = g_s32(ctx, ctl + SNDCTL_TRACK_IDS + g_u32(ctx, ctl + SNDCTL_TRACK_COUNT) * 4);
            if (id < 4) break;
            guest_call(ctx, 0x80362560u);
            soundtrack_free_track(ctx, ctl + (u32)id * SNDTRK_RECORD_SIZE);
            g_w32(ctx, ctl + SNDCTL_TRACK_COUNT, g_u32(ctx, ctl + SNDCTL_TRACK_COUNT) - 1);
        }
        g_w32(ctx, ctl + SNDCTL_STATE, 0);
    }
    ctx->gpr[3] = 0;
}

/* PSO3_SoundTrack_StartFX (original: 0x8014C2EC, 53 ins, frame 0x10).
 * Args: r3 = controller, r4 = effect id (0..0x14). Returns r3: 4 = id out of range, 8 = controller
 * off (id != 0), 0xA = the effect has no data (halfword < 0 at the table entry, table 0x8045A5E0),
 * 9 = controller busy (+0x298 != 1), 0 = started (frees loaded tracks first when state > 0, starts
 * FX 0x7F, then records the request at +0x2B0 / +0x2B4 / +0x29C). */
void port_SoundTrack_StartFX(CPUState* ctx) {
    const u32 ctl = ctx->gpr[3];
    const s32 id = (s32)ctx->gpr[4];
    if (id < 0 || id >= 0x15) { ctx->gpr[3] = 4; return; }
    if (id != 0 && g_s32(ctx, ctl + SNDCTL_STATE) == -1) { ctx->gpr[3] = 8; return; }
    if (g_s32(ctx, ctl + SNDCTL_STATE) > 0)
        guest_call(ctx, PSO3_SoundTrack_FreeAll, ctl, 0);
    guest_call(ctx, SDK_sndFXStart, 0x7F, 0, 0xFF);
    const u32 entry = g_u32(ctx, G_SOUND_FX_REQ_TABLE + (u32)id * 4);
    if (g_s16(ctx, entry) < 0) { ctx->gpr[3] = 0xA; return; }
    if (g_s32(ctx, ctl + SNDCTL_FX_STATE) != 1) { ctx->gpr[3] = 9; return; }
    g_w32(ctx, ctl + SNDCTL_FX_REQ_A, 0xFFFFFFFFu);
    g_w32(ctx, ctl + SNDCTL_FX_REQ_B, g_u32(ctx, G_SOUND_FX_REQ_TABLE + (u32)id * 4));
    g_w32(ctx, ctl + SNDCTL_FX_ID, (u32)id);
    ctx->gpr[3] = 0;
}

  /* (record) clears a countdown record */

/* PSO3_Timer_AdvanceTwoStage (original: 0x8014DC7C, 70 ins).
 * Advances one rumble timer (r3 = timer: s16 stage at +0, float accumulators at +4 / +8) by the level
 * value at r4 (a s16 pointer). With a level <= 0 the timer is reset to stage 2 (accumulators set to
 * the r2-0x629C / r2-0x6298 constants) and 0 is returned. Stage 1 adds the level (PSO3_Level_ToFloat)
 * to +4 and, once it reaches the limit (r2-0x6298), drops to stage 2, subtracts the limit and returns 0
 * (else 1); stages 0, 2, 3 add the signed level (PSO3_Level_ToFloatSigned) to +8 and, once at the
 * limit, go to stage 1, subtract the limit and return 1 (else 0). Other stages return 0. */
void port_Timer_AdvanceTwoStage(CPUState* ctx) {
    const u32 timer = ctx->gpr[3], level = ctx->gpr[4];
    if (g_s16(ctx, level) <= 0) {
        sc_stfs(ctx, timer + TIMER_ACC_A, sc_pl(ctx, CP_TIMER_ZERO));
        sc_stfs(ctx, timer + TIMER_ACC_B, sc_pl(ctx, CP_TIMER_LIMIT));
        g_w16(ctx, timer, 2);
        ctx->gpr[3] = 0;
        return;
    }
    const s32 stage = g_s16(ctx, timer);
    if (stage == 1) {
        guest_call(ctx, PSO3_Level_ToFloat, level);
        const f64 limit = sc_pl(ctx, CP_TIMER_LIMIT);
        sc_stfs(ctx, timer + TIMER_ACC_A, sc_fadds(sc_lfs(ctx, timer + TIMER_ACC_A), ctx->fpr[1]));
        const f64 acc = sc_lfs(ctx, timer + TIMER_ACC_A);
        if (acc >= limit) {
            g_w16(ctx, timer, 2);
            sc_stfs(ctx, timer + TIMER_ACC_A, sc_fsubs(sc_lfs(ctx, timer + TIMER_ACC_A), limit));
            ctx->gpr[3] = 0;
        } else {
            ctx->gpr[3] = 1;
        }
    } else if (stage == 0 || stage == 2 || stage == 3) {
        guest_call(ctx, PSO3_Level_ToFloatSigned, level);
        const f64 limit = sc_pl(ctx, CP_TIMER_LIMIT);
        sc_stfs(ctx, timer + TIMER_ACC_B, sc_fadds(sc_lfs(ctx, timer + TIMER_ACC_B), ctx->fpr[1]));
        const f64 acc = sc_lfs(ctx, timer + TIMER_ACC_B);
        if (acc >= limit) {
            g_w16(ctx, timer, 1);
            sc_stfs(ctx, timer + TIMER_ACC_B, sc_fsubs(sc_lfs(ctx, timer + TIMER_ACC_B), limit));
            ctx->gpr[3] = 1;
        } else {
            ctx->gpr[3] = 0;
        }
    } else {
        ctx->gpr[3] = 0;
    }
}

/* PSO3_Timer_UpdateCountdownField (original: 0x8014DDA0, 42 ins).
 * One countdown record (r3; byte 0 = flags, s16 +0x10 value, s16 +0x12 counter). With bit 0 set:
 * flag 0x20 pending: when 0x40 is also set clear 0x40, otherwise reset the record and stop; then, with
 * flag 0x04: when flag 0x08 reduces the value by value / counter (divw), counts the counter down and
 * resets the record when it reaches 0. */
void port_Timer_UpdateCountdownField(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    if ((g_u8(ctx, rec) & CD_F_ACTIVE) == 0) return;
    u32 flags = g_u8(ctx, rec);
    if ((flags & CD_F_PENDING) != 0) {
        if ((flags & CD_F_SECOND) != 0) {
            g_w8(ctx, rec, flags & ~(u32)CD_F_SECOND);
        } else {
            guest_call(ctx, K_scrc_Struct18_Init, rec);
            return;
        }
    }
    flags = g_u8(ctx, rec);
    if ((flags & CD_F_TICK) == 0) return;
    if ((flags & CD_F_DIVIDE) != 0) {
        const s32 value = g_s16(ctx, rec + CD_VALUE);
        const s32 counter = g_s16(ctx, rec + CD_COUNTER);
        g_w16(ctx, rec + CD_VALUE, (u32)(value - port_div(value, counter)));
    }
    g_w16(ctx, rec + CD_COUNTER, (u32)(g_s16(ctx, rec + CD_COUNTER) - 1));
    if (g_s16(ctx, rec + CD_COUNTER) <= 0)
        guest_call(ctx, K_scrc_Struct18_Init, rec);
}

/* PSO3_TMovie_Create (original: 0x80193408, 62 ins).
 * Arg r3 = the 0x24-byte object. TObject constructor under r13-0x506C, vtable 0x80465DD4. In the
 * trial build conditions (global 4B4C == 1 and 4D80 == 1) sets the r13-0x4E30 flag and stops. Otherwise
 * creates the movie player (0x4C bytes, PSO3_TMovie_Ctor(obj, layer r13-0x5074, file name of the
 * language from the table at 0x80465DAC (flag byte r13-0x4E2F == 0) or 0x80465DC0, callback 0x801933A4,
 * 0, 1, 0)). Returns this. */
void port_TMovie_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 base = 0x80465D70u;
    guest_call(ctx, K_scrc_TObject_Ctor, self, g_u32(ctx, G_TOBJECT_PARENT));
    g_w32(ctx, self + TOBJ_VTABLE, base + 0x64);
    guest_call(ctx, K_scrc_Lang_ResolveFromSave);
    if (guest_call(ctx, PSO3_Global_Get4b4c) == 1 && guest_call(ctx, PSO3_Global_Get4d80) == 1) {
        guest_call(ctx, PSO3_Global_Set4e30One, 0);
        ctx->gpr[3] = self;
        return;
    }
    const u32 table = (g_s8(ctx, G_LANG_MODE) == 0) ? base + 0x3C : base + 0x50;
    const u32 movie = guest_call(ctx, K_scrc_Heap_Alloc, 0x4C);
    if (movie != 0) {
        const u32 layer = g_u32(ctx, G_WINDOWCTRL_OWNER);
#if PSO_THIS_BUILD == PSO_BUILD_NTSC
        /* NTSC-U body (0x80192E3C): with the usual table (flag -0x4E2F clear) a second flag (byte r13-0x4B44) selects one fixed movie
         * name (0x80406D1C); the constructor's 5th argument is 1 in every case */
        u32 name;
        if (g_s8(ctx, G_LANG_MODE) == 0 && g_s8(ctx, G_GMS_TIME_INIT_A) != 0) name = 0x80406D1Cu;
        else name = g_u32(ctx, table + g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) * 4);
        guest_call(ctx, 0x800A1B9Cu, movie, layer, name, 0x80192DD8u, 1, 1, 0);  /* PSO3_TMovie_Ctor */
#else
        const u32 name = g_u32(ctx, table + g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) * 4);
        guest_call(ctx, PSO3_TMovie_Ctor, movie, layer, name, PSO3_Global_Set4e30One, 0, 1, 0);
#endif
    }
    ctx->gpr[3] = self;
}
