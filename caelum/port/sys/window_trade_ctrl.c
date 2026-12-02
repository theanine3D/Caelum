/* Hot-function batch130 (2026-11-27 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch130.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* ---- field offsets, stack slots and constants named for the functions below ---- */

/* Download data block (DownloadData_VerifyCRC) and the download state that receives it. */
enum {
    DLDATA_LENGTH = 0x2040,         /* u32: payload length */
    DLDATA_CRC = 0x2044,            /* u32: stored CRC32 of the first 0x2048 bytes (zeroed while hashing) */
    DLDATA_PAYLOAD = 0x2048,        /* the payload starts after this 0x2048-byte header */
    DLSTATE_DATA = 0x58,            /* state: pointer to the payload */
    DLSTATE_LENGTH = 0x5C,          /* state: payload length */
};

/* Memory card / save system. */
#define SD_CARD_CHAN        G_CARD_CHAR_SLOT     /* memory card channel/object */
#define SD_CARD_FILE_BLOCKS G_SD_CARD_FILE_BLOCKS     /* card file size in 0x2000-byte blocks (<< 13 = bytes) */
#define SD_CARD_WRITE_DATA  G_CARD_READ_SIZE     /* data pointer of the character file write */
#define SD_CARD_STATE       SMALL_DATA(-0x53F8)     /* card state word */
#define SD_CARD_WRITING     G_QVM_G_WRITING     /* "card write in progress" flag */
#define SD_SAVE_BASE        G_SAVE_BLOCK_B_8057CB0C     /* save data block (7 slots) */
#define SD_SAVE_CURRENT     G_SAVE_BLOCK_A_8057CB08     /* the current save data block */
#define SAVE_SLOT_STRIDE    0x39B4u                 /* bytes per save slot */
#define SAVE_SLOT_COUNT     7                       /* slot indices must be below this */
#define CARDFILE_SLOTS_SIZE 0x000194B0u             /* size of the 7-slot array inside the character file */
enum {
    CARDFILE_HEADER_SIZE = 0x2048,  /* the slot array follows this header in the card file */
    SAVE_SLOT_HEADER = 4,           /* slot address = table + slot * stride + 4 */
    SAVE_SLOT_GAMEDATA = 0x420,     /* the player's game data copy inside a slot */
    SAVE_GAMEDATA_SIZE = 0x358C,
    SAVE_CHECKSUM = 0x19428,        /* checksum word at the end of the slot array */
    BATTLESTATS_NAME = 0x2120,      /* s8 name text in the battle stats; 0 = empty */
    IDENTITY_NAME = 0x370,          /* name text inside the identity object */
    IDENTITY_NAME_SIZE = 0x50,
};

/* Window preset (Window_ApplyPreset_ThunkJ): 12-byte record at 0x8045AF24 copied to the stack. */
#define WINDOW_PRESET_SRC G_WINDOW_PRESET_SRC
enum { STK_PRESET_W0 = 8, STK_PRESET_W1 = 0xC, STK_PRESET_W2 = 0x10 };

/* TWindow with a widget (+0x84). */
enum { WINDOW_WIDGET = 0x84 };

/* TWindowSubSymbolChat: window fields, the face part object (+0x50) and the global flags. */
#define SD_SYMCHAT_MODE_WORD   G_SD_SYMCHAT_MODE_WORD  /* mode word sent in the packet; the mirror packet sends (word == 0) */
#define SD_SYMCHAT_MIRROR_FLAG G_SD_SYMCHAT_MIRROR_FLAG  /* nonzero: also send the mirrored packet */
enum {
    SYMCHAT_SLOT_INDEX = 0x1E,      /* s16: index of the symbol slot being edited */
    SYMCHAT_SYMBOL = 0x28,          /* symbol being edited */
    SYMCHAT_PART = 0x50,            /* object holding the face part position */
    FACEPART_POS_X = 0x6E,          /* s16 */
    FACEPART_POS_Y = 0x70,          /* s16 */
    FACEPART_MIRROR_WIDTH = 0x40,   /* mirrored x = 0x40 - x */
    FACEMENU_TEXT_FIRST = 0xD1,     /* menu text ids */
    FACEMENU_TEXT_SECOND = 0xD2,
};
#define FACEMENU_SCROLL_ARG1 0x5934u    /* r2-0x5934: f32 193.0, f1 of TWindow_SetScrollBottom */
#define FACEMENU_SCROLL_ARG2 0x592Cu    /* r2-0x592C: f32 127.0, f2 of TWindow_SetScrollBottom */

/* TWindowPart / TWindowSubSymbolChatPartsSet. */
#define SYMPART_VEC2_XY  0x5870u        /* r2-0x5870: f32 32.0 (both vec2 components of entry 0) */
#define SYMPART_RECT_W   0x586Cu        /* r2-0x586C: f32 185.0 (scaled rect width) */
#define SYMPART_RECT_H   0x5868u        /* r2-0x5868: f32 22.0 (scaled rect height) */
#define SYMPARTS_FLOAT98 0x5858u        /* r2-0x5858: f32 2.0, stored at +0x98 */
enum {
    PARTSSET_KIND = 0x6D,           /* part kind byte */
    PARTSSET_SCALE = 0x98,          /* f32 draw scale */
    SYMPART_ARG = 0x88,             /* pointer argument stored by SetScaledRectFromEntry / PartsSet */
    SYMPART_STATE_7A = 0x7A,        /* s16, set to 0x44 */
    SYMPART_BYTE_75 = 0x75,
    SYMPARTS_SIZE_A = 0x6E,         /* s16: 0x14 when the record kind is 1, else 0x20 */
    SYMPARTS_SIZE_B = 0x70,         /* s16: 0x20 */
    SYMPARTS_SLOT_A = 0x78,         /* first free list slot */
    SYMPARTS_SLOT_B = 0x7C,         /* second free list slot */
    SYMPARTS_PART_COUNT = 4,
};

/* TAdChrSelBSlotGC (character select slot). */
#define SD_CHRSEL_SLOT_INSTANCE SMALL_DATA(-0x4CDC)     /* singleton instance */
#define CHRSEL_VEC2_SRC G_CHRSEL_VEC2_SRC
enum {
    CHRSEL_VTABLE = 0x18,
    BSLOT_STATE = 0x1C,             /* state machine value */
    BSLOT_COUNTER = 0x24,           /* frame counter of the current state */
    CHRSEL_CLIPS_OBJ = 0x28,        /* object with five clips */
    CHRSEL_SLOT_TABLE_OBJ = 0x2C,
    CHRSEL_SLOTS_OBJ = 0x30,
    CHRSEL_UI_FIRST = 0x38,         /* two UI objects at +0x38, +0x3C */
    CHRSEL_UI_LAST = 0x3C,
    CHRSEL_WINDOW_FIRST = 0x40,     /* windows/children at +0x40.. */
    CHRSEL_WINDOW_LAST = 0x68,      /* last window released by StateReset */
    CHRSEL_CHILD_LAST = 0x7C,       /* last child released by the destructor */
    CHRSEL_OBJECT_SIZE = 0x80,
};

/* TAdEnterSerialAccessGC_ParseU32Hex. */
#define SERIAL_TEXT_BUFFER   G_SERIAL_TEXT_BUFFER    /* 0x40-byte result buffer */
#define SERIAL_SCAN_FORMAT   0x5038u        /* r2-0x5038: sscanf format */
#define SERIAL_PRINT_FORMAT  G_SERIAL_PRINT_FORMAT    /* sprintf format */
enum { STK_PARSED_VALUE = 8 };

/* TAdDialingGC. */
#define SD_DIAL_DISCONNECT_FLAG SMALL_DATA(-0x57DC)
#define DIAL_MSG_SRC_A G_DIAL_MSG_SRC_A
#define DIAL_MSG_SRC_B G_DIAL_MSG_SRC_B
enum {
    DIAL_MODE = 0x1C,               /* 0 Connecting, 1 ModeA, 2 ModeB */
    DIAL_MODEB_STATE = 0x20,        /* sub-state of ModeB / ModeA */
    DIAL_FRAME = 0x24,              /* frame counter */
    DIAL_SUBOBJ = 0x2C,             /* polled sub-object */
    DIAL_SIGNAL = 0x30,             /* s16 */
    DIAL_SIGNAL_PREV = 0x68,        /* s16: previous DIAL_SIGNAL */
    DIAL_STATUS = 0x9C,             /* s32: 0 or 0x10/0x11 end the wait */
    DIAL_MSG_WINDOW = 0xA8,
    DIAL_REDRAW = 0xAC,
    DIAL_TEXT = 0xB0,
    DIAL_TEXT_SIZE = 0x80,
    STK_DIAL_RECT_A = 0x10,
    STK_DIAL_RECT_B = 8,
};

/* Battle player tables. */
#define PLAYER_DEFAULT_BLOCK G_PLAYER_DEFAULT_BLOCK
#define PLAYER_REC_SIZE 0x14u
enum { PLAYER_BLOCK_8C = 0x8C };

/* Team slot table (16-byte records). */
enum {
    TEAM_SLOTS = 0xCBC,
    TEAM_SLOT_COUNT = 0xE4C,
    TEAM_CHILD_OBJ = 0xE50,
    TEAM_SLOT_SIZE = 0x10,
    STK_TEAM_SORTED = 8,
};


/* TWindowTradeCtrl (card trade controller): fields, layout widget ids and constants. */
enum {
    TRADECTRL_PARENT = 0x24,        /* parent passed to every window created here */
    TRADECTRL_EVENT_OBJ = 0x28,     /* object that fires the card-trade event texts */
    TRADECTRL_TRADE = 0x2C,         /* the trade (my side at +0x3C, partner side at +0x34) */
    WIDGET_TRADE_MAIN_MENU = 0x62,
    WIDGET_TRADE_CONFIRM_MENU = 0x65,
    WIDGET_TRADE_ACCEPT_CONFIRM = 0x66,
    WIDGET_TRADE_MY_INVENTORY = 0x67,
    WIDGET_TRADE_PARTNER_OFFER = 0x68,
    WIDGET_TRADE_MY_OFFER = 0x6B,
    TRADELIST_SIDE_A = 0x20,        /* trade window: the two trade lists */
    TRADELIST_SIDE_B = 0x24,
    STK_FIND_RESULT = 8,
};
#define TRADE_POPUP_SCROLL_ARG 0x3A48u      /* r2-0x3A48: f32 282.0, f1 of the scroll/popup calls */
#define PLAYERMENU_SCROLL_TOP  0x3AA4u      /* r2-0x3AA4: f32 290.0, f1 of TWindow_SetScrollTop */
#define PLAYERMENU_PRIORITY    0x3AA0u      /* r2-0x3AA0: f32 30300.0, f1 of SetPriorityAndReinsert */

/** 800F18D8 PSO3_ByteSwap16At2And16Alt22 (15 instructions). Byte-swaps the 16-bit fields at self+2, +4 and +6 in place (the +2 one through the Dup helper). */
void port_ByteSwap16At2And16Alt22(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);             /* ByteSwap16AtPlus2_Dup */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 4);         /* ByteSwap16InPlace */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 6);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F9D8C PSO3_DownloadData_VerifyCRC (27 instructions). r3 = download state, r4 = data block. The CRC32 of the first 0x2048 bytes
 * (with the stored CRC at +0x2044 zeroed) must match the stored one; on success the state gets length (+0x5C) and data pointer (+0x58),
 * result 0; on mismatch result -0xE0. */
