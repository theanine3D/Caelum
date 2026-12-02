/* lobby.c - ui: 17 port(s), split out of hand_drwb.c, hand_drwc.c, hand_scra.c, hand_scrb.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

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

/* light state record at K_scrb_LightState */
enum {
    TLIGHT_DIR = 0x00,        /* normalised direction vector (3 floats) */
    TLIGHT_DIR2 = 0x0C,       /* direction vector used for the GX / Nj light (3 floats) */
    TLIGHT_B = 0x18,          /* 3 floats copied from source +0x18 */
    TLIGHT_COLOR = 0x28,      /* light colour r,g,b (3 floats) */
    TLIGHT_C = 0x38,          /* 3 floats copied from source +0x38 */
};

/* ======================================================================================
 * Section 3: lobby player entry copies, slot data, the Scene01 logo screen, sub-heap
 * (0x8009297C..0x8009EA24)
 * ====================================================================================== */

static const u32 K_scrb_CopyCardItem       = PSO3_LobbyPlayerEntry_CopyCardItem;

  /* (dst, src) */
static const u32 K_scrb_CopyCardRow        = PSO3_LobbyPlayerEntry_CopyCardRow;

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

static const u32 K_TAdEnterBaseGC_ClearSavedLogin    = PSO3_TAdEnterBaseGC_ClearSavedLogin;

static const u32 K_TAdEnterBaseGC_SaveLoginFields    = PSO3_TAdEnterBaseGC_SaveLoginFields;

static const u32 K_TAdEnterBaseGC_ClearSavedPassword = PSO3_TAdEnterBaseGC_ClearSavedPassword;

static const u32 K_MemCard_GetOpState                = PSO3_MemCard_GetOpState;

static const u32 K_Lobby_ShowMenuWidget_0xcf   = PSO3_Lobby_ShowMenuWidget_0xcf;

static const u32 K_UiLayout_GetWidgetPos       = PSO3_UiLayout_GetWidgetPos;

  /* (id) */
static const u32 K_TWindowMessage_NewScaledSize = PSO3_TWindowMessage_NewScaledSize;

 /* (pos, size2*) */
static const u32 K_TWindow_AddLine             = PSO3_TWindow_AddLine;

static const u32 K_Window_Close                = PSO3_Window_Close;

static const u32 K_Net_SndA0_ShipListRequest   = PSO3_Net_SndA0_ShipListRequest;

static const u32 K_Text_GetGroup6_Thunk        = PSO3_Text_GetGroup6_Thunk;

static const u32 K_TWindowBase_SetPriorityAndReinsert = PSO3_TWindowBase_SetPriorityAndReinsert;

/* ---- callee addresses (generated: name -> address, from the original's call sites) ---- */
/* K-BEGIN */
static const u32 K_AngleAndDistB = PSO3_AngleAndDistB;

static const u32 K_BinModel_GetEntry = PSO3_BinModel_GetEntry_8001B6B0;

static const u32 K_Gfx_SetCullFront = PSO3_Gfx_SetCullFront;

static const u32 K_Nj_CalcPoint = PSO3_Nj_CalcPoint_80386F90;

static const u32 K_Nj_DrawObjectEnvMap = PSO3_Nj_DrawObjectEnvMap_80393ADC;

static const u32 K_Nj_PopMatrixN = PSO3_Nj_PopMatrixN_80387EE0;

static const u32 K_Nj_PushMatrixFrom = PSO3_Nj_PushMatrixFrom_80387E78;

static const u32 K_Nj_RotateY = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_Scale = PSO3_Nj_Scale_803871E0;

static const u32 K_Nj_SetConstantAttr = PSO3_Nj_SetConstantAttr_8038D51C;

static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;

static const u32 K_Nj_SetTexList = PSO3_Nj_SetTexList_80388E20;

static const u32 K_Nj_TranslateV = PSO3_Nj_TranslateV_80387300;

static const u32 K_Nj_Vec3_Distance = PSO3_Nj_Vec3_Distance_803906A8;

static const u32 K_Nj_Vec3_Length = PSO3_Nj_Vec3_Length_8038725C;

static const u32 K_Nj_Vec3_LengthSq = PSO3_Nj_Vec3_LengthSq_80387384;

static const u32 K_Nj_Vec3_Normalize = PSO3_Nj_Vec3_Normalize;

static const u32 K_Render_CullBackOn = PSO3_Render_CullBackOn_8009EC04;

static const u32 K_Render_CullOff = PSO3_Render_CullOff_8009EBBC;

static const u32 K_S16_StepToward = PSO3_S16_StepToward;

static const u32 K_Sprite_DrawBillboardedFogged = PSO3_Sprite_DrawBillboardedFogged;

static const u32 K_Sub_80387280 = 0x80387280u;

static const u32 K_TLobbySoccerBall_DrawShadow = PSO3_TLobbySoccerBall_DrawShadow;

static const u32 K_TParticleCtrl_CopyRgba = PSO3_TParticleCtrl_CopyRgba_80035654;

