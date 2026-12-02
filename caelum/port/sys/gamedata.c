/* gamedata.c - sys: 16 port(s), split out of hand_scrb.c, hand_scrc.c, hand_scrd.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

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

  /* file name loaded through Rel_LoadAndLink */
static const u32 K_scrb_SplitScreen_IsActive = PSO3_SplitScreen_IsActive_800C64F0;

static const u32 K_scrb_Global_GetSignedHalf5DA0 = PSO3_Global_GetSignedHalf5da0;

static const u32 K_scrb_Global_Set7A98     = PSO3_Global_Set7a98;

static const u32 K_scrb_Global_Set5DA4     = PSO3_Global_Set5da4;

static const u32 K_scrb_Global_Clear5DA0   = PSO3_Global_Clear5da0;

static const u32 K_scrb_GetCurrentGameData = PSO3_GetCurrentGameData;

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

  /* system file name */
static const u32 K_scrb_SLOT_STRIDE        = 0x39B4u;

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

  /* two seed words (+0, +4) */
static const u32 K_scrb_CRC32              = PSO3_CRC32;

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

/* () */
static const u32 K_scrc_ChatLogLists     = G_CHAT_LOG_LISTS;

/* ---- callee addresses ---- */
static const u32 K_TObject_Ctor        = PSO3_TObject_Ctor_80134A60;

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

/* save image layout: 7 slots of SAVE_SLOT_STRIDE bytes; fields inside one slot */
enum {
    SAVE_SLOT_COUNT = 7,
    SAVE_SLOT_IDENTITY = 0x04,    /* identity block of a slot */
    SAVE_SLOT_GAMEDATA = 0x420,   /* game data of a slot */
    SAVE_SLOT_MARKER = 0x428,     /* word: 0 or SAVE_EMPTY_MARKER = unused slot */
    SAVE_TAIL_BYTES = 0x194AC     /* image bytes covered by the tail-key pass (all but the last word) */
};
#define SAVE_EMPTY_MARKER 0xA205B064u

/* system file inside the file buffer / system object */
enum { SYSFILE_BUF_OFFSET = 0x2048, SYSFILE_BYTES = 0x12C, SYSFILE_CRC = 0x00 };

/* game data object fields */
enum { GDATA_FLAGS = 0x10, GDATA_CARD_COLL = 0x44, GDATA_CARD_COLL_BYTES = 0x400 };
#define CARD_COLL_BUFFER G_CARD_COLL_BUFFER

/* chat-log record / window fields */
enum { CHATLOG_LIST_COUNT = 6, CHATLOG_RECORD_SIZE = 0x1C, CHATWIN_SORT_FLOAT = 0x5C };

/* TCCAeOptionBack-style trade-result object fields (set by CardTrade_SaveResult) */
enum {
    CTRADE_OWNER = 0x00, CTRADE_SLOT_1C = 0x1C, CTRADE_SLOT_20 = 0x20, CTRADE_ARG_B = 0x24,
    CTRADE_ARG_A = 0x28, CTRADE_SLOT_2C = 0x2C, CTRADE_SLOT_30 = 0x30
};
#define CTRADE_GLOBAL_WORD_0 G_CTRADE_GLOBAL_WORD_0
#define CTRADE_GLOBAL_WORD_1 G_CTRADE_GLOBAL_WORD_1

enum { NAME_GUILDCARD = G_STR_CARD_GUILD_FALLBACK, NAME_CHARACTER = G_CF_FILE_REC, NAME_SYSTEM = G_STR_CARD_SYSTEM };

static const u32 K_Object_MarkForDelete_Thunk10 = PSO3_Object_MarkForDelete_Thunk10;

static const u32 K_Scene_GetCurrent    = PSO3_Scene_GetCurrent_8000E9C8;

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

   /* lfs fD, off(r2) */
static f64 sc_lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

/* PSO3_CardBattle_InitObjects (original: 0x800C6690, 12 instructions).
 * Sets the card-battle globals: 7A98 = 1, 5DA4 = 1, 5DA0 cleared. */