void port_DownloadData_VerifyCRC(CPUState* ctx) {
    const u32 state = ctx->gpr[3], data = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = data;
    ctx->gpr[29] = state;
    const u32 stored = g_u32(ctx, data + DLDATA_CRC);
    ctx->gpr[30] = stored;
    g_w32(ctx, data + DLDATA_CRC, 0);
    const u32 crc = guest_call(ctx, PSO3_CRC32, data, DLDATA_PAYLOAD);
    g_w32(ctx, data + DLDATA_CRC, stored);
    if (crc != stored) {
        ctx->gpr[3] = (u32)-0xE0;
    } else {
        g_w32(ctx, state + DLSTATE_LENGTH, g_u32(ctx, data + DLDATA_LENGTH));
        g_w32(ctx, state + DLSTATE_DATA, data + DLDATA_PAYLOAD);
        ctx->gpr[3] = 0;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80114BD0 PSO3_MemCard_PrepareCharacterFile (110 instructions). Reads the character save file from the memory card into
 * a scratch buffer, decrypts the slot array copy and checks its checksum word against the current one.
 * Returns 1 if the card file is valid, 0 on any failure (every failure path frees the buffers it allocated). */
void port_MemCard_PrepareCharacterFile(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 K_FileName = G_CF_FILE_REC;     /* lis -0x7fbb; addi 0x5290 */
    const u32 K_SlotBase = G_CRYPT_SEEDS;     /* lis -0x7fb6; addi 0x7d28 */
    const u32 K_SlotSize = CARDFILE_SLOTS_SIZE;     /* lis 2; addi -0x6b50 */
    const u32 card = g_u32(ctx, SD_CARD_CHAN);
    u32 result = 0;

    if (guest_call(ctx, PSO3_MemCard_OpenByName, card, K_FileName, 1) != 0) {
        ctx->gpr[3] = 0;
        ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
        port_frame_leave(ctx, 0x10);
        return;
    }
    u32 size = g_u32(ctx, SD_CARD_FILE_BLOCKS) << 13;
    ctx->gpr[31] = size;
    const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, size);
    ctx->gpr[30] = buf;
    if (buf == 0) {
        ctx->gpr[3] = 0;
        ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
        port_frame_leave(ctx, 0x10);
        return;
    }
    guest_call(ctx, SDK_memset, buf, 0, size);
    ctx->gpr[31] = K_FileName;

    /* read the file; on failure probe the card and retry while it reports 1 */
    for (;;) {
        if (guest_call(ctx, PSO3_MemCard_ReadFileImpl, g_u32(ctx, SD_CARD_CHAN), K_FileName, buf,
                       g_u32(ctx, SD_CARD_FILE_BLOCKS)) == 0)            /* PSO3_MemCard_ReadFileImpl */
            break;
        if (guest_call(ctx, PSO3_MemCard_Probe, g_u32(ctx, SD_CARD_CHAN)) != 1) {
            guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, buf);
            ctx->gpr[3] = 0;
            ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
            port_frame_leave(ctx, 0x10);
            return;
        }
    }
    /* finish and close; retry the same way */
    for (;;) {
        if (guest_call(ctx, PSO3_MemCard_FinishAndClose, g_u32(ctx, SD_CARD_CHAN)) == 0)
            break;
        if (guest_call(ctx, PSO3_MemCard_Probe, g_u32(ctx, SD_CARD_CHAN)) != 1) {
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);
            ctx->gpr[3] = 0;
            ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
            port_frame_leave(ctx, 0x10);
            return;
        }
    }

    const u32 g118 = guest_call(ctx, PSO3_GetGlobal5404_Field118);
    g_w32(ctx, K_SlotBase + 4, g118);
    g_w32(ctx, K_SlotBase, g118);
    u32 slots = guest_call(ctx, PSO3_SysAlloc_8002C654, K_SlotSize);
    ctx->gpr[31] = slots;
    if (slots) {
        slots = guest_call(ctx, PSO3_InitAllSlots, slots);                 /* PSO3_InitAllSlots (r3 = the allocation) */
        ctx->gpr[31] = slots;
    }
    if (slots == 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);
        ctx->gpr[3] = 0;
        ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
        port_frame_leave(ctx, 0x10);
        return;
    }
    guest_call(ctx, SDK_memset, slots, 0, K_SlotSize);
    guest_call(ctx, SDK_memmove, slots, buf + CARDFILE_HEADER_SIZE, K_SlotSize);
    guest_call(ctx, PSO3_DecryptBlock, slots);
    const u32 current = g_u32(ctx, SD_SAVE_CURRENT);
    const u32 stored = g_u32(ctx, slots + SAVE_CHECKSUM);                  /* addis 2, -0x6bd8 */
    const u32 expected = g_u32(ctx, current + SAVE_CHECKSUM);
    result = (expected == stored) ? 1 : 0;
    guest_call(ctx, PSO3_SaveSlotArray7_Dtor, slots, 1);
    guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);
    ctx->gpr[3] = result;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80115AB4 PSO3_MemCard_WriteCharacterFileQuick (17 instructions). Sets the "writing" flag (r13-0x5ecc = 1), writes the
 *  character file (memcard file 1, name table 0x80455290, data/size from the two small-data globals) and sets the
 *  state word r13-0x53f8 to 0x12. Host effect: memory-card write. */
void port_MemCard_WriteCharacterFileQuick(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = G_CF_FILE_REC;           /* lis -0x7fbb; addi 0x5290 */
    ctx->gpr[3] = 1;
    g_w32(ctx, SD_CARD_WRITING, 1);
    ctx->gpr[5] = g_u32(ctx, SD_CARD_WRITE_DATA);
    ctx->gpr[6] = g_u32(ctx, SD_CARD_FILE_BLOCKS);
    guest_call(ctx, PSO3_MemCard_WriteFile, 1, G_CF_FILE_REC, ctx->gpr[5], ctx->gpr[6]);
    g_w32(ctx, SD_CARD_STATE, 0x12);
    port_frame_leave(ctx, 0x10);
}

/** 801164E8 PSO3_SaveSlot_IsUsed_Thunk6 (21 instructions). Returns the address of save slot `slot` (table at r13-0x5414, 0x39B4 bytes per
 * slot, +4 header) if PSO3_SaveSlot_IsUsed says it is in use, else 0. Argument r3 = slot index. */
void port_SaveSlot_IsUsed_Thunk6(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = slot;
    if (guest_call(ctx, PSO3_SaveSlot_IsUsed, g_u32(ctx, SD_SAVE_BASE), slot)) {
        ctx->gpr[3] = g_u32(ctx, SD_SAVE_BASE) + slot * SAVE_SLOT_STRIDE + SAVE_SLOT_HEADER;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801168D8 PSO3_SaveSlot_IsUsed_Thunk4 (21 instructions). Returns 1 when the slot index (r3) is below 7, the save-data
 *  base pointer (r13-0x5414) is set and PSO3_SaveSlot_IsUsed(base, slot) is nonzero; otherwise 0. */
void port_SaveSlot_IsUsed_Thunk4(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = slot;
    if (slot >= SAVE_SLOT_COUNT) {
        ctx->gpr[3] = 0;
    } else {
        const u32 base = g_u32(ctx, SD_SAVE_BASE);
        ctx->gpr[3] = base;
        if (base != 0 && guest_call(ctx, PSO3_SaveSlot_IsUsed, base, slot) != 0) ctx->gpr[3] = 1;
        else ctx->gpr[3] = 0;
    }
    port_frame_leave(ctx, 0x10);
}

/** 801176FC PSO3_SaveSystem_LoadCurrentIdentityAndCards (54 instructions). Stops rumble, then for each of the 4 players with a valid
 * save slot index (table PSO3_Global_GetAddr467c10) copies the identity name into the battle stats (when empty) and the current
 * game data into that save slot, updates the profile playtime and clears the low two flag bits; finally loads the card collection.
 * Returns 0xFFFF0000 (leftover r3). */
void port_SaveSystem_LoadCurrentIdentityAndCards(CPUState* ctx) {
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    guest_call(ctx, PSO3_Pad_StopAllRumble);                               /* Pad_StopAllRumble */
    const u32 slots = guest_call(ctx, PSO3_Global_GetAddr467c10);             /* Global_GetAddr467c10: 4 slot indices */
    ctx->gpr[29] = slots;
    for (u32 player = 0; player < 4; player++) {
        const u32 slot = g_u32(ctx, slots + player * 4);
        ctx->gpr[28] = player; ctx->gpr[31] = player * 4; ctx->gpr[27] = slot;
        if ((s32)slot < 0) continue;
        const u32 stats = guest_call(ctx, PSO3_GetBattleStats, player); /* GetBattleStats */
        ctx->gpr[30] = stats;
        if (!stats) continue;
        const u32 data = guest_call(ctx, PSO3_GetCurrentGameData, player);  /* GetCurrentGameData */
        ctx->gpr[26] = data;
        if (!data) continue;
        if (g_s8(ctx, stats + BATTLESTATS_NAME) == 0) {                   /* name empty: take it from the identity */
            const u32 identity = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, player);
            if (identity) guest_call(ctx, SDK_memmove, stats + BATTLESTATS_NAME, identity + IDENTITY_NAME, IDENTITY_NAME_SIZE);
        }
        guest_call(ctx, SDK_memmove, g_u32(ctx, SD_SAVE_CURRENT) + slot * SAVE_SLOT_STRIDE + SAVE_SLOT_GAMEDATA, data, SAVE_GAMEDATA_SIZE);
        guest_call(ctx, PSO3_Profile_UpdatePlaytimeAndTimestamp, data);                     /* Profile_UpdatePlaytimeAndTimestamp */
        g_w32(ctx, data, g_u32(ctx, data) & 0xFFFFFFFCu);
    }
    guest_call(ctx, PSO3_CardColl_LoadToGD);                               /* CardColl_LoadToGD */
    ctx->gpr[3] = 0xFFFF0000u;                                  /* lis r3, -1 */
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80118744 PSO3_SaveFile_EncryptAndCreate (17 instructions). Stores the global from 0x8011B4FC twice at 0x804A7D28/+4, encrypts the block in r13-0x5414 and creates the file entry 0. Returns 1. */
void port_SaveFile_EncryptAndCreate(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 global = guest_call(ctx, PSO3_Global_Get118);
    const u32 table = G_CRYPT_SEEDS; /* lis -0x7fb6; addi 0x7d28 */
    ctx->gpr[4] = table;
    g_w32(ctx, table + 4, global);
    g_w32(ctx, table, global);
    guest_call(ctx, PSO3_EncryptBlock, g_u32(ctx, SD_SAVE_BASE));
    guest_call(ctx, PSO3_CreateFileEntry, 0);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x10);
}

/** 80155318 PSO3_Window_ApplyPreset_ThunkJ (17 instructions). Copies a 12-byte preset record from 0x8045AF24 onto the
 * stack and tail-calls PSO3_Window_ApplyPreset(self, &record). */
void port_Window_ApplyPreset_ThunkJ(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 src = WINDOW_PRESET_SRC;            /* lis -0x7fba; addi -0x50dc */
    const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8);
    g_w32(ctx, sp + STK_PRESET_W0, w0);
    g_w32(ctx, sp + STK_PRESET_W1, w1);
    g_w32(ctx, sp + STK_PRESET_W2, w2);
    guest_call(ctx, PSO3_Window_ApplyPreset, self, sp + STK_PRESET_W0, w1, w0, src);
    port_frame_leave(ctx, 0x20);
}

/** 8016D008 PSO3_TWindow_OpenWithWidgetRefresh (29 instructions). Opens the window with its sound effect, then if it has a
 *  widget (+0x84) sets the widget's byte 0x18 to 2 (field 0x74 bit 1 set) or 1, and clears two groups of flag bits. */