static const u32 K_Vec3_Copy = PSO3_Vec3_Copy_8000EF4C;

static const u32 K_csnVectorUnderUseBuffer = PSO3_csnVectorUnderUseBuffer;

/* mine-display state (+0xA4): 0 = waiting for the owner to come near, 2 = following the owner's target */
enum { MINEDISP_STATE = 0xA4, MINEDISP_OWNER = 0x10, MINEDISP_SLOT = 0xA8, MINETRAP_SLOT = 0xAC };

/* vtables of the two display classes */
enum { VT_TOMINETRAPDISP = VTABLE_TOMineTrapDisp, VT_TOMINEDISP = VTABLE_TOMineDisp };

/* The chip objects draw `count` (+0x54) chips from the array at +0x70 (0x38 bytes each: position at
 * +0, rotation ints at +0x18..+0x20, alpha float at +0x30), model +0x64, uniform scale +0x60.
 * Flag +0x6C bit 4 = fade (per-chip constant-material colour from a 4-word table, alpha from +0x30
 * of the chip), bit 8 = environment-mapped. */
enum { CHIP_FLAGS = 0x6C, CHIP_COUNT = 0x54, CHIP_ARRAY = 0x70, CHIP_STRIDE = 0x38 };

/* the packet-handler table: 8-byte entries {u16 command, u16 scene mask, u32 handler}, ends at command 0;
 * the scene mask byte for the current scene is read from 0x80452008 + Scene_GetCurrentSub() */
enum { NET_CMD_TABLE = 0x8045202C, NET_SCENE_MASKS = G_NET_SCENE_MASKS };

/* ---- the quad-sprite classes: Base is the shared list owner; Col / Normal / Scl differ only in how the
 * sprites are projected and when they are drawn (see quad_sprite_render) ---- */
enum { QS_VT_COL = VTABLE_TQuadSpriteCol, QS_VT_NORMAL = VTABLE_TQuadSpriteNormal, QS_VT_SCL = VTABLE_TQuadSpriteScl,
       QS_VT_SCLCOL = VTABLE_TQuadSpriteSclCol, QS_VT_SCLCOLROT = VTABLE_TQuadSpriteSclColRot };

enum { QS_COL = 0, QS_NORMAL = 1, QS_SCL = 2 };

/* shared by the two scene model walkers: one node's start (fog / flag bits) and end */
enum { SCN_FOG = 1, SCN_FLAG2 = 2, SCN_SHADOW = 0x10 };

/* copy `n` pairs of words: for k in 0..n-1 the words at base + 8k + 4 and base + 8k + 8 (the
 * original's lwz / lwzu, stw / stwu pairs, both words read before both are written) */
static void sc_copy_word_pairs(CPUState* ctx, u32 dst, u32 src, u32 base, u32 n) {
    for (u32 k = 0; k < n; k++) {
        const u32 a = g_u32(ctx, src + base + 8 * k + 4);
        const u32 b = g_u32(ctx, src + base + 8 * k + 8);
        g_w32(ctx, dst + base + 8 * k + 4, a);
        g_w32(ctx, dst + base + 8 * k + 8, b);
    }
}

/* small-data (r13-relative) lobby globals */
enum {
    SD_LOBBY_STATE = -0x5998,   /* lobby state machine value (LOBBYST_*) */
    SD_LOBBY_CTX = -0x59B0,     /* pointer to the lobby object (login fields live inside it) */
    SD_WIN_D6 = -0x594C,        /* the 0xD6 display window */
    SD_WIN_CF = -0x5950,        /* the 0xCF menu-widget window */
    SD_BIN_MODELS = -0x5620,    /* model container passed to BinModel_GetEntry */
    SD_SAVED_ATTR_A = -0x58A4,  /* saved copy of the Nj constant-attribute word A */
    SD_SAVED_ATTR_B = -0x58A0   /* saved copy of the Nj constant-attribute word B */
};

/* lobby state values written to SD_LOBBY_STATE */
enum { LOBBYST_MENU = 1, LOBBYST_SHIP_LIST = 7, LOBBYST_WIDGET_2 = 0x16, LOBBYST_DISPLAY_D6 = 0x17 };

/* widget ids given to UiLayout_GetWidgetPos, TWindow_AddLine modes */
enum { WIDGET_DISPLAY_D6 = 0xD6, WIDGET_MENU_CF = 0xCF, ADDLINE_MODE_MENU = 1, ADDLINE_MODE_DISPLAY = 3 };

/* size words (2 words each) of the two message windows */
#define MSG_SIZE_D6 LISADDI(-0x7fc1, -0x504c)
#define MSG_SIZE_CF LISADDI(-0x7fc1, -0x5074)

/* offsets inside the lobby object (*SD_LOBBY_CTX): saved login fields */
enum { LOBBYCTX_LOGIN_FIELD_A = 0x5FC6, LOBBYCTX_LOGIN_FIELD_B = 0x5FD7, LOBBYCTX_LOGIN_FIELD_C = 0x5F76 };