void port_CardBattle_InitObjects(CPUState* ctx) {
    guest_call(ctx, K_scrb_Global_Set7A98, 1);
    guest_call(ctx, K_scrb_Global_Set5DA4, 1);
    guest_call(ctx, K_scrb_Global_Clear5DA0);
}

/* PSO3_Battle_GetLocalPlayerIndexEx (original: 0x800C66E0, 13 instructions).
 * The local player index: the signed half at SMALL_DATA(-0x5DA0) while split-screen is active, else the
 * word at SMALL_DATA(-0x5BB8). Result r3 = index. */
void port_Battle_GetLocalPlayerIndexEx(CPUState* ctx) {
    if (guest_call(ctx, K_scrb_SplitScreen_IsActive) != 0)
        ctx->gpr[3] = guest_call(ctx, K_scrb_Global_GetSignedHalf5DA0);
    else
        ctx->gpr[3] = g_u32(ctx, G_GAME_HUD_SEAT);
}

/* PSO3_GameData_TestFlags10 (original: 0x800C8B00, 19 instructions).
 * Tests whether any bit of the mask r4 is set in the flags word at +0x10 of the current game data
 * (r3 is passed through to GetCurrentGameData as its id). Result r3 = 0 / 1; 0 without game data. */
void port_GameData_TestFlags10(CPUState* ctx) {
    const u32 mask = ctx->gpr[4];
    /* no game data -> 0, else test the mask against its flags */
    const u32 data = guest_call(ctx, K_scrb_GetCurrentGameData, ctx->gpr[3]);
    if (data == 0) ctx->gpr[3] = 0;
    else ctx->gpr[3] = (g_u32(ctx, data + GDATA_FLAGS) & mask) != 0;
}

/* PSO3_CardColl_SaveFromGD (original: 0x8010C37C, 16 instructions).
 * Copies 0x400 bytes (+0x44) of the game data object for id r3 (low 16 bits) into the card
 * collection buffer at 0x804A6A10; nothing when there is no game data. */
void port_CardColl_SaveFromGD(CPUState* ctx) {
    const u32 data = guest_call(ctx, K_scrb_GetCurrentGameData, ctx->gpr[3] & 0xFFFF);
    if (data != 0) guest_call(ctx, SDK_memmove, CARD_COLL_BUFFER, data + GDATA_CARD_COLL, GDATA_CARD_COLL_BYTES);
}

/* PSO3_SlotValidity_Check (original: 0x80114F64, 18 instructions, leaf).
 * Walks the 7 slots of a save image (word at +0x428 of each): 1 when any slot's marker is neither
 * 0 nor the "empty" marker 0xA205B064. Args: r3 = save image (0 allowed). Result r3 = 0 / 1. */
void port_SlotValidity_Check(CPUState* ctx) {
    const u32 image = ctx->gpr[3];
    u32 result = 0;
    if (image != 0) {
        for (u32 i = 0; i < SAVE_SLOT_COUNT; i++) {
            const u32 marker = g_u32(ctx, image + SAVE_SLOT_MARKER + i * K_scrb_SLOT_STRIDE);
            if (marker != 0 && marker != SAVE_EMPTY_MARKER) { result = 1; break; }
        }
    }
    ctx->gpr[3] = result;
}

/* PSO3_GetIdentityPtr (original: 0x80115164, 14 instructions).
 * Address of the identity block (+4) of the current slot (index SMALL_DATA(-0x53FC)) in save image r3. */
void port_GetIdentityPtr(CPUState* ctx) {
    const u32 image = ctx->gpr[3];
    const u32 index = g_u32(ctx, G_SAVE_SLOT_INDEX);
    ctx->gpr[3] = image + index * K_scrb_SLOT_STRIDE + SAVE_SLOT_IDENTITY;
}

/* PSO3_GetGameDataPtr (original: 0x8011519C, 14 instructions).
 * Address of the game data (+0x420) of the current slot in save image r3. */