void port_TWindow_OpenWithWidgetRefresh(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TWindow_OpenWithSE, self);
    const u32 widget = g_u32(ctx, self + WINDOW_WIDGET);
    if (widget != 0) {
        if (guest_call(ctx, PSO3_Field74_Bit1, self) != 0) guest_call(ctx, PSO3_Widget_SetByte18AndRefresh, g_u32(ctx, self + WINDOW_WIDGET), 2);
        else guest_call(ctx, PSO3_Widget_SetByte18AndRefresh, g_u32(ctx, self + WINDOW_WIDGET), 1);
    }
    guest_call(ctx, PSO3_Object_Clear74Bits678C, self);
    guest_call(ctx, PSO3_Object_Clear74Bits567B, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8017D6FC PSO3_TWindowSubSymbolChat_ApplyFacePartPos (35 instructions). Reads the face part position (halves at +0x6E / +0x70 of
 * the object at +0x50) and sends it as a small packet; when the flag at r13-0x4F40 is set, sends a second, mirrored packet
 * (x -> 0x40 - x, mode flag = (word at r13-0x4F48 == 0)). Argument r3 = window. Host effect: network packets. */
void port_TWindowSubSymbolChat_ApplyFacePartPos(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    const u32 part = g_u32(ctx, self + SYMCHAT_PART);
    const u32 posX = (u32)g_s16(ctx, part + FACEPART_POS_X);     /* GetSignedHalf6e */
    guest_call(ctx, PSO3_Object_GetSignedHalf6e, part);
    ctx->gpr[31] = posX;
    const u32 posY = (u32)g_s16(ctx, g_u32(ctx, self + SYMCHAT_PART) + FACEPART_POS_Y);   /* GetSignedHalf70 */
    guest_call(ctx, PSO3_Object_GetSignedHalf70, g_u32(ctx, self + SYMCHAT_PART));
    ctx->gpr[30] = posY;
    guest_call(ctx, PSO3_Net_SendSmallPacket, g_u32(ctx, self + SYMCHAT_SYMBOL), (u32)g_s16(ctx, self + SYMCHAT_SLOT_INDEX), posX, posY,
               g_u32(ctx, SD_SYMCHAT_MODE_WORD), g_u32(ctx, G_SYMCHAT_MODE_WORD2));
    if (g_u32(ctx, SD_SYMCHAT_MIRROR_FLAG) != 0) {
        const u32 mode = g_u32(ctx, SD_SYMCHAT_MODE_WORD);
        guest_call(ctx, PSO3_Net_SendSmallPacket, g_u32(ctx, self + SYMCHAT_SYMBOL), (u32)g_s16(ctx, self + SYMCHAT_SLOT_INDEX), FACEPART_MIRROR_WIDTH - posX, posY,
                   mode == 0 ? 1u : 0u, g_u32(ctx, G_SYMCHAT_MODE_WORD2));
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8017DCE8 PSO3_TWindowSubSymbolChat_FillFaceMenu (45 instructions). r4 = menu window. Clears it and adds text 0xD1 (enabled only if
 * the default table has a free entry) and text 0xD2, then sets flag 0x10, the scroll bottom and lays out the scrolling entries. */
void port_TWindowSubSymbolChat_FillFaceMenu(CPUState* ctx) {
    const u32 menu = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = menu;
    guest_call(ctx, PSO3_TWindowMenu_ClearItems, menu);             /* TWindowMenu_ClearItems */
    if ((s32)guest_call(ctx, PSO3_Table_CountFree12Default) > 0) {    /* Table_CountFree12Default */
        const u32 text = guest_call(ctx, PSO3_Text_GetGroup2, FACEMENU_TEXT_FIRST);
        guest_call(ctx, PSO3_TWindow_AddItem, menu, text, 6, 0x0C);          /* TWindow_AddItem */
    } else {
        const u32 text = guest_call(ctx, PSO3_Text_GetGroup2, FACEMENU_TEXT_FIRST);
        guest_call(ctx, PSO3_TWindow_AddItemDisabled, menu, text, 6, 0x0C);          /* TWindow_AddItemDisabled */
    }
    {
        const u32 text = guest_call(ctx, PSO3_Text_GetGroup2, FACEMENU_TEXT_SECOND);
        guest_call(ctx, PSO3_TWindow_AddItem, menu, text, 6, 0x10);
    }
    guest_call(ctx, PSO3_TWindowBase_SetFlag10, menu);             /* TWindowBase_SetFlag10 */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - FACEMENU_SCROLL_ARG1));
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - FACEMENU_SCROLL_ARG2));
    guest_call(ctx, PSO3_TWindow_SetScrollBottom, menu);             /* TWindow_SetScrollBottom(f1, f2) */
    guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, menu);             /* TWindow_LayoutEntriesScroll */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801806D4 PSO3_SlotList_AssignNext (37 instructions). r3 = window (row/col packed in it). If the number of free slots is below the
 * requested index, removes/resets that slot; otherwise marks the n-th still-free (non-0xFF) slot among the first 4 as used (0xFF). */