/* lobby slot copy: 0xC0-byte header, then 0xD2 records of 0x100 bytes (0xD2C0 total) */
enum { LSLOT_HEADER = 0xC0, LSLOT_RECORD = 0x100, LSLOT_TOTAL = 0xD2C0 };

/* card row: word at +0, eight card items at +4..+0x20; a lobby player entry holds two rows 0x24 apart */
enum { CARDROW_FIRST_ITEM = 4, CARDROW_LAST_ITEM = 0x20, CARDROW_STRIDE = 0x24 };

/* constant pool entries (offsets below GUEST_R2, read with pl()); the value is in the name or comment */
enum {
    POOL_F32_0_0 = 0x6A80,       /* 0.0 */
    POOL_F32_1_0 = 0x6A74,       /* 1.0 */
    POOL_F32_2_0 = 0x6A64,       /* 2.0 */
    POOL_F32_0_5 = 0x6A68,       /* 0.5 */
    POOL_F32_10_0 = 0x6A5C,      /* 10.0 */
    POOL_F32_NEG_0_75 = 0x6A58,  /* -0.75 */
    POOL_F32_NEG_200 = 0x6E58,   /* -200.0: priority for SetPriorityAndReinsert */
    POOL_SHADOW_SCALE = 0x6A70,  /* f32 0.2: shadow size numerator */
    POOL_SHADOW_BASE = 0x6A6C,   /* f32 0.85: shadow base scale */
    POOL_ROLL_SCALE = 0x6A98,    /* f32 7.0: roll speed factor */
    POOL_ANGLE_PER_DEG = 0x6A54, /* f32 182.0444: 16-bit angle units per degree */
    POOL_ROLL_UNIT = 0x6A50,     /* f32 4096.0 */
    POOL_BALL_SCALE = 0x6A4C     /* f32 0.15: ball model scale */
};

/* soccer ball object fields */
enum {
    SOCCER_ROLL = 0x5C,          /* roll angle (accumulates length * pool) */
    SOCCER_ROLL_ANGLE = 0x60,    /* AngleAndDistB outputs: angle ... */
    SOCCER_ROLL_DIST = 0x64,     /* ... and distance */
    SOCCER_POS = 0x38,           /* ball position vector */
    SOCCER_DIR = 0x44,           /* last normalised roll direction */
    SOCCER_GROUND_PROBE = 0x120, /* second vector for csnVectorUnderUseBuffer */
    BALL_SPIN_YAW = 0x334,     /* yaw stepped by S16_StepToward */
    BALL_SPIN_PITCH = 0x338,   /* pitch stepped by S16_StepToward */
    SOCCER_VELOCITY = 0x344,     /* velocity vector */
    BALL_STOPPED = 0x358         /* nonzero: ball at rest (colour changes) */
};

/* soccer ball stack frames */
enum {
    SHD_STK_SIZE = 0x08,         /* DrawShadow: shadow size (3 floats) */
    SHD_STK_TRI = 0x14,          /* ground record copy (6 floats) */
    SHD_STK_AUX = 0x20,          /* second half of that copy */
    BALL_STK_POS = 0x08,         /* Render: position (3 floats) */
    BALL_STK_COLOR = 0x14,       /* 4-float colour block for the constant material */
    BALL_STK_VEL = 0x24,         /* velocity copy (3 floats) */
    BALL_STK_VEL_Y = 0x28,
    BALL_STK_CVT = 0x30,         /* fctiwz result slot */
    BALL_STK_BIAS = 0x38         /* int-to-double bias slot */
};

/* soccer ball data: colour table (4 floats), int-to-double bias constant, per-scene texture list words */
#define SOCCER_COLOR_TABLE G_SOCCER_COLOR_TABLE
#define SOCCER_BIAS_F64 G_SOCCER_BIAS_F64
#define SOCCER_TEXLIST_TABLE G_SOCCER_TEXLIST_TABLE

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

/* the "make the window if it does not exist yet" step the message widgets share: when the pointer
 * at `slot` is 0, the two size words at `sizeAddr` go to frame +8 and the window is created with
 * TWindowMessage_NewScaledSize(UiLayout_GetWidgetPos(id), frame+8); returns the window */
static u32 msg_window_get(CPUState* ctx, u32 sp, u32 slot, u32 id, u32 sizeAddr, bool reinsert) {
    if (g_u32(ctx, slot) == 0) {
        g_w32(ctx, sp + 8, g_u32(ctx, sizeAddr));
        g_w32(ctx, sp + 0xc, g_u32(ctx, sizeAddr + 4));
        const u32 pos = guest_call(ctx, K_UiLayout_GetWidgetPos, id);
        const u32 w = guest_call(ctx, K_TWindowMessage_NewScaledSize, pos, sp + 8);
        g_w32(ctx, slot, w);
        if (reinsert) {
            setf(ctx, 1, pl(ctx, POOL_F32_NEG_200));
            guest_call(ctx, K_TWindowBase_SetPriorityAndReinsert, w);
        }
    }
    return g_u32(ctx, slot);
}

       /* lfs fD, -off(r2) */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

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