void port_GetGameDataPtr(CPUState* ctx) {
    const u32 image = ctx->gpr[3];
    const u32 index = g_u32(ctx, G_SAVE_SLOT_INDEX);
    ctx->gpr[3] = image + index * K_scrb_SLOT_STRIDE + SAVE_SLOT_GAMEDATA;
}

/* PSO3_SystemFile_VerifyCRC (original: 0x801180B0, 30 instructions).
 * Copies the system file (0x12C bytes at +0x2048 of the file buffer SMALL_DATA(-0x53D4)) to the system
 * object SMALL_DATA(-0x5404), zeroes its CRC word (+0) and compares the CRC32 of the block with the stored
 * one. Args: r3 = keep-on-failure flag (0: reset the system file to defaults when the CRC fails).
 * Result r3 = 1 CRC ok, 0 mismatch. */
void port_SystemFile_VerifyCRC(CPUState* ctx) {
    const u32 keep = ctx->gpr[3];
    guest_call(ctx, SDK_memmove, g_u32(ctx, G_MC_CARD_OBJ), g_u32(ctx, G_MC_SYSTEM_SIZE) + SYSFILE_BUF_OFFSET, SYSFILE_BYTES);
    const u32 sys = g_u32(ctx, G_MC_CARD_OBJ);
    const u32 stored = g_u32(ctx, sys + SYSFILE_CRC);
    g_w32(ctx, sys + SYSFILE_CRC, 0);
    const u32 crc = guest_call(ctx, K_scrb_CRC32, g_u32(ctx, G_MC_CARD_OBJ), SYSFILE_BYTES);
    if (crc != stored) {
        if (keep == 0) guest_call(ctx, PSO3_SystemFile_InitDefaults);                /* SystemFile_InitDefaults */
        ctx->gpr[3] = 0;
    } else {
        ctx->gpr[3] = 1;
    }
}

/* PSO3_DecryptBlock (original: 0x80118E74, 76 instructions, frame 0x20).
 * Same as DecryptGuildCard for the whole save image r3 (0x194B0 bytes of 7 slots): two scratch
 * images (InitAllSlots), SaveImage_Copy, cipher with seed word 1, copy back, destroy both, in-place
 * pass with seed word 0 and the tail word keyed by Get194AC. Args: r3 = image. */
void port_DecryptBlock(CPUState* ctx) {
    const u32 image = ctx->gpr[3];
    port_frame_enter(ctx, 0x20);
    /* two scratch images a, b: copy the image into a, decrypt a into b (seed word 1), copy b back */
    u32 a = guest_call(ctx, K_scrb_SysAlloc, K_scrb_SaveImage_Bytes);
    if (a != 0) a = guest_call(ctx, PSO3_InitAllSlots, a);
    u32 b = guest_call(ctx, K_scrb_SysAlloc, K_scrb_SaveImage_Bytes);
    if (b != 0) b = guest_call(ctx, PSO3_InitAllSlots, b);
    guest_call(ctx, PSO3_SaveImage_Copy, a, image);
    guest_call(ctx, K_scrb_V2Crypt_Init, K_scrb_CryptState, g_u32(ctx, K_scrb_CryptSeeds + 4));
    guest_call(ctx, K_scrb_LFG_Init, K_scrb_CryptState);
    guest_call(ctx, K_scrb_LFG_DecryptBuffer, K_scrb_CryptState, a, b, K_scrb_SaveImage_Bytes);
    guest_call(ctx, PSO3_SaveImage_Copy, image, b);
    guest_call(ctx, PSO3_SaveSlotArray7_Dtor, b, 1);
    guest_call(ctx, PSO3_SaveSlotArray7_Dtor, a, 1);
    /* second layer: in-place pass with seed word 0, then the tail pass keyed by the image's own key word */
    guest_call(ctx, K_scrb_V2Crypt_Init, K_scrb_CryptState, g_u32(ctx, K_scrb_CryptSeeds));
    guest_call(ctx, K_scrb_LFG_DecryptInPlace, K_scrb_CryptState, image, K_scrb_SaveImage_Bytes);
    const u32 tail_key = guest_call(ctx, PSO3_Object_Get194AC, image);        /* Object_Get194AC */
    guest_call(ctx, K_scrb_V2Crypt_Init, K_scrb_CryptState, tail_key);
    guest_call(ctx, K_scrb_V2Crypt_Crypt, K_scrb_CryptState, image, SAVE_TAIL_BYTES);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_GameData_TestFlags10_ThunkE (original: 0x8014E120, 9 ins).
 * Arg r3 = player. Returns PSO3_GameData_TestFlags10(player, 8). */
void port_GameData_TestFlags10_ThunkE(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_GameData_TestFlags10, ctx->gpr[3], 8);
}

