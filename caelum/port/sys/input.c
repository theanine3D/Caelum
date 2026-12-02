/* input.c - sys: 22 port(s), split out of hand_drwb.c, hand_scra.c, hand_scrb.c, hand_scrc.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

#define SCRB_STREAM_BUF   SMALL_DATA(-0x5B88)

#define SCRB_STREAM_SIZE  SMALL_DATA(-0x5B68)   /* size of the file being streamed */

#define SCRB_STREAM_FILL  SMALL_DATA(-0x5B6C)   /* bytes currently valid in the stream buffer */

#define SCRB_STREAM_POS   SMALL_DATA(-0x5B70)   /* read position inside the stream buffer */

#define SCRB_STREAM_DONE  SMALL_DATA(-0x5B74)   /* bytes of the file already read */

/* Stick deadzone used when a stick is turned into d-pad bits */
#define SCRB_STICK_DEADZONE 0x30

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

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

  /* (handle) */
static const u32 K_scrb_ADXF_ReadNw    = SDK_ADXF_ReadNw;

  /* (handle) */
static const u32 K_scrb_ADXF_GetStat   = SDK_ADXF_GetStat;

  /* (a, name) -> done */
static const u32 K_scrb_Frame_UpdateAndRender = PSO3_Frame_UpdateAndRender;

/* () */
static const u32 K_scrb_State_CheckFlags = PSO3_State_CheckFlags_8004D6FC;

/* () -> 1 while a read is active or queued */
static const u32 K_scrb_FileServer_AsyncReadUpdate = PSO3_FileServer_AsyncReadUpdate_8004DBB0;

static const u32 K_scrb_Global_StoreTripleB = PSO3_Global_StoreTripleB;

 /* (a, b, c) -> SMALL_DATA(-0x5C20..-0x5C18) */
static const u32 K_scrb_Globals5C20_Clear = PSO3_Globals5C20_Clear;

static const u32 K_scrb_MaxDiffZero    = PSO3_MaxDiffZero;

  /* () -> max(SMALL_DATA(-0x5B6C) - SMALL_DATA(-0x5B70), 0) */
static const u32 K_scrb_Frame_UpdateAndRenderWithAfsRead = PSO3_Frame_UpdateAndRenderWithAfsRead;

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

/* ======================================================================================
 * Section 2: keyboard state, language text / font textures, the light object (0x8008CDF8..0x8008EB50)
 * ====================================================================================== */

static const u32 K_scrb_Kbd_GetStatus      = 0x803A0A24u;

  /* (channel, &status) -> result code */
static const u32 K_scrb_Kbd_SetMode        = 0x803A02B0u;

static const u32 K_scrb_KbdState           = G_KBD_STATE;

/* light state record at K_scrb_LightState */
enum {
    TLIGHT_DIR = 0x00,        /* normalised direction vector (3 floats) */
    TLIGHT_DIR2 = 0x0C,       /* direction vector used for the GX / Nj light (3 floats) */
    TLIGHT_B = 0x18,          /* 3 floats copied from source +0x18 */
    TLIGHT_COLOR = 0x28,      /* light colour r,g,b (3 floats) */
    TLIGHT_C = 0x38,          /* 3 floats copied from source +0x38 */
};

static const u32 K_scrb_Kbd_GetQueuedCount = PSO3_Kbd_GetQueuedCount_8008D0C4;

  /* (kbd) */
static const u32 K_scrb_Kbd_GetQueuedChar  = PSO3_Kbd_GetQueuedChar_8008D0A0;

  /* (kbd, index) */
static const u32 K_scrb_Kbd_IsShiftHeld    = PSO3_Kbd_IsShiftHeld_8008D014;

  /* (kbd) */
static const u32 K_scrb_Global_Clear55CF   = PSO3_Global_Clear55cf;

static const u32 K_scrb_PadState_Table     = G_PAD_STATE_TABLE;

  /* default pad record fields (words +8..+0x14, halves +0x18..+0x22) */
static const u32 K_scrb_PadRecords         = G_PAD_STATE;

  /* 4 pad records of 0x50 bytes */
static const u32 K_scrb_PadRecordCopy      = G_PAD_RECORD_COPY;

  /* a fifth record: a copy of the first */
static const u32 K_scrb_Struct50_Copy      = PSO3_Struct50_Copy;

/* ======================================================================================
 * Section 5: pad helpers, memory card basics, byte swaps, save slot copies
 * (0x800CA298..0x80114D88)
 * ====================================================================================== */

static const u32 K_scrb_Pad_SetDirectionBit = PSO3_Pad_SetDirectionBit;

 /* (pad, bit, value) */
static const u32 K_scrb_Pad_MaskWithStick  = PSO3_Pad_MaskWithStick;

  /* (pad, buttons) -> buttons | stick mirror bits */
static const u32 K_scrb_Pad_MaskPlain      = PSO3_Pad_MaskPlain;

  /* (pad, buttons) -> buttons without stick bits */
static const u32 K_scrb_Pad_RepeatCore     = PSO3_Pad_RepeatCore;

  /* (obj, mask) -> 0 / 1 */
static const u32 K_scrb_Pad_RepeatMasks    = G_PAD_REPEAT_MASKS;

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

/* ======================================================================================
 * Section 8: the per-frame pad update (0x800C97E8)
 * ====================================================================================== */

static const u32 K_scrb_Pad_MapControllers  = PSO3_Pad_MapControllers;

static const u32 K_scrb_Pad_HeldComboCheck  = PSO3_Pad_HeldComboCheck;

static const u32 K_scrb_Pad_UpdateHoldCounters = PSO3_Pad_UpdateHoldCounters_800CA3EC;

static const u32 K_scrb_Pad_StickToDpad     = PSO3_Pad_StickToDpad;

static const u32 K_scrb_Pad_CStickToDpad    = PSO3_Pad_CStickToDpad;

static const u32 K_scrb_sqrtf               = PSO3_sqrtf_80015100;

  /* f1 -> f1 */
static const u32 K_scrb_atan2f              = PSO3_atan2f_8001594C;

  /* (y = f1, x = f2) -> f1 */
static const u32 K_scrb_PadRawA             = G_BATTLE_CARD_TABLE;

  /* set 0: 4 raw pad pointers, 4 status words, records at +0x20 */
static const u32 K_scrb_PadRawB             = G_BATTLE_SEAT_TABLE;

  /* set 1 (same layout) */
static const u32 K_scrb_F64_Magic           = G_F64_MAGIC;

  /* 2^52 + 2^31 (int -> float bias) */
static const u32 K_scrb_F64_AngleScale      = G_F64_ANGLE_SCALE;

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