/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word */
static u32 ctiwz(CPUState* c, f64 v, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("drwc: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* lfd: a double from guest memory (two big-endian words) */
static f64 lfd(CPUState* c, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)g_u32(c, a) << 32) | g_u32(c, a + 4);
    return x.d;
}

/* an int through the magic double whose constant sits in guest memory at `bias`: words (0x43300000,
 * v ^ 0x80000000) go to `at`; fsubs(lfd(at), lfd(bias)) */
static f64 bias_mem(CPUState* c, u32 at, u32 v, u32 bias) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v ^ 0x80000000u);
    return fsubs(lfd(c, at), lfd(c, bias));
}

/* the cases of the soccer ball's draw: texture list word at 0x8044F744 + tl, model entry `entry`;
 * drawn twice env-mapped, once back-face culled and once front-face culled */
static void soccer_draw_model(CPUState* ctx, u32 tl, u32 entry) {
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, SOCCER_TEXLIST_TABLE + tl));
    guest_call(ctx, K_Render_CullBackOn);
    u32 m = guest_call(ctx, K_BinModel_GetEntry, g_u32(ctx, SMALL_DATA(SD_BIN_MODELS)), entry);
    guest_call(ctx, K_Nj_DrawObjectEnvMap, m);
    guest_call(ctx, K_Gfx_SetCullFront);
    m = guest_call(ctx, K_BinModel_GetEntry, g_u32(ctx, SMALL_DATA(SD_BIN_MODELS)), entry);
    guest_call(ctx, K_Nj_DrawObjectEnvMap, m);
    guest_call(ctx, K_Render_CullOff);
}

/* Lobby fields (named in readability round 3). */
enum {
    SPLITSEAT_SLOTS = 0x10,   /* u32[4] player slot ids (0xFFFF/neg = unused) in split screen */
};

/* 0x8001E120 PSO3_Lobby_GetNthPlayerSlot (36 instructions): r3 = n. Outside split screen returns the
 * low half of r13-0x5BB8; in split screen walks the 4 words at table+0x10 (table =
 * Global_GetAddr467c10), skipping negative entries and entries equal to 0xFFFF, and returns the low
 * half of the n-th remaining one (0 when there is none). */
void port_Lobby_GetNthPlayerSlot(CPUState* ctx) {
    const s32 n = (s32)ctx->gpr[3];
    s32 count = 0;
    u32 found = 0;
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) == 0) {                            /* SplitScreen_IsActive */
        ctx->gpr[3] = g_u32(ctx, G_GAME_HUD_SEAT) & 0xFFFFu;
        return;
    }
    const u32 tbl = guest_call(ctx, PSO3_Global_GetAddr467c10);
    for (u32 i = 0; i < 4; i++) {
        const u32 v = g_u32(ctx, tbl + SPLITSEAT_SLOTS + 4 * i);
        if ((s32)v < 0 || v == 0xFFFFu) continue;
        if (count == n) found = v & 0xFFFFu;
        count++;
    }
    ctx->gpr[3] = found;
}

/* 0x80028CD8 PSO3_LobbySlot_FillFromEntryThunk (32 instructions): r3 = lobby slot, r4 = entry. Runs
 * LobbySlot_FillFromEntry(slot, entry) (copies the first 0x90 bytes), then copies the next block:
 * bytes +0x90..+0x93 one by one and the words +0x94 .. +0xFC. Returns the slot. */
void port_LobbySlot_FillFromEntryThunk(CPUState* ctx) {
    const u32 slot = ctx->gpr[3], entry = ctx->gpr[4];
    guest_call(ctx, PSO3_LobbySlot_FillFromEntry, slot, entry);
    for (u32 i = 0; i < 4; i++) g_w8(ctx, slot + 0x90 + i, g_u8(ctx, entry + 0x90 + i));
    sc_copy_word_pairs(ctx, slot, entry, 0x90, 13);
    g_w32(ctx, slot + 0xFC, g_u32(ctx, entry + 0xFC));
    ctx->gpr[3] = slot;
}

/* 0x80028D58 PSO3_LobbySlot_FillFromEntry (12 instructions): LobbySlot_CopyFields(slot, entry); returns the slot. */
void port_LobbySlot_FillFromEntry(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    guest_call(ctx, PSO3_LobbySlot_CopyFields, slot, ctx->gpr[4]);
    ctx->gpr[3] = slot;
}

/* 0x80028D88 PSO3_LobbySlot_CopyFields (33 instructions): r3 = dst slot, r4 = src entry. Copies the
 * first 0x90 bytes: words +0 .. +0x88 and bytes +0x8C..+0x8F. */
void port_LobbySlot_CopyFields(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    const u32 w0 = g_u32(ctx, src + 0), w1 = g_u32(ctx, src + 4);
    g_w32(ctx, dst + 0, w0);
    g_w32(ctx, dst + 4, w1);
    sc_copy_word_pairs(ctx, dst, src, 4, 3);
    sc_copy_word_pairs(ctx, dst, src, 0x1C, 13);
    g_w32(ctx, dst + 0x88, g_u32(ctx, src + 0x88));
    for (u32 i = 0; i < 4; i++) g_w8(ctx, dst + 0x8C + i, g_u8(ctx, src + 0x8C + i));
}