/* PSO3_Battle_GetViewPlayerIfInStage (original: 0x8014E144, 45 ins).
 * Arg r3 = player index. Picks the player that the pad / rumble of `index` follows: in game mode 1
 * inside a battle stage the active player object (PSO3_Battle_GetActivePlayerObj); in game mode 4 the
 * view player index; otherwise only index 0 (returning r13-0x5BB8, the local slot; other indexes give
 * 0xFFFF). The pick is rejected (0xFFFF) when it is 0xFFFF or its game data has flag 8. */
void port_Battle_GetViewPlayerIfInStage(CPUState* ctx) {
    u32 player = ctx->gpr[3];
    if (g_u32(ctx, G_STORY_MODE_WORD_EZ) == 1 && guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0) {
        player = guest_call(ctx, PSO3_Battle_GetActivePlayerObj, player);
    } else if (g_u32(ctx, G_STORY_MODE_WORD_EZ) == 4) {
        player = guest_call(ctx, PSO3_Battle_GetViewPlayerIndex);
    } else if (player != 0) {
        ctx->gpr[3] = 0xFFFFu;
        return;
    } else {
        player = g_u32(ctx, G_GAME_HUD_SEAT);
    }
    if (player == 0xFFFFu) {
        ctx->gpr[3] = 0xFFFFu;
        return;
    }
    ctx->gpr[3] = (guest_call(ctx, PSO3_GameData_TestFlags10_ThunkE, player) != 0) ? 0xFFFFu : player;
}

/* PSO3_ChatLog_GetFirstEntry (original: 0x80154100, 71 ins, frame 0x20).
 * Despite the name: resolves overlapping chat-log windows. First clears the state bits of every window
 * in the 6 log lists (PSO3_ChatLog_GetFirstField(i); first window at +0x14, next at +0xC) with
 * PSO3_Object_Clear30Bits. Then, per list, for every window w and each later window x that is an idle
 * overlapping candidate (PSO3_TWindow_CheckIdleAndFlag4_Thunk) marks one of the two with state bit
 * 0x400 (PSO3_Object_Set30Bit400): x when w has "bit 8", w when x has it, else w when the float at
 * +0x5C of w is larger than x's, else x. */
