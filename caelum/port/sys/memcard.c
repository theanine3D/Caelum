/* memcard.c - sys: 44 port(s), split out of hand_drwc.c, hand_scrb.c, hand_scrc.c, hand_scrd.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "pso_build.h"
#include "port.h"

#include "layout.h"

/* (array, ctor, dtor, elemSize, count) */

/* ---- sizes / objects ---- */
#define MC_SECTOR_SIZE 0x2000u        /* bytes per memory-card sector (the only supported size) */
#define SC_SAVE_IMAGE_SIZE 0x194B0u   /* the 7-slot save image: lis 2, addi -0x6b50 */

/* the globals of the memory-card operation */
#define MC_STATE      SMALL_DATA(-0x53F8)   /* operation state 0..0x17 (0 = idle) */

#define MC_BUSY       G_QVM_G_WRITING   /* set while a card operation is in flight */

#define MC_HANDLE_A   G_CARD_CHAR_SLOT   /* card slot handle of the character file operations */

#define MC_HANDLE_B   G_MC_HANDLE_B   /* card slot handle of the guild-card operations */

#define MC_HANDLE_C   G_MC_HANDLE_C   /* card slot handle of the system-file operations */

#define MC_PENDING    SMALL_DATA(-0x53C8)   /* a second read is queued after the current one */

#define MC_ACTIVE_SLOT G_MC_ACTIVE_SLOT  /* s8, -1 = none */
#define MC_CHAN_FLAGS SMALL_DATA(-0x5550)   /* per-channel card op bits: 0x04 slot mounted, 0x10 write open, 0x40 read open, 0x400 error latched */
#define MC_ERROR SMALL_DATA(-0x553C)   /* game error code of the last card operation (negative) */
#define MC_SAVE_IMAGE G_SAVE_BLOCK_A_8057CB08   /* the loaded 7-slot save image */
#define MC_CARD_OBJ G_MC_CARD_OBJ   /* card/slot object (+0x118 seed, +0x11C channel s8, +0x128 cached system id) */
#define MC_GUILDCARD_OBJ G_CARD_CHAR_IMAGE   /* guild card object */
#define MC_GAMEDATA_PTR G_SAVE_GAMEDATA_COPY_8057CB14   /* game data pointer */
#define MC_IDENTITY_BUF G_SAVE_IDENTITY_COPY_8057CB10   /* local identity buffer (0x41C bytes) */
#define MC_SLOT_ACTIVE_FLAG SMALL_DATA(-0x541F)   /* byte: 1 when the guild card came from the active slot */
#define MC_SAVE_SRC G_CARD_READ_SIZE   /* source record of the save image (image at +0x2048) */
#define MC_GUILDCARD_SIZE G_CARD_FILE_BUF   /* size argument of the guild card read */
#define MC_SYSTEM_SIZE G_MC_SYSTEM_SIZE   /* size argument of the system file read */
#define REC_CLEAR4B G_REC_CLEAR4B   /* 4-byte record cleared by Record_Clear4B */

  /* (size) -> block or 0 */
static const u32 K_scrb_SysFree        = PSO3_SysFree_8002C634;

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

static const u32 K_scrb_ClearCardEventData = PSO3_ClearCardEventData;

static const u32 K_scrb_ClearCardEventDataThunk = PSO3_ClearCardEventData_Thunk;

/* ======================================================================================
 * Section 4: vectors, movie object, battle / game-data helpers, keyboard text, pad state
 * (0x8009F624..0x800C9FE0)
 * ====================================================================================== */

static const u32 K_scrb_SysAlloc           = PSO3_SysAlloc_8002C654;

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

  /* (channel, &8 bytes) */
static const u32 K_scrb_MemCard_Probe      = PSO3_MemCard_Probe;

  /* (channel) -> 1 when a card is present */
static const u32 K_scrb_MemCard_Mount      = PSO3_MemCard_Mount;

static const u32 K_scrb_MemCard_FinishAndClose = PSO3_MemCard_FinishAndClose;

static const u32 K_scrb_MemCard_OpenByName = PSO3_MemCard_OpenByName;

  /* (channel, name, flag) -> 0 on success */
static const u32 K_scrb_MemCard_ReadFile   = PSO3_MemCard_ReadFile;

  /* (channel, name, size) */
static const u32 K_scrb_MemCard_GetOpState = PSO3_MemCard_GetOpState;

static const u32 K_scrb_GetGlobalByte5E38  = PSO3_GetGlobalByte5E38;

static const u32 K_scrb_Global_Set4AEC     = PSO3_Global_Set4aec;

static const u32 K_scrb_Global_Set53C4     = PSO3_Global_Set53c4;

static const u32 K_scrb_SaveSlot_IsUsed    = PSO3_SaveSlot_IsUsed;

  /* (slot array, index) */
static const u32 K_scrb_Scene_GetCurrent   = PSO3_Scene_GetCurrent_8000E9C8;

static const u32 K_scrb_STR_CardName1      = G_STR_CARD_NAME1;

  /* first card file name checked by Verify */
static const u32 K_scrb_STR_CardGuild      = G_STR_CARD_GUILD;

  /* guild card file name */
static const u32 K_scrb_STR_CardGuildFallback = G_STR_CARD_GUILD_FALLBACK;

  /* character file name */
static const u32 K_scrb_STR_CardSystem     = G_STR_CARD_SYSTEM;

  /* system file name */
static const u32 K_scrb_SLOT_STRIDE        = 0x39B4u;

/* the save image: u32 header word, then 7 character slots of 0x39B4 bytes starting at +4 */
enum { SAVEIMG_FIRST_SLOT = 0x04, SAVEIMG_SLOT_COUNT = 7 };

/* trailing words of the save image that SaveImage_Copy copies after the slots (offsets are the
 * `base` arguments of scrb_copy_pairs: the first copied word is at base + 4) */
enum { SAVEIMG_TAIL_A = 0x193EC, SAVEIMG_TAIL_WORD_B = 0x19428, SAVEIMG_TAIL_C = 0x19428, SAVEIMG_TAIL_LAST = 0x194AC };

/* one character slot (0x39B4 bytes) */
enum {
    SLOT_GAMEDATA = 0x41C,       /* embedded game data (0x358C bytes) */
    SLOT_INFO_NAME = 0x374,      /* address returned as the first word of the char-info record */
    SLOT_INFO_B = 0x368,         /* word copied to the second word of the char-info record */
    SLOT_INFO_C = 0x39AC,        /* word copied to the third word of the char-info record */
};

/* the game data object (offsets relative to its own start, i.e. slot + SLOT_GAMEDATA) */
enum { GAMEDATA_DECKREFS = 0x450, GAMEDATA_SUBOBJ = 0x4B0 };

/* one deck-reference slot (0x18 bytes) */
enum { DECKREF_SIZE = 0x18, DECKREF_COUNT = 4, DECKREF_HALF_A = 0x14, DECKREF_HALF_B = 0x16 };

/* the character file block (0xE28C bytes, "struct D2C8"): the word pairs SaveSlot_Copy copies after the
 * lobby slot, and the word at +0xE288 that seeds the cipher of the tail */
enum { CHARFILE_PAIRS_FIRST = 0xD2C4, CHARFILE_PAIRS_LAST = 0xE27C, CHARFILE_WORD_A = 0xE284, CHARFILE_CRYPT_SEED = 0xE288 };

/* the card manager object (SMALL_DATA(-0x5404); same names as sys/ccentry_counter_sequence.c) */
enum { CARDMGR_SEED = 0x118, CARDMGR_FLAG_BYTE = 0x11C, CARDMGR_SYSTEM_WORD = 0x128 };

/* the relocatable file record (REL_*, same names as rules/rules.c) and its relocation header */
enum { REL_BASE = 0x1C, REL_ENTRY = 0x24, RELHDR_COUNT = 0x04, RELHDR_ENTRY_OFFSET = 0x10, RELHDR_INDEXES = 0x20 };

/* card event record (0x1C bytes, EVT_STRIDE as in battle/ply_motion_pool.c): the word at +0xC is -1 when empty */
enum { CARDEVT_WORD0C = 0x0C, CARDEVT_WORD10 = 0x10 };

/* the character record: the 30 card event records start at +4, the card rows at +0x3C0
 * (names as in sys/obj_player_65.c / battle/ply_motion_pool.c) */
enum { CHARREC_EVENTS = 0x04, CHARREC_CARD_ROWS = 0x3C0, EVT_STRIDE = 0x1C, EVT_COUNT_THUNK3 = 0x1E };

/* identity block (first 0x41C bytes of a slot), game data object and the card file */
enum {
    SLOT_IDENTITY_SIZE = 0x41C, SLOT_WORD_36C = 0x36C,
    GAMEDATA_WORD_448 = 0x448, GAMEDATA_WORD = 0x44C, SAVE_GAMEDATA_SIZE = 0x358C,
    CARDFILE_HEADER_SIZE = 0x2048     /* the slot array follows this header in the card file */
};

/* stack slots (offsets from sp) of Mount / ReadFileImpl */
enum {
    MOUNT_SECTOR_SIZE = 0x08, MOUNT_MEM_SIZE = 0x0C,
    SYSID_OUT = 0x08,
    READ_SIZE = 0x08, READ_CARDSTAT = 0x0C, READ_CARDSTAT_LENGTH = 0x2C
};

/* game error codes left in MC_ERROR by the card routines */
enum {
    MCERR_NO_CARD = -0xFF,        /* no card present */
    MCERR_WRONG_SECTOR = -0xDF,   /* sector size is not MC_SECTOR_SIZE */
    MCERR_NEEDS_REPAIR = -0xFD,   /* recoverable card error */
    MCERR_FAILED = -0xFB,         /* open / mount failed, or no such file */
    MCERR_FILE_DAMAGED = -0xBF,   /* file found but its icon address is -1 */
    MCERR_MOUNT_FAILED = -0x7F,
    MCERR_WRONG_DEVICE = -0x7D,
    MCERR_BUSY = -1,
};

/* CARD directory */
enum { MC_DIR_ENTRIES = 0x7F, MC_NAME_LEN = 0x20 };