/* float constants from the constant pool (GUEST_R2 - x) used by the pad update and Frame_End */
#define PAD_F32_ZERO          (GUEST_R2 - 0x69C8)   /* f32 0.0 */
#define PAD_F32_DEADZONE_LO   (GUEST_R2 - 0x69D0)   /* f32 -31.0: lower stick dead-zone bound */
#define PAD_F32_DEADZONE_HI   (GUEST_R2 - 0x69CC)   /* f32 31.0: upper stick dead-zone bound */
#define PAD_F32_STICK_SCALE   (GUEST_R2 - 0x69C4)   /* f32 0.0078125 (1/128): stick magnitude scale */
#define PAD_F32_ONE           (GUEST_R2 - 0x69C0)   /* f32 1.0: stick magnitude clamp */
#define VIEW_F32_ZERO         (GUEST_R2 - 0x67FC)   /* f32 0.0: viewport origin / near depth */
#define VIEW_F32_WIDTH        (GUEST_R2 - 0x6808)   /* f32 640.0 */
#define VIEW_F32_HEIGHT       (GUEST_R2 - 0x680C)   /* f32 480.0 */
#define VIEW_F32_ONE          (GUEST_R2 - 0x6810)   /* f32 1.0: far depth */

/* pad record words (same names as rules.c): +0 held, +4 not held, +8 newly pressed, +0xC newly released */
enum { PADSTATE_HELD = 0x00, PADSTATE_NOT_HELD = 0x04, PADSTATE_PRESSED = 0x08, PADSTATE_RELEASED = 0x0C };

/* pad sets (K_scrb_PadRawA / B): 4 raw pad pointers, 4 status words, then 4 pad records */
enum { PAD_RECORD_SIZE = 0x50, PAD_BUTTON_STATE = 0x20, PADSET_STATUS = 0x10 };

/* raw pad block (the default table, and what the raw pad pointers point to): buttons words at +8..+0x14,
 * halves at +0x18..+0x22; same layout as the pad record from PADR_TRIG_L on, shifted by 8 */
enum {
    PADRAW_HELD = 0x08, PADRAW_NOT_HELD = 0x0C, PADRAW_PRESSED = 0x10, PADRAW_RELEASED = 0x14,
    PADRAW_TRIG_L = 0x18, PADRAW_TRIG_R = 0x1A,
    PADRAW_STICK_X = 0x1C, PADRAW_STICK_Y = 0x1E, PADRAW_CSTICK_X = 0x20, PADRAW_CSTICK_Y = 0x22
};

/* button bits of the pad words */
enum { PADBTN_L = 0x10000, PADBTN_R = 0x20000, PAD_TRIGGER_THRESHOLD = 0x70 };

/* camera object (G_GAME_CAMERA_OBJ): per-player s32 values, as named in fieldobj.c */
enum { SPLITCAM_VALUES = 0x94 };

/* Pad_Update stack frame slots */
enum {
    STK_STICK_BIAS = 0x08,    /* four 0x10-byte int-to-float bias slots (hi word 0x43300000, lo word the axis) */
    STK_ANGLE_C_FIXED = 0x38, /* fctiwz result of the C-stick angle */
    STK_ANGLE_MAIN_FIXED = 0x40, /* fctiwz result of the main stick angle */
};

/* SE record flag bits (word at +0 of a 0x28-byte record) */
enum {
    SE_F_PLAYING_BIT = 0x00000200,    /* cleared at the start of each update */
    SE_F_KEYED       = 0x00000400,    /* the channel has been started */
    SE_F_RETRIGGER   = 0x00001000,    /* kick it again while the countdown runs */
    SE_COUNTDOWN     = 0x18,          /* s16 frames left */
    SE_HANDLE        = 0x08           /* the voice handle / pointer */
};

/* TObject field offsets (the common object header) */
enum {
    TOBJ_FLAGS  = 0x04,   /* u16: 0x20 = being destroyed */
    TOBJ_PREV   = 0x08,   /* previous sibling; the first child's PREV is the LAST child (circular back link) */
    TOBJ_NEXT   = 0x0C,   /* next sibling, 0 at the end */
    TOBJ_PARENT = 0x10,
    TOBJ_CHILD  = 0x14,   /* first child */
    TOBJ_VTABLE = 0x18
};

/* =====================================================================================
 *  Pad rumble timers
 * ===================================================================================== */

static const u32 K_scrc_RumbleFields = G_RUMBLE_FIELDS;

   /* 16 countdown records of 0x18 bytes (PSO3_Struct18) */
static const u32 K_scrc_RumbleMotors = G_RUMBLE_MOTORS;

   /* 4 two-stage timers of 0xC bytes: s16 stage, f32 +4, f32 +8 */
static const u32 K_scrc_PADControlMotor = SDK_PADControlMotor;

/* ---- weapon draw transforms, part 4; spinner, light object, lobby / network thunks ---- */
static const u32 K_Kbd_GetLayoutKind   = PSO3_Kbd_GetLayoutKind_8008D108;

static const u32 K_Kbd_IsKeyDown       = PSO3_Kbd_IsKeyDown_8008D0CC;

/* write an f32 to guest memory (stfs of an already single-precision value) */
static void scrb_wf32(CPUState* ctx, u32 a, float v) {
    union { float f; u32 u; } x;
    x.f = v;
    g_w32(ctx, a, x.u);
}

static f64 scrb_ld64(CPUState* c, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)g_u32(c, a) << 32) | g_u32(c, a + 4);
    return x.d;
}

static f64 scrb_fmadds(CPUState* c, f64 a, f64 m, f64 b) {      /* a * m + b with one rounding to f32 */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}