/* PSO3_LobbyPlayerEntry_CopyCardRows (original: 0x80092A74, 16 instructions).
 * Copies two card rows (at +0 and +0x24). Args: r3 = dst, r4 = src. Result r3 = dst. */
void port_LobbyPlayerEntry_CopyCardRows(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    guest_call(ctx, K_scrb_CopyCardRow, dst, src);
    guest_call(ctx, K_scrb_CopyCardRow, dst + CARDROW_STRIDE, src + CARDROW_STRIDE);
    ctx->gpr[3] = dst;
}

/* PSO3_LobbyPlayerEntry_CopyCardRow (original: 0x80092AB4, 38 instructions).
 * Copies one card row: the word at +0, then eight card items (+4..+0x20) one by one.
 * Args: r3 = dst, r4 = src. Result r3 = dst. */
void port_LobbyPlayerEntry_CopyCardRow(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    g_w32(ctx, dst, g_u32(ctx, src));
    for (u32 off = CARDROW_FIRST_ITEM; off <= CARDROW_LAST_ITEM; off += 4) guest_call(ctx, K_scrb_CopyCardItem, dst + off, src + off);
    ctx->gpr[3] = dst;
}

/* PSO3_LobbySlot_FillFromEntryThunk2 (original: 0x801139CC, 31 instructions, frame 0x20).
 * Copies a lobby slot: 0x18 word pairs (0xC0 bytes), then 0xD2 sub-records of 0x100 bytes each
 * through FillFromEntryThunk (0x80028CD8). Args: r3 = dst, r4 = src. Result r3 = dst. */
void port_LobbySlot_FillFromEntryThunk2(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    for (u32 off = 0; off < LSLOT_HEADER; off += 8) {
        const u32 a = g_u32(ctx, src + off), b = g_u32(ctx, src + off + 4);
        g_w32(ctx, dst + off, a);
        g_w32(ctx, dst + off + 4, b);
    }
    u32 p = dst + LSLOT_HEADER, q = src + LSLOT_HEADER;
    const u32 end = dst + LSLOT_TOTAL;
    do {
        guest_call(ctx, PSO3_LobbySlot_FillFromEntryThunk, p, q);
        p += LSLOT_RECORD;
        q += LSLOT_RECORD;
    } while (p < end);
    ctx->gpr[3] = dst;
}

/* PSO3_TLobby_ShowEnterBanner(sel) (original: 0x80091CBC, 30 ins): sel 0 -> ClearSavedLogin; 1 ->
 * SaveLoginFields(p + 0x5FC6, p + 0x5FD7, p + 0x5F76) with p = *(r13-0x59B0); 2 -> ClearSavedPassword;
 * anything else nothing. */
void port_TLobby_ShowEnterBanner(CPUState* ctx) {
    s32 sel = (s32)ctx->gpr[3];
    if (sel > 3 || sel < 0) sel = 0;
    if (sel == 0) {
        guest_call(ctx, K_TAdEnterBaseGC_ClearSavedLogin);
    } else if (sel == 1) {
        const u32 p = g_u32(ctx, SMALL_DATA(SD_LOBBY_CTX));
        guest_call(ctx, K_TAdEnterBaseGC_SaveLoginFields, p + LOBBYCTX_LOGIN_FIELD_A, p + LOBBYCTX_LOGIN_FIELD_B, p + LOBBYCTX_LOGIN_FIELD_C);
    } else if (sel == 2) {
        guest_call(ctx, K_TAdEnterBaseGC_ClearSavedPassword);
    }
}

/* PSO3_TLobby_Render() (original: 0x80091DB4, 8 ins): returns MemCard_GetOpState(). */
void port_TLobby_Render(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_MemCard_GetOpState);
}

/* PSO3_Lobby_ShowDisplayWidget_0xd6(text) (original: 0x8009521C, 30 ins): the 0xD6 display window
 * (pointer r13-0x594C, created on demand) gets `text` as a line (mode 3); sets the lobby state
 * r13-0x5998 = 0x17. */