/* stack slots of the card routines */
enum {
    STK_PROBE_SECTOR = 0x08,      /* CARDProbeEx out: sector size */
    STK_PROBE_MEMSIZE = 0x0C,     /* CARDProbeEx out: memory size */
    STK_CARDSTAT = 0x08,          /* CARDStat of the directory entry (name at +0) */
    STK_CARDSTAT_GAMECODE = 0x30, /* its 4-byte game code */
    STK_CARDSTAT_ICONADDR = 0x38, /* its icon address */
};

/* ======================================================================================
 * Section 7: memory card probe / open / read / close, pvm loading, save decryption
 * (0x800FA1BC..0x80118FA4)
 * ====================================================================================== */

static const u32 K_scrb_CardFileInfo       = G_CARD_FILE_INFO;

  /* CARDFileInfo of the file being worked on (+4 = file number) */
static const u32 K_scrb_CardStatBuf        = G_CARD_STAT_BUF;

  /* CARDStat written back by CARDSetStatus */
static const u32 K_scrb_MemCard_MountSlot  = PSO3_MemCard_MountSlot;

  /* (channel) -> 0 on success */
static const u32 K_scrb_CARDGetResultCode  = SDK_CARDGetResultCode;

static const u32 K_scrb_CARDProbeEx        = SDK_CARDProbeEx;

static const u32 K_scrb_CARDClose          = SDK_CARDClose;

static const u32 K_scrb_CARDGetStatus      = SDK_CARDGetStatus;

  /* (channel, file no, CARDStat*) */
static const u32 K_scrb_CARDSetStatus      = SDK_CARDSetStatus;

  /* (channel, file no, CARDStat*) */
static const u32 K_scrb_GameCodeA          = G_GAME_CODE_A;

  /* 4-byte game codes whose files are skipped */
static const u32 K_scrb_GameCodeB          = G_GAME_CODE_B;

static const u32 K_scrb_V2Crypt_Init       = PSO3_V2Crypt_Init;

  /* (crypt state, seed) */
static const u32 K_scrb_V2Crypt_Crypt      = PSO3_V2Crypt_Crypt;

  /* (state, buffer, bytes) */
static const u32 K_scrb_LFG_Init           = PSO3_LFG_Init;

static const u32 K_scrb_LFG_DecryptBuffer  = PSO3_LFG_DecryptBuffer;

  /* (state, src, dst, bytes) */
static const u32 K_scrb_LFG_DecryptInPlace = PSO3_LFG_DecryptInPlace;

  /* (state, buffer, bytes) */
static const u32 K_scrb_CryptState         = G_CRYPT_STATE;

  /* cipher state used for save files */
static const u32 K_scrb_CryptSeeds         = G_CRYPT_SEEDS;

  /* (buffer, bytes) */
static const u32 K_scrb_GetGlobal5404_Field118 = PSO3_GetGlobal5404_Field118;

static const u32 K_scrb_CharFile_BytesGC   = 0xE28Cu;

      /* size of a decrypted guild-card block */
static const u32 K_scrb_SaveImage_Bytes    = 0x194B0u;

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

static const u32 K_scrc_SysAlloc     = PSO3_SysAlloc_8002C654;

  /* (p) */
static const u32 K_scrc_ConstructArray = SDK___construct_array;

static const u32 K_scrc_StopAllRumble  = PSO3_Pad_StopAllRumble;

   /* PSO3_Pad_StopAllRumble () */
static const u32 K_scrc_CardFinish     = PSO3_MemCard_FinishAndClose;

   /* PSO3_MemCard_FinishAndClose (handle) -> 0 when done */
static const u32 K_scrc_SetFFFF        = PSO3_Global_SetFFFF;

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

static const u32 K_MemCard_OpenByName  = PSO3_MemCard_OpenByName;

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

static const u32 K_SaveImage_GetBase   = PSO3_SaveImage_GetBase;

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

static const u32 K_Global_SetHalf5da0 = PSO3_Global_SetHalf5da0_800C732C;

static const u32 K_Gx_SetFullViewportScissor = PSO3_Gx_SetFullViewportScissor;

static const u32 K_Gx_SetSplitViewport = PSO3_Gx_SetSplitViewport;

static const u32 K_Lobby_GetNthPlayerSlotFog_Thunk = PSO3_Lobby_GetNthPlayerSlotFog_Thunk;

static const u32 K_ObjLayer5070_UpdateLocked = PSO3_ObjLayer5070_UpdateLocked;

static const u32 K_ObjList_Draw = PSO3_ObjList_Draw_80133834;

static const u32 K_ObjList_PreUpdate_Stub = PSO3_ObjList_PreUpdate_Stub_80133498;

static const u32 K_ObjList_Present = PSO3_ObjList_Present_80133440;

static const u32 K_Pad_Update = PSO3_Pad_Update_800C97E8;

static const u32 K_SplitScreen_IsActive = PSO3_SplitScreen_IsActive_800C64F0;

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

/* PowerPC slw: shift amounts of 32..63 give 0 */
static inline u32 scrb_slw(u32 v, u32 n) { return (n & 0x20) ? 0 : v << (n & 0x1F); }

/* copy `n` pairs of words, the pair k being the words at base+4+8k and base+8+8k (the PowerPC
 * lwz / lwzu loop of the original; both are read before either is written) */
static void scrb_copy_pairs(CPUState* ctx, u32 dst, u32 src, u32 base, u32 n) {
    for (u32 k = 0; k < n; k++) {
        const u32 o = base + 4 + 8 * k;
        const u32 a = g_u32(ctx, src + o), b = g_u32(ctx, src + o + 4);
        g_w32(ctx, dst + o, a);
        g_w32(ctx, dst + o + 4, b);
    }
}

static void scrb_copy_word(CPUState* ctx, u32 dst, u32 src, u32 off) {
    g_w32(ctx, dst + off, g_u32(ctx, src + off));
}

static int scrb_card_class(s32 rc) {
    switch (rc) {
    case -0x0A: case 0: return CARDC_DONE;
    case -0x0E: case -1: return CARDC_BUSY;
    case -5: return CARDC_BROKEN;
    case -2: return CARDC_WRONG;
    default: return CARDC_OTHER;
    }
}

/* run the card operation state machine until it is idle (MC_PENDING marks "pumping") */
static void scrb_pump_card_ops(CPUState* ctx) {
    for (;;) {
        const u32 state = guest_call(ctx, K_scrb_MemCard_GetOpState);
        if (state == 0) break;
        guest_call(ctx, PSO3_MemCard_OpStateMachine_8011A13C, state);                           /* MemCard_OpStateMachine */
    }
}

   /* PSO3_Global_SetFFFF () */

/* the idle tail every finished operation shares: state 0, busy flag 0 */
static void mc_finish(CPUState* ctx) {
    g_w32(ctx, MC_STATE, 0);
    g_w32(ctx, MC_BUSY, 0);
}

/* the same, with the global at r13-0x4AEC set to 0xFFFF in between */
static void mc_finish_ffff(CPUState* ctx) {
    g_w32(ctx, MC_STATE, 0);
    guest_call(ctx, K_scrc_SetFFFF);
    g_w32(ctx, MC_BUSY, 0);
}

/* the six memory-card file probes: MemCard_OpenByName(0, name, 1) == -0xBF means "not found" */
static u32 card_file_missing(CPUState* ctx, u32 name) {
    return (s32)guest_call(ctx, K_MemCard_OpenByName, 0, name, 1) == -0xBF ? 1 : 0;
}

static u32 card_file_present(CPUState* ctx, u32 name) {
    return guest_call(ctx, K_MemCard_OpenByName, 0, name, 1) == 0 ? 1 : 0;
}

/* the function pointer at vtable offset `off` of the object (its vtable pointer sits at +0x18) */
static u32 vfn(CPUState* c, u32 obj, u32 off) { return g_u32(c, g_u32(c, obj + TOBJ_VTABLE) + off); }

/* PSO3_Record_ApplyPointerRelocs (original: 0x8004D2E0, 21 instructions, leaf).
 * Rebases the pointer words listed in a relocation header. The header (r4) has a count at +4, the
 * root object offset at +0x10 and, from +0x20, `count` u16 delta-coded word indexes: each index
 * (times 4) is added to a running address that starts at the base (record +0x1C); the word there
 * gets the base added. Stores base + root offset at +0x24 of the record.
 * Args: r3 = file record, r4 = relocation header. Result r3 = pointer to the root object. */
void port_Record_ApplyPointerRelocs(CPUState* ctx) {
    const u32 rec = ctx->gpr[3], hdr = ctx->gpr[4];
    const u32 count = g_u32(ctx, hdr + RELHDR_COUNT);
    const u32 base = g_u32(ctx, rec + REL_BASE);
    u32 addr = base;
    for (u32 i = 0; i < count; i++) {
        addr += (g_u16(ctx, hdr + RELHDR_INDEXES + 2 * i) << 2) & 0x3FFFCu;
        g_w32(ctx, addr, g_u32(ctx, addr) + g_u32(ctx, rec + REL_BASE));
    }
    const u32 root_off = g_u32(ctx, hdr + RELHDR_ENTRY_OFFSET);
    g_w32(ctx, rec + REL_ENTRY, root_off + g_u32(ctx, rec + REL_BASE));
    ctx->gpr[3] = g_u32(ctx, rec + REL_ENTRY);
    ctx->gpr[4] = root_off;
}

/* PSO3_ClearCardEventData (original: 0x800697E4, 19 instructions, leaf).
 * Zeroes a card event record: bytes 0..11 and the word at +0x10, sets the word at +0xC to -1.
 * Args: r3 = record. */
void port_ClearCardEventData(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    for (u32 i = 0; i < 6; i++) g_w8(ctx, p + i, 0);
    g_w32(ctx, p + CARDEVT_WORD10, 0);
    for (u32 i = 6; i < 12; i++) g_w8(ctx, p + i, 0);
    g_w32(ctx, p + CARDEVT_WORD0C, 0xFFFFFFFFu);
    ctx->gpr[4] = 0;
    ctx->gpr[5] = 0;
}

/* PSO3_SlotData_Init (original: 0x80099548, 22 instructions, frame 0x20).
 * Constructs the two card-item arrays at +0x3C0, then clears 30 card event records of 0x1C bytes
 * starting at +4. Args: r3 = this. Result r3 = this. */