/* fctiwz then stfd to `at`: stores the 64-bit result there and returns its low word */
static u32 scrb_ctiwz_store(CPUState* c, f64 v, u32 at) {
    union { f64 d; u64 u; } o;
    o.d = v;
    u64 r = o.u;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("scrb: float conversion refused");
    g_w32(c, at, (u32)(r >> 32));
    g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

/* 0x8000E814 PSO3_Frame_UpdateInputAndAudio (14 instructions): the per-frame peripheral poll. */
void port_Frame_UpdateInputAndAudio(CPUState* ctx) {
    /* poll peripherals, reset disconnected keyboards, pass-through call, rumble timers, clear the global flag */
    guest_call(ctx, PSO3_Nj_UpdatePeripherals);                        /* Nj_UpdatePeripherals */
    guest_call(ctx, PSO3_Kbd_ResetDisconnected, G_KBD_STATE);           /* Kbd_ResetDisconnected(&kbd) */
    guest_call(ctx, 0x80379ED8u);                        /* (pass-through r3) */
    guest_call(ctx, PSO3_Pad_RumbleTimerUpdate);                        /* Pad_RumbleTimerUpdate */
    guest_call(ctx, PSO3_Global_ClearIfFlagZero);                        /* Global_ClearIfFlagZero */
}

/* keyboard record fields (Kbd_ClearState) */
enum {
    KBD_FLAG2 = 0x02,        /* byte cleared by ClearState */
    KBD_KEYS_DOWN = 0x85,    /* 8 key-down bytes */
    KBD_KEY_TABLE = 0xA0,    /* 8 (code, 0x23) byte pairs: no key / default state */
    KBD_WORDS = 0x90,        /* 4 words */
    KBD_KEY_DEFAULT = 0x23   /* default second byte of a key-table pair */
};

/* Frame_UpdateAndRenderWithAfsRead stack slot, stream chunk limits */
enum { AFSR_STK_HANDLE = 0x08 };
#define STREAM_CHUNK_MAX  0x37000   /* largest piece read into the stream buffer at once */
#define DISC_SECTOR_SIZE  2048      /* bytes per disc sector */

/* rumble timer stack slot, motor commands and table sizes */
enum { RUMBLE_STK_LEVEL = 0x08, RUMBLE_MOTOR_OFF = 0, RUMBLE_MOTOR_ON = 1, RUMBLE_PAD_COUNT = 4, RUMBLE_FIELD_COUNT = 16,
       RUMBLE_FIELD_SIZE = 0x18, RUMBLE_MOTOR_SIZE = 0x0C };

/* pad direction bits set by Pad_SetDirectionBit */
enum {
    PADDIR_MAIN_DOWN  = 0x00100000, PADDIR_MAIN_UP    = 0x00200000,
    PADDIR_MAIN_LEFT  = 0x00400000, PADDIR_MAIN_RIGHT = 0x00800000,
    PADDIR_C_DOWN     = 0x04000000, PADDIR_C_UP       = 0x08000000,
    PADDIR_C_LEFT     = 0x10000000, PADDIR_C_RIGHT    = 0x20000000
};
enum { PAD_BUTTON_SLOTS = 14 };

/* PSO3_Frame_RunForever (original: 0x8004D6C8, 13 instructions).
 * While a file read is active or queued: advance the async file server and render a frame.
 * May not terminate if the server never finishes. */
void port_Frame_RunForever(CPUState* ctx) {
    while (guest_call(ctx, K_scrb_State_CheckFlags) != 0) {
        guest_call(ctx, K_scrb_FileServer_AsyncReadUpdate);
        guest_call(ctx, K_scrb_Frame_UpdateAndRender);
    }
}

/* PSO3_Frame_UpdateAndRenderWithAfsRead (original: 0x80059694, 28 instructions, frame 0x20).
 * Same as ADXF_ReadSectorsBlocking but takes the bare handle (kept in a stack slot, whose address
 * goes into the SMALL_DATA(-0x5C20) triple). Args: r3 = handle, r4 = sectors, r5 = dest.
 * Host effect: renders frames until the read completes. */
void port_Frame_UpdateAndRenderWithAfsRead(CPUState* ctx) {
    const u32 handle = ctx->gpr[3], count = ctx->gpr[4], dest = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x20);
    g_w32(ctx, sp + AFSR_STK_HANDLE, handle);   /* the handle lives in a stack slot */
    /* start the async read, then publish the triple (handle slot, count, dest) */
    guest_call(ctx, K_scrb_ADXF_ReadNw, handle, count, dest);
    guest_call(ctx, K_scrb_Global_StoreTripleB, sp + AFSR_STK_HANDLE, count, dest);
    /* render frames until the read is done */
    while (guest_call(ctx, K_scrb_ADXF_GetStat, g_u32(ctx, sp + AFSR_STK_HANDLE)) != 3)   /* 3 = read finished */
        guest_call(ctx, K_scrb_Frame_UpdateAndRender);
    /* clear the triple and count the sectors as consumed (<< 11 = * 2048) */
    guest_call(ctx, K_scrb_Globals5C20_Clear);
    g_w32(ctx, SCRB_STREAM_DONE, g_u32(ctx, SCRB_STREAM_DONE) + (count << 11));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Frame_UpdateAndRender_Thunk (original: 0x800597E0, 36 instructions, frame 0x10).
 * Refill the stream window: when the window is used up and the file has bytes left, read the next
 * chunk (at most 0x37000 bytes) into the stream buffer. Args: r3 = handle (0 = nothing to do).
 * Result r3 = bytes available in the window.
 * Host effect: may render frames until the chunk read completes. */
void port_Frame_UpdateAndRender_Thunk(CPUState* ctx) {
    const u32 handle = ctx->gpr[3];
    if (handle == 0) { ctx->gpr[3] = 0; return; }
    /* window used up: refill from the file */
    if (guest_call(ctx, K_scrb_MaxDiffZero) == 0) {
        s32 chunk = g_s32(ctx, SCRB_STREAM_SIZE) - g_s32(ctx, SCRB_STREAM_DONE);
        if (chunk >= STREAM_CHUNK_MAX) chunk = STREAM_CHUNK_MAX;   /* at most one chunk per refill */
        if (chunk > 0) {
            g_w32(ctx, SCRB_STREAM_FILL, (u32)chunk);
            g_w32(ctx, SCRB_STREAM_POS, 0);
            guest_call(ctx, K_scrb_Frame_UpdateAndRenderWithAfsRead, handle, (u32)((chunk + DISC_SECTOR_SIZE - 1) / DISC_SECTOR_SIZE)   /* round up to whole sectors */,
                       g_u32(ctx, SCRB_STREAM_BUF));
        }
    }
    ctx->gpr[3] = guest_call(ctx, K_scrb_MaxDiffZero);
}

/* PSO3_Kbd_ResetDisconnected (original: 0x8008CDF8, 23 instructions, frame 0x20).
 * For each of the 4 controller channels asks the status; a status of -1 or -0x80 (disconnected /
 * not ready) resets the channel's mode to 0. */
void port_Kbd_ResetDisconnected(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    for (u32 ch = 0; ch < 4; ch++) {
        const s32 status = (s32)guest_call(ctx, K_scrb_Kbd_GetStatus, ch, sp + 8);
        if (status == -1 || status == -0x80) guest_call(ctx, K_scrb_Kbd_SetMode, ch, 0);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Kbd_ClearState (original: 0x8008D470, 28 instructions, leaf).
 * Clears the keyboard record r3: byte +2, bytes +0x85..+0x8C, the 8 (0, 0x23) byte pairs from +0xA0
 * and the 4 words from +0x90. Args: r3 = record. */
void port_Kbd_ClearState(CPUState* ctx) {
    const u32 kbd = ctx->gpr[3];
    g_w8(ctx, kbd + KBD_FLAG2, 0);
    for (u32 i = 0; i < 8; i++) g_w8(ctx, kbd + KBD_KEYS_DOWN + i, 0);
    for (u32 i = 0; i < 8; i++) {
        g_w8(ctx, kbd + KBD_KEY_TABLE + 2 * i, 0);
        g_w8(ctx, kbd + KBD_KEY_TABLE + 1 + 2 * i, KBD_KEY_DEFAULT);
    }
    for (u32 i = 0; i < 4; i++) g_w32(ctx, kbd + KBD_WORDS + 4 * i, 0);
}

/* PSO3_Kbd_ReadQueuedText (original: 0x800C9388, 83 instructions, frame 0x10).
 * Pops one typed key from the keyboard queue (record at 0x8049AA10) and translates its scan code to
 * a character code: 0x2A..0x32 -> +7; 0x10..0x29 -> +0x51 (+0x31 with shift held); the symbol keys
 * 0x33..0x61 through a jump table (digits 0x30, Enter 0x0D, Esc 0x1B, BS 8, Tab 9, punctuation with
 * shift variants, shift+key 0x52 = '_'). Result r3 = character or 0 (empty queue / unmapped).
 * Host effect: none besides consuming the queue entry. */
void port_Kbd_ReadQueuedText(CPUState* ctx) {
    /* empty queue: result 0 */
    const u32 count = guest_call(ctx, K_scrb_Kbd_GetQueuedCount, K_scrb_KbdState) & 0xFF;
    if (count == 0) { ctx->gpr[3] = 0; return; }
    /* pop the scan code and read the shift state */
    const s32 key = (s32)(guest_call(ctx, K_scrb_Kbd_GetQueuedChar, K_scrb_KbdState, 0) & 0xFF);
    const s32 shift = (s32)guest_call(ctx, K_scrb_Kbd_IsShiftHeld, K_scrb_KbdState);
    /* translate: ranges first, then the symbol keys */
    u32 ch = 0;
    if (key >= 0x2A && key <= 0x32) {
        ch = (u32)(key + 7);
    } else if (key >= 0x10 && key <= 0x29) {
        ch = (u32)(shift == 0 ? key + 0x51 : key + 0x31);
    } else {
        switch (key) {
        case 0x33: ch = 0x30; break;          /* digit 0 */
        case 0x39: ch = shift == 0 ? 0x3B : 0x2B; break;
        case 0x3A: ch = shift == 0 ? 0x3A : 0x2A; break;
        case 0x3C: ch = shift == 0 ? 0x2C : 0x3C; break;
        case 0x3D: ch = shift == 0 ? 0x2E : 0x3E; break;
        case 0x4C: ch = 0x1B; break;          /* Esc */
        case 0x50: ch = 8; break;             /* backspace */
        case 0x51: ch = 9; break;             /* tab */
        case 0x52: ch = shift != 0 ? 0x5F : 0; break;
        case 0x61: ch = 0x0D; break;          /* Enter */
        default: ch = 0; break;
        }
    }
    ctx->gpr[3] = ch;
}

/* PSO3_PadState_ResetAll (original: 0x800C9EF4, 59 instructions, frame 0x20).
 * Initialises the 4 pad records (0x50 bytes each at 0x804A2938) from the default table at
 * 0x80450738: words +0..+0xC and halves +0x10..+0x1A from the table, +0x1C = 0, +0x24 = a float
 * constant, 14 halves from +0x2C zero, +0x48 / +0x4C zero. Then copies record 0 to 0x804A2A78 and
 * clears the global SMALL_DATA(-0x55CF). */
void port_PadState_ResetAll(CPUState* ctx) {
    const u32 T = K_scrb_PadState_Table;
    const u32 w0 = g_u32(ctx, T + PADRAW_HELD), w1 = g_u32(ctx, T + PADRAW_NOT_HELD), w2 = g_u32(ctx, T + PADRAW_PRESSED), w3 = g_u32(ctx, T + PADRAW_RELEASED);
    const u32 h12 = g_u16(ctx, T + PADRAW_TRIG_R), h10 = g_u16(ctx, T + PADRAW_TRIG_L);
    const u32 h14 = g_u16(ctx, T + PADRAW_STICK_X), h16 = g_u16(ctx, T + PADRAW_STICK_Y);
    const u32 h18 = g_u16(ctx, T + PADRAW_CSTICK_X), h1a = g_u16(ctx, T + PADRAW_CSTICK_Y);
    const u32 fconst = g_u32(ctx, PAD_F32_ZERO);
    port_frame_enter(ctx, 0x20);
    u32 rec = K_scrb_PadRecords;
    for (u32 pad = 0; pad < 4; pad++, rec += PAD_RECORD_SIZE) {
        g_w32(ctx, rec + PADSTATE_HELD, w0);
        g_w32(ctx, rec + PADSTATE_NOT_HELD, w1);
        g_w32(ctx, rec + PADSTATE_PRESSED, w2);
        g_w32(ctx, rec + PADSTATE_RELEASED, w3);
        g_w16(ctx, rec + PADR_TRIG_R, h12);
        g_w16(ctx, rec + PADR_TRIG_L, h10);
        g_w16(ctx, rec + PADR_STICK_X, h14);
        g_w16(ctx, rec + PADR_STICK_Y, h16);
        g_w16(ctx, rec + PADR_CSTICK_X, h18);
        g_w16(ctx, rec + PADR_CSTICK_Y, h1a);
        g_w32(ctx, rec + PADR_ANGLE_MAIN, 0);
        g_w32(ctx, rec + PADR_MAG_MAIN, fconst);
        for (u32 i = 0; i < PAD_BUTTON_SLOTS; i++) g_w16(ctx, rec + PAD_COUNTERS + 2 * i, 0);
        g_w32(ctx, rec + PADR_PREV_HELD, 0);
        g_w32(ctx, rec + PADR_PREV_PRESSED, 0);
    }
    guest_call(ctx, K_scrb_Struct50_Copy, K_scrb_PadRecordCopy, K_scrb_PadRecords);
    guest_call(ctx, K_scrb_Global_Clear55CF);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Pad_CStickToDpad (original: 0x800CA298, 38 instructions, frame 0x20).
 * Turns the C-stick (x = r4, y = r5, s16 each) of pad record r3 into d-pad style direction bits:
 * y > 0x30 -> 0x08000000, y < -0x30 -> 0x04000000, x > 0x30 -> 0x20000000, x < -0x30 -> 0x10000000.
 * Each bit is set through Pad_SetDirectionBit(pad, bit, r6). */
void port_Pad_CStickToDpad(CPUState* ctx) {
    const u32 pad = ctx->gpr[3], value = ctx->gpr[6];
    const s32 x = (s16)ctx->gpr[4], y = (s16)ctx->gpr[5];
    /* up / down first, then right / left; at most one bit per axis */
    if (y > SCRB_STICK_DEADZONE) guest_call(ctx, K_scrb_Pad_SetDirectionBit, pad, (u32)PADDIR_C_UP, value);
    else if (y < -SCRB_STICK_DEADZONE) guest_call(ctx, K_scrb_Pad_SetDirectionBit, pad, (u32)PADDIR_C_DOWN, value);
    if (x > SCRB_STICK_DEADZONE) guest_call(ctx, K_scrb_Pad_SetDirectionBit, pad, (u32)PADDIR_C_RIGHT, value);
    else if (x < -SCRB_STICK_DEADZONE) guest_call(ctx, K_scrb_Pad_SetDirectionBit, pad, (u32)PADDIR_C_LEFT, value);
}

/* PSO3_Pad_StickToDpad (original: 0x800CA330, 38 instructions, frame 0x20).
 * Same for the main stick: y > 0x30 -> 0x00200000, y < -0x30 -> 0x00100000, x > 0x30 -> 0x00800000,
 * x < -0x30 -> 0x00400000. Args: r3 = pad, r4 = x, r5 = y, r6 = value. */
void port_Pad_StickToDpad(CPUState* ctx) {
    const u32 pad = ctx->gpr[3], value = ctx->gpr[6];
    const s32 x = (s16)ctx->gpr[4], y = (s16)ctx->gpr[5];
    /* up / down first, then right / left; at most one bit per axis */
    if (y > SCRB_STICK_DEADZONE) guest_call(ctx, K_scrb_Pad_SetDirectionBit, pad, (u32)PADDIR_MAIN_UP, value);
    else if (y < -SCRB_STICK_DEADZONE) guest_call(ctx, K_scrb_Pad_SetDirectionBit, pad, (u32)PADDIR_MAIN_DOWN, value);
    if (x > SCRB_STICK_DEADZONE) guest_call(ctx, K_scrb_Pad_SetDirectionBit, pad, (u32)PADDIR_MAIN_RIGHT, value);
    else if (x < -SCRB_STICK_DEADZONE) guest_call(ctx, K_scrb_Pad_SetDirectionBit, pad, (u32)PADDIR_MAIN_LEFT, value);
}

/* PSO3_Pad_IsPressedWithStick (original: 0x800CA5DC, 16 instructions).
 * Was any of the buttons r4 (stick mirror bits included) newly pressed on pad r3? Result r3 = 0 / 1. */
void port_Pad_IsPressedWithStick(CPUState* ctx) {
    const u32 pad = ctx->gpr[3];
    const u32 mask = guest_call(ctx, K_scrb_Pad_MaskWithStick, pad, ctx->gpr[4]);
    ctx->gpr[3] = (g_u32(ctx, pad + PAD_PRESSED) & mask) != 0;
}

/* PSO3_Pad_IsPressed (original: 0x800CA65C, 16 instructions).
 * Was any of the buttons r4 newly pressed on pad r3 (plain buttons only)? Result r3 = 0 / 1. */
void port_Pad_IsPressed(CPUState* ctx) {
    const u32 pad = ctx->gpr[3];
    const u32 mask = guest_call(ctx, K_scrb_Pad_MaskPlain, pad, ctx->gpr[4]);
    ctx->gpr[3] = (g_u32(ctx, pad + PAD_PRESSED) & mask) != 0;
}

/* PSO3_Pad_IsHeld (original: 0x800CA75C, 16 instructions).
 * Is any of the buttons r4 held on pad r3? Result r3 = 0 / 1. */
void port_Pad_IsHeld(CPUState* ctx) {
    const u32 pad = ctx->gpr[3];
    const u32 mask = guest_call(ctx, K_scrb_Pad_MaskPlain, pad, ctx->gpr[4]);
    ctx->gpr[3] = (g_u32(ctx, pad + PAD_HELD) & mask) != 0;
}

/* PSO3_Pad_IsPressedRepeatWithStick (original: 0x800CA79C, 19 instructions, frame 0x20).
 * Press-or-auto-repeat test with the stick mirror bits. Args: r3 = pad, r4 = buttons, r5 = delay,
 * r6 = interval. Result r3 = 0 / 1 (Pad_RepeatCore). */
void port_Pad_IsPressedRepeatWithStick(CPUState* ctx) {
    const u32 pad = ctx->gpr[3], delay = ctx->gpr[5], interval = ctx->gpr[6];
    const u32 mask = guest_call(ctx, K_scrb_Pad_MaskWithStick, pad, ctx->gpr[4]);
    ctx->gpr[3] = guest_call(ctx, K_scrb_Pad_RepeatCore, pad, mask, delay, interval);
}

/* PSO3_Pad_IsPressedRepeat (original: 0x800CA8A4, 19 instructions, frame 0x20).
 * Same with plain buttons. Args: r3 = pad, r4 = buttons, r5 = delay, r6 = interval. */
void port_Pad_IsPressedRepeat(CPUState* ctx) {
    const u32 pad = ctx->gpr[3], delay = ctx->gpr[5], interval = ctx->gpr[6];
    const u32 mask = guest_call(ctx, K_scrb_Pad_MaskPlain, pad, ctx->gpr[4]);
    ctx->gpr[3] = guest_call(ctx, K_scrb_Pad_RepeatCore, pad, mask, delay, interval);
}

/* PSO3_Pad_RepeatCore (original: 0x800CA964, 34 instructions, leaf).
 * Is a button of `mask` (r4) newly pressed, or held long enough to auto-repeat? A new press gives 1.
 * Otherwise for each of the 14 button slots whose mask bit is in `mask`: with the slot's hold
 * counter c (s16 at pad+0x2C+2*i) and d = c - (delay + 1) >= 0, a repeat fires when d is an exact
 * multiple of the interval r6. Args: r3 = pad, r4 = mask, r5 = delay, r6 = interval. Result 0 / 1. */
void port_Pad_RepeatCore(CPUState* ctx) {
    const u32 pad = ctx->gpr[3], mask = ctx->gpr[4], delay = ctx->gpr[5];
    const s32 interval = (s32)ctx->gpr[6];
    /* nothing asked: no; newly pressed: yes */
    if (mask == 0) { ctx->gpr[3] = 0; return; }
    if ((g_u32(ctx, pad + PAD_PRESSED) & mask) != 0) { ctx->gpr[3] = 1; return; }
    /* auto-repeat: check every button slot in the mask */
    u32 result = 0;
    for (u32 i = 0; i < PAD_BUTTON_SLOTS; i++) {
        if ((mask & g_u32(ctx, K_scrb_Pad_RepeatMasks + 4 * i)) == 0) continue;
        const s32 d = g_s16(ctx, pad + PAD_COUNTERS + 2 * i) - (s32)(delay + 1);
        if (d < 0) continue;
        /* fires when d is an exact multiple of the interval */
        const s32 q = port_div(d, interval);
        if (d - (s32)((u32)q * (u32)interval) == 0) result = 1;
    }
    ctx->gpr[3] = result;
}

/* PSO3_Pad_Update (original: 0x800C97E8, 381 instructions, frame 0xB0).
 * Per-frame pad refresh. When pad handling is enabled (SMALL_DATA(-0x7A90) != 0): maps the controllers,
 * then for the two pad sets (0x804A2918 and 0x804A2AC8) and their 4 controllers builds the pad
 * record (0x50 bytes at set + 0x20 + 0x50 * i): a connected pad (status word == 1) copies buttons,
 * triggers and sticks from the raw pad data (sticks -8..8 snapped to 0, the C-stick y inverted),
 * computes both stick magnitudes (sqrt, scaled, clamped), masks the button words, derives the
 * d-pad bits from the sticks and stores both stick angles (atan2 in 16-bit units, added to the
 * camera yaw SMALL_DATA(-0x5DB8)+0x94[+4*i when split screen] when a camera exists), then updates the hold
 * counters. A disconnected pad is reset to the default table at 0x80450738.
 * Finally runs the held-combo check.
 * Host effect: none besides writing the pad records and calling the above helpers.
 * The bias words of the int-to-float idiom stay in the frame (+8/+0x18/+0x28/+0x38) as in the
 * original. */
void port_Pad_Update(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0xB0);
    if (g_u32(ctx, G_PAD_UPDATE_ENABLED) == 0) { port_frame_leave(ctx, 0xB0); return; }
    guest_call(ctx, K_scrb_Pad_MapControllers);
    const u32 T = K_scrb_PadState_Table;
    for (u32 set = 0; set < 2; set++) {
        const u32 base = set == 0 ? K_scrb_PadRawA : K_scrb_PadRawB;
        u32 rec = base + PAD_BUTTON_STATE;
        for (u32 i = 0; i < 4; i++, rec += PAD_RECORD_SIZE) {
            const u32 raw = g_u32(ctx, base + 4 * i);
            if (g_s32(ctx, base + PADSET_STATUS + 4 * i) != 1) {
                /* disconnected: defaults */
                g_w32(ctx, rec + PADSTATE_HELD, g_u32(ctx, T + PADRAW_HELD));
                g_w32(ctx, rec + PADSTATE_NOT_HELD, g_u32(ctx, T + PADRAW_NOT_HELD));
                g_w32(ctx, rec + PADSTATE_PRESSED, g_u32(ctx, T + PADRAW_PRESSED));
                g_w32(ctx, rec + PADSTATE_RELEASED, g_u32(ctx, T + PADRAW_RELEASED));
                g_w16(ctx, rec + PADR_TRIG_R, g_u16(ctx, T + PADRAW_TRIG_R));
                g_w16(ctx, rec + PADR_TRIG_L, g_u16(ctx, T + PADRAW_TRIG_L));
                g_w16(ctx, rec + PADR_STICK_X, g_u16(ctx, T + PADRAW_STICK_X));
                g_w16(ctx, rec + PADR_STICK_Y, g_u16(ctx, T + PADRAW_STICK_Y));
                g_w16(ctx, rec + PADR_CSTICK_X, g_u16(ctx, T + PADRAW_CSTICK_X));
                g_w16(ctx, rec + PADR_CSTICK_Y, g_u16(ctx, T + PADRAW_CSTICK_Y));
                g_w32(ctx, rec + PADR_ANGLE_MAIN, 0);
                g_w32(ctx, rec + PADR_MAG_MAIN, g_u32(ctx, PAD_F32_ZERO));
                for (u32 k = 0; k < PAD_BUTTON_SLOTS; k++) g_w16(ctx, rec + PAD_COUNTERS + 2 * k, 0);
                g_w32(ctx, rec + PADR_PREV_HELD, 0);
                g_w32(ctx, rec + PADR_PREV_PRESSED, 0);
                continue;
            }
            const u32 prev_buttons = g_u32(ctx, rec + PADSTATE_HELD);                    /* r24 */
            g_w32(ctx, rec + PADSTATE_HELD, g_u32(ctx, raw + PADRAW_HELD));
            ctx->fpr[2] = scrb_ld64(ctx, K_scrb_F64_Magic);                 /* f2: int-to-float bias */
            ctx->fpr[0] = (f64)g_f32(ctx, PAD_F32_DEADZONE_LO);               /* f0 = lower dead-zone bound */
            ctx->ps1[0] = ctx->fpr[0];
            g_w32(ctx, sp + STK_STICK_BIAS, 0x43300000u);
            g_w32(ctx, rec + PADSTATE_NOT_HELD, g_u32(ctx, raw + PADRAW_NOT_HELD));
            g_w32(ctx, sp + STK_STICK_BIAS + 0x10, 0x43300000u);
            g_w32(ctx, rec + PADSTATE_PRESSED, g_u32(ctx, raw + PADRAW_PRESSED));
            g_w32(ctx, sp + STK_STICK_BIAS + 0x20, 0x43300000u);
            g_w32(ctx, rec + PADSTATE_RELEASED, g_u32(ctx, raw + PADRAW_RELEASED));
            g_w32(ctx, sp + STK_STICK_BIAS + 0x30, 0x43300000u);
            g_w16(ctx, rec + PADR_TRIG_R, g_u16(ctx, raw + PADRAW_TRIG_R));
            g_w16(ctx, rec + PADR_TRIG_L, g_u16(ctx, raw + PADRAW_TRIG_L));
            /* the four stick axes: f31 = x, f30 = y, f29 = cx, f28 = -cy (as locals s[0..3]) */
            static const u8 in_off[4] = { PADRAW_STICK_X, PADRAW_STICK_Y, PADRAW_CSTICK_X, PADRAW_CSTICK_Y };
            static const u8 out_off[4] = { PADR_STICK_X, PADR_STICK_Y, PADR_CSTICK_X, PADR_CSTICK_Y };
            f64 s[4];
            for (u32 k = 0; k < 4; k++) {
                s32 v = g_s16(ctx, raw + in_off[k]);
                if (k == 3) v = -v;
                const u32 slot = sp + STK_STICK_BIAS + 0x10 * k;
                g_w32(ctx, slot + 4, (u32)v ^ 0x80000000u);
                const f64 loaded = scrb_ld64(ctx, slot);
                s[k] = (f64)(f32)(loaded - ctx->fpr[2]);
                const u32 low = scrb_ctiwz_store(ctx, s[k], slot + 8);
                g_w16(ctx, rec + out_off[k], low);
            }
            /* dead zone: values in (lo, hi] become 0 */
            {
                const f64 lo = (f64)g_f32(ctx, PAD_F32_DEADZONE_LO);
                const f64 hi = (f64)g_f32(ctx, PAD_F32_DEADZONE_HI);
                const f64 zero = (f64)g_f32(ctx, PAD_F32_ZERO);
                for (u32 k = 0; k < 4; k++) {
                    if (lo < s[k] && s[k] <= hi) {
                        s[k] = zero;
                        g_w16(ctx, rec + out_off[k], 0);
                    }
                }
            }
            /* magnitudes: main stick (s[0], s[1]) -> +0x24, C-stick (s[2], s[3]) -> +0x28 */
            for (u32 which = 0; which < 2; which++) {
                const f64 a = s[which == 0 ? 1 : 3], b = s[which == 0 ? 0 : 2];
                ctx->fpr[0] = (f64)(f32)(a * a); ctx->ps1[0] = ctx->fpr[0];
                const f64 sum = scrb_fmadds(ctx, b, b, ctx->fpr[0]);
                ctx->fpr[1] = sum; ctx->ps1[1] = sum;
                guest_call(ctx, K_scrb_sqrtf);
                ctx->fpr[0] = (f64)g_f32(ctx, PAD_F32_ZERO); ctx->ps1[0] = ctx->fpr[0];
                if (ctx->fpr[0] != ctx->fpr[1]) {
                    ctx->fpr[0] = (f64)g_f32(ctx, PAD_F32_STICK_SCALE); ctx->ps1[0] = ctx->fpr[0];
                    ctx->fpr[1] = (f64)(f32)(ctx->fpr[1] * ctx->fpr[0]); ctx->ps1[1] = ctx->fpr[1];
                }
                ctx->fpr[0] = (f64)g_f32(ctx, PAD_F32_ONE); ctx->ps1[0] = ctx->fpr[0];
                if (ctx->fpr[1] > ctx->fpr[0]) ctx->fpr[1] = ctx->fpr[0];
                scrb_wf32(ctx, rec + (which == 0 ? PADR_MAG_MAIN : PADR_MAG_C), (float)ctx->fpr[1]);
            }
            /* mask off the two stick-trigger bits (0x30000) of the four button words */
            for (u32 off = 0; off < 0x10; off += 4) g_w32(ctx, rec + off, g_u32(ctx, rec + off) & ~(u32)(PADBTN_L | PADBTN_R));
            /* analog trigger L / R: past the threshold 0x70 mark pressed (and edge) */
            if (g_u16(ctx, rec + PADR_TRIG_L) > PAD_TRIGGER_THRESHOLD) {
                g_w32(ctx, rec + PADSTATE_HELD, g_u32(ctx, rec + PADSTATE_HELD) | PADBTN_L);
                if ((prev_buttons & PADBTN_L) == 0) g_w32(ctx, rec + PADSTATE_PRESSED, g_u32(ctx, rec + PADSTATE_PRESSED) | PADBTN_L);
            } else {
                g_w32(ctx, rec + PADSTATE_NOT_HELD, g_u32(ctx, rec + PADSTATE_NOT_HELD) | PADBTN_L);
                if ((prev_buttons & PADBTN_L) != 0) g_w32(ctx, rec + PADSTATE_RELEASED, g_u32(ctx, rec + PADSTATE_RELEASED) | PADBTN_L);
            }
            if (g_u16(ctx, rec + PADR_TRIG_R) > PAD_TRIGGER_THRESHOLD) {
                g_w32(ctx, rec + PADSTATE_HELD, g_u32(ctx, rec + PADSTATE_HELD) | PADBTN_R);
                if ((prev_buttons & PADBTN_R) == 0) g_w32(ctx, rec + PADSTATE_PRESSED, g_u32(ctx, rec + PADSTATE_PRESSED) | PADBTN_R);
            } else {
                g_w32(ctx, rec + PADSTATE_NOT_HELD, g_u32(ctx, rec + PADSTATE_NOT_HELD) | PADBTN_R);
                if ((prev_buttons & PADBTN_R) != 0) g_w32(ctx, rec + PADSTATE_RELEASED, g_u32(ctx, rec + PADSTATE_RELEASED) | PADBTN_R);
            }
            /* published masks: held -> +0x48, pressed -> +0x4C */
            const u32 mask = 0xC30FFFFFu;
            const u32 prev_held = g_u32(ctx, rec + PADR_PREV_HELD);          /* r24, reused as the d-pad argument */
            const u32 held = g_u32(ctx, rec + PADSTATE_HELD) & mask;
            g_w32(ctx, rec + PADSTATE_HELD, held);
            g_w32(ctx, rec + PADR_PREV_HELD, held);
            const u32 pressed = g_u32(ctx, rec + PADSTATE_PRESSED) & mask;
            g_w32(ctx, rec + PADSTATE_PRESSED, pressed);
            g_w32(ctx, rec + PADR_PREV_PRESSED, pressed);
            guest_call(ctx, K_scrb_Pad_StickToDpad, rec, (u32)g_s16(ctx, rec + PADR_STICK_X),
                       (u32)g_s16(ctx, rec + PADR_STICK_Y), prev_held);
            guest_call(ctx, K_scrb_Pad_CStickToDpad, rec, (u32)g_s16(ctx, rec + PADR_CSTICK_X),
                       (u32)g_s16(ctx, rec + PADR_CSTICK_Y), prev_held);
            /* angles: atan2 in 16-bit units plus the camera yaw (per pad when split screen) */
            const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
            u32 yaw = 0;
            if (cam != 0) {
                const int split = guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0;       /* SplitScreen_IsActive */
                yaw = g_u32(ctx, cam + SPLITCAM_VALUES + (split ? 4 * i : 0));
            }
            ctx->fpr[1] = s[0]; ctx->fpr[2] = s[1];
            guest_call(ctx, K_scrb_atan2f);                                 /* atan2(f31, f30) */
            ctx->fpr[0] = scrb_ld64(ctx, K_scrb_F64_AngleScale) * ctx->fpr[1];
            ctx->fpr[2] = s[3];
            ctx->fpr[1] = s[2];
            const u32 ang_main = yaw + scrb_ctiwz_store(ctx, ctx->fpr[0], sp + STK_ANGLE_MAIN_FIXED);
            guest_call(ctx, K_scrb_atan2f);                                 /* atan2(f29, f28) */
            ctx->fpr[0] = scrb_ld64(ctx, K_scrb_F64_AngleScale) * ctx->fpr[1];
            const u32 ang_c = yaw + scrb_ctiwz_store(ctx, ctx->fpr[0], sp + STK_ANGLE_C_FIXED);
            g_w32(ctx, rec + PADR_ANGLE_MAIN, ang_main & 0xFFFF);
            g_w32(ctx, rec + PADR_ANGLE_C, ang_c & 0xFFFF);
            guest_call(ctx, K_scrb_Pad_UpdateHoldCounters, rec);
        }
    }
    guest_call(ctx, K_scrb_Pad_HeldComboCheck);
    port_frame_leave(ctx, 0xB0);
}

/* PSO3_Pad_StopAllRumble (original: 0x8014DE78, 18 ins).
 * Resets the rumble tables (PSO3_Table_Reset16x18(2)) and stops the motors of all four pads
 * (PADControlMotor(chan, 0)). HOST EFFECT: pad motor commands. */
void port_Pad_StopAllRumble(CPUState* ctx) {
    /* reset the rumble tables, then switch every motor off */
    guest_call(ctx, PSO3_Table_Reset16x18, 2);
    for (u32 chan = 0; chan < RUMBLE_PAD_COUNT; chan++)
        guest_call(ctx, K_scrc_PADControlMotor, chan, RUMBLE_MOTOR_OFF);
}

/* PSO3_Pad_RumbleTimerUpdate (original: 0x8014E2DC, 59 ins, frame 0x20).
 * Per frame: for each of the 4 pads builds a level value (halfword at sp+8, cleared, then
 * PSO3_TObjPlayer_NormalizeVector with the view player and with the battle-stage player of the pad),
 * advances the pad's two-stage timer by it and switches the motor on (1) or off (0); then updates the 16
 * countdown records. HOST EFFECT: PADControlMotor. */
void port_Pad_RumbleTimerUpdate(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    for (u32 pad = 0; pad < RUMBLE_PAD_COUNT; pad++) {
        /* clear the level, then let the view player and the battle-stage player add to it (0xFFFF = none) */
        guest_call(ctx, PSO3_Object_ClearHalf0, sp + RUMBLE_STK_LEVEL);
        u32 who = guest_call(ctx, PSO3_Battle_GetViewPlayerIfInStage, pad);
        if (who != 0xFFFFu)
            guest_call(ctx, PSO3_TObjPlayer_NormalizeVector, sp + RUMBLE_STK_LEVEL, who, pad);
        who = guest_call(ctx, PSO3_Scene_IsInBattleStage_Thunk, pad);
        if (who != 0xFFFFu)
            guest_call(ctx, PSO3_TObjPlayer_NormalizeVector, sp + RUMBLE_STK_LEVEL, who, pad);
        /* advance the pad's two-stage timer by the level and drive the motor from the result */
        const u32 on = guest_call(ctx, PSO3_Timer_AdvanceTwoStage, K_scrc_RumbleMotors + pad * RUMBLE_MOTOR_SIZE, sp + RUMBLE_STK_LEVEL);
        guest_call(ctx, K_scrc_PADControlMotor, pad, on != 0 ? (u32)RUMBLE_MOTOR_ON : (u32)RUMBLE_MOTOR_OFF);
    }
    /* tick the 16 countdown records */
    for (u32 i = 0; i < RUMBLE_FIELD_COUNT; i++)
        guest_call(ctx, PSO3_Timer_UpdateCountdownField, K_scrc_RumbleFields + i * RUMBLE_FIELD_SIZE);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Kbd_IsKey5BWithLayout(kbd) (original: 0x8008CF78, 28 ins): 0 when the keyboard layout kind
 * (Kbd_GetLayoutKind of the global keyboard at LISADDI(-0x7fb6,-0x55f0)) is 0 or 1; otherwise 1 when
 * key 0x5B is down (Kbd_IsKeyDown(kbd, 0x5B) non-zero), else 0. */
void port_Kbd_IsKey5BWithLayout(CPUState* ctx) {
    const u32 kbd = ctx->gpr[3];
    /* layout kinds 0 and 1 give 0; any other layout reports whether key 0x5B is down */
    const u32 layout = LISADDI(-0x7fb6, -0x55f0);
    u32 r = 0;
    if ((guest_call(ctx, K_Kbd_GetLayoutKind, layout) & 0xFF) != 0 &&
        (guest_call(ctx, K_Kbd_GetLayoutKind, layout) & 0xFF) != 1) {
        r = guest_call(ctx, K_Kbd_IsKeyDown, kbd, 0x5b) != 0;
    }
    ctx->gpr[3] = r;
}

/* PSO3_Frame_End (original: 0x800FC81C): the BGM sequencer step, then the end-of-frame state: fog
 * off, Z always without update, the full-screen view, no culling, the debug text flushed
 * (Nj_PrintFlush(GAME_PRINT_CTX)), Z less-equal with update, the viewport (0, 0, 640, 480, 0, 1 -
 * the pool constants), no culling, fog on; Nj_EndFrameCopyDisp, Nj_EndFrame, and the object tree
 * update (PSO3_TObject_UpdateChildren_Thunk2) */
void port_Frame_End(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_BGM_SegmentSequencerUpdate);
    guest_call(ctx, PSO3_Fog_Disable);
    guest_call(ctx, PSO3_GXSetZMode, 1, 7, 0);
    guest_call(ctx, PSO3_Gx_ResetFullScreenView);
    guest_call(ctx, PSO3_Render_CullOff);
    guest_call(ctx, PSO3_Nj_PrintFlush, rd(ctx, GAME_PRINT_CTX));
    guest_call(ctx, PSO3_GXSetZMode, 1, 3, 1);
    const f64 z = (f64)g_f32(ctx, VIEW_F32_ZERO), w = (f64)g_f32(ctx, VIEW_F32_WIDTH);
    const f64 h = (f64)g_f32(ctx, VIEW_F32_HEIGHT), one = (f64)g_f32(ctx, VIEW_F32_ONE);
    ctx->fpr[1] = z; ctx->ps1[1] = z;
    ctx->fpr[3] = w; ctx->ps1[3] = w;
    ctx->fpr[2] = z;                                                    /* fmr: ps0 only */
    ctx->fpr[4] = h; ctx->ps1[4] = h;
    ctx->fpr[5] = z;
    ctx->fpr[6] = one; ctx->ps1[6] = one;
    guest_call(ctx, PSO3_GXSetViewport);
    guest_call(ctx, PSO3_Render_CullOff);
    guest_call(ctx, PSO3_Fog_Enable);
    guest_call(ctx, PSO3_Nj_EndFrameCopyDisp);
    guest_call(ctx, NJ_FN_END_FRAME);
    guest_call(ctx, PSO3_TObject_UpdateChildren_Thunk2);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Frame_UpdateAndRender (original: 0x8004D54C): one game frame - Nj_ApplyViewport,
 * Global_Set5c08One, the update of the object trees GAME_OBJ_ROOT_A, _B, _C, _D (and _E while
 * Global_Get5e28 and TObject_IsAliveChain say so), Gfx_ResetZState, the render of trees A, C, D (and
 * E likewise - B is updated but not rendered here), the two empty hooks on tree A, the loader check
 * (Loader_WaitIdleThenIsReady -> System_HardReset + Stub_Nop_CD), the recorded alpha / Z state back,
 * the disc error poll (Disc_PollError -> Global_Set5c06If), the card-load screen and Frame_End */
void port_Frame_UpdateAndRender(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* set up the view, then update the object trees */
    guest_call(ctx, PSO3_Nj_ApplyViewport);
    guest_call(ctx, PSO3_Global_Set5c08One);
    guest_call(ctx, PSO3_TObject_UpdateChildren, mem_read32(ctx, GAME_OBJ_ROOT_A));
    guest_call(ctx, PSO3_TObject_UpdateChildren, mem_read32(ctx, GAME_OBJ_ROOT_B));
    guest_call(ctx, PSO3_TObject_UpdateChildren, mem_read32(ctx, GAME_OBJ_ROOT_C));
    guest_call(ctx, PSO3_TObject_UpdateChildren, mem_read32(ctx, GAME_OBJ_ROOT_D));
    if (guest_call(ctx, PSO3_Global_Get5e28) != 0 && guest_call(ctx, PSO3_TObject_IsAliveChain) != 0)
        guest_call(ctx, PSO3_TObject_UpdateChildren, mem_read32(ctx, GAME_OBJ_ROOT_E));
    /* render the trees (B is update-only) */
    guest_call(ctx, PSO3_Gfx_ResetZState);
    guest_call(ctx, PSO3_TObject_RenderChildren, mem_read32(ctx, GAME_OBJ_ROOT_A));
    guest_call(ctx, PSO3_TObject_RenderChildren, mem_read32(ctx, GAME_OBJ_ROOT_C));
    guest_call(ctx, PSO3_TObject_RenderChildren, mem_read32(ctx, GAME_OBJ_ROOT_D));
    if (guest_call(ctx, PSO3_Global_Get5e28) != 0 && guest_call(ctx, PSO3_TObject_IsAliveChain) != 0)
        guest_call(ctx, PSO3_TObject_RenderChildren, mem_read32(ctx, GAME_OBJ_ROOT_E));
    /* empty hooks, loader check (hard reset when ready) */
    guest_call(ctx, PSO3_Stub_Nop_BI, mem_read32(ctx, GAME_OBJ_ROOT_A));
    guest_call(ctx, PSO3_Stub_Nop_BJ, mem_read32(ctx, GAME_OBJ_ROOT_A));
    if (guest_call(ctx, PSO3_Loader_WaitIdleThenIsReady) != 0) {
        guest_call(ctx, PSO3_System_HardReset);
        guest_call(ctx, PSO3_Stub_Nop_CD);
    }
    /* restore alpha / Z state, poll the disc, draw the card-load screen, finish the frame */
    guest_call(ctx, PSO3_Gx_ApplyAlphaZState);
    if ((int8_t)guest_call(ctx, PSO3_Disc_PollError) != 0) guest_call(ctx, PSO3_Global_Set5c06If);
    guest_call(ctx, PSO3_CardLoadScreen_Draw);
    guest_call(ctx, PSO3_Frame_End);
    port_frame_leave(ctx, 0x10);
}