void port_Lobby_ShowDisplayWidget_0xd6(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 text = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    msg_window_get(ctx, sp, SMALL_DATA(SD_WIN_D6), WIDGET_DISPLAY_D6, MSG_SIZE_D6, false);
    guest_call(ctx, K_TWindow_AddLine, g_u32(ctx, SMALL_DATA(SD_WIN_D6)), text, ADDLINE_MODE_DISPLAY);
    g_w32(ctx, SMALL_DATA(SD_LOBBY_STATE), LOBBYST_DISPLAY_D6);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Lobby_ShipListRequestAndShowMenu() (original: 0x800967BC, 48 ins): shows menu widget 6, closes
 * and clears the five lobby windows (r13-0x5948, -0x5944, -0x595C, -0x5960, -0x5958), stores the
 * constant LISADDI(-0x7ff7,0x50A8) at (*(r13-0x59B0) + 0x10000 - 0x23E0), sends the ship-list request
 * (Net_SndA0) and sets the lobby state r13-0x5998 = 7.  Sends a network packet. */
void port_Lobby_ShipListRequestAndShowMenu(CPUState* ctx) {
    guest_call(ctx, K_Lobby_ShowMenuWidget_0xcf, 6);
    static const s32 slots[5] = { -0x5948, -0x5944, -0x595c, -0x5960, -0x5958 };
    for (int i = 0; i < 5; i++) {
        const u32 w = g_u32(ctx, SMALL_DATA(slots[i]));
        if (w != 0) {
            guest_call(ctx, K_Window_Close, w);
            g_w32(ctx, SMALL_DATA(slots[i]), 0);
        }
    }
    g_w32(ctx, g_u32(ctx, SMALL_DATA(SD_LOBBY_CTX)) + 0x10000u - 0x23e0u, LISADDI(-0x7ff7, 0x50a8));
    ctx->gpr[3] = guest_call(ctx, K_Net_SndA0_ShipListRequest, g_u32(ctx, SMALL_DATA(SD_LOBBY_CTX)));
    g_w32(ctx, SMALL_DATA(SD_LOBBY_STATE), LOBBYST_SHIP_LIST);
}

/* the three ShowMenuWidget_0xcf thunks: show menu widget `sel`, then set the lobby state */
/* PSO3_Lobby_ShowMenuWidget_0xcf_Thunk2() (original: 0x80096E54, 11 ins): widget 2, state 0x16. */
void port_Lobby_ShowMenuWidget_0xcf_Thunk2(CPUState* ctx) {
    guest_call(ctx, K_Lobby_ShowMenuWidget_0xcf, 2);
    g_w32(ctx, SMALL_DATA(SD_LOBBY_STATE), LOBBYST_WIDGET_2);
}

/* PSO3_Lobby_ShowMenuWidget_0xcf_Thunk3() (original: 0x80096E80, 11 ins): widget 1, state 1. */
void port_Lobby_ShowMenuWidget_0xcf_Thunk3(CPUState* ctx) {
    guest_call(ctx, K_Lobby_ShowMenuWidget_0xcf, 1);
    g_w32(ctx, SMALL_DATA(SD_LOBBY_STATE), LOBBYST_MENU);
}

/* PSO3_Lobby_ShowMenuWidget_0xcf_Thunk4() (original: 0x80096EAC, 11 ins): widget 0, state 1. */
void port_Lobby_ShowMenuWidget_0xcf_Thunk4(CPUState* ctx) {
    guest_call(ctx, K_Lobby_ShowMenuWidget_0xcf, 0);
    g_w32(ctx, SMALL_DATA(SD_LOBBY_STATE), LOBBYST_MENU);
}

/* PSO3_Lobby_ShowMenuWidget_0xcf(msgId) (original: 0x800988D8, 32 ins): as BuildMessageWithLayout
 * (own size constant) but the line is Text_GetGroup6_Thunk(msgId). */
void port_Lobby_ShowMenuWidget_0xcf(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 id = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    msg_window_get(ctx, sp, SMALL_DATA(SD_WIN_CF), WIDGET_MENU_CF, MSG_SIZE_CF, true);
    const u32 text = guest_call(ctx, K_Text_GetGroup6_Thunk, id);
    ctx->gpr[3] = guest_call(ctx, K_TWindow_AddLine, g_u32(ctx, SMALL_DATA(SD_WIN_CF)), text, ADDLINE_MODE_MENU);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TLobbySoccerBall_DrawShadow(this) (original: 0x800C2000, 70 ins): the ball's ground shadow.
 * Finds the ground triangle under the ball (csnVectorUnderUseBuffer(this+0x38, this+0x120, 0x15));
 * with a hit, copies the 6-float record into the frame, scales the shadow by 1/(distance + c)
 * (clamped), tints with the particle RGBA (the 0x804A0660 / 0x8053D370 colour pair is swapped around
 * the draw) and draws the fogged billboard sprite. */
void port_TLobbySoccerBall_DrawShadow(CPUState* ctx) {
    enum { FRAME = 0x50 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 hit = guest_call(ctx, K_csnVectorUnderUseBuffer, self + SOCCER_POS, self + SOCCER_GROUND_PROBE, 0x15);
    if (hit != 0) {
        const u32 rec = g_u32(ctx, hit + 4);
        for (u32 k = 0; k < 6; k++) stfs(ctx, sp + SHD_STK_TRI + 4 * k, lfs(ctx, rec + 4 * k));
        guest_call(ctx, K_Nj_Vec3_Distance, sp + SHD_STK_TRI, self + SOCCER_POS);
        const f64 f0 = pl(ctx, POOL_F32_1_0);
        const f64 f2 = pl(ctx, POOL_SHADOW_SCALE);
        const f64 f1 = fadds(f0, ctx->fpr[1]);
        const f64 f31 = fdivs(f2, f1);
        const f64 g0 = fadds(pl(ctx, POOL_SHADOW_BASE), f31);
        stfs(ctx, sp + SHD_STK_SIZE, g0);
        stfs(ctx, sp + SHD_STK_SIZE + 4, g0);
        stfs(ctx, sp + SHD_STK_SIZE + 8, g0);
        guest_call(ctx, K_TParticleCtrl_CopyRgba, G_GAME_RSTATE_BASE, G_NJ_ENV_VALUE);
        f64 s = fmadds(ctx, pl(ctx, POOL_F32_2_0), f31, pl(ctx, POOL_F32_0_5));
        const f64 lim = pl(ctx, POOL_F32_1_0);
        if (s >= lim) s = lim;                          /* fcmpo + cror: > or ==; NaN keeps s */
        setf(ctx, 1, s);
        guest_call(ctx, K_Sprite_DrawBillboardedFogged, self, sp + SHD_STK_TRI, sp + SHD_STK_AUX, 0, sp + SHD_STK_SIZE);
        guest_call(ctx, K_TParticleCtrl_CopyRgba, G_NJ_ENV_VALUE, G_GAME_RSTATE_BASE);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TLobbySoccerBall_Render(this) (original: 0x800C23D0, 279 ins): the lobby soccer ball.  Derives
 * the ball's roll from its velocity (+0x344 vector, length -> angle / distance), advances the spin
 * angles (+0x334 yaw and +0x338 pitch step by S16_StepToward, +0x5C roll by length * pool), then draws
 * the ball model (texture list chosen by the scene halfword 0x804A2480 + 0x48: 0,1,2,3,6) env-mapped
 * twice (back / front culled) with constant material from the frame colour block, and finally its
 * shadow.  Globals r13-0x3194/-0x319C/-0x31A0 are saved at r13-0x58A8/-0x58A4/-0x58A0 and restored. */
void port_TLobbySoccerBall_Render(CPUState* ctx) {
    enum { FRAME = 0x60 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 SCENE = G_SCENE;
    for (u32 k = 0; k < 4; k++) g_w32(ctx, sp + BALL_STK_COLOR + 4 * k, g_u32(ctx, SOCCER_COLOR_TABLE + 4 * k));
    guest_call(ctx, K_Vec3_Copy, sp + BALL_STK_POS, self + SOCCER_POS);
    {
        const f64 f1 = pl(ctx, POOL_F32_2_0), f0 = pl(ctx, POOL_F32_10_0), f3 = lfs(ctx, SCENE + 0x1c), f2 = lfs(ctx, sp + BALL_STK_POS + 4);
        f64 t = fmuls(f1, f3);
        t = fdivs(t, f0);
        t = fsubs(f3, t);
        t = fadds(f2, t);
        stfs(ctx, sp + BALL_STK_POS + 4, t);
    }
    stfs(ctx, sp + BALL_STK_COLOR, g_s32(ctx, self + BALL_STOPPED) != 0 ? pl(ctx, POOL_F32_0_0) : pl(ctx, POOL_F32_NEG_0_75));
    guest_call(ctx, K_Vec3_Copy, sp + BALL_STK_VEL, self + SOCCER_VELOCITY);
    stfs(ctx, sp + BALL_STK_VEL_Y, pl(ctx, POOL_F32_0_0));
    guest_call(ctx, K_Nj_Vec3_Length, sp + BALL_STK_VEL);
    const f64 len = ctx->fpr[1];                                   /* f31 */
    guest_call(ctx, K_AngleAndDistB, sp + BALL_STK_VEL, self + SOCCER_ROLL_ANGLE, self + SOCCER_ROLL_DIST);
    g_w32(ctx, self + BALL_SPIN_YAW, g_u32(ctx, self + BALL_SPIN_YAW) & 0xFFFF);
    const f64 zero = pl(ctx, POOL_F32_0_0);
    g_w32(ctx, self + SOCCER_ROLL_ANGLE, g_u32(ctx, self + SOCCER_ROLL_ANGLE) & 0xFFFF);
    if (zero != len) {                                             /* fcmpu: NaN counts as different */
        guest_call(ctx, K_Nj_Vec3_Normalize, sp + BALL_STK_VEL);
        guest_call(ctx, K_Vec3_Copy, self + SOCCER_DIR, sp + BALL_STK_VEL);
    } else {
        guest_call(ctx, K_Vec3_Copy, sp + BALL_STK_VEL, self + SOCCER_DIR);
    }
    guest_call(ctx, K_Nj_PushMatrixFrom, G_NJ_ENVMAP_MATRIX);
    guest_call(ctx, K_Nj_RotateY, 0, 0x4000);
    guest_call(ctx, K_Nj_CalcPoint, 0, sp + BALL_STK_VEL, sp + BALL_STK_VEL);
    guest_call(ctx, K_Nj_PopMatrixN, 1);
    g_w32(ctx, G_GAME_SAVED_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE));
    guest_call(ctx, K_TParticleCtrl_CopyRgba, G_GAME_RSTATE_BASE, G_NJ_ENV_VALUE);
    {
        const u32 a = g_u32(ctx, G_NJ_RENDER_MODE), b = g_u32(ctx, G_NJ_CONST_ATTR_A), c = g_u32(ctx, G_NJ_CONST_ATTR_B);
        g_w32(ctx, SMALL_DATA(SD_SAVED_ATTR_A), b);
        g_w32(ctx, SMALL_DATA(SD_SAVED_ATTR_B), c);
        g_w32(ctx, G_NJ_RENDER_MODE, a | 0x821);
    }
    guest_call(ctx, K_Nj_SetConstantAttr, 0xFFFFFFFFu, 0x800);
    {
        /* speed = (int)(pool(-0x6A54) * (pool(-0x6A50) * len)), re-read as a single */
        const f64 f0 = fmuls(pl(ctx, POOL_ROLL_UNIT), len);
        g_w32(ctx, sp + BALL_STK_BIAS, 0x43300000u);
        const f64 f1 = fmuls(pl(ctx, POOL_ANGLE_PER_DEG), f0);
        const u32 n = ctiwz(ctx, f1, sp + BALL_STK_CVT);
        const f64 f1b = bias_mem(ctx, sp + BALL_STK_BIAS, n, SOCCER_BIAS_F64);
        if (pl(ctx, POOL_F32_0_0) != f1b) {
            const u32 r29 = ctiwz(ctx, f1b, sp + BALL_STK_BIAS);
            const u32 yaw = guest_call(ctx, K_S16_StepToward, g_u32(ctx, self + BALL_SPIN_YAW), g_u32(ctx, self + SOCCER_ROLL_ANGLE), r29);
            g_w32(ctx, self + BALL_SPIN_YAW, yaw);
            const u32 pit = guest_call(ctx, K_S16_StepToward, g_u32(ctx, self + BALL_SPIN_PITCH), g_u32(ctx, self + SOCCER_ROLL), r29);
            g_w32(ctx, self + BALL_SPIN_PITCH, pit);
        }
    }
    {
        const f64 f0 = fmuls(pl(ctx, POOL_ROLL_SCALE), len);
        const u32 r4 = g_u32(ctx, self + SOCCER_ROLL);
        const f64 f1 = fmuls(pl(ctx, POOL_ANGLE_PER_DEG), f0);
        const u32 add = ctiwz(ctx, f1, sp + BALL_STK_BIAS);
        g_w32(ctx, self + SOCCER_ROLL, r4 + add);
    }
    guest_call(ctx, K_Nj_PushMatrixFrom, 0);
    guest_call(ctx, K_Nj_TranslateV, 0, sp + BALL_STK_POS);
    {
        const f64 s = fmuls(pl(ctx, POOL_BALL_SCALE), lfs(ctx, SCENE + 0x1c));
        setf(ctx, 1, s); setf(ctx, 2, s); setf(ctx, 3, s);
        guest_call(ctx, K_Nj_Scale, 0);
    }
    guest_call(ctx, K_Nj_SetConstantMaterial, sp + BALL_STK_COLOR);
    guest_call(ctx, K_Nj_Vec3_LengthSq, sp + BALL_STK_VEL);
    if (ctx->fpr[1] != pl(ctx, POOL_F32_0_0))
        guest_call(ctx, K_Sub_80387280, 0, sp + BALL_STK_VEL, g_u32(ctx, self + BALL_SPIN_PITCH));
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + BALL_SPIN_YAW));
    if (g_u32(ctx, SMALL_DATA(SD_BIN_MODELS)) != 0) {                            /* (0x8044F744 itself is never 0) */
        switch (g_u16(ctx, SCENE + 0x48)) {
        case 0: soccer_draw_model(ctx, 0x00, 3); break;
        case 1: soccer_draw_model(ctx, 0x04, 0); break;
        case 2: soccer_draw_model(ctx, 0x08, 0); break;
        case 3: soccer_draw_model(ctx, 0x0c, 0); break;
        case 6: soccer_draw_model(ctx, 0x18, 2); break;
        default: break;
        }
    }
    guest_call(ctx, K_Nj_SetConstantMaterial, G_GAME_FIGURE_BASE_MATERIAL);
    guest_call(ctx, K_Nj_PopMatrixN, 1);
    g_w32(ctx, G_NJ_CONST_ATTR_A, g_u32(ctx, SMALL_DATA(SD_SAVED_ATTR_A)));
    g_w32(ctx, G_NJ_CONST_ATTR_B, g_u32(ctx, SMALL_DATA(SD_SAVED_ATTR_B)));
    guest_call(ctx, K_TParticleCtrl_CopyRgba, G_NJ_ENV_VALUE, G_GAME_RSTATE_BASE);
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
    guest_call(ctx, K_TLobbySoccerBall_DrawShadow, self);
    port_frame_leave(ctx, FRAME);
}