void port_SlotData_Init(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_ConstructArrayViaThunk18, self + CHARREC_CARD_ROWS);
    for (u32 i = 0; i < EVT_COUNT_THUNK3; i++) guest_call(ctx, K_scrb_ClearCardEventDataThunk, self + CHARREC_EVENTS + EVT_STRIDE * i);
    ctx->gpr[3] = self;
}

/* PSO3_ClearCardEventData_Thunk (original: 0x800995A0, 17 instructions).
 * Resets a card event slot: byte0 = 0, byte1 = 0xFF, word +4 = 0, bytes 2,3 = 0, then clears the
 * data record at +8. Args: r3 = slot. */
void port_ClearCardEventData_Thunk(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    g_w8(ctx, p, 0);
    g_w8(ctx, p + 1, 0xFF);
    g_w32(ctx, p + 4, 0);
    g_w8(ctx, p + 3, 0);
    g_w8(ctx, p + 2, 0);
    guest_call(ctx, K_scrb_ClearCardEventData, p + 8);
}

/* PSO3_MemCard_GetSerial (original: 0x800F9420, 11 instructions).
 * Clears the two words at r4 and asks the card (channel r3) for its serial number into them.
 * Args: r3 = channel, r4 = 8-byte output. Result r3 = CARD result code. */
void port_MemCard_GetSerial(CPUState* ctx) {
    const u32 chan = ctx->gpr[3], out = ctx->gpr[4];
    g_w32(ctx, out + 4, 0);
    g_w32(ctx, out, 0);
    ctx->gpr[3] = guest_call(ctx, SDK_CARDGetSerialNo, chan, out);
}

/* PSO3_MemCard_Mount (original: 0x800F9578, 136 instructions, frame 0x20).
 * Mounts and checks the memory card of channel r3. Polls the card until it answers (blocking),
 * mounts the slot when needed, runs CARDCheckAsync and maps the CARD result to a game error code in
 * SMALL_DATA(-0x553C) (-0x7D no card / wrong device, -0x7F mount failed, -0xFD recoverable card error,
 * -0xFF no card present after check, -0xDF anything else).
 * Args: r3 = channel. Result r3 = 1 when the card may be used (also with a recoverable error), 0 else.
 * Host effect: CARD API polling loops (does not terminate while the card stays busy). */