void port_SlotList_AssignNext(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    s32 want = (s32)guest_call(ctx, PSO3_Window_GetRowColPacked, self);     /* Window_GetRowColPacked */
    ctx->gpr[30] = (u32)want;
    const u32 list = guest_call(ctx, PSO3_Global_Get5d70);          /* Global_Get5d70 */
    ctx->gpr[29] = list;
    const s32 freeSlots = (s32)guest_call(ctx, PSO3_Object_GetFreeSlots, list);   /* Object_GetFreeSlots */
    if (freeSlots > want) {
        guest_call(ctx, PSO3_Slot_RemoveAndReset, list, (u32)want);      /* Slot_RemoveAndReset */
    } else {
        want -= freeSlots;
        ctx->gpr[30] = (u32)want;
        for (s32 i = 0; i < 4; i++) {
            ctx->gpr[31] = (u32)i;
            if (guest_call(ctx, PSO3_IsByteNotFFAtIndexed, list, (u32)i) != 0) {   /* IsByteNotFFAtIndexed */
                const s32 before = want;
                want--;
                ctx->gpr[30] = (u32)want;
                if (!(before > 0)) {
                    guest_call(ctx, PSO3_Object_SetFFAt20, list, (u32)i);       /* Object_SetFFAt20 */
                    break;
                }
            }
            ctx->gpr[31] = (u32)(i + 1);
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TWindowPart fields (named in readability round 3). */
enum {
    WPART_STYLE = 0x38,   /* u32 frame style of an icon part (cleared to 0) */
};

/** 80181458 PSO3_TWindowPart_SetScaledRectFromEntry (41 instructions). Stores arg r4 at +0x88 and zeroes the word it
 *  points to, then sets flag 2 on entry 2, resets entry 0 (vec2 at +0x14, scaled rect, +0x38 = 0), sets +0x7A = 0x44,
 *  recomputes +0x78 and clears byte +0x75. */
void port_TWindowPart_SetScaledRectFromEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    g_w32(ctx, self + SYMPART_ARG, arg4);
    g_w32(ctx, g_u32(ctx, self + SYMPART_ARG), 0);
    const u32 entry2 = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 2);
    ctx->gpr[31] = entry2;
    const u32 entry0 = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 0);
    ctx->gpr[31] = entry0;
    guest_call(ctx, PSO3_WinFlags2_Set2, entry2);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - SYMPART_VEC2_XY));
    ctx->fpr[2] = ctx->fpr[1];
    guest_call(ctx, PSO3_Object_StoreVec2At14, entry0);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - SYMPART_RECT_W));
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - SYMPART_RECT_H));
    guest_call(ctx, PSO3_TWindowPart_SetScaledRect, entry0);
    g_w32(ctx, entry0 + WPART_STYLE, 0);
    g_w16(ctx, self + SYMPART_STATE_7A, 0x44);
    guest_call(ctx, PSO3_Window_Compute78From7a, self);
    g_w8(ctx, self + SYMPART_BYTE_75, 0);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80181A64 PSO3_TWindowSubSymbolChatPartsSet_UpdateAndFlag (63 instructions). Stores the owner record, sets the part sizes (0x14/0x20 when the record's kind is 1, else 0x20/0x20), flags the 3 window entries of each of the 4 parts, looks up two free list slots, clears 0x6D and updates the preview parts. */
void port_TWindowSubSymbolChatPartsSet_UpdateAndFlag(CPUState* ctx) {
    const u32 self = ctx->gpr[3], rec = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - SYMPARTS_FLOAT98));
    g_w32(ctx, self + SYMPART_ARG, rec);
    write_f32(ctx, self + PARTSSET_SCALE, ctx->fpr[0]);
    if (g_u32(ctx, rec) == 1) {
        g_w16(ctx, self + SYMPARTS_SIZE_A, 0x14);
        g_w16(ctx, self + SYMPARTS_SIZE_B, 0x20);
    } else {
        g_w16(ctx, self + SYMPARTS_SIZE_A, 0x20);
        g_w16(ctx, self + SYMPARTS_SIZE_B, 0x20);
    }
    for (ctx->gpr[31] = 0; (s32)ctx->gpr[31] < SYMPARTS_PART_COUNT; ctx->gpr[31]++) {
        const u32 part = ctx->gpr[31];
        ctx->gpr[30] = guest_call(ctx, PSO3_TWindow_GetEntry_Thunk5, self, part);   /* entry kind 5 */
        ctx->gpr[29] = guest_call(ctx, PSO3_TWindow_GetEntry_Thunk6, self, part);   /* entry kind 6 */
        const u32 entryA = ctx->gpr[30];
        ctx->gpr[30] = guest_call(ctx, PSO3_TWindow_GetEntry_Thunk7, self, part);   /* entry kind 7 */
        guest_call(ctx, PSO3_WinFlags2_Set2, entryA);
        guest_call(ctx, PSO3_WinFlags2_Set2, ctx->gpr[29]);
        guest_call(ctx, PSO3_WinFlags2_Set2, ctx->gpr[30]);
    }
    const u32 list = guest_call(ctx, PSO3_Global_Get5d70);
    ctx->gpr[31] = list;
    g_w32(ctx, self + SYMPARTS_SLOT_A, guest_call(ctx, PSO3_List_FindFreeSlot, list, 0));
    g_w32(ctx, self + SYMPARTS_SLOT_B, guest_call(ctx, PSO3_List_FindFreeSlot, list, g_u32(ctx, self + SYMPARTS_SLOT_A) + 1));
    g_w8(ctx, self + PARTSSET_KIND, 0);
    guest_call(ctx, PSO3_TWindowSubSymbolChatPartsSet_UpdatePreviewParts, self);
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801AFD34 PSO3_TAdChrSelBSlotGC_StateReset (111 instructions). Releases every member object/window of the slot (clips, 2 UI objects, 10 windows), resets the slot tables, re-inits the 0x28 object and sets 0x24 = -1, 0x1C = 1. Returns -1. */
void port_TAdChrSelBSlotGC_StateReset(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = g_u32(ctx, self + CHRSEL_CLIPS_OBJ);
    if (obj) guest_call(ctx, PSO3_Ae_InitFiveClips, obj);
    for (u32 off = CHRSEL_UI_FIRST; off <= CHRSEL_UI_LAST; off += 4) {      /* UI objects: mark for delete */
        obj = g_u32(ctx, self + off);
        if (obj) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
            g_w32(ctx, self + off, 0);
        }
    }
    for (u32 off = CHRSEL_WINDOW_FIRST; off <= CHRSEL_WINDOW_LAST; off += 4) {      /* windows: close */
        obj = g_u32(ctx, self + off);
        if (obj) {
            guest_call(ctx, PSO3_Window_Close, obj);
            g_w32(ctx, self + off, 0);
        }
    }
    obj = g_u32(ctx, self + CHRSEL_SLOT_TABLE_OBJ);
    if (obj) guest_call(ctx, PSO3_TAdChrSel_ResetSlotTable, obj);
    obj = g_u32(ctx, self + CHRSEL_SLOTS_OBJ);
    if (obj) guest_call(ctx, PSO3_TAdChrSel_ClearSlots43C, obj);
    obj = g_u32(ctx, self + CHRSEL_CLIPS_OBJ);
    if (obj) guest_call(ctx, PSO3_Vec2_Copy_Thunk2, obj, 1, CHRSEL_VEC2_SRC /* lis -0x7fbf; addi 0x2768 */);
    ctx->gpr[3] = 0xFFFFFFFFu;
    ctx->gpr[0] = 1;
    g_w32(ctx, self + BSLOT_COUNTER, 0xFFFFFFFFu);
    g_w32(ctx, self + BSLOT_STATE, 1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B0444 PSO3_TAdChrSelBSlotGC_Dtor (124 instructions). Destructor: when self is non-null, installs its vtable
 *  (0x80468B70), marks the 16 child objects at +0x40..+0x7C for deletion (each non-null pointer is released and zeroed),
 *  clears the global r13-0x4CDC if set, runs the base destructor and frees self when (s16)arg4 > 0. Returns self. */
void port_TAdChrSelBSlotGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        g_w32(ctx, self + CHRSEL_VTABLE, VTABLE_TAdChrSelBSlotGC); /* lis -0x7fb9; addi -0x7490 */
        for (u32 off = CHRSEL_WINDOW_FIRST; off <= CHRSEL_CHILD_LAST; off += 4) {
            const u32 child = g_u32(ctx, self + off);
            if (child != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
                g_w32(ctx, self + off, 0);
            }
        }
        if (g_u32(ctx, SD_CHRSEL_SLOT_INSTANCE) != 0) g_w32(ctx, SD_CHRSEL_SLOT_INSTANCE, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B0634 PSO3_TAdChrSelBSlotGC_Ctor (21 instructions). Base constructor, sets the vtable-like pointer at 0x18 and the word at 0 (from r13-0x7308), clears the members. Returns self. */
void port_TAdChrSelBSlotGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + CHRSEL_VTABLE, VTABLE_TAdChrSelBSlotGC);
    g_w32(ctx, self, g_u32(ctx, G_CLASSDESC_TADCHRSELBSLOTGC));
    guest_call(ctx, PSO3_TAdChrSelBSlotGC_ClearMembers, self);
    guest_call(ctx, PSO3_TAdChrSelBSlotGC_Nop_1b03d0, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B0688 PSO3_TAdChrSelBSlotGC_Create (24 instructions). Singleton at r13-0x4CDC: returns the existing instance, else allocates 0x80
 * bytes, constructs it with the argument (r3) and stores it. */
void port_TAdChrSelBSlotGC_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 inst = g_u32(ctx, SD_CHRSEL_SLOT_INSTANCE);
    if (inst != 0) {
        ctx->gpr[3] = inst;
    } else {
        inst = guest_call(ctx, PSO3_Heap_Alloc_80134514, CHRSEL_OBJECT_SIZE);          /* Heap_Alloc */
        if (inst != 0) inst = guest_call(ctx, PSO3_TAdChrSelBSlotGC_Ctor, inst, arg);   /* TAdChrSelBSlotGC_Ctor */
        g_w32(ctx, SD_CHRSEL_SLOT_INSTANCE, inst);
        ctx->gpr[3] = inst;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B15FC PSO3_TAdEnterSerialAccessGC_ParseU32Hex (27 instructions). sscanf the text in r3 with the format at r2-0x5038 into a local u32 (0 first), clears the 0x40-byte buffer at 0x804D5470 and sprintf's the value into it. Returns the buffer address. */
void port_TAdEnterSerialAccessGC_ParseU32Hex(CPUState* ctx) {
    const u32 text = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 buffer = SERIAL_TEXT_BUFFER; /* lis -0x7fb3; addi 0x5470 */
    g_w32(ctx, sp + STK_PARSED_VALUE, 0);
    ctx->cr &= ~0x02000000u;                           /* crclr cr1eq (variadic call) */
    guest_call(ctx, 0x80346520u, text, GUEST_R2 - SERIAL_SCAN_FORMAT, sp + STK_PARSED_VALUE);
    guest_call(ctx, SDK_memset, buffer, 0, 0x40);
    ctx->cr &= ~0x02000000u;
    guest_call(ctx, SDK_sprintf, buffer, SERIAL_PRINT_FORMAT /* lis -0x7fbf; addi 0x28a0 */, g_u32(ctx, sp + STK_PARSED_VALUE));
    ctx->gpr[3] = buffer;
    port_frame_leave(ctx, 0x10);
}

/** 801B3EC8 PSO3_TAdDialingGC_StateModeB (42 instructions). State machine on the +0x20 state: 0 -> 1; 2 -> 3 when the
 * +0x9C value is 0 or 0x10/0x11, else 3 on a pad press; 3 -> mark the object for deletion; other states do nothing. */
void port_TAdDialingGC_StateModeB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const s32 state = g_s32(ctx, self + DIAL_MODEB_STATE);
    if (state == 0) {
        g_w32(ctx, self + DIAL_MODEB_STATE, 1);
    } else if (state == 2) {
        const s32 v = g_s32(ctx, self + DIAL_STATUS);
        if ((v >= 0x10 && v < 0x12) || v == 0) {
            g_w32(ctx, self + DIAL_MODEB_STATE, 3);
        } else if (guest_call(ctx, PSO3_Pad_IsPressedOrWithStick, self) != 0) {
            g_w32(ctx, self + DIAL_MODEB_STATE, 3);
        }
    } else if (state == 3) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B4204 PSO3_TAdDialingGC_PollDisconnect (26 instructions). Remembers the previous +0x30 value in +0x68, then either
 * clears +0x30 (flag at r13-0x57DC set) or polls the sub-object at +0x2C and clears +0x24 when +0x30 changed. */
void port_TAdDialingGC_PollDisconnect(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    g_w16(ctx, self + DIAL_SIGNAL_PREV, g_s16(ctx, self + DIAL_SIGNAL));
    if (g_u32(ctx, SD_DIAL_DISCONNECT_FLAG) != 0) {
        g_w16(ctx, self + DIAL_SIGNAL, 0);
        ctx->gpr[3] = self;
    } else {
        guest_call(ctx, 0x803AAE54u, self + DIAL_SUBOBJ);
        const s32 prev = g_s16(ctx, self + DIAL_SIGNAL_PREV);
        ctx->gpr[3] = (u32)prev;
        if (prev != g_s16(ctx, self + DIAL_SIGNAL)) g_w32(ctx, self + DIAL_FRAME, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B49DC PSO3_TAdDialingGC_Update (72 instructions). r3 = dialing screen. If the redraw flag (+0xAC) is set it clears it, creates the
 * message window (+0xA8) when missing (parenting it to self) and refills it with the text at +0xB0; then runs the state handler for
 * state (+0x1C): 0 Connecting, 1 ModeA, 2 ModeB; polls for disconnect and increments the frame counter (+0x24). Returns the old counter. */
void port_TAdDialingGC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if ((s32)g_u32(ctx, self + DIAL_REDRAW) != 0) {
        g_w32(ctx, self + DIAL_REDRAW, 0);
        if (g_u32(ctx, self + DIAL_MSG_WINDOW) == 0) {
            const u32 srcA = DIAL_MSG_SRC_A;       /* lis -0x7fbf; addi 0x2900 */
            const u32 srcB = DIAL_MSG_SRC_B;       /* lis -0x7fbf; addi 0x2908 */
            const u32 a0 = g_u32(ctx, srcA), a1 = g_u32(ctx, srcA + 4);
            const u32 b0 = g_u32(ctx, srcB), b1 = g_u32(ctx, srcB + 4);
            g_w32(ctx, sp + STK_DIAL_RECT_A, a0);
            g_w32(ctx, sp + STK_DIAL_RECT_A + 4, a1);
            g_w32(ctx, sp + STK_DIAL_RECT_B, b0);
            g_w32(ctx, sp + STK_DIAL_RECT_B + 4, b1);
            const u32 win = guest_call(ctx, PSO3_TWindowMessage_New, sp + STK_DIAL_RECT_A, sp + STK_DIAL_RECT_B, 1, 4);    /* TWindowMessage_New */
            g_w32(ctx, self + DIAL_MSG_WINDOW, win);
            if (g_u32(ctx, self + DIAL_MSG_WINDOW) != 0)
                guest_call(ctx, PSO3_TObject_SetParent, g_u32(ctx, self + DIAL_MSG_WINDOW), self);          /* TObject_SetParent */
        }
        if (g_u32(ctx, self + DIAL_MSG_WINDOW) != 0) {
            guest_call(ctx, PSO3_TWindow_AddLine, g_u32(ctx, self + DIAL_MSG_WINDOW), self + DIAL_TEXT, DIAL_TEXT_SIZE); /* TWindow_AddLine */
            guest_call(ctx, PSO3_TWindow_ResetLines, g_u32(ctx, self + DIAL_MSG_WINDOW));                    /* TWindow_ResetLines */
        }
    }
    const s32 state = g_s32(ctx, self + DIAL_MODE);
    if (state == 0) guest_call(ctx, PSO3_TAdDialingGC_StateConnecting, self);         /* StateConnecting */
    else if (state == 1) guest_call(ctx, PSO3_TAdDialingGC_StateModeA, self);    /* StateModeA */
    else if (state == 2) guest_call(ctx, PSO3_TAdDialingGC_StateModeB, self);    /* StateModeB */
    guest_call(ctx, PSO3_TAdDialingGC_PollDisconnect, self);                         /* PollDisconnect */
    const u32 counter = g_u32(ctx, self + DIAL_FRAME);
    ctx->gpr[3] = counter;
    g_w32(ctx, self + DIAL_FRAME, counter + 1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801BF4EC PSO3_MemCard_OpenSaveFileByName (33 instructions). Tries to open the name in r3 as save file 3 different ways in order; returns 0 as soon as one succeeds (nonzero), 1 if all three fail. */
void port_MemCard_OpenSaveFileByName(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = name;
    u32 result = 1;
    if (guest_call(ctx, PSO3_MemCard_OpenByName, name, G_STR_CARD_SYSTEM /* lis -0x7fbb; addi 0x52e4 */, 1) != 0) result = 0;
    else if (guest_call(ctx, PSO3_MemCard_OpenByName, name, G_CF_FILE_REC /* lis -0x7fbb; addi 0x5290 */, 1) != 0) result = 0;
    else if (guest_call(ctx, PSO3_MemCard_OpenByName, name, G_STR_CARD_GUILD_FALLBACK /* lis -0x7fbb; addi 0x53c0 */, 1) != 0) result = 0;
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022C6F8 PSO3_Battle_GetPlayerBlock8C (25 instructions). For player index r3 (signed 16-bit): when the byte at +0x10 of its
 * 0x14-byte record (table 0x804D71A0) is non-negative, returns the pointer table entry (0x804D6C30 + 4*index) + 0x8C, else the
 * default block 0x804E1C58. */
void port_Battle_GetPlayerBlock8C(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 index = (u32)(s32)(s16)ctx->gpr[3];
    ctx->gpr[31] = index;
    if (guest_call(ctx, PSO3_Object_CheckByte10NonNeg, G_PLAYER_VALID /* lis -0x7fb3; addi 0x71a0 */ + index * PLAYER_REC_SIZE)) {
        ctx->gpr[3] = g_u32(ctx, G_PLAYER_TABLE /* lis -0x7fb3; addi 0x6c30 */ + index * 4u) + PLAYER_BLOCK_8C;
    } else {
        ctx->gpr[3] = PLAYER_DEFAULT_BLOCK;                      /* lis -0x7fb2; addi 0x1c58 */
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8026DCD8 PSO3_TeamSlots_RemoveAndMove (54 instructions). Selection-sorts the team slot table (16-byte records at +0xCBC, count at +0xE4C, free slots marked by a halfword -1): repeatedly picks the live record that FindIndexById ranks lowest, copies it to a stack buffer, re-inits the picked record, then moves the sorted buffer back and stores the new count. */
void port_TeamSlots_RemoveAndMove(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x1C0);
    ctx->gpr[24] = self;
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0;
    ctx->gpr[28] = 0;
    while ((s32)ctx->gpr[28] < g_s32(ctx, self + TEAM_SLOT_COUNT)) {
        ctx->gpr[25] = 0;
        ctx->gpr[27] = 0;
        ctx->gpr[30] = 0;
        while ((s32)ctx->gpr[27] < g_s32(ctx, self + TEAM_SLOT_COUNT)) {
            ctx->gpr[26] = self + (ctx->gpr[30] + TEAM_SLOTS);
            ctx->gpr[0] = (u32)g_s16(ctx, ctx->gpr[26]);
            if (g_s16(ctx, ctx->gpr[26]) != -1) {
                if (ctx->gpr[25] == 0 || (s32)guest_call(ctx, PSO3_TeamSlots_FindIndexById_Thunk, self, ctx->gpr[25], ctx->gpr[26]) > 0)
                    ctx->gpr[25] = ctx->gpr[26];
            }
            ctx->gpr[27]++;
            ctx->gpr[30] += TEAM_SLOT_SIZE;
        }
        const u32 picked = ctx->gpr[25];
        ctx->gpr[3] = sp + STK_TEAM_SORTED + ctx->gpr[31];
        ctx->gpr[29]++;
        ctx->gpr[31] += TEAM_SLOT_SIZE;
        guest_call(ctx, PSO3_Struct10_CopyShortsWords, ctx->gpr[3], picked);
        guest_call(ctx, PSO3_Record_InitSentinels3, picked);
        ctx->gpr[28]++;
    }
    guest_call(ctx, SDK_memmove, self + TEAM_SLOTS, sp + STK_TEAM_SORTED, ctx->gpr[29] << 4);
    g_w32(ctx, self + TEAM_SLOT_COUNT, ctx->gpr[29]);
    ctx->gpr[24] = saved_r24;
    ctx->gpr[25] = saved_r25;
    ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x1C0);
}

/** 8026E020 PSO3_Object_MarkForDelete_Thunk9 (16 instructions). If the child object at +0xE50 exists, marks it for delete and
 * clears the pointer. Argument r3 = owner. Returns the child pointer (leftover r3) or 0. */
void port_Object_MarkForDelete_Thunk9(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 child = g_u32(ctx, self + TEAM_CHILD_OBJ);
    ctx->gpr[3] = child;
    if (child != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);            /* UIObject_MarkForDelete */
        g_w32(ctx, self + TEAM_CHILD_OBJ, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* AiObj (random AI vector object) creation: stack slots, record table and constants. */
#define AI_RECORD_TABLE   G_AI_RECORD_TABLE   /* table of 0x1C-byte records, picked by a random index */
#define AI_PARAM_TEMPLATE G_AI_PARAM_TEMPLATE   /* 0x30-byte parameter block template */
#define AI_RAND_BIAS_F64  G_AIOBJ_INT_BIAS   /* f64 0x4330000080000000: int-to-double conversion bias */
#define CONST_RAND_SCALE  0x3D10u       /* r2-0x3D10: f32 3.0517578125e-05 (1/32768, scales the raw rand) */
#define CONST_RAND_RANGE  0x3D14u       /* r2-0x3D14: f32 3.0, number of records the scaled rand maps onto */
#define CONST_AI_OFFSET   0x3D18u       /* r2-0x3D18: f32 0.0, added to the record floats */
#define AIOBJ_SIZE        0xCCu         /* heap size of the AiObjVec */
enum {
    AIREC_SIZE = 0x1C,              /* bytes per table record */
    AIREC_F0 = 0x00, AIREC_F4 = 0x04, AIREC_F8 = 0x08, AIREC_FC = 0x0C,
    AIREC_F10 = 0x10, AIREC_F14 = 0x14, AIREC_F18 = 0x18,
    STK_AI_PARAMS = 8,              /* 0x30-byte parameter block handed to AiObjVec_Ctor */
    STK_AIP_REC4 = 0x08, STK_AIP_RECFC = 0x0C, STK_AIP_POS_X = 0x10, STK_AIP_REC0_BIASED = 0x14,
    STK_AIP_POS_Z = 0x18, STK_AIP_ARG_F1 = 0x1C, STK_AIP_REC10 = 0x20,
    STK_AIP_POS_X2 = 0x2C, STK_AIP_REC18_BIASED = 0x30, STK_AIP_POS_Z2 = 0x34,
    STK_AI_CONV_HI = 0x38,          /* f64 scratch of the rand int-to-double conversion: high word 0x43300000 */
    STK_AI_CONV_LO = 0x3C,          /* low word: rand ^ 0x80000000 */
    STK_AI_FCTIW_HI = 0x40,         /* fctiw result scratch (the integer is in the low word) */
    STK_AI_FCTIW_LO = 0x44,
    STK_AI_SAVED_F31 = 0x60,
};

/* TFlagB8Setter. */
#define TFLAGB8_VTABLE G_TFLAGB8_VTABLE
enum { TFLAGB8_VTABLE_OFF = 0x18 };

/* Battle prep screen: 4-entry pad slot menu. */
#define PADMENU_TEMPLATE   G_PADMENU_TEMPLATE  /* window template of the menu */
#define PADMENU_FORMAT     G_PADMENU_FORMAT  /* sprintf format of an entry */
#define PADMENU_SCROLL_A   G_PADMENU_SCROLL_A  /* f32 169.0, f1 of TWindow_SetScrollBottom */
#define PADMENU_SCROLL_B   G_PADMENU_SCROLL_B  /* f32 168.0, f2 of TWindow_SetScrollBottom */
enum {
    BATTLEPREP_PADMENU = 0x78,      /* the pad slot menu window */
    BATTLEPREP_SOURCE = 0xA8,       /* object passed to GetPadSlotState */
    BATTLEPREP_SLOT_STATES = 0x15C, /* 4 words: pad state per slot */
    RULETEXT_PADMENU_TITLE = 0x16,
    RULETEXT_SLOT_LABEL = 0x0F,
    STK_PADMENU_NUMBER = 8,         /* digit words of the slot number */
    STK_PADMENU_LABEL = 0x10,       /* formatted entry text */
};

/* Object with 10 fade children (+0x24) and a flag word per child (+0x4C). */
enum {
    FADEOBJ_CHILDREN = 0x24,
    FADEOBJ_CHILD_FLAGS = 0x4C,
    FADEOBJ_CHILD_COUNT = 10,
    FADEOBJ_FLAG_FADING = 1,
};

/* Event script commands and the objects they drive. */
#define EVSE_TABLE G_EVSE_TABLE          /* sound effect numbers by command value */
enum {
    EVSE_COUNT = 0x32,
    EVCMD_VALUE = 4,                /* s16 operand of the current command */
    EVCMD_MODE = 6,                 /* s16 second operand */
    EVSCRIPT_TARGET = 0x20,         /* object the fade / list commands act on */
    CTEVENT_TEXT_ARG = 0x18,        /* card-trade event text that takes one %s argument */
    CTEVENT_TRADE_FAILED = 0x1A,
    STK_RECBA = 8,                  /* kind-0xBA network record */
    STK_RECBA_HALF = 0xC,
    STK_RECBA_ARG5 = 0x10,
    STK_RECBA_ARG6 = 0x14,
    TRADECTRL_MY_WINDOW = 0x3C,     /* trade list window of my side */
    TRADECTRL_PARTNER_WINDOW = 0x40,/* trade list window of the partner side */
};

/** 8026E89C PSO3_AiObj_CreateWithRandomVecAlt4 (84 instructions). Picks a random entry (rand scaled by two float constants, truncated)
 * of a table of 0x1C-byte records at 0x8041C858, builds a 0x30-byte parameter block on the stack (template copied from 0x8041CA50,
 * then patched with record floats, the position at r5 and the f1 argument), allocates 0xCC bytes, constructs the AiObjVec with
 * (owner r3, r4, params) and sets its vector B8 from the record. Returns the new object (or 0). Host effect: rand(). */
void port_AiObj_CreateWithRandomVecAlt4(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], pos = ctx->gpr[5];
    const f64 f31 = ctx->fpr[31], f31ps1 = ctx->ps1[31];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    port_save_fpr(ctx, sp + STK_AI_SAVED_F31, 31);
    ctx->fpr[31] = ctx->fpr[1]; ctx->ps1[31] = ctx->fpr[1];       /* fmr f31, f1 */
    ctx->gpr[29] = arg3; ctx->gpr[30] = arg4; ctx->gpr[31] = pos;
    /* step 1: random value, converted to double the PPC way (xoris + 0x43300000 bias) */
    const u32 rnd = guest_call(ctx, SDK_rand);
    const u32 biased = rnd ^ 0x80000000u;                         /* xoris: bias rand into signed range */
    g_w32(ctx, sp + STK_AI_CONV_LO, biased);
    g_w32(ctx, sp + STK_AI_CONV_HI, 0x43300000u);
    const double bias = read_f64(ctx, AI_RAND_BIAS_F64);
    double f0 = read_f64(ctx, sp + STK_AI_CONV_HI);
    double f1 = g_f32(ctx, GUEST_R2 - CONST_RAND_SCALE);
    double f2 = (float)(f0 - bias);
    f0 = g_f32(ctx, GUEST_R2 - CONST_RAND_RANGE);
    f1 = (float)(f1 * f2);
    f0 = (float)(f0 * f1);
    set_fpr(ctx, 0, f0); set_fpr(ctx, 1, f1); set_fpr(ctx, 2, f2);
    {
        u64 bits;
        if (ppc_fctiw(ctx, f0, true, &bits)) { union { u64 u; double d; } v = { bits }; f0 = v.d; }
        union { double d; u64 u; } b = { f0 };
        g_w32(ctx, sp + STK_AI_FCTIW_HI, (u32)(b.u >> 32)); g_w32(ctx, sp + STK_AI_FCTIW_LO, (u32)b.u);
        set_fpr(ctx, 0, f0);
        ctx->gpr[3] = (u32)b.u;
    }
    /* step 2: pick the table record from the scaled random value */
    const u32 record = AI_RECORD_TABLE + ctx->gpr[3] * AIREC_SIZE;
    ctx->gpr[28] = record;
    /* step 3: fill the parameter block: template, then record floats, position and the f1 argument */
    for (u32 i = 0; i < 12; i++) g_w32(ctx, sp + STK_AI_PARAMS + i * 4, g_u32(ctx, AI_PARAM_TEMPLATE + i * 4));
    const float c = g_f32(ctx, GUEST_R2 - CONST_AI_OFFSET);
    const float rec0 = g_f32(ctx, record + AIREC_F0), rec18 = g_f32(ctx, record + AIREC_F18);
    const float px = g_f32(ctx, pos), pz = g_f32(ctx, pos + 8);   /* position x / z */
    const float f3 = (float)(rec0 + c);
    const float f0n = (float)(rec18 + c);
    const float rec4 = g_f32(ctx, record + AIREC_F4), rec0c = g_f32(ctx, record + AIREC_FC), rec10 = g_f32(ctx, record + AIREC_F10);
    set_fpr(ctx, 2, rec0); set_fpr(ctx, 1, c); set_fpr(ctx, 0, rec18); set_fpr(ctx, 4, px);
    set_fpr(ctx, 3, f3); set_fpr(ctx, 2, pz); set_fpr(ctx, 0, f0n);
    set_fpr(ctx, 6, rec4); set_fpr(ctx, 5, rec0c); set_fpr(ctx, 1, rec10);
    write_f32(ctx, sp + STK_AIP_REC4, rec4);
    write_f32(ctx, sp + STK_AIP_RECFC, rec0c);
    write_f32(ctx, sp + STK_AIP_POS_X, px);
    write_f32(ctx, sp + STK_AIP_REC0_BIASED, f3);
    write_f32(ctx, sp + STK_AIP_POS_Z, pz);
    write_f32(ctx, sp + STK_AIP_ARG_F1, ctx->fpr[31]);
    write_f32(ctx, sp + STK_AIP_REC10, rec10);
    write_f32(ctx, sp + STK_AIP_POS_X2, px);
    write_f32(ctx, sp + STK_AIP_REC18_BIASED, f0n);
    write_f32(ctx, sp + STK_AIP_POS_Z2, pz);
    /* step 4: allocate and construct the AiObjVec, then set its vector B8 from the record */
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, AIOBJ_SIZE);                 /* Heap_Alloc */
    ctx->gpr[31] = obj;
    if (obj) {
        obj = guest_call(ctx, PSO3_AiObjVec_Ctor, obj, arg3, arg4, sp + STK_AI_PARAMS);   /* AiObjVec_Ctor */
        ctx->gpr[31] = obj;
    }
    set_fpr(ctx, 1, g_f32(ctx, record + AIREC_F10));
    set_fpr(ctx, 2, g_f32(ctx, record + AIREC_F14));
    set_fpr(ctx, 3, g_f32(ctx, record + AIREC_F8));
    guest_call(ctx, PSO3_AiObj_SetVecB8, obj);                            /* AiObj_SetVecB8 */
    ctx->gpr[3] = obj;
    ctx->fpr[31] = f31; ctx->ps1[31] = (f64)(f32)f31ps1;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

/** 80272188 PSO3_TFlagB8Setter_Dtor (22 instructions). Destructor: when self is non-null, installs its vtable
 *  (0x8047E510), runs the NPC base destructor and frees self when (s16)arg4 > 0. Returns self. */
void port_TFlagB8Setter_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        ctx->gpr[5] = G_CARDRULER_HI;          /* lis -0x7fb8 */
        g_w32(ctx, self + TFLAGB8_VTABLE_OFF, TFLAGB8_VTABLE); /* install this class vtable */
        /* run the base destructor, then free when the delete flag (s16 arg4 > 0) is set */
        guest_call(ctx, PSO3_TObjNpcBase_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8028CC48 PSO3_BattlePrep_BuildPadSlotMenu (87 instructions). r3 = battle-prep screen. First call: builds the 4-entry pad slot menu
 * (+0x78): per slot the pad state (GetPadSlotState) is stored at +0x15C+4*i, the label is "<rule text 0xF> <number>" and the item is
 * enabled when the state is 0. Later calls just reopen it (OpenWithSE). Both then clear/set the menu's 0x74 flag bits. */
void port_BattlePrep_BuildPadSlotMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[27] = self;
    u32 menu = g_u32(ctx, self + BATTLEPREP_PADMENU);
    if (menu == 0) {
        /* first call: create the menu titled by rule text 0x16 */
        const u32 title = guest_call(ctx, PSO3_RuleText_Get, RULETEXT_PADMENU_TITLE);                    /* RuleText_Get */
        menu = guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll_Thunk, PADMENU_TEMPLATE, 4, title);   /* CreateWithScroll_Thunk */
        g_w32(ctx, self + BATTLEPREP_PADMENU, menu);
        const u32 fmt = PADMENU_FORMAT;
        ctx->gpr[30] = fmt;
        /* one entry per pad slot: store its state, label it "<rule text> <number>", enable it when the state is 0 */
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[28] = i;
            ctx->gpr[31] = i * 4;
            const u32 state = guest_call(ctx, PSO3_BattlePrep_GetPadSlotState, g_u32(ctx, self + BATTLEPREP_SOURCE), i);   /* BattlePrep_GetPadSlotState */
            const u32 off = i * 4 + BATTLEPREP_SLOT_STATES;
            ctx->gpr[29] = off;
            g_w32(ctx, self + off, state);
            const u32 pad = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) != 0 ? 1 : 2;
            guest_call(ctx, PSO3_Number_ToDigitWords, i + 1, sp + STK_PADMENU_NUMBER, 1, pad);                  /* Number_ToDigitWords */
            const u32 text = guest_call(ctx, PSO3_RuleText_Get, RULETEXT_SLOT_LABEL);
            ctx->cr &= ~0x02000000u;            /* crclr 6 (variadic call, no vector args) */
            guest_call(ctx, SDK_sprintf, sp + STK_PADMENU_LABEL, fmt, text, sp + STK_PADMENU_NUMBER);
            if (g_u32(ctx, self + off) == 0)
                guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, self + BATTLEPREP_PADMENU), sp + STK_PADMENU_LABEL, 5, i);   /* TWindow_AddItem */
            else
                guest_call(ctx, PSO3_TWindow_AddItemDisabled, g_u32(ctx, self + BATTLEPREP_PADMENU), sp + STK_PADMENU_LABEL, 5, i);   /* TWindow_AddItemDisabled */
        }
        /* cursor to the first entry, scroll window, layout */
        ctx->gpr[28] = 4;
        ctx->gpr[31] = 16;
        guest_call(ctx, PSO3_TWindowMenu_SetCursorClamped, g_u32(ctx, self + BATTLEPREP_PADMENU), 0);                 /* TWindowMenu_SetCursorClamped */
        set_fpr(ctx, 1, g_f32(ctx, PADMENU_SCROLL_A));     /* f32 169.0 */
        set_fpr(ctx, 2, g_f32(ctx, PADMENU_SCROLL_B));          /* f32 168.0 */
        ctx->gpr[4] = PADMENU_SCROLL_A;
        guest_call(ctx, PSO3_TWindow_SetScrollBottom, g_u32(ctx, self + BATTLEPREP_PADMENU));                    /* TWindow_SetScrollBottom */
        guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, g_u32(ctx, self + BATTLEPREP_PADMENU));                    /* TWindow_LayoutEntriesScroll */
        guest_call(ctx, PSO3_Object_Set74Bit200, g_u32(ctx, self + BATTLEPREP_PADMENU));                    /* Object_Set74Bit200 */
    } else {
        /* later calls: reopen the existing menu */
        guest_call(ctx, PSO3_TWindow_OpenWithSE, menu);                                       /* TWindow_OpenWithSE */
    }
    /* in both cases adjust the menu's 0x74 flag bits */
    guest_call(ctx, PSO3_Object_Clear74Bits567C, g_u32(ctx, self + BATTLEPREP_PADMENU));                        /* Object_Clear74Bits567C */
    guest_call(ctx, PSO3_Object_Clear74Bits345, g_u32(ctx, self + BATTLEPREP_PADMENU));                        /* Object_Clear74Bits345 */
    guest_call(ctx, PSO3_Object_Clear74Bits678B, g_u32(ctx, self + BATTLEPREP_PADMENU));                        /* Object_Clear74Bits678B */
    guest_call(ctx, PSO3_Object_Set74Bit1000, g_u32(ctx, self + BATTLEPREP_PADMENU));                        /* Object_Set74Bit1000 */
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 802907A0 PSO3_ByteSwap16At2And32Alt56 (13 instructions). Byte-swaps the halfword at +2 and the word at +0xC of the record in r3 (through two callees). Returns the second callee's r3. */
void port_ByteSwap16At2And32Alt56(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0xC);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80291B14 PSO3_Object_MarkForDelete_Thunk17 (58 instructions). r3 = object with 10 child slots at +0x24, r4 = slot index (-1 = all,
 * else 0..9; anything else does nothing), r5 = fade value. A non-empty slot with r5 > 0 gets CopyRgba(child, r5) and flag 1 at
 * +0x4C+4*i; with r5 <= 0 the child is marked for delete and the slot cleared. */
void port_Object_MarkForDelete_Thunk17(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 idx = (s32)ctx->gpr[4];
    const s32 fade = (s32)ctx->gpr[5];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[26] = self;
    ctx->gpr[27] = (u32)fade;
    if (idx == -1 || (idx >= 0 && idx < FADEOBJ_CHILD_COUNT)) {
        /* idx -1: every slot; otherwise just slot idx. Per non-empty slot: fade > 0 -> recolor + flag, else delete */
        if (idx == -1) {
            ctx->gpr[30] = 0;
            for (s32 i = 0; i < FADEOBJ_CHILD_COUNT; i++) {
                ctx->gpr[28] = (u32)i;
                ctx->gpr[31] = (u32)(i * 4);
                const u32 slot = self + (u32)(i * 4);
                ctx->gpr[29] = slot;
                const u32 child = g_u32(ctx, slot + FADEOBJ_CHILDREN);
                ctx->gpr[3] = child;
                if (child != 0) {
                    if (fade > 0) {
                        guest_call(ctx, PSO3_ParticleCtrl_CopyRgba_ThunkA, child, (u32)fade);           /* ParticleCtrl_CopyRgba_ThunkA */
                        g_w32(ctx, slot + FADEOBJ_CHILD_FLAGS, g_u32(ctx, slot + FADEOBJ_CHILD_FLAGS) | FADEOBJ_FLAG_FADING);
                    } else {
                        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);                      /* UIObject_MarkForDelete */
                        g_w32(ctx, slot + FADEOBJ_CHILDREN, 0);
                    }
                }
            }
        } else {
            const u32 slot = self + ((u32)idx << 2);
            ctx->gpr[29] = (u32)idx << 2;
            ctx->gpr[30] = slot;
            const u32 child = g_u32(ctx, slot + FADEOBJ_CHILDREN);
            ctx->gpr[3] = child;
            if (child != 0) {
                if (fade > 0) {
                    guest_call(ctx, PSO3_ParticleCtrl_CopyRgba_ThunkA, child, (u32)fade);
                    g_w32(ctx, slot + FADEOBJ_CHILD_FLAGS, g_u32(ctx, slot + FADEOBJ_CHILD_FLAGS) | FADEOBJ_FLAG_FADING);
                } else {
                    guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
                    g_w32(ctx, slot + FADEOBJ_CHILDREN, 0);
                }
            }
        }
    }
    ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80292E28 PSO3_EvOp_PlaySE (22 instructions). Event-script opcode: plays sound effect number (s16 at cmd+4) from the
 * table at 0x8041E328 when it is in 0..0x31. */
void port_EvOp_PlaySE(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 cmd = guest_call(ctx, PSO3_EventScript_CurCmd, ctx->gpr[3]);
    const s32 id = g_s16(ctx, cmd + EVCMD_VALUE);
    if (id >= 0 && (u32)id < EVSE_COUNT) {
        const u32 se = g_u32(ctx, EVSE_TABLE + (u32)id * 4);
        guest_call(ctx, PSO3_SE_Play_80130608, se, 0, 0, 0);
    } else {
        ctx->gpr[3] = cmd;
    }
    port_frame_leave(ctx, 0x10);
}

/** 80292F20 PSO3_EventScript_CurCmd_Thunk3 (19 instructions). Starts a UI fade on the object at +0x20: the "in" variant when the
 * current script command's halfword at +4 is non-zero, else the "out" variant. Returns the fade call's result. */
void port_EventScript_CurCmd_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 cmd = guest_call(ctx, PSO3_EventScript_CurCmd, self);           /* EventScript_CurCmd */
    if (g_s16(ctx, cmd + EVCMD_VALUE) != 0) guest_call(ctx, PSO3_UiFade_Start_ThunkA, g_u32(ctx, self + EVSCRIPT_TARGET));
    else guest_call(ctx, PSO3_UiFade_Start_ThunkB, g_u32(ctx, self + EVSCRIPT_TARGET));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802932D0 PSO3_EventScript_CurCmd_Thunk2 (22 instructions). r3 = event script. Reads the current command: its s16 at +6 selects
 * SetParentAndFlag (non-zero) or ProcessSlot (zero) on the object at +0x20 with the s16 slot number at +4. */
void port_EventScript_CurCmd_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 cmd = guest_call(ctx, PSO3_EventScript_CurCmd, self);         /* EventScript_CurCmd */
    ctx->gpr[4] = cmd;
    const s32 mode = g_s16(ctx, cmd + EVCMD_MODE);
    const u32 obj = g_u32(ctx, self + EVSCRIPT_TARGET);
    const u32 slot = (u32)g_s16(ctx, cmd + EVCMD_VALUE);
    if (mode != 0) guest_call(ctx, PSO3_Object_SetParentAndFlag_Thunk, obj, slot);     /* Object_SetParentAndFlag_Thunk */
    else guest_call(ctx, PSO3_List_ProcessSlot, obj, slot);               /* List_ProcessSlot */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80297EEC PSO3_TCShopTradeSequence_CreatePlayerSelectMenu (54 instructions). Builds the player-select menu window:
 * one entry per player (name text of identity +0x370, id = index), the entry `disabledIdx` (arg r5) disabled.
 * r3 = sequence, r4 = layout widget id, r5 = index to disable. Returns the menu window. */
void port_TCShopTradeSequence_CreatePlayerSelectMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 widget = ctx->gpr[4], disabledIdx = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = widget;
    ctx->gpr[29] = disabledIdx;
    u32 lim = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, g_u32(ctx, self + TRADECTRL_PARENT)) & 0xFFFFu;   /* u16 at +0x1C */
    ctx->gpr[31] = lim;
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, widget);
    const u32 menu = guest_call(ctx, PSO3_TWindowMenu_Create, pos, 4, lim);
    ctx->gpr[30] = menu;
    s32 i = 0;
    ctx->gpr[31] = 0;
    for (;;) {
        const s32 count = (s32)guest_call(ctx, PSO3_GetGlobal7A98);
        if (!(i < count)) break;
        const u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, (u32)i);
        if ((u32)i != disabledIdx)
            guest_call(ctx, PSO3_TWindow_AddItem, menu, ident + IDENTITY_NAME, 6, (u32)i);
        else
            guest_call(ctx, PSO3_TWindow_AddItemDisabled, menu, ident + IDENTITY_NAME, 6, (u32)i);
        i++;
        ctx->gpr[31] = (u32)i;
    }
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - PLAYERMENU_SCROLL_TOP));
    guest_call(ctx, PSO3_TWindow_SetScrollTop, menu);                              /* PSO3_TWindow_SetScrollTop (f1) */
    guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, menu);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - PLAYERMENU_PRIORITY));
    guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsert, menu);                              /* PSO3_TWindowBase_SetPriorityAndReinsert (f1) */
    ctx->gpr[3] = menu;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80299CEC PSO3_CardTrade_FireEventWithText (19 instructions). r4 = argument string. Looks up the card-trade event text 0x18 and
 * sprintf()s it with r4 into the shared string buffer; returns the buffer base. */