void port_ChatLog_GetFirstEntry(CPUState* ctx) {
    /* pass 1: clear the state bits of every window in every list */
    for (u32 list = 0; list < CHATLOG_LIST_COUNT; list++) {
        const u32 head = guest_call(ctx, PSO3_ChatLog_GetFirstField, list);
        for (u32 w = g_u32(ctx, head + TOBJ_CHILD); w != 0; w = g_u32(ctx, w + TOBJ_NEXT))
            guest_call(ctx, PSO3_Object_Clear30Bits, w);
    }
    /* pass 2: per list, mark the loser of every overlapping window pair (w, x) with state bit 0x400 */
    for (u32 list = 0; list < CHATLOG_LIST_COUNT; list++) {
        const u32 head = guest_call(ctx, PSO3_ChatLog_GetFirstField, list);
        u32 w = g_u32(ctx, head + TOBJ_CHILD);
        if (w == 0) continue;
        while (g_u32(ctx, w + TOBJ_NEXT) != 0) {
            u32 x = guest_call(ctx, PSO3_TWindow_CheckIdleAndFlag4_Thunk, w, g_u32(ctx, w + TOBJ_NEXT));   /* CheckIdleAndFlag4_Thunk */
            while (x != 0) {
                if (guest_call(ctx, PSO3_Object_Get30Bit8, w) != 0) {
                    guest_call(ctx, PSO3_Object_Set30Bit400, x);
                } else if (guest_call(ctx, PSO3_Object_Get30Bit8, x) != 0) {
                    guest_call(ctx, PSO3_Object_Set30Bit400, w);
                } else if (sc_lfs(ctx, w + CHATWIN_SORT_FLOAT) > sc_lfs(ctx, x + CHATWIN_SORT_FLOAT)) {
                    guest_call(ctx, PSO3_Object_Set30Bit400, w);
                } else {
                    guest_call(ctx, PSO3_Object_Set30Bit400, x);
                }
                x = guest_call(ctx, PSO3_TWindow_CheckIdleAndFlag4_Thunk, w, g_u32(ctx, x + TOBJ_NEXT));
            }
            w = g_u32(ctx, w + TOBJ_NEXT);
        }
    }
}

/* PSO3_ChatLog_GetFirstField (original: 0x801577A0, 21 ins).
 * Arg r3 = list index. Returns the word at +0 of the chat-log record (0x1C bytes each at 0x804AC9B0):
 * record `index` when PSO3_UiLayout_GetFlag1 is set, else record 0. */
void port_ChatLog_GetFirstField(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    if (guest_call(ctx, PSO3_UiLayout_GetFlag1) != 0)
        ctx->gpr[3] = g_u32(ctx, K_scrc_ChatLogLists + index * CHATLOG_RECORD_SIZE);
    else
        ctx->gpr[3] = g_u32(ctx, K_scrc_ChatLogLists);
}

/* PSO3_CardModule_ModTex_End(this) (original: 0x8022714C, 8 ins): marks the object for deletion
 * (Object_MarkForDelete_Thunk10). */
void port_CardModule_ModTex_End(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Object_MarkForDelete_Thunk10, ctx->gpr[3]);
}

/* PSO3_Battle_IsScene0EAnd440CIs1() (original: 0x8022B308, 16 ins): 1 when the current scene is 0xE
 * and the word at r13-0x440C is 1. */
void port_Battle_IsScene0EAnd440CIs1(CPUState* ctx) {
    u32 r = 0;
    if (guest_call(ctx, K_Scene_GetCurrent) == 0xe) r = g_u32(ctx, G_STORY_MODE_WORD_EZ) == 1 ? 1 : 0;
    ctx->gpr[3] = r;
}

/* PSO3_CardTrade_SaveResult(this, _, a, b) (original: 0x802F85D4, 35 ins): TObject_Ctor, vtable
 * 0x804864E0, +0 = r13-0x6658, +0x2C / +0x1C / +0x20 = 0, the two words at 0x804F6AF8 cleared,
 * +0x30 = 0, +0x24 = b (r6), +0x28 = a (r5).  Returns `this`. */
void port_CardTrade_SaveResult(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a = ctx->gpr[5], b = ctx->gpr[6];
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCCAeOptionBack);
    g_w32(ctx, self + CTRADE_OWNER, g_u32(ctx, SMALL_DATA(-0x6658)));
    g_w32(ctx, self + CTRADE_SLOT_2C, 0);
    g_w32(ctx, self + CTRADE_SLOT_1C, 0);
    g_w32(ctx, self + CTRADE_SLOT_20, 0);
    g_w32(ctx, CTRADE_GLOBAL_WORD_0, 0);
    g_w32(ctx, CTRADE_GLOBAL_WORD_1, 0);
    g_w32(ctx, self + CTRADE_SLOT_30, 0);
    g_w32(ctx, self + CTRADE_ARG_B, b);
    g_w32(ctx, self + CTRADE_ARG_A, a);
    ctx->gpr[3] = self;
}