void port_MemCard_Mount(CPUState* ctx) {
    const u32 chan = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 ERR = MC_ERROR;
    u32 result;
    s32 rc;
    if ((g_u32(ctx, MC_CHAN_FLAGS) & scrb_slw(0x400, chan)) != 0) {
        rc = (s32)guest_call(ctx, SDK_CARDGetResultCode, chan);
        if (rc == -5 || rc == -2) {
            g_w32(ctx, ERR, (u32)(rc == -2 ? -0x7D : -0x7F));
            result = 0;
            goto done;
        }
    }
    do {
        rc = (s32)guest_call(ctx, SDK_CARDProbeEx, chan, sp + MOUNT_MEM_SIZE, sp + MOUNT_SECTOR_SIZE);
    } while (rc == -1);
    if (rc == -2) { g_w32(ctx, ERR, (u32)-0x7D); result = 0; goto done; }
    if (g_s32(ctx, sp + MOUNT_SECTOR_SIZE) != (s32)MC_SECTOR_SIZE) { g_w32(ctx, ERR, (u32)-0xDF); result = 0; goto done; }
    if ((g_u32(ctx, MC_CHAN_FLAGS) & scrb_slw(4, chan)) == 0) {
        guest_call(ctx, PSO3_MemCard_MountSlot, chan);                          /* MountSlot */
        const u32 last = guest_call(ctx, PSO3_MemCard_GetLastStatus, chan);         /* GetLastStatus */
        if (last == 0xFFFFFF81u) { g_w32(ctx, ERR, (u32)-0x7F); result = 0; goto done; }
    }
    do {
        rc = (s32)guest_call(ctx, SDK_CARDCheckAsync, chan, 0);
    } while (rc == -1);
    if (rc == 0) {
        for (;;) {
            rc = (s32)guest_call(ctx, SDK_CARDGetResultCode, chan);
            if (rc == -5 || rc == -0x80) { g_w32(ctx, ERR, (u32)-0x7F); result = 0; break; }
            if (rc == -3) { g_w32(ctx, ERR, (u32)-0xFF); result = 0; break; }
            if (rc == 0) { result = 1; break; }
            if (rc == -0xD || rc == -6) { g_w32(ctx, ERR, (u32)-0xFD); result = 1; break; }
        }
    } else if (rc == -5 || rc == -0x80) {
        g_w32(ctx, ERR, (u32)-0x7D); result = 0;
    } else if (rc == -0xD || rc == -6) {
        g_w32(ctx, ERR, (u32)-0xFD); result = 1;
    } else if (rc == -3) {
        g_w32(ctx, ERR, (u32)-0xFF); result = 0;
    } else {
        g_w32(ctx, ERR, (u32)-0xDF); result = 0;
    }
done:
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_SaveSlot_Copy (original: 0x80113944, 34 instructions).
 * Copies a whole save slot: the word at +0, the lobby slot (+4, through FillFromEntryThunk2), then
 * the words +0xD2C4..+0xE288. Args: r3 = dst, r4 = src. Result r3 = dst. */
void port_SaveSlot_Copy(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    g_w32(ctx, dst, g_u32(ctx, src));
    guest_call(ctx, PSO3_LobbySlot_FillFromEntryThunk2, dst + 4, src + 4);
    for (u32 off = CHARFILE_PAIRS_FIRST; off <= CHARFILE_PAIRS_LAST; off += 8) {               /* 0x1F8 word pairs */
        const u32 a = g_u32(ctx, src + off), b = g_u32(ctx, src + off + 4);
        g_w32(ctx, dst + off, a);
        g_w32(ctx, dst + off + 4, b);
    }
    g_w32(ctx, dst + CHARFILE_WORD_A, g_u32(ctx, src + CHARFILE_WORD_A));
    g_w32(ctx, dst + CHARFILE_CRYPT_SEED, g_u32(ctx, src + CHARFILE_CRYPT_SEED));
    ctx->gpr[3] = dst;
}

/* PSO3_MemCard_ClearActiveSlot (original: 0x801140BC, 26 instructions).
 * Resets both card disk-id copies, the active-slot byte (-1) and word, and mirrors the word at
 * +0x118 of the object SMALL_DATA(-0x5404) into both words at 0x804A7D28. Result r3 = 0. */
void port_MemCard_ClearActiveSlot(CPUState* ctx) {
    for (u32 i = 0; i < 2; i++) guest_call(ctx, PSO3_Card_GetDiskIDAndCopy, i);
    g_w8(ctx, MC_ACTIVE_SLOT, 0xFF);
    g_w32(ctx, MC_HANDLE_B, 0);
    const u32 v = g_u32(ctx, g_u32(ctx, MC_CARD_OBJ) + CARDMGR_SEED);
    g_w32(ctx, G_CRYPT_SEEDS + 4, v);
    g_w32(ctx, G_CRYPT_SEEDS, v);
    ctx->gpr[3] = 0;
}

      /* size of one save slot record */

/* PSO3_MemCard_VerifySystemAndGuildCard (original: 0x80114350, 79 instructions, frame 0x20).
 * Checks the card of the active slot: probe, mount, finish pending ops, open the two named files,
 * read the system file and compare its id with the one cached at +0x128; when r3 != 0 and the scene
 * is not 0xE / 0xF also loads the guild card. Args: r3 = load guild card flag.
 * Result r3 = the card channel (s8, sign-extended) on success, -1 on any failure. */
void port_MemCard_VerifySystemAndGuildCard(CPUState* ctx) {
    const u32 flag = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 result;
    const s32 chan = g_s8(ctx, g_u32(ctx, MC_CARD_OBJ) + CARDMGR_FLAG_BYTE);
    if (chan < 0) { result = 0xFFFFFFFFu; goto done; }
    if (guest_call(ctx, K_scrb_MemCard_Probe, (u32)chan) == 0) { result = 0xFFFFFFFFu; goto done; }
    if (guest_call(ctx, K_scrb_MemCard_Mount, (u32)chan) == 0) { result = 0xFFFFFFFFu; goto done; }
    if (guest_call(ctx, K_scrb_MemCard_FinishAndClose, (u32)chan) != 0) { result = 0xFFFFFFFFu; goto done; }
    if (guest_call(ctx, K_scrb_MemCard_OpenByName, (u32)chan, K_scrb_STR_CardName1, 1) != 0) { result = 0xFFFFFFFFu; goto done; }
    if (guest_call(ctx, K_scrb_MemCard_OpenByName, (u32)chan, K_scrb_STR_CardGuild, 1) != 0) { result = 0xFFFFFFFFu; goto done; }
    if (guest_call(ctx, PSO3_MemCard_ReadSystemFile, (u32)chan, sp + SYSID_OUT) != 1) { result = 0xFFFFFFFFu; goto done; }
    if (g_u32(ctx, g_u32(ctx, MC_CARD_OBJ) + CARDMGR_SYSTEM_WORD) != g_u32(ctx, sp + SYSID_OUT)) { result = 0xFFFFFFFFu; goto done; }
    if (flag != 0) {
        const u32 scene = guest_call(ctx, K_scrb_Scene_GetCurrent);
        if (scene != 0xF && scene != 0xE) {
            if (guest_call(ctx, PSO3_MemCard_LoadGuildCard) != 0) { result = 0xFFFFFFFFu; goto done; }
        }
    }
    result = (u32)chan;
done:
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_MemCard_ReadGuildCardWithFallback (original: 0x801149FC, 53 instructions, frame 0x30).
 * Verifies the card (with guild card load); on success the guild card file name is used and the
 * channel becomes the active slot, else the fallback name is used with channel r3 and the active
 * slot is cleared. Then opens that file and reads it.
 * Args: r3 = fallback channel. Result r3 = read result, -1 when the channel is out of 0..7 or the
 * open fails. */
void port_MemCard_ReadGuildCardWithFallback(CPUState* ctx) {
    const u32 fallback = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 name = sp + 8;
    const s32 verified = (s32)guest_call(ctx, PSO3_MemCard_VerifySystemAndGuildCard, 1);
    if (verified >= 0) {
        guest_call(ctx, SDK_strcpy, name, K_scrb_STR_CardGuild);
        guest_call(ctx, PSO3_MemCard_SetActiveSlot, (u32)verified);                /* SetActiveSlot */
        g_w32(ctx, MC_HANDLE_B, (u32)verified);
        g_w8(ctx, MC_SLOT_ACTIVE_FLAG, 1);
    } else {
        guest_call(ctx, SDK_strcpy, name, K_scrb_STR_CardGuildFallback);
        guest_call(ctx, PSO3_MemCard_ClearActiveSlot);                               /* ClearActiveSlot */
        g_w32(ctx, MC_HANDLE_B, fallback);
        g_w8(ctx, MC_SLOT_ACTIVE_FLAG, 0);
    }
    u32 result = 0xFFFFFFFFu;
    const s32 slot = g_s32(ctx, MC_HANDLE_B);
    if (slot >= 0 && slot <= 7) {
        if (guest_call(ctx, K_scrb_MemCard_OpenByName, (u32)slot, name, 1) == 0) {
            guest_call(ctx, K_scrb_Global_Set4AEC, g_u32(ctx, MC_HANDLE_B));
            g_w32(ctx, MC_BUSY, 1);
            result = guest_call(ctx, K_scrb_MemCard_ReadFile, g_u32(ctx, MC_HANDLE_B), name, g_u32(ctx, MC_GUILDCARD_SIZE));
        }
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x30);
}

/* PSO3_SaveSlotArray7_Dtor (original: 0x80114D88, 23 instructions).
 * Destroys the 7 save slots (0x39B4 bytes each, from +4) and frees the object when the s16 flag r4
 * is positive. Args: r3 = this (may be 0), r4 = delete flag. Result r3 = this. */
void port_SaveSlotArray7_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 flag = (s16)ctx->gpr[4];
    if (self != 0) {
        guest_call(ctx, SDK___destroy_arr, self + 4, PSO3_SysFreeAndFree5, K_scrb_SLOT_STRIDE, 7);
        if (flag > 0) guest_call(ctx, K_scrb_SysFree, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_MemCard_ReadSystemSlot (original: 0x80115AF8, 28 instructions, frame 0x10).
 * Remembers slot r3 in SMALL_DATA(-0x53E4); when it is 0..7 and the system file opens, reads it.
 * Result r3 = read result, -1 otherwise. */
void port_MemCard_ReadSystemSlot(CPUState* ctx) {
    const s32 slot = (s32)ctx->gpr[3];
    g_w32(ctx, MC_HANDLE_C, (u32)slot);
    u32 result = 0xFFFFFFFFu;
    if (slot >= 0 && slot <= 7) {
        if (guest_call(ctx, K_scrb_MemCard_OpenByName, (u32)slot, K_scrb_STR_CardSystem, 1) == 0) {
            g_w32(ctx, MC_BUSY, 1);
            result = guest_call(ctx, K_scrb_MemCard_ReadFile, g_u32(ctx, MC_HANDLE_C), K_scrb_STR_CardSystem,
                                g_u32(ctx, MC_SYSTEM_SIZE));
        }
    }
    ctx->gpr[3] = result;
}

/* PSO3_SaveSlot_IsUsed_Thunk5 (original: 0x8011653C, 21 instructions).
 * Game data pointer (+0x420) of save slot r3 of the loaded image SMALL_DATA(-0x5418) when the slot is
 * used, else 0. */
void port_SaveSlot_IsUsed_Thunk5(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 image = g_u32(ctx, MC_SAVE_IMAGE);
    if (guest_call(ctx, K_scrb_SaveSlot_IsUsed, image, index) != 0)
        ctx->gpr[3] = g_u32(ctx, MC_SAVE_IMAGE) + index * K_scrb_SLOT_STRIDE + 0x420;
    else
        ctx->gpr[3] = 0;
}

/* PSO3_SaveSlot_GetCharInfo (original: 0x80116590, 31 instructions).
 * For a used slot r3 (< 7) fills the 3-word record at 0x804A7BE0 with {slot + 0x374, [slot + 0x368],
 * [slot + 0x39AC]} and returns its address; 0 for an unused / invalid slot. */
void port_SaveSlot_GetCharInfo(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    if (index >= SAVEIMG_SLOT_COUNT) { ctx->gpr[3] = 0; return; }
    if (guest_call(ctx, K_scrb_SaveSlot_IsUsed, g_u32(ctx, MC_SAVE_IMAGE), index) == 0) { ctx->gpr[3] = 0; return; }
    const u32 slot = g_u32(ctx, MC_SAVE_IMAGE) + index * K_scrb_SLOT_STRIDE;
    const u32 info = G_SAVESLOT_INFO_BLOCK;
    g_w32(ctx, info, slot + SLOT_INFO_NAME);
    g_w32(ctx, info + 4, g_u32(ctx, slot + SLOT_INFO_B));
    g_w32(ctx, info + 8, g_u32(ctx, slot + SLOT_INFO_C));
    ctx->gpr[3] = info;
}

/* PSO3_MemCard_CloseGuildCardFile (original: 0x80116A18, 39 instructions).
 * Finishes the pending card operation on the selected slot and re-reads the guild card (fallback
 * name file): sets global 53C4 to 0 first; only when a guild card object exists (SMALL_DATA(-0x5408)) and
 * no operation is active. Stores state 0xD in SMALL_DATA(-0x53F8) when the read returns 0.
 * Result r3 = first failing step's value (0xFFFF0000 when skipped), or the read result. */
void port_MemCard_CloseGuildCardFile(CPUState* ctx) {
    guest_call(ctx, K_scrb_Global_Set53C4, 0);
    u32 result = 0xFFFF0000u;
    if (g_u32(ctx, MC_GUILDCARD_OBJ) != 0 && guest_call(ctx, K_scrb_MemCard_GetOpState) == 0) {
        g_w32(ctx, MC_HANDLE_B, (u32)(s32)(s8)guest_call(ctx, K_scrb_GetGlobalByte5E38));
        result = guest_call(ctx, K_scrb_MemCard_FinishAndClose, g_u32(ctx, MC_HANDLE_B));
        if (result == 0) {
            result = guest_call(ctx, K_scrb_MemCard_OpenByName, g_u32(ctx, MC_HANDLE_B), K_scrb_STR_CardGuildFallback, 1);
            if (result == 0) {
                result = guest_call(ctx, PSO3_MemCard_ReadGuildCardWithFallback, g_u32(ctx, MC_HANDLE_B));
                if (result == 0) g_w32(ctx, MC_STATE, 0xD);
            }
        }
    }
    ctx->gpr[3] = result;
}

/* PSO3_MemCard_CloseSystemFile (original: 0x80116AB4, 43 instructions).
 * Same for the system file: finishes the operation, reopens and reads the system slot; a
 * successful read sets SMALL_DATA(-0x53F8) to 0x11 (r3 != 0) or 0x10. Args: r3 = flag.
 * Result r3 = first failing step's value (0xFFFF0000 when skipped), or the read result. */
void port_MemCard_CloseSystemFile(CPUState* ctx) {
    const u32 flag = ctx->gpr[3];
    u32 result = 0xFFFF0000u;
    if (g_u32(ctx, MC_CARD_OBJ) != 0 && guest_call(ctx, K_scrb_MemCard_GetOpState) == 0) {
        g_w32(ctx, MC_HANDLE_C, (u32)(s32)(s8)guest_call(ctx, K_scrb_GetGlobalByte5E38));
        result = guest_call(ctx, K_scrb_MemCard_FinishAndClose, g_u32(ctx, MC_HANDLE_C));
        if (result == 0) {
            result = guest_call(ctx, K_scrb_MemCard_OpenByName, g_u32(ctx, MC_HANDLE_C), K_scrb_STR_CardSystem, 1);
            if (result == 0) {
                result = guest_call(ctx, PSO3_MemCard_ReadSystemSlot, g_u32(ctx, MC_HANDLE_C));
                if (result == 0) g_w32(ctx, MC_STATE, flag != 0 ? 0x11 : 0x10);
            }
        }
    }
    ctx->gpr[3] = result;
}

/* PSO3_MemCard_ReadFileImpl (original: 0x800FA1BC, 131 instructions, frame 0x90).
 * Opens a card file (r4 = name, passed straight to CARDOpen) on channel r3, determines the size
 * to read (r6 sectors of 0x2000, or the file length when r6 = 0) and starts an async read into r5.
 * On success marks the channel "read open" (0x40 << channel in SMALL_DATA(-0x5550)).
 * Args: r3 = channel, r4 = name, r5 = buffer, r6 = sector count. Result r3 = 0 ok, else the error
 * code (also stored in SMALL_DATA(-0x553C)): -1 busy, -0xFB, -0xFD, -0xFF, -0xF9. */
void port_MemCard_ReadFileImpl(CPUState* ctx) {
    const u32 chan = ctx->gpr[3], name = ctx->gpr[4], buf = ctx->gpr[5], sectors = ctx->gpr[6];
    const u32 ERR = MC_ERROR;
    if ((s32)chan >= 2) { ctx->gpr[3] = 0; return; }
    const u32 sp = port_frame_enter(ctx, 0x90);
    s32 result;
    s32 rc = (s32)guest_call(ctx, SDK_CARDOpen, chan, name, K_scrb_CardFileInfo);
    if (rc != 0) {
        if (rc == -1) { g_w32(ctx, ERR, (u32)-1); result = -1; }
        else if (rc == -3) { g_w32(ctx, ERR, (u32)-0xFF); result = -0xFF; }
        else if (rc == -4) { g_w32(ctx, ERR, (u32)-0xFF); result = -0xFB; }
        else { g_w32(ctx, ERR, (u32)-0xFD); result = -0xFD; }
        goto done;
    }
    guest_call(ctx, SDK_CARDGetSectorSize, chan, sp + READ_SIZE);
    if (g_u32(ctx, sp + READ_SIZE) != MC_SECTOR_SIZE) { g_w32(ctx, ERR, (u32)-0xFD); result = -0xFD; goto done; }
    if (sectors != 0) {
        g_w32(ctx, sp + READ_SIZE, sectors * g_u32(ctx, sp + READ_SIZE));
    } else {
        guest_call(ctx, K_scrb_CARDGetStatus, chan, g_u32(ctx, K_scrb_CardFileInfo + 4), sp + READ_CARDSTAT);
        g_w32(ctx, sp + READ_SIZE, g_u32(ctx, sp + READ_CARDSTAT_LENGTH));                                    /* file length */
    }
    rc = (s32)guest_call(ctx, SDK_CARDReadAsync, K_scrb_CardFileInfo, buf, g_u32(ctx, sp + READ_SIZE), 0, 0);
    if (rc == 0) {
        g_w32(ctx, MC_CHAN_FLAGS, g_u32(ctx, MC_CHAN_FLAGS) | scrb_slw(0x40, chan));
        g_w32(ctx, ERR, 0);
        result = 0;
    } else if (rc == -1) { g_w32(ctx, ERR, (u32)-1); result = -1; }
    else if (rc == -3) { g_w32(ctx, ERR, (u32)-0xFF); result = -0xFF; }
    else if (rc == -4) { g_w32(ctx, ERR, (u32)-0xFF); result = -0xFB; }
    else { g_w32(ctx, ERR, (u32)-0xF9); result = -0xF9; }
done:
    ctx->gpr[3] = (u32)result;
    port_frame_leave(ctx, 0x90);
}

/* PSO3_MemCard_FinishAndClose (original: 0x800FA3C8, 186 instructions, frame 0x10).
 * Completes the pending operation of channel r3 (write-open 0x10 / read-open 0x40 bit of
 * SMALL_DATA(-0x5550)): when the CARD result says it finished the status is written back (write case) and
 * the file closed. Result r3: 0 done / nothing pending, -1 still busy (error -1 for a pending
 * write; none for a read) or a read that failed with a broken card. The error code goes to
 * SMALL_DATA(-0x553C). Args: r3 = channel. */
void port_MemCard_FinishAndClose(CPUState* ctx) {
    const u32 chan = ctx->gpr[3];
    const u32 ERR = MC_ERROR;
    if ((s32)chan >= 2) { ctx->gpr[3] = 0; return; }
    const s32 rc = (s32)guest_call(ctx, K_scrb_CARDGetResultCode, chan);
    const u32 s = g_u32(ctx, MC_CHAN_FLAGS);
    const u32 bit_write = scrb_slw(0x10, chan), bit_read = scrb_slw(0x40, chan);
    const int cls = scrb_card_class(rc);
    s32 result = 0;
    if ((s & bit_write) != 0) {
        switch (cls) {
        case CARDC_DONE:
            g_w32(ctx, MC_CHAN_FLAGS, g_u32(ctx, MC_CHAN_FLAGS) & ~bit_write);
            guest_call(ctx, K_scrb_CARDSetStatus, chan, g_u32(ctx, K_scrb_CardFileInfo + 4), K_scrb_CardStatBuf);
            guest_call(ctx, K_scrb_CARDClose, K_scrb_CardFileInfo);
            g_w32(ctx, ERR, 0);
            break;
        case CARDC_BUSY: g_w32(ctx, ERR, (u32)-1); result = -1; break;
        case CARDC_BROKEN:
            g_w32(ctx, ERR, (u32)-0x7F);
            g_w32(ctx, MC_CHAN_FLAGS, s & ~scrb_slw(4, chan));
            break;
        case CARDC_WRONG: g_w32(ctx, ERR, (u32)-0x7D); break;
        default: g_w32(ctx, ERR, 0); break;
        }
    } else if ((s & bit_read) != 0) {
        switch (cls) {
        case CARDC_DONE:
            g_w32(ctx, MC_CHAN_FLAGS, g_u32(ctx, MC_CHAN_FLAGS) & ~bit_read);
            guest_call(ctx, K_scrb_CARDClose, K_scrb_CardFileInfo);
            g_w32(ctx, ERR, 0);
            break;
        case CARDC_BUSY: result = -1; break;                       /* no error code written */
        case CARDC_BROKEN:
            g_w32(ctx, ERR, (u32)-0x7F);
            g_w32(ctx, MC_CHAN_FLAGS, s & ~scrb_slw(4, chan));
            result = -1;
            break;
        case CARDC_WRONG: g_w32(ctx, ERR, (u32)-0x7D); break;
        default: g_w32(ctx, ERR, 0); break;
        }
    } else {
        switch (cls) {
        case CARDC_BUSY: g_w32(ctx, ERR, (u32)-1); result = -1; break;
        case CARDC_BROKEN:
            g_w32(ctx, ERR, (u32)-0x7F);
            g_w32(ctx, MC_CHAN_FLAGS, s & ~scrb_slw(4, chan));
            break;
        case CARDC_WRONG: g_w32(ctx, ERR, (u32)-0x7D); break;
        default: g_w32(ctx, ERR, 0); break;
        }
    }
    ctx->gpr[3] = (u32)result;
}

/* PSO3_MemCard_Probe (original: 0x800FA6B0, 66 instructions, frame 0x20).
 * Is a usable card inserted in channel r3 (0 or 1)? Polls CARDProbeEx until not busy, sets the
 * error code in SMALL_DATA(-0x553C) (-0xFF no card, -0xDF wrong sector size, 0 ok) and mounts the slot
 * when it is not mounted yet. Result r3 = 1 when a card is present (even with an error code set),
 * 0 for no card / channel >= 2.
 * Host effect: CARD polling loop. */
void port_MemCard_Probe(CPUState* ctx) {
    const u32 chan = ctx->gpr[3];
    const u32 ERR = MC_ERROR;
    /* only channels 0 and 1 exist */
    if ((s32)chan >= 2) { ctx->gpr[3] = 0; return; }
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 result = 1;
    /* an error is latched for this channel: a broken card is reported as the wrong device */
    if ((g_u32(ctx, MC_CHAN_FLAGS) & scrb_slw(0x400, chan)) != 0) {
        if ((s32)guest_call(ctx, K_scrb_CARDGetResultCode, chan) == CARD_IOERROR) {
            g_w32(ctx, ERR, (u32)MCERR_WRONG_DEVICE);
            goto done;
        }
    }
    s32 rc;
    /* poll the card until the probe is no longer busy */
    do {
        rc = (s32)guest_call(ctx, K_scrb_CARDProbeEx, chan, sp + STK_PROBE_MEMSIZE, sp + STK_PROBE_SECTOR);
    } while (rc == CARD_BUSY);
    if (rc == CARD_NOCARD) { g_w32(ctx, ERR, (u32)MCERR_NO_CARD); result = 0; goto done; }
    if (g_s32(ctx, sp + STK_PROBE_SECTOR) != (s32)MC_SECTOR_SIZE) { g_w32(ctx, ERR, (u32)MCERR_WRONG_SECTOR); goto done; }
    if (rc != 0) goto done;
    /* mount the slot when it is not mounted yet; success clears the error code */
    if ((g_u32(ctx, MC_CHAN_FLAGS) & scrb_slw(4, chan)) == 0) {
        if (guest_call(ctx, K_scrb_MemCard_MountSlot, chan) == 0) g_w32(ctx, ERR, 0);
    } else {
        g_w32(ctx, ERR, 0);
    }
done:
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_MemCard_MountAndCheck (original: 0x800FA7B8, 66 instructions, frame 0x10).
 * Probe, finish pending work and mount channel r3, mount its slot and run CARDCheck.
 * Result r3 = 0 ok / unrecoverable-but-ignored, -0xFF no card, -0xFD card needs repair
 * (-6 / -0xD from CARDCheck); the same value is stored in SMALL_DATA(-0x553C). */
void port_MemCard_MountAndCheck(CPUState* ctx) {
    const u32 chan = ctx->gpr[3];
    const u32 ERR = MC_ERROR;
    s32 result;
    if ((s32)chan >= 2) { g_w32(ctx, ERR, (u32)MCERR_NO_CARD); ctx->gpr[3] = (u32)MCERR_NO_CARD; return; }
    /* probe, finish pending work, mount the channel: any failure means "no card" */
    if (guest_call(ctx, K_scrb_MemCard_Probe, chan) == 0 ||
        guest_call(ctx, K_scrb_MemCard_FinishAndClose, chan) != 0 ||
        guest_call(ctx, K_scrb_MemCard_Mount, chan) == 0) {
        g_w32(ctx, ERR, (u32)MCERR_NO_CARD);
        ctx->gpr[3] = (u32)MCERR_NO_CARD;
        return;
    }
    /* mount the slot when it is not mounted yet */
    if ((g_u32(ctx, MC_CHAN_FLAGS) & scrb_slw(4, chan)) == 0) {
        if (guest_call(ctx, K_scrb_MemCard_MountSlot, chan) != 0) {
            g_w32(ctx, ERR, (u32)MCERR_NO_CARD);
            ctx->gpr[3] = (u32)MCERR_NO_CARD;
            return;
        }
    }
    /* run CARDCheck: a card that needs repair (-6 / -0xD) is reported as recoverable, anything else is ok */
    const s32 rc = (s32)guest_call(ctx, SDK_CARDCheck, chan);
    result = (rc == CARD_BROKEN || rc == -0xD) ? MCERR_NEEDS_REPAIR : 0;
    g_w32(ctx, ERR, (u32)result);
    ctx->gpr[3] = (u32)result;
}

/* PSO3_MemCard_OpenByName (original: 0x800FA8C0, 117 instructions, frame 0xA0).
 * Checks the card of channel r3 (probe / finish / mount / mount-and-check / slot mount), then scans
 * the directory entries 0..0x7E for a file whose name starts with r4 (r5 != 0: the first 0x20
 * characters, else strlen capped at 0x20), skips the files of the two excluded game codes, and
 * records the match. Args: r3 = channel, r4 = name, r5 = compare-full-length flag.
 * Result r3 = 0 found, -0xBF found but the icon address is -1 (damaged), -1 busy, -0xFB failure.
 * The result is also written to SMALL_DATA(-0x553C) (except the busy case it writes -1 too).
 * Host effect: CARD API calls. */
void port_MemCard_OpenByName(CPUState* ctx) {
    const u32 chan = ctx->gpr[3], name = ctx->gpr[4], full = ctx->gpr[5];
    const u32 ERR = MC_ERROR;
    if ((s32)chan >= 2) { g_w32(ctx, ERR, (u32)MCERR_FAILED); ctx->gpr[3] = (u32)MCERR_FAILED; return; }
    const u32 sp = port_frame_enter(ctx, 0xA0);
    const u32 stat = sp + STK_CARDSTAT, game_code = sp + STK_CARDSTAT_GAMECODE, icon_addr = sp + STK_CARDSTAT_ICONADDR;
    s32 result;
    /* check the card: probe, finish pending work, mount, mount-and-check */
    if (guest_call(ctx, K_scrb_MemCard_Probe, chan) == 0 ||
        guest_call(ctx, K_scrb_MemCard_FinishAndClose, chan) != 0 ||
        guest_call(ctx, K_scrb_MemCard_Mount, chan) == 0 ||
        guest_call(ctx, PSO3_MemCard_MountAndCheck, chan) != 0) {
        g_w32(ctx, ERR, (u32)MCERR_FAILED); result = MCERR_FAILED; goto done;
    }
    if ((g_u32(ctx, MC_CHAN_FLAGS) & scrb_slw(4, chan)) == 0) {
        if (guest_call(ctx, K_scrb_MemCard_MountSlot, chan) != 0) {
            g_w32(ctx, ERR, (u32)MCERR_FAILED); result = MCERR_FAILED; goto done;
        }
    }
    /* a card operation is still in flight */
    if ((s32)guest_call(ctx, K_scrb_CARDGetResultCode, chan) == CARD_BUSY) {
        g_w32(ctx, ERR, (u32)MCERR_BUSY); result = MCERR_BUSY; goto done;
    }
    /* compare length: the whole 0x20-character field, or the name's own length capped at 0x20 */
    u32 len = MC_NAME_LEN;
    if (full == 0) {
        len = guest_call(ctx, SDK_strlen, name);
        if ((s32)len > MC_NAME_LEN) len = MC_NAME_LEN;
    }
    /* scan the directory for a file whose name starts with `name` */
    for (u32 i = 0; i < MC_DIR_ENTRIES; i++) {
        if (guest_call(ctx, K_scrb_CARDGetStatus, chan, i, stat) != 0) continue;
        if (guest_call(ctx, SDK_strncmp, stat, name, len) != 0) continue;
#if PSO_THIS_BUILD != PSO_BUILD_NTSC
        /* PAL only: files of the two other game codes are skipped (the NTSC-U body has no such test) */
        if (guest_call(ctx, SDK_memcmp, game_code, K_scrb_GameCodeA, 4) == 0) continue;
        if (guest_call(ctx, SDK_memcmp, game_code, K_scrb_GameCodeB, 4) == 0) continue;
#endif
        if (g_u32(ctx, icon_addr) == 0xFFFFFFFFu) { g_w32(ctx, ERR, (u32)MCERR_FILE_DAMAGED); result = MCERR_FILE_DAMAGED; }
        else { g_w32(ctx, ERR, 0); result = 0; }
        goto done;
    }
    g_w32(ctx, ERR, (u32)MCERR_FAILED);
    result = MCERR_FAILED;
done:
    ctx->gpr[3] = (u32)result;
    port_frame_leave(ctx, 0xA0);
}

/* PSO3_MemCard_CloseAndVerifySystemFile (original: 0x80117508, 29 instructions, frame 0x10).
 * Closes / re-reads the system file, pumps the card state machine until idle and checks the system
 * file CRC. Result r3 = 1 when the CRC is valid, 0 on failure.
 * Host effect: card operations; loops until the state machine is idle. */
void port_MemCard_CloseAndVerifySystemFile(CPUState* ctx) {
    /* close the system file; a non-zero result means the close failed */
    const u32 r = guest_call(ctx, PSO3_MemCard_CloseSystemFile, 1);
    g_w32(ctx, MC_PENDING, 0);
    if (r != 0) { ctx->gpr[3] = 0; return; }
    /* run the state machine until idle (MC_PENDING marks "pumping"), then check the file's CRC */
    g_w32(ctx, MC_PENDING, 1);
    scrb_pump_card_ops(ctx);
    g_w32(ctx, MC_PENDING, 0);
    ctx->gpr[3] = guest_call(ctx, PSO3_SystemFile_VerifyCRC, 1) == 0;
}

/* PSO3_CharSave_LoadAndClearHandsWithClose (original: 0x8011757C, 28 instructions, frame 0x10).
 * Finishes the character file read, pumps the card state machine and loads the save image,
 * clearing the hand slots. Result r3 = 1 on success (LoadAndClearHands returned 0), else 0. */
void port_CharSave_LoadAndClearHandsWithClose(CPUState* ctx) {
    /* finish the character file read; a non-zero result means it failed */
    const u32 r = guest_call(ctx, PSO3_CharFile_ReadAndCloseA);
    g_w32(ctx, MC_PENDING, 0);
    if (r != 0) { ctx->gpr[3] = 0; return; }
    /* run the state machine until idle, then load the save image */
    g_w32(ctx, MC_PENDING, 1);
    scrb_pump_card_ops(ctx);
    g_w32(ctx, MC_PENDING, 0);
    ctx->gpr[3] = guest_call(ctx, PSO3_CharSave_LoadAndClearHands, 1) == 0;
}

/* PSO3_MemCard_DecryptGuildCard (original: 0x80118204, 76 instructions, frame 0x20).
 * Decrypts the character file block r3 (0xE28C bytes) in place: two scratch copies, the buffer
 * cipher with seed word 1, copy back, then the in-place pass with seed word 0, and finally the
 * tail bytes (offset +0xE288 .. keyed by the word at +0xE288). Args: r3 = block. */
void port_MemCard_DecryptGuildCard(CPUState* ctx) {
    const u32 block = ctx->gpr[3];
    port_frame_enter(ctx, 0x20);
    /* two scratch blocks of the file's size */
    u32 a = guest_call(ctx, K_scrb_SysAlloc, K_scrb_CharFile_BytesGC);
    if (a != 0) a = guest_call(ctx, PSO3_StructD2C8_Ctor, a);
    u32 b = guest_call(ctx, K_scrb_SysAlloc, K_scrb_CharFile_BytesGC);
    if (b != 0) b = guest_call(ctx, PSO3_StructD2C8_Ctor, b);
    guest_call(ctx, PSO3_SaveSlot_Copy, a, block);
    guest_call(ctx, PSO3_SaveSlot_Copy, b, block);
    /* buffer cipher with seed word 1: a -> b, then copy back over the block */
    guest_call(ctx, K_scrb_V2Crypt_Init, K_scrb_CryptState, g_u32(ctx, K_scrb_CryptSeeds + 4));
    guest_call(ctx, K_scrb_LFG_Init, K_scrb_CryptState);
    guest_call(ctx, K_scrb_LFG_DecryptBuffer, K_scrb_CryptState, a, b, K_scrb_CharFile_BytesGC);
    guest_call(ctx, PSO3_SaveSlot_Copy, block, b);
    guest_call(ctx, K_scrb_SysFree, b);
    guest_call(ctx, K_scrb_SysFree, a);
    /* in-place pass with seed word 0 */
    guest_call(ctx, K_scrb_V2Crypt_Init, K_scrb_CryptState, g_u32(ctx, K_scrb_CryptSeeds));
    guest_call(ctx, K_scrb_LFG_DecryptInPlace, K_scrb_CryptState, block, K_scrb_CharFile_BytesGC);
    /* the part before the seed word, keyed by that word */
    guest_call(ctx, K_scrb_V2Crypt_Init, K_scrb_CryptState, g_u32(ctx, block + CHARFILE_CRYPT_SEED));
    guest_call(ctx, K_scrb_V2Crypt_Crypt, K_scrb_CryptState, block, CHARFILE_CRYPT_SEED);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_CharSave_LoadAndClearHands (original: 0x80118554, 76 instructions, frame 0x10).
 * Decrypts the character save image (copied from SMALL_DATA(-0x53DC) + 0x2048, 0x194B0 bytes into
 * SMALL_DATA(-0x5418)), verifies it with Card0_VerifyAndRead (must be 7 = empty / valid), copies the
 * identity (0x41C) and game data (0x358C) of the current slot into the live objects and, unless
 * flag r3 is set, clears the hand slots / copies the starter item record for a fresh character.
 * Args: r3 = verify-only flag. Result r3 = 1 ok, 0 failed. */
void port_CharSave_LoadAndClearHands(CPUState* ctx) {
    const u32 verify_only = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* both cipher seed words are the card object's seed (+0x118) */
    const u32 seed = guest_call(ctx, K_scrb_GetGlobal5404_Field118);
    g_w32(ctx, K_scrb_CryptSeeds + 4, seed);
    g_w32(ctx, K_scrb_CryptSeeds, seed);
    /* copy the image out of the source record and decrypt it */
    guest_call(ctx, SDK_memmove, g_u32(ctx, MC_SAVE_IMAGE), g_u32(ctx, MC_SAVE_SRC) + CARDFILE_HEADER_SIZE, K_scrb_SaveImage_Bytes);
    guest_call(ctx, PSO3_DecryptBlock, g_u32(ctx, MC_SAVE_IMAGE));          /* DecryptBlock */
    u32 result;
    /* the verify must return 7 (valid) */
    if (guest_call(ctx, PSO3_Card0_VerifyAndRead) != 7) { result = 0; goto done; }
    if (verify_only != 0) { result = 1; goto done; }
    /* copy the current slot's identity and game data into the live objects */
    const u32 identity = guest_call(ctx, PSO3_GetIdentityPtr, g_u32(ctx, MC_SAVE_IMAGE));   /* GetIdentityPtr */
    guest_call(ctx, SDK_memmove, g_u32(ctx, MC_IDENTITY_BUF), identity, SLOT_IDENTITY_SIZE);
    const u32 gamedata = guest_call(ctx, PSO3_GetGameDataPtr, g_u32(ctx, MC_SAVE_IMAGE));   /* GetGameDataPtr */
    guest_call(ctx, SDK_memmove, g_u32(ctx, MC_GAMEDATA_PTR), gamedata, SAVE_GAMEDATA_SIZE);
    guest_call(ctx, PSO3_CardColl_SaveFromGD, 0);                                 /* CardColl_SaveFromGD */
    /* clear the hand slots, or give a fresh character its starter item record */
    if (guest_call(ctx, PSO3_GetGlobal53CC) == 0) {
        if (guest_call(ctx, PSO3_Object_TestGlobalFlag, 1) != 0) {
            guest_call(ctx, PSO3_CharSave_ClearHandsAndStats);                            /* ClearHandsAndStats */
        } else {
            const u32 ident = g_u32(ctx, MC_IDENTITY_BUF);
            if (g_u8(ctx, ident) == 0 && g_u32(ctx, ident + SLOT_WORD_36C) == 0 &&
                g_u32(ctx, g_u32(ctx, MC_GAMEDATA_PTR) + GAMEDATA_WORD_448) == 0 &&
                g_u32(ctx, g_u32(ctx, MC_GAMEDATA_PTR) + GAMEDATA_WORD) == 0)
                guest_call(ctx, PSO3_TItem_CopyItemRecordForPlayer, ident);                 /* CopyItemRecordForPlayer */
        }
    }
    g_w8(ctx, g_u32(ctx, MC_IDENTITY_BUF) + 3, g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK));
    guest_call(ctx, PSO3_Global_Set53d0, 0);
    result = 1;
done:
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_SaveImage_Copy (original: 0x80118FA4, 69 instructions, frame 0x20).
 * Copies a save image: the first word, the 7 roster entries (0x39B4 bytes each from +4, through
 * ItemRec_CopyAllFromRoster), then the trailing words +0x193F0..+0x194AC. Args: r3 = dst, r4 = src.
 * Result r3 = dst. */
void port_SaveImage_Copy(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    port_frame_enter(ctx, 0x20);
    g_w32(ctx, dst, g_u32(ctx, src));
    u32 p = dst + SAVEIMG_FIRST_SLOT, q = src + SAVEIMG_FIRST_SLOT;
    const u32 end = dst + 0x20000 - 0x6C10;
    /* the 7 character slots, one roster entry each */
    do {
        guest_call(ctx, PSO3_ItemRec_CopyAllFromRoster, p, q);
        p += K_scrb_SLOT_STRIDE;
        q += K_scrb_SLOT_STRIDE;
    } while (p < end);
    /* the trailing words after the slots */
    scrb_copy_pairs(ctx, dst, src, SAVEIMG_TAIL_A, 7);       /* +0x193F0..+0x19424 */
    scrb_copy_word(ctx, dst, src, SAVEIMG_TAIL_WORD_B);
    scrb_copy_pairs(ctx, dst, src, SAVEIMG_TAIL_C, 0x10);    /* +0x1942C..+0x194A8 */
    scrb_copy_word(ctx, dst, src, SAVEIMG_TAIL_LAST);
    ctx->gpr[3] = dst;
    port_frame_leave(ctx, 0x20);
}

  /* the sound-track controller object */

/* =====================================================================================
 *  Save image CRC, memory-card operation state machine, save buffers
 * ===================================================================================== */

/* PSO3_SaveImage_VerifyCRC (original: 0x80119B38, 39 ins, frame 0x20).
 * Copies the save image `r3` into a freshly allocated, initialised 7-slot image, takes the CRC word the
 * copy holds, clears it, computes the CRC32 of the whole image and compares the two.
 * Returns r3 = 1 when the stored CRC matches, else 0. The temporary image is destroyed. */
void port_SaveImage_VerifyCRC(CPUState* ctx) {
    const u32 src = ctx->gpr[3];
    /* a scratch 7-slot image */
    u32 img = guest_call(ctx, K_scrc_SysAlloc, SC_SAVE_IMAGE_SIZE);
    if (img != 0) img = guest_call(ctx, PSO3_InitAllSlots, img);
    guest_call(ctx, PSO3_SaveImage_Copy, img, src);                         /* PSO3_SaveImage_Copy(dst, src) */
    const u32 stored = guest_call(ctx, PSO3_Object_Get0WordF, img);           /* PSO3_Object_Get0WordF: the CRC word */
    guest_call(ctx, PSO3_Object_Set0C, img, 0);                           /* PSO3_Object_Set0C: clear it */
    /* CRC32 over the whole image with the CRC word zeroed */
    const u32 crc = guest_call(ctx, PSO3_CRC32, img, SC_SAVE_IMAGE_SIZE);
    guest_call(ctx, PSO3_SaveSlotArray7_Dtor, img, 1);                           /* PSO3_SaveSlotArray7_Dtor(img, free) */
    ctx->gpr[3] = (stored == crc) ? 1u : 0u;
}

/* PSO3_MemCard_OpStateMachine (original: 0x8011A13C, 228 ins, frame 0x10, jump table 0x80455480).
 * One step of the memory-card save / load operation, called once per frame. The state in
 * r13-0x53F8 selects the step; most steps stop the rumble, wait for the card operation on a handle
 * (PSO3_MemCard_FinishAndClose returns 0 when done) and then run the next phase or go idle.
 * No arguments, no result. States 0 / 1 and above 0x17 do nothing. */
void port_MemCard_OpStateMachine(CPUState* ctx) {
    switch (g_u32(ctx, MC_STATE)) {
    case 2:     /* new character */
        guest_call(ctx, PSO3_NewCharacter);
        g_w32(ctx, MC_STATE, 4);
        break;
    case 3:     /* snapshot the character from the local identity */
        guest_call(ctx, PSO3_CharSave_SnapshotFromIdentity);
        guest_call(ctx, PSO3_Global_Return1G);
        g_w32(ctx, MC_STATE, 4);
        break;
    case 4:
        guest_call(ctx, PSO3_MemCard_WriteSaveFile);
        g_w32(ctx, MC_STATE, 5);
        break;
    case 5:
        if (guest_call(ctx, PSO3_CharFile_Write) == 0)
            g_w32(ctx, MC_STATE, 6);
        break;
    case 6:
        guest_call(ctx, K_scrc_StopAllRumble);
        if (guest_call(ctx, K_scrc_CardFinish, g_u32(ctx, MC_HANDLE_A)) == 0)
            mc_finish_ffff(ctx);
        break;
    case 7:
        if (guest_call(ctx, PSO3_CharFile_AsyncRead) == 0)
            g_w32(ctx, MC_STATE, 8);
        break;
    case 8:
        guest_call(ctx, K_scrc_StopAllRumble);
        if (guest_call(ctx, K_scrc_CardFinish, g_u32(ctx, MC_HANDLE_A)) == 0)
            g_w32(ctx, MC_STATE, 9);
        break;
    case 9:
        guest_call(ctx, PSO3_CharSave_LoadAndClearHands, 0);                        /* PSO3_CharSave_LoadAndClearHands(0) */
        mc_finish_ffff(ctx);
        break;
    case 10:
        if (guest_call(ctx, PSO3_CharFile_Write) == 0)
            g_w32(ctx, MC_STATE, 6);
        break;
    case 11:
        guest_call(ctx, K_scrc_StopAllRumble);
        if (guest_call(ctx, K_scrc_CardFinish, g_u32(ctx, MC_HANDLE_A)) == 0)
            mc_finish_ffff(ctx);
        break;
    case 12:    /* guild card file write: finish, then (with an active slot) begin the next write */
        guest_call(ctx, K_scrc_StopAllRumble);
        if (guest_call(ctx, K_scrc_CardFinish, g_u32(ctx, MC_HANDLE_B)) == 0) {
            bool done = true;
            if (g_s8(ctx, MC_ACTIVE_SLOT) >= 0) {
                guest_call(ctx, PSO3_MemCard_ClearActiveSlot);
                if (guest_call(ctx, PSO3_Save_StopRumbleAndBegin) != 0) {
                    if (guest_call(ctx, PSO3_MemCard_WriteGuildCardFile, g_u32(ctx, MC_HANDLE_B)) == 0)  /* WriteGuildCardFile */
                        done = false;                           /* the next write is in flight: keep the state */
                }
            }
            if (done) {
                guest_call(ctx, PSO3_MemCard_ClearActiveSlot);
                mc_finish_ffff(ctx);
            }
        }
        break;
    case 13:    /* guild card file read finished: copy the disc id, go to state 14 */
        guest_call(ctx, K_scrc_StopAllRumble);
        if (guest_call(ctx, K_scrc_CardFinish, g_u32(ctx, MC_HANDLE_B)) == 0) {
            guest_call(ctx, PSO3_Card_GetDiskIDAndCopy, g_u32(ctx, MC_HANDLE_B));
            g_w32(ctx, MC_HANDLE_B, 0);
            g_w32(ctx, MC_STATE, 0xE);
        }
        break;
    case 14:
        guest_call(ctx, PSO3_CharFile_DecryptAndVerify, 0);                        /* PSO3_CharFile_DecryptAndVerify(0) */
        mc_finish_ffff(ctx);
        break;
    case 15:
        if (guest_call(ctx, K_scrc_CardFinish, g_u32(ctx, MC_HANDLE_C)) == 0)
            mc_finish(ctx);
        break;
    case 16:    /* system file, variant 0 */
        if (guest_call(ctx, K_scrc_CardFinish, g_u32(ctx, MC_HANDLE_C)) == 0) {
            guest_call(ctx, PSO3_SystemFile_VerifyCRC, 0);                    /* PSO3_SystemFile_VerifyCRC(0) */
            if (g_u32(ctx, MC_PENDING) != 0) {
                g_w32(ctx, MC_PENDING, 0);
                guest_call(ctx, PSO3_CharFile_ReadAndCloseB);
            } else {
                mc_finish(ctx);
            }
        }
        break;
    case 17:    /* system file, variant 1 */
        if (guest_call(ctx, K_scrc_CardFinish, g_u32(ctx, MC_HANDLE_C)) == 0) {
            guest_call(ctx, PSO3_SystemFile_VerifyCRC, 1);                    /* PSO3_SystemFile_VerifyCRC(1) */
            if (g_u32(ctx, MC_PENDING) != 0) {
                g_w32(ctx, MC_PENDING, 0);
                guest_call(ctx, PSO3_CharFile_ReadAndCloseB);
            } else {
                mc_finish(ctx);
            }
        }
        break;
    case 18:
        guest_call(ctx, K_scrc_StopAllRumble);
        if (guest_call(ctx, K_scrc_CardFinish, 1) == 0)
            mc_finish(ctx);
        break;
    case 19:
        guest_call(ctx, K_scrc_StopAllRumble);
        if (guest_call(ctx, K_scrc_CardFinish, 0) == 0)
            mc_finish(ctx);
        break;
    case 20:
        guest_call(ctx, K_scrc_StopAllRumble);
        if (guest_call(ctx, K_scrc_CardFinish, 1) == 0)
            g_w32(ctx, MC_STATE, 0x15);
        break;
    case 21:
        guest_call(ctx, PSO3_CardFile_DecryptAndVerify);
        mc_finish(ctx);
        break;
    case 22:
        if (guest_call(ctx, K_scrc_CardFinish, 1) == 0) {
            guest_call(ctx, PSO3_Checksum_CRC32ToBuffer);
            if (g_u32(ctx, MC_PENDING) != 0) {
                g_w32(ctx, MC_PENDING, 0);
                guest_call(ctx, PSO3_MemCard_ReadCharacterSlotAndClose);
            } else {
                mc_finish(ctx);
            }
        }
        break;
    case 23:
        guest_call(ctx, K_scrc_StopAllRumble);
        if (guest_call(ctx, K_scrc_CardFinish, g_u32(ctx, MC_HANDLE_B)) == 0) {
            guest_call(ctx, PSO3_MemCard_ClearActiveSlot);
            mc_finish_ffff(ctx);
        }
        break;
    default:
        break;
    }
}

/* PSO3_GetCurrentGameData (original: 0x8011B514, 22 ins).
 * Arg r3 = player slot (0xFFFF = the local one). In a battle scene (PSO3_Battle_IsScene0EAnd440CIs1)
 * returns PSO3_GetGameDataObj(slot) (slot 0 for 0xFFFF); otherwise the game-data pointer at r13-0x540C. */
void port_GetCurrentGameData(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Battle_IsScene0EAnd440CIs1) != 0) {
        if (slot == 0xFFFFu)
            ctx->gpr[3] = guest_call(ctx, PSO3_GetGameDataObj, 0);
        else
            ctx->gpr[3] = guest_call(ctx, PSO3_GetGameDataObj, slot);
    } else {
        ctx->gpr[3] = g_u32(ctx, MC_GAMEDATA_PTR);
    }
}

/* PSO3_InitAllSlots (original: 0x8011B7B0, 19 ins).
 * Constructs the 7 save slots (0x39B4 bytes each) at this+4 with PSO3_InitSlot (0x8011B7FC) and the
 * slot destructor 0x80114DE4. Arg r3 = this. Returns this. */
void port_InitAllSlots(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrc_ConstructArray, self + SAVEIMG_FIRST_SLOT, PSO3_InitSlot, PSO3_SysFreeAndFree5, K_scrb_SLOT_STRIDE, SAVEIMG_SLOT_COUNT);
    ctx->gpr[3] = self;
}

/* PSO3_InitSlot (original: 0x8011B7FC, 14 ins).
 * Initialises one save slot: the slot data, then the embedded game data at +0x41C. Returns this. */
void port_InitSlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_SlotData_Init, self);
    guest_call(ctx, PSO3_InitGameData, self + SLOT_GAMEDATA);
    ctx->gpr[3] = self;
}

/* PSO3_InitGameData (original: 0x8011B834, 20 ins).
 * Constructs the 4 deck-reference slots (0x18 bytes each) at this+0x450, then initialises the
 * sub-object at +0x4B0. Returns this. */
void port_InitGameData(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrc_ConstructArray, self + GAMEDATA_DECKREFS, PSO3_InitDeckRefSlot_Thunk, 0, DECKREF_SIZE, DECKREF_COUNT);
    guest_call(ctx, PSO3_Nop_Thunk15_Thunk2, self + GAMEDATA_SUBOBJ);
    ctx->gpr[3] = self;
}