void port_CardTrade_FireEventWithText(CPUState* ctx) {
    const u32 arg = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg;
    const u32 fmt = guest_call(ctx, PSO3_CardTrade_FireEvent, CTEVENT_TEXT_ARG);         /* CardTrade_FireEvent */
    ctx->gpr[31] = fmt;
    const u32 buf = guest_call(ctx, PSO3_StrBuf_GetBase);               /* StrBuf_GetBase */
    ctx->cr &= ~0x02000000u;                                    /* crclr 6 */
    guest_call(ctx, SDK_sprintf, buf, fmt, arg);
    guest_call(ctx, PSO3_StrBuf_GetBase);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80299D38 PSO3_CardTrade_ValidateBothSides (76 instructions). Validates each side's offered list against the other's:
 * returns the BuildMessage result for the first failing side, BuildMessage(self, 0, 2, 0) when both are fine, or 0 when a side
 * is missing / the check yielded 0 for both. Argument r3 = trade window (+0x20 / +0x24 = the two trade lists). */
void port_CardTrade_ValidateBothSides(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self; ctx->gpr[29] = 1;
    const u32 sideA = g_u32(ctx, self + TRADELIST_SIDE_A), sideB = g_u32(ctx, self + TRADELIST_SIDE_B);
    ctx->gpr[28] = sideA; ctx->gpr[27] = sideB;
    u32 ok = 1;
    if (sideA == 0 || sideB == 0) {
        ctx->gpr[3] = 0;
    } else {
        u32 result = 0, done = 0;
        const u32 a3c = guest_call(ctx, PSO3_Object_GetAt3c, sideA);      /* GetAt3c */
        const u32 b34 = guest_call(ctx, PSO3_Object_GetAt34, sideB);      /* GetAt34 */
        u32 r = guest_call(ctx, PSO3_List_FindValidEntry, a3c, b34, sp + STK_FIND_RESULT);   /* List_FindValidEntry */
        ctx->gpr[30] = r;
        if (r != 2) {
            if (r == 0) ok = 0;
            else {
                const u32 owner = guest_call(ctx, PSO3_CardTradeList_GetOwnerGameData, sideA);   /* CardTradeList_GetOwnerGameData */
                result = guest_call(ctx, PSO3_CardTrade_BuildMessage, self, owner, r, g_u32(ctx, sp + STK_FIND_RESULT));
                done = 1;
            }
        }
        if (!done) {
            const u32 b3c = guest_call(ctx, PSO3_Object_GetAt3c, sideB);
            ctx->gpr[30] = b3c;
            const u32 a34 = guest_call(ctx, PSO3_Object_GetAt34, sideA);
            r = guest_call(ctx, PSO3_List_FindValidEntry, b3c, a34, sp + STK_FIND_RESULT);
            ctx->gpr[30] = r;
            if (r != 2) {
                if (r == 0) ok = 0;
                else {
                    const u32 owner = guest_call(ctx, PSO3_CardTradeList_GetOwnerGameData, sideB);
                    result = guest_call(ctx, PSO3_CardTrade_BuildMessage, self, owner, r, g_u32(ctx, sp + STK_FIND_RESULT));
                    done = 1;
                }
            }
        }
        if (done) ctx->gpr[3] = result;
        else if (ok) guest_call(ctx, PSO3_CardTrade_BuildMessage, self, 0, 2, 0);
        else ctx->gpr[3] = 0;
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 8029A6C0 PSO3_Scene_IsOnlineOrOffline_Thunk2 (11 instructions). Calls the thunk with a constant 1 inserted as the
 * second argument: (a, b, c) -> thunk(a, 1, b, c). */
void port_Scene_IsOnlineOrOffline_Thunk2(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Scene_IsOnlineOrOffline_Thunk, a, 1, b, c);
    port_frame_leave(ctx, 0x10);
}

/** 8029AA3C PSO3_Scene_IsOnlineOrOffline_Thunk (27 instructions). Builds a 0xBA record on the stack (arg4 low byte as
 *  halfword at +4, arg5 at +8, arg6 at +0xC) and, when PSO3_Scene_IsOnlineOrOffline returns 0, sends it to the owner
 *  of the trade list (r3). Host effect: network send (or loopback). */
void port_Scene_IsOnlineOrOffline_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[28] = self; ctx->gpr[29] = arg4; ctx->gpr[30] = arg5; ctx->gpr[31] = arg6;
    guest_call(ctx, PSO3_Record_InitKindBA, sp + STK_RECBA);
    if (guest_call(ctx, PSO3_Scene_IsOnlineOrOffline) == 0) {
        g_w32(ctx, sp + STK_RECBA_ARG5, arg5);
        g_w16(ctx, sp + STK_RECBA_HALF, arg4 & 0xFF);
        g_w32(ctx, sp + STK_RECBA_ARG6, arg6);
        const u32 owner = guest_call(ctx, PSO3_CardTradeList_GetOwnerGameData_ThunkA, self);
        guest_call(ctx, PSO3_Net_SendToPlayerOrLoopback_Thunk2, sp + STK_RECBA, owner);
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 8029E97C PSO3_TWindow_ResetAndClampWithFilterViaThunk2 (21 instructions). If the window has a child at +0x40, resets
 * and clamps it with the filter from the +0x2C object's +0x34 slot (0, 0, 1 flags). */
void port_TWindow_ResetAndClampWithFilterViaThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + TRADECTRL_PARTNER_WINDOW) != 0) {
        const u32 filter = guest_call(ctx, PSO3_Object_GetAt34, g_u32(ctx, self + TRADECTRL_TRADE));
        guest_call(ctx, PSO3_TWindow_ResetAndClampWithFilter, g_u32(ctx, self + TRADECTRL_PARTNER_WINDOW), filter, 0, 0, 1);
    } else {
        ctx->gpr[3] = self;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029E9D0 PSO3_TWindow_ResetAndClampWithFilterViaThunk (24 instructions). If the child window at +0x3C exists: resets/clamps it with the query result of the object at +0x2C and sets its state field to 3. Otherwise returns r3 unchanged (self). */
void port_TWindow_ResetAndClampWithFilterViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[0] = g_u32(ctx, self + TRADECTRL_MY_WINDOW);
    if (ctx->gpr[0] != 0) {
        const u32 query = guest_call(ctx, PSO3_Object_QuerySub30, g_u32(ctx, self + TRADECTRL_TRADE));
        guest_call(ctx, PSO3_TWindow_ResetAndClampWithFilter, g_u32(ctx, self + TRADECTRL_MY_WINDOW), query, 0, 0, 1);
        guest_call(ctx, PSO3_Object_SetField8cAndTimer, g_u32(ctx, self + TRADECTRL_MY_WINDOW), 3);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029EB94 PSO3_TWindowTradeCtrl_CreateMyOfferList (43 instructions). Builds the "my offer" trade list window from the object at +0x2C (its 0x3C-field record), positions it from UI widget 0x6B, fires card-trade event 0x28 into the window helper, resets/clamps it and sets its flag 0x8000. Returns the new window, or 0 when the object or record is missing. */
void port_TWindowTradeCtrl_CreateMyOfferList(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 result = 0;
    const u32 owner = g_u32(ctx, self + TRADECTRL_TRADE);
    if (owner != 0) {
        const u32 record = guest_call(ctx, PSO3_Object_GetAt3c, owner);
        ctx->gpr[30] = record;
        if (record != 0) {
            const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, WIDGET_TRADE_MY_OFFER);
            const u32 list = guest_call(ctx, PSO3_TWindowTradeList_Create, pos, G_TRADELIST_MY_OFFER_RECT /* lis -0x7fbe; addi -0x13a4 */,
                                        g_u32(ctx, record + 4), g_u32(ctx, self + TRADECTRL_PARENT));
            ctx->gpr[31] = list;
            const u32 event = guest_call(ctx, PSO3_CardTrade_FireEvent, 0x28);
            guest_call(ctx, PSO3_TWindow_CreateHelper84, list, event);
            guest_call(ctx, PSO3_TWindow_ResetAndClampWithFilter, list, record, 0, 1, 1);
            guest_call(ctx, PSO3_Object_Set30Bit8000, list);
            ctx->gpr[3] = list;
            result = list;
        }
    }
    if (ctx->gpr[3] != result) ctx->gpr[3] = result;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029EC40 PSO3_TWindowTradeCtrl_CreatePartnerOfferList (48 instructions). Builds the partner's offer list window: needs the
 * trade at +0x2C and its object at +0x34; creates a TWindowTradeList at the layout widget position 0x68, names it with the
 * partner name, resets it with a filter and returns it (0 on a missing trade). Argument r3 = controller. */
void port_TWindowTradeCtrl_CreatePartnerOfferList(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 trade = g_u32(ctx, self + TRADECTRL_TRADE);
    if (trade == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 offer = guest_call(ctx, PSO3_Object_GetAt34, trade);    /* GetAt34 */
        ctx->gpr[30] = offer;
        if (offer == 0) {
            ctx->gpr[3] = 0;
        } else {
            const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, WIDGET_TRADE_PARTNER_OFFER);   /* UiLayout_GetWidgetPos */
            const u32 win = guest_call(ctx, PSO3_TWindowTradeList_Create, pos, G_TRADELIST_PARTNER_OFFER_RECT /* lis -0x7fbe; addi -0x13ac */,
                                       g_u32(ctx, offer + 4), g_u32(ctx, self + TRADECTRL_PARENT));
            const u32 name = guest_call(ctx, PSO3_Trade_GetPartnerName, g_u32(ctx, self + TRADECTRL_TRADE));   /* Trade_GetPartnerName */
            ctx->gpr[31] = win;
            guest_call(ctx, PSO3_TWindow_CreateHelper84, win, name);
            guest_call(ctx, PSO3_Object_SetField8cAndTimer, win, 0);
            guest_call(ctx, PSO3_TWindow_ResetAndClampWithFilter, win, offer, 0, 0, 1);
            guest_call(ctx, PSO3_Widget_SetByte18AndRefresh_Thunk, win);
            guest_call(ctx, PSO3_Object_Set30Bit8000, win);
            ctx->gpr[3] = win;
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029ED00 PSO3_TWindowTradeCtrl_CreateMyInventoryList (50 instructions). Creates the trade list window of my
 *  inventory from the sub-object of the object at +0x2C; returns the new window, or 0 when there is no object/sub-object. */
void port_TWindowTradeCtrl_CreateMyInventoryList(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 result = 0;
    const u32 obj = g_u32(ctx, self + TRADECTRL_TRADE);
    if (obj != 0) {
        const u32 sub = guest_call(ctx, PSO3_Object_QuerySub30, obj);
        ctx->gpr[30] = sub;
        if (sub != 0) {
            const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, WIDGET_TRADE_MY_INVENTORY);
            const u32 win = guest_call(ctx, PSO3_TWindowTradeList_Create, pos, G_TRADELIST_MY_INVENTORY_RECT /* lis -0x7fbe; addi -0x13b4 */,
                                       g_u32(ctx, sub + 4), g_u32(ctx, self + TRADECTRL_PARENT));
            ctx->gpr[31] = win;
            const u32 name = guest_call(ctx, PSO3_Trade_GetPartnerName_Thunk, g_u32(ctx, self + TRADECTRL_TRADE));
            guest_call(ctx, PSO3_TWindow_CreateHelper84, win, name);
            guest_call(ctx, PSO3_Object_SetField8cAndTimer, win, 0);
            guest_call(ctx, PSO3_TWindow_ResetAndClampWithFilter, win, sub, 0, 0, 1);
            guest_call(ctx, PSO3_Widget_SetByte18AndRefresh_Thunk, win);
            guest_call(ctx, PSO3_Object_Set30Bit8000, win);
            guest_call(ctx, PSO3_TWindow_ResetOpenState, win);
            result = win;
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029EECC PSO3_TWindowTradeCtrl_ShowTradeFailedMessage (15 instructions). Shows the trade-event 0x1A text through
 *  PSO3_TWindowTradeCtrl_ShowMessage(self, text). */
void port_TWindowTradeCtrl_ShowTradeFailedMessage(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 text = guest_call(ctx, PSO3_CardTrade_FireEvent, CTEVENT_TRADE_FAILED);
    guest_call(ctx, PSO3_TWindowTradeCtrl_ShowMessage, self, text);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029EF08 PSO3_TWindowTradeCtrl_ShowPartnerReadyMessage (28 instructions). If the controller has an event object (+0x28) and a
 * trade (+0x2C), fires the event with the partner name and shows the resulting message; returns the ShowMessage result (0 when
 * either is missing). Argument r3 = controller. */
void port_TWindowTradeCtrl_ShowPartnerReadyMessage(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + TRADECTRL_EVENT_OBJ) == 0 || g_u32(ctx, self + TRADECTRL_TRADE) == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 name = guest_call(ctx, PSO3_Trade_GetPartnerName_Thunk, g_u32(ctx, self + TRADECTRL_TRADE));       /* Trade_GetPartnerName_Thunk */
        const u32 msg = guest_call(ctx, PSO3_CardTrade_FireEventWithText, g_u32(ctx, self + TRADECTRL_EVENT_OBJ), name);  /* CardTrade_FireEventWithText */
        guest_call(ctx, PSO3_TWindowTradeCtrl_ShowMessage, self, msg);                                      /* ShowMessage */
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029EF78 PSO3_TWindowTradeCtrl_CreateAcceptConfirm (33 instructions). Creates the yes/no accept-confirm popup for the
 * trade (text group 0x4F, event 0x19, widget 0x66), cursor on "no" (1). Returns the popup. */
void port_TWindowTradeCtrl_CreateAcceptConfirm(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 popup = guest_call(ctx, PSO3_TWindowMessageYesNo_Create, self, g_u32(ctx, self + TRADECTRL_PARENT));
    ctx->gpr[29] = popup;
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, WIDGET_TRADE_ACCEPT_CONFIRM);
    ctx->gpr[30] = pos;
    const u32 ev = guest_call(ctx, PSO3_CardTrade_FireEvent, 0x19);
    ctx->gpr[31] = ev;
    const u32 text = guest_call(ctx, PSO3_Text_GetGroup2, 0x4F);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - TRADE_POPUP_SCROLL_ARG));
    guest_call(ctx, PSO3_Popup_CreateWithYesNo, popup, text, ev, pos);              /* PSO3_Popup_CreateWithYesNo (f1) */
    guest_call(ctx, PSO3_TWindowSub_SetMenuCursor, popup, 1);
    guest_call(ctx, PSO3_Object_FreeTwo, popup);
    ctx->gpr[3] = popup;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8029EFFC PSO3_TWindowTradeCtrl_CreateConfirmMenu (61 instructions). Builds the 4-entry confirm menu (scrolling menu at
 *  widget position 0x65; entries: event 0x14 (id 0x13), text 0x108 (id 0x18), text 0x103 (id 0x1C), event 0x16
 *  (id 0x19)), scrolls to top and returns the menu. */
void port_TWindowTradeCtrl_CreateConfirmMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    u32 text = guest_call(ctx, PSO3_Text_GetGroup2, 0x102);
    ctx->gpr[31] = text;
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, WIDGET_TRADE_CONFIRM_MENU);
    const u32 menu = guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll, pos, 4, text, g_u32(ctx, self + TRADECTRL_PARENT));
    ctx->gpr[31] = menu;
    text = guest_call(ctx, PSO3_CardTrade_FireEvent, 0x14);
    guest_call(ctx, PSO3_TWindow_AddItem, menu, text, 6, 0x13);
    text = guest_call(ctx, PSO3_Text_GetGroup2, 0x108);
    guest_call(ctx, PSO3_TWindow_AddItem, menu, text, 6, 0x18);
    text = guest_call(ctx, PSO3_Text_GetGroup2, 0x103);
    guest_call(ctx, PSO3_TWindow_AddItemImpl, menu, text, 6, 0x1C, 0xFFEE946Eu /* lis -0x11; addi -0x6b92 */);
    text = guest_call(ctx, PSO3_CardTrade_FireEvent, 0x16);
    guest_call(ctx, PSO3_TWindow_AddItemImpl, menu, text, 6, 0x19, 0xFFEE6ED8u /* lis -0x12; addi 0x6ed8 */);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - TRADE_POPUP_SCROLL_ARG));
    guest_call(ctx, PSO3_TWindow_SetScrollTop, menu);
    guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, menu);
    guest_call(ctx, PSO3_Object_Set30Bit8000, menu);
    ctx->gpr[3] = menu;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029F0F0 PSO3_TWindowTradeCtrl_CreateMainMenu (68 instructions). Builds the trade main menu: title text group 0x55,
 * widget 0x62, five items from card-trade events 0x12..0x16 (ids 3, 0xC, 0x13, 0x16, 0x19; the last two carry extra
 * values 0xFFEE946E and 0xFFEE6ED8). Returns the menu window. */
void port_TWindowTradeCtrl_CreateMainMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    const u32 text = guest_call(ctx, PSO3_Text_GetGroup2, 0x55);
    ctx->gpr[31] = text;
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, WIDGET_TRADE_MAIN_MENU);
    const u32 menu = guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll, pos, 5, text, g_u32(ctx, self + TRADECTRL_PARENT));
    ctx->gpr[31] = menu;
    u32 ev;
    ev = guest_call(ctx, PSO3_CardTrade_FireEvent, 0x12);
    guest_call(ctx, PSO3_TWindow_AddItem, menu, ev, 6, 3);
    ev = guest_call(ctx, PSO3_CardTrade_FireEvent, 0x13);
    guest_call(ctx, PSO3_TWindow_AddItem, menu, ev, 6, 0xC);
    ev = guest_call(ctx, PSO3_CardTrade_FireEvent, 0x14);
    guest_call(ctx, PSO3_TWindow_AddItem, menu, ev, 6, 0x13);
    ev = guest_call(ctx, PSO3_CardTrade_FireEvent, 0x15);
    guest_call(ctx, PSO3_TWindow_AddItemImpl, menu, ev, 6, 0x16, 0xFFEE946Eu);    /* PSO3_TWindow_AddItemImpl; lis -0x11; addi -0x6b92 */
    ev = guest_call(ctx, PSO3_CardTrade_FireEvent, 0x16);
    guest_call(ctx, PSO3_TWindow_AddItemImpl, menu, ev, 6, 0x19, 0xFFEE6ED8u);    /* lis -0x12; addi 0x6ed8 */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - TRADE_POPUP_SCROLL_ARG));
    guest_call(ctx, PSO3_TWindow_SetScrollTop, menu);                              /* PSO3_TWindow_SetScrollTop (f1) */
    guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, menu);
    guest_call(ctx, PSO3_Object_Set30Bit8000, menu);
    ctx->gpr[3] = menu;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