/* PSO3_InitDeckRefSlot (original: 0x80126820, 15 ins).
 * Clears the card-event data of the slot (0x800697E4) and zeroes its two halfwords at +0x14 / +0x16.
 * Arg r3 = slot. Returns r3 = 0. */
void port_InitDeckRefSlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_ClearCardEventData, self);
    g_w16(ctx, self + DECKREF_HALF_A, 0);
    g_w16(ctx, self + DECKREF_HALF_B, 0);
    ctx->gpr[3] = 0;
}

/* PSO3_InitDeckRefSlot_Thunk (original: 0x8012685C, 12 ins). Initialises the slot, returns it. */
void port_InitDeckRefSlot_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_InitDeckRefSlot, self);
    ctx->gpr[3] = self;
}

/* PSO3_Record_Clear4B (original: 0x80140530, 8 ins, leaf). Zeroes the four bytes at r13-0x7848. */
void port_Record_Clear4B(CPUState* ctx) {
    for (u32 i = 0; i < 4; i++) g_w8(ctx, REC_CLEAR4B + i, 0);
    ctx->gpr[3] = REC_CLEAR4B + 4;
    ctx->gpr[4] = 0;
}

/* PSO3_MemCard_ReadFile (original: 0x8014E4A0, 9 ins).
 * Args r3..r5 as given; calls PSO3_MemCard_ReadFileImpl (0x800FA1BC) with a fourth argument r6 = 0.
 * Returns its result. */
void port_MemCard_ReadFile(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_MemCard_ReadFileImpl, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], 0);
}

/* PSO3_MemCard_IsGuildCardFileMissing() (original: 0x801A5E60, 15 ins): 1 when opening the guild-card
 * file reports -0xBF (not found). */
void port_MemCard_IsGuildCardFileMissing(CPUState* ctx) { ctx->gpr[3] = card_file_missing(ctx, NAME_GUILDCARD); }

/* PSO3_MemCard_IsCharacterFileMissing() (original: 0x801A5E9C, 15 ins): same for the character file. */
void port_MemCard_IsCharacterFileMissing(CPUState* ctx) { ctx->gpr[3] = card_file_missing(ctx, NAME_CHARACTER); }

/* PSO3_MemCard_IsSystemFileMissing() (original: 0x801A5ED8, 15 ins): same for the system file. */
void port_MemCard_IsSystemFileMissing(CPUState* ctx) { ctx->gpr[3] = card_file_missing(ctx, NAME_SYSTEM); }

/* PSO3_MemCard_IsGuildCardFilePresent() (original: 0x801A5F14, 14 ins): 1 when opening the guild-card
 * file returns 0. */
void port_MemCard_IsGuildCardFilePresent(CPUState* ctx) { ctx->gpr[3] = card_file_present(ctx, NAME_GUILDCARD); }

/* PSO3_MemCard_IsCharacterFilePresent() (original: 0x801A5F4C, 14 ins). */
void port_MemCard_IsCharacterFilePresent(CPUState* ctx) { ctx->gpr[3] = card_file_present(ctx, NAME_CHARACTER); }

/* PSO3_MemCard_IsSystemFilePresent() (original: 0x801A5F84, 14 ins). */
void port_MemCard_IsSystemFilePresent(CPUState* ctx) { ctx->gpr[3] = card_file_present(ctx, NAME_SYSTEM); }

/* PSO3_SaveImage_GetBaseViaThunk(index, outMask) (original: 0x801D9264, 33 ins): for an option index
 * 0..0x30 returns the address of the word holding its flag (SaveImage base + 0x19420 + 4 * (index
 * >> 5)) and stores the flag's bit mask (1 << (index & 31)) at *outMask; 0 for an index outside the
 * range (nothing stored). */
void port_SaveImage_GetBaseViaThunk(CPUState* ctx) {
    const s32 idx = (s32)ctx->gpr[3];
    const u32 outMask = ctx->gpr[4];
    if (idx < 0 || idx >= 0x31) { ctx->gpr[3] = 0; return; }
    const u32 word = (u32)idx >> 5;
    if ((s32)word >= 2) { ctx->gpr[3] = 0; return; }
    g_w32(ctx, outMask, 1u << ((u32)idx & 31));
    const u32 base = guest_call(ctx, K_SaveImage_GetBase, 1);
    ctx->gpr[3] = base + (word << 2) + 0x20000u - 0x6be0u;
}

/* PSO3_MemCard_DrawWaitFrame() (original: 0x801151D4, 46 ins): draws one frame of the object list
 * (0x804AA294) while a memory-card operation is pending; needs the camera object (r13-0x5DB8).  Split
 * screen: slot 0 / fog, the camera virtual +0xC, viewport (1, 0), draw, slot 0x64, full scissor; else
 * Pad_Update and the locked-layer update; both then draw and present. */
/* camera object vtable slot called each split-screen frame; global slot value 0x64 = back to the default */
enum { CAM_VFN_PREPARE = 0xC, SLOT_5DA0_DEFAULT = 0x64 };

void port_MemCard_DrawWaitFrame(CPUState* ctx) {
    const u32 LIST = G_GAME_SPECIALCAM_OBJ;
    /* nothing to draw without a camera */
    if (g_u32(ctx, G_GAME_CAMERA_OBJ) == 0) return;
    guest_call(ctx, K_ObjList_PreUpdate_Stub, LIST);
    if (guest_call(ctx, K_SplitScreen_IsActive) != 0) {
        guest_call(ctx, K_Global_SetHalf5da0, 0);
        guest_call(ctx, K_Lobby_GetNthPlayerSlotFog_Thunk);
        const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
        if (cam != 0) guest_call(ctx, vfn(ctx, cam, CAM_VFN_PREPARE), cam);
        guest_call(ctx, K_Gx_SetSplitViewport, 1, 0);
        guest_call(ctx, K_ObjList_Draw, LIST);
        guest_call(ctx, K_Global_SetHalf5da0, SLOT_5DA0_DEFAULT);
        guest_call(ctx, K_Gx_SetFullViewportScissor);
    } else {
        guest_call(ctx, K_Pad_Update);
        guest_call(ctx, K_ObjLayer5070_UpdateLocked, LIST);
        guest_call(ctx, K_ObjList_Draw, LIST);
    }
    guest_call(ctx, K_ObjList_Present, LIST);
}
