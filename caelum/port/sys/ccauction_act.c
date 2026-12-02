/* rp2c.c - readable ports of region-specific functions (they differ between the PAL, USA and Japan discs;
 * these are the PAL bodies).
 *
 *   0x802EE240  PSO3_TCCAuctionAct_State3_RunLot        auction: one frame of the "lot running" state
 *   0x802EE7EC  PSO3_EntryCounter_RecvBracketTable      tournament entry counter: receive the bracket table
 *   0x802EFCF8  PSO3_TCardMapDataDL_ScanMemoryCards     list the downloaded map files on both memory cards
 *   0x802F21BC  PSO3_TAeLayer_Create_Thunk              create the auction's language-dependent layer
 *   0x802F25E8  PSO3_TCCAuctionActDisp_State_Build      auction display: build state
 *   0x802F35EC  PSO3_TCCAuctionRsltDisp_State_Build     auction result display: build state
 *   0x802F814C  PSO3_TAdMcSelectMcCard_Ctor             "select memory card" window constructor
 */
#include "port.h"

/* ---- small-data globals (r13 = 0x80581F20) ---- */
static const u32 G_Language          = G_GAME_FONT_SINGLE_BYTE_OK;  /* s32 the game language (0 = Japanese) */
static const u32 G_AuctionTickInit   = SMALL_DATA(-0x3BCC);  /* s8 "tick interval initialised" guard of RunLot */
static const u32 G_AuctionTickEvery  = SMALL_DATA(-0x3BD0);  /* s32 tick sound every N frames (35, set once) */
static const u32 G_BracketLimit      = SMALL_DATA(-0x3BB4);  /* s32 the highest valid bracket entry value */
static const u32 G_ActDispPkgName    = SMALL_DATA(-0x66B0);  /* u32 -> name of the auction display's Ae package */
static const u32 G_RsltDispPkgName   = SMALL_DATA(-0x66A8);  /* u32 -> name of the auction result display's Ae package */
static const u32 G_SelectMcCardName  = SMALL_DATA(-0x6660);  /* u32 -> the object name of TAdMcSelectMcCard */
static const u32 G_SelectMcCardInst  = SMALL_DATA(-0x3B68);  /* u32 -> the live TAdMcSelectMcCard (singleton) */
static const u32 G_UiObjA            = G_WEIGHT_OWNER_PTR;  /* u32 -> UI objects hidden (flag 0x10) while the window is open */
static const u32 G_UiObjB            = G_GAME_OBJ_ROOT_D;
static const u32 G_UiObjC            = G_SD_TASK_PARENT_5068;

/* ---- float constants (r2 = 0x80587340) ---- */
static const u32 C_BidSendFrames     = CONST_POOL(-0x30A8);  /* f32 0.33 - bid resend countdown, times the frame step */
static const u32 C_LotTickFrames     = CONST_POOL(-0x30A0);  /* f32 17.0 - frames of the ticking phase / hammer frame */
static const u32 C_LotEndFrames      = CONST_POOL(-0x309C);  /* f32 19.0 - frames until the lot is finished */

/* ---- data in the DOL / BSS ---- */
static const u32 D_IntToFloatBias    = 0x8042B578u;   /* f64 0x4330000080000000 (the int -> float bias) */
static const u32 S_MapFilePrefix     = 0x8042B5F8u;   /* "PSO3DL_m" - downloaded map file name prefix (8 chars compared) */
static const u32 S_SelectMcCardPkg   = 0x8042C424u;   /* the Ae package name of the select-card window */
static const u32 D_SelectMcCardVtbl  = VTABLE_TAdMcSelectMcCard;   /* TAdMcSelectMcCard vtable */
static const u32 D_PlayerEntryFlags  = 0x804F6798u;   /* u32[] per player; bit 1 = bracket table received */
static const u32 D_BracketTable      = 0x804F6698u;   /* 8 rows of 0x1C bytes; row +8: s32[4] entries */

/* ---- callees ---- */
static const u32 F_MenuSeq_IsStateJustChanged = PSO3_TCCMenuSeqBase_IsStateJustChanged;
static const u32 F_TAeLayer_Create_Thunk      = PSO3_TAeLayer_Create_Thunk;
static const u32 F_TAeLayer_Create            = PSO3_TAeLayer_Create;
static const u32 F_Object_Clear244Bit0        = PSO3_Object_Clear244Bit0;
static const u32 F_Object_Set244Bit1          = PSO3_Object_Set244Bit1;
static const u32 F_SE_Play                    = PSO3_SE_Play_80130608;
static const u32 F_SE_PlayKeyed               = PSO3_SE_PlayKeyed_80130424;
static const u32 F_AuctionAct_SendBidUpdate   = PSO3_TCCAuctionAct_SendBidUpdate;
static const u32 F_Video_GetFrameStep         = PSO3_Video_GetFrameStep;
static const u32 F_AuctionUi_SetDisplayBC     = PSO3_AuctionUi_SetDisplayBC;
static const u32 F_MenuSeq_SetState           = PSO3_TCCMenuSeqBase_SetState;
static const u32 F_ByteSwap16At2And16Alt3     = PSO3_ByteSwap16At2And16Alt3;
static const u32 F_Object_CheckResult         = PSO3_Object_CheckResult;
static const u32 F_Battle_GetLocalPlayerIndex = PSO3_Battle_GetLocalPlayerIndex;
static const u32 F_MapDL_ClearEntries         = PSO3_TCardMapDataDL_ClearEntries;
static const u32 F_MemCard_Probe              = PSO3_MemCard_Probe;
static const u32 F_MemCard_Mount              = PSO3_MemCard_Mount;
static const u32 F_MemCard_GetLastStatus      = PSO3_MemCard_GetLastStatus;
static const u32 F_CARDCheckEx                = SDK_CARDCheckEx;
static const u32 F_CARDGetStatus              = SDK_CARDGetStatus;
static const u32 F_CARDDelete                 = SDK_CARDDelete;
static const u32 F_Lang_GetFileSuffix         = PSO3_Lang_GetFileSuffix;
static const u32 F_strncmp                    = SDK_strncmp;
static const u32 F_strlen                     = SDK_strlen;
static const u32 F_strcpy                     = SDK_strcpy;
static const u32 F_MemCard_ReadFile           = PSO3_MemCard_ReadFile;
static const u32 F_MemCard_FinishAndClose     = PSO3_MemCard_FinishAndClose;
static const u32 F_MapDL_DecodeMapFile        = PSO3_TCardMapDataDL_DecodeMapFile;
static const u32 F_AePackage_CreateForLang    = PSO3_AePackage_CreateForLang;
static const u32 F_AePackage_Create           = PSO3_AePackage_Create;
static const u32 F_Field28_Bit1               = PSO3_Field28_Bit1_8024F884;
static const u32 F_AuctionUi_EnsureLayers     = PSO3_AuctionUi_EnsureLayers;
static const u32 F_LayoutElem_CreateTextBoxAe = PSO3_LayoutElem_CreateTextBoxAe;
static const u32 F_ActDisp_SetState           = PSO3_TCCAuctionActDisp_SetState;
static const u32 F_Object_Get64               = PSO3_Object_Get64;
static const u32 F_Table_GetActiveEntry       = PSO3_Table_GetActiveEntry;
static const u32 F_AeObjCard_AttachToLiveCard = PSO3_TCCAeObjCardBase_AttachToLiveCard;
static const u32 F_Heap_Alloc                 = PSO3_Heap_Alloc_80134514;
static const u32 F_DeckCardView_Ctor          = PSO3_DeckCardView_Ctor;
static const u32 F_CardSpriteFlags_Thunk      = PSO3_TCardDetailPage_ApplyCardSpriteFlags_Thunk;
static const u32 F_Object_GetField24IfFlag    = PSO3_Object_GetField24IfFlag;
static const u32 F_LayoutElem_SetAeSprite     = PSO3_LayoutElem_SetAeSprite;
static const u32 F_PointBar_CreateForPlayer   = PSO3_TCCAeObjPointBar_CreateForPlayer;
static const u32 F_RsltDisp_SetState          = PSO3_TCCAuctionRsltDisp_SetState;
static const u32 F_TObject_Ctor               = PSO3_TObject_Ctor_80134A60;
static const u32 F_UIObject_SetFlag0x10       = PSO3_UIObject_SetFlag0x10_80018538;
static const u32 F_CardObjFlags_Set80         = PSO3_CardObjFlags_Set80;
static const u32 F_LayoutElem_SetTextByIndex  = PSO3_LayoutElem_SetTextByIndex_8024EFF0;
static const u32 F_TAdMcCheckGC_Create        = PSO3_TAdMcCheckGC_Create;
static const u32 F_LayoutElem_Clear           = PSO3_LayoutElem_Clear_8024EEE4;
static const u32 F_AeAnim_SetMode             = PSO3_AeAnim_SetMode_8024F1E4;
static const u32 F_AeFlags4_Clear161          = PSO3_AeFlags4_Clear161;
static const u32 F_LayoutElem_SetKind4        = PSO3_LayoutElem_SetKind4;

/* ---- helpers ---- */
static f64 rp2c_lfd(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4);
    return x.d;
}
static void rp2c_stfd(CPUState* ctx, u32 a, f64 v) {
    union { u64 u; f64 d; } x;
    x.d = v;
    g_w32(ctx, a, (u32)(x.u >> 32));
    g_w32(ctx, a + 4, (u32)x.u);
}
static f64 rp2c_f64_from_bits(u64 bits) { union { u64 u; f64 d; } x; x.u = bits; return x.d; }

/* =====================================================================================
 * TCCAuctionAct (the auction sequence) fields used by RunLot
 */
enum {
    AUC_UI          = 0x68,   /* u32 -> the auction UI object (+0x244 flags: bit0 hammer anim, bit1 sold) */
    AUC_LOT         = 0x6C,   /* s32 index of the lot being auctioned */
    AUC_LOT_COUNT   = 0x70,   /* s32 number of lots */
    AUC_LOT_FRAME   = 0x94,   /* s32 frames since the lot started */
    AUC_BID_TIMER   = 0x98,   /* s32 frames until the next bid update may be sent */
    AUC_A0          = 0xA0,   /* s32[2] cleared when the lot starts */
    AUC_FLAGS       = 0xAC,   /* u32 bit0 = a bid changed, send an update */
};
enum { SE_LOT_START = 0x51478, SE_LOT_TICK = 0x51479, SE_LOT_SOLD = 0x52319 };

/* The int -> float idiom of RunLot: f2 = (f32)(k * frame_step), the bias words {0x43300000, v ^ 0x80000000}
 * at sp+8 (stack leftovers others may read), f1 = the bias double, f0 = (f32)(double - bias) = (f32)v.
 * Leaves f0/f1/f2 exactly as the original does (f1 is the function's final f1) and returns f0; *f2 gets f2. */
static f64 rp2c_lot_frame_vs(CPUState* ctx, u32 sp, u32 k_addr, s32 v, f64* f2_out) {
    const f64 f2 = (f64)(f32)((f64)g_f32(ctx, k_addr) * ctx->fpr[1]);
    g_w32(ctx, sp + 8, 0x43300000u);
    ctx->fpr[1] = rp2c_lfd(ctx, D_IntToFloatBias);          /* lfd: ps1[1] keeps the frame step */
    g_w32(ctx, sp + 0xC, (u32)v ^ 0x80000000u);
    const f64 f0 = (f64)(f32)(rp2c_lfd(ctx, sp + 8) - ctx->fpr[1]);
    ctx->fpr[2] = f2; ctx->ps1[2] = f2;
    ctx->fpr[0] = f0; ctx->ps1[0] = f0;
    *f2_out = f2;
    return f0;
}

/* PSO3_TCCAuctionAct_State3_RunLot(TCCAuctionAct* self)  (original 0x802EE240, 147 instructions)
 * One frame of the "lot is running" state of the card auction.
 *  - On the first frame of the state: (re)creates the UI layer, clears the lot frame counter and the two
 *    words at +0xA0, clears the UI's hammer bit and plays the lot-start sound.
 *  - Bid updates: the countdown at +0x98 is decremented; when it was <= 0 and a bid changed (flags bit0),
 *    the update packet is sent, the bit cleared and the countdown reloaded with (s32)(0.33 * frame step).
 *  - While the lot frame is below 17 * frame step a tick sound plays every 35th frame (interval set once).
 *  - At exactly 17 * frame step the lot is sold: UI "sold" bit, final bid update, sold sound, and the next
 *    lot's numbers are shown if there is a next lot.
 *  - The frame counter advances; at 19 * frame step the lot index advances and the state becomes 3 (next lot)
 *    or 4 (all lots done).
 * Host-side effects: plays sounds, sends a network packet (SendBidUpdate).
 * Result: r3 = self when the state changed, else the last frame counter ^ 0x80000000 (an idiom leftover);
 * f1 = the int->float bias double. */
void port_TCCAuctionAct_State3_RunLot(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    f64 f0, f2;

    if (guest_call(ctx, F_MenuSeq_IsStateJustChanged, self) != 0) {
        guest_call(ctx, F_TAeLayer_Create_Thunk, g_u32(ctx, self + AUC_UI));
        g_w32(ctx, self + AUC_LOT_FRAME, 0);
        for (u32 i = 0; i < 2; i++)
            g_w32(ctx, self + AUC_A0 + 4 * i, 0);
        guest_call(ctx, F_Object_Clear244Bit0, g_u32(ctx, self + AUC_UI));
        guest_call(ctx, F_SE_Play, SE_LOT_START, 0, 0, 0);
    }

    /* bid update countdown */
    const s32 timer = g_s32(ctx, self + AUC_BID_TIMER);
    g_w32(ctx, self + AUC_BID_TIMER, (u32)(timer - 1));
    if (timer <= 0 && (g_u32(ctx, self + AUC_FLAGS) & 1u)) {
        guest_call(ctx, F_AuctionAct_SendBidUpdate, self);
        g_w32(ctx, self + AUC_FLAGS, g_u32(ctx, self + AUC_FLAGS) & ~1u);
        guest_call(ctx, F_Video_GetFrameStep);
        /* (s32)(0.33f * step) via fctiwz + stfd at sp+8; the low word is the new countdown */
        f64 v = (f64)(f32)((f64)g_f32(ctx, C_BidSendFrames) * ctx->fpr[1]);
        u64 bits;
        if (ppc_fctiw(ctx, v, true, &bits)) v = rp2c_f64_from_bits(bits);
        ctx->fpr[0] = v;
        rp2c_stfd(ctx, sp + 8, v);
        g_w32(ctx, self + AUC_BID_TIMER, g_u32(ctx, sp + 0xC));
    }

    /* function-static: the tick interval */
    if (g_s8(ctx, G_AuctionTickInit) == 0) {
        g_w32(ctx, G_AuctionTickEvery, 35);
        g_w8(ctx, G_AuctionTickInit, 1);
    }

    /* ticking phase: a tick every N frames while frame < 17 * step */
    guest_call(ctx, F_Video_GetFrameStep);
    {
        const s32 frame = g_s32(ctx, self + AUC_LOT_FRAME);
        f0 = rp2c_lot_frame_vs(ctx, sp, C_LotTickFrames, frame, &f2);
        if (f0 < f2) {
            const s32 every = g_s32(ctx, G_AuctionTickEvery);
            if ((u32)frame - (u32)port_div(frame, every) * (u32)every == 0)
                guest_call(ctx, F_SE_PlayKeyed, SE_LOT_TICK, self, 0, 0, 0);
        }
    }

    /* hammer frame: exactly 17 * step */
    guest_call(ctx, F_Video_GetFrameStep);
    f0 = rp2c_lot_frame_vs(ctx, sp, C_LotTickFrames, g_s32(ctx, self + AUC_LOT_FRAME), &f2);
    if (f0 == f2) {
        guest_call(ctx, F_Object_Set244Bit1, g_u32(ctx, self + AUC_UI));
        guest_call(ctx, F_AuctionAct_SendBidUpdate, self);
        guest_call(ctx, F_SE_Play, SE_LOT_SOLD, 0, 0, 0);
        const s32 next = g_s32(ctx, self + AUC_LOT) + 1;
        if (next < g_s32(ctx, self + AUC_LOT_COUNT))
            guest_call(ctx, F_AuctionUi_SetDisplayBC, g_u32(ctx, self + AUC_UI), (u32)next);
    }

    g_w32(ctx, self + AUC_LOT_FRAME, g_u32(ctx, self + AUC_LOT_FRAME) + 1);

    /* end of the lot: frame >= 19 * step */
    guest_call(ctx, F_Video_GetFrameStep);
    const s32 frame = g_s32(ctx, self + AUC_LOT_FRAME);
    f0 = rp2c_lot_frame_vs(ctx, sp, C_LotEndFrames, frame, &f2);
    ctx->gpr[3] = (u32)frame ^ 0x80000000u;
    if (f0 > f2 || f0 == f2) {
        const s32 lot = g_s32(ctx, self + AUC_LOT) + 1;
        g_w32(ctx, self + AUC_LOT, (u32)lot);
        guest_call(ctx, F_MenuSeq_SetState, self, lot < g_s32(ctx, self + AUC_LOT_COUNT) ? 3u : 4u);
        ctx->gpr[3] = self;                                 /* SetState returns its r3 untouched */
    }
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * PSO3_EntryCounter_RecvBracketTable(packet* pkt)  (original 0x802EE7EC, 66 instructions)
 * Handles the tournament bracket-table packet: byte-swaps it, and - when table entry 0x12 exists, the
 * packet's s8 at +5 is 0..3, and the local player has not received the table yet (flag bit 1) - copies
 * the 8 x 4 s16 entries at pkt+8 (row stride 8) into the bracket table at 0x804F6698 (row stride 0x1C,
 * words at +8). An entry below -1 or above the limit at r13-0x3BB4 is stored as 0. Then marks the
 * local player's flag bit 1.
 * Result r3: 0 if table entry 0x12 is missing, 1 if the +5 byte is out of range, else 0x804F6798
 * (the flags table address, a leftover).
 */
enum { BRK_PKT_INDEX = 5, BRK_PKT_ENTRIES = 8, BRK_ROWS = 8, BRK_COLS = 4, BRK_ROW_STRIDE = 0x1C, BRK_ROW_ENTRIES = 8 };
enum { ENTRY_FLAG_HAVE_BRACKET = 2 };

void port_EntryCounter_RecvBracketTable(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];

    guest_call(ctx, F_ByteSwap16At2And16Alt3, pkt);
    if (guest_call(ctx, F_Object_CheckResult, 0x12) == 0) {
        ctx->gpr[3] = 0;
        return;
    }
    const s32 index = g_s8(ctx, pkt + BRK_PKT_INDEX);
    if (index < 0 || index >= 4) {
        ctx->gpr[3] = 1;                                     /* CheckResult's result */
        return;
    }
    s32 me = (s16)guest_call(ctx, F_Battle_GetLocalPlayerIndex);
    ctx->gpr[3] = D_PlayerEntryFlags;
    if (g_u32(ctx, D_PlayerEntryFlags + (u32)me * 4) & ENTRY_FLAG_HAVE_BRACKET)
        return;

    const s32 limit = g_s32(ctx, G_BracketLimit);
    for (u32 row = 0; row < BRK_ROWS; row++) {
        for (u32 col = 0; col < BRK_COLS; col++) {
            s32 v = g_s16(ctx, pkt + row * 8 + BRK_PKT_ENTRIES + col * 2);
            if (v < -1 || limit < v)
                v = 0;
            g_w32(ctx, D_BracketTable + row * BRK_ROW_STRIDE + BRK_ROW_ENTRIES + col * 4, (u32)v);
        }
    }

    me = (s16)guest_call(ctx, F_Battle_GetLocalPlayerIndex);
    const u32 flags = D_PlayerEntryFlags + (u32)me * 4;
    g_w32(ctx, flags, g_u32(ctx, flags) | ENTRY_FLAG_HAVE_BRACKET);
    ctx->gpr[3] = D_PlayerEntryFlags;
}

/* =====================================================================================
 * TCardMapDataDL (downloaded map data list)
 */
enum {
    MDL_COUNT        = 0x20,   /* s32 number of entries (max 0x60) */
    MDL_ENTRIES      = 0x24,   /* 0x28-byte entries: +0 u8 card slot, +1 file name, +0x24 u32 map id */
    MDL_ENTRY_SIZE   = 0x28,
    MDL_ENTRY_NAME   = 0x01,
    MDL_ENTRY_MAPID  = 0x24,
    MDL_MAX_ENTRIES  = 0x60,
    MDL_FILE_BUF     = 0xF24,  /* u32 -> buffer a map file is read into */
    MDL_SCAN_COUNT   = 0xF34,  /* s32 number of scans done */
    MDL_PROBE        = 0xF38,  /* s32[2] MemCard_Probe result per slot */
    MDL_DELETED_BAD  = 0xF48,  /* s32[2] 1 = a bad map file was found (and deleted) */
    MDL_MOUNT_STATUS = 0xF50,  /* s32[2] the memory-card status after a successful mount */
    MDL_DELETE_FAIL  = 0xF58,  /* s32[2] 1 = deleting a bad file failed */
};
/* stack frame locals (frame 0x5AE0) */
enum {
    SCAN_XFER_BYTES = 0x08,    /* u32 CARDCheckEx transfer size */
    SCAN_FILE_NAME  = 0x0C,    /* char[0x20] the accepted file name */
    SCAN_STAT       = 0x2C,    /* CARDStat: +0 fileName[32], +0x30 iconAddr */
    SCAN_STAT_SUFFIX= 0x3C,    /* fileName[16]: the language letter */
    SCAN_STAT_ICON  = 0x5C,    /* iconAddr: 0xFFFFFFFF = none */
    SCAN_MAP_HEADER = 0x98,    /* the decoded map header (DecodeMapFile output) */
    SCAN_MAP_ID     = 0x9C,    /* its u32 map id */
};
/* display / layer / memory-card constants */
enum {
    ACTDISP_OBJ = 0x1C, ACTDISP_PKG = 0x20, ACTDISP_LAYER = 0x28, ACTDISP_CARDVIEW = 0x2C,
    RSLTDISP_PKG = 0x1C, RSLTDISP_LAYER = 0x24, RSLTDISP_CARDVIEW = 0x30,
    AELAYER_JP = 0x6C, AELAYER_OTHER = 0x70, AELAYER_KIND_8 = 8,
    ACTDISP_CARD_ELEM = 0x51, RSLTDISP_CARD_ELEM = 0x20,
    DISP_STATE_RUN = 1, DISP_STATE_FAILED = 2,
    MC_DIR_ENTRIES = 0x7F, MC_NAME_MIN_LEN = 0x11
};
/* the verdict on a card file */
enum { FILE_OURS_OK = 0, FILE_OURS_BAD = -0xBF, FILE_NOT_OURS = -0xFB };

/* PSO3_TCardMapDataDL_ScanMemoryCards(TCardMapDataDL* self)  (original 0x802EFCF8, 170 instructions)
 * Rebuilds the list of downloaded maps from both memory cards. For each slot (0, 1): probes the card
 * (result at +0xF38), mounts it (status at +0xF50 if the mount succeeds), checks it (CARDCheckEx), then
 * walks the 127 directory entries. A file is ours when its name starts with "PSO3DL_m", is at least 17
 * characters long and its 17th character is the language suffix letter (Lang_GetFileSuffix(5)[1]).
 * Our file with no icon (iconAddr -1) is bad: flagged at +0xF48 and deleted (+0xF58 on failure).
 * A good file is read and decoded; one that fails to decode is flagged and deleted the same way; a
 * decoded map whose id is not listed yet is appended (slot, name, id). Stops the slot when the list
 * holds 0x60 entries. Finally counts the scan (+0xF34).
 * Host-side effects: memory-card I/O (reads, deletes). The FinishAndClose wait loops until the card
 * reports done (does not terminate if it never does).
 * Result r3: the scan count before the increment (leftover).
 */
void port_TCardMapDataDL_ScanMemoryCards(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x5AE0);

    guest_call(ctx, F_MapDL_ClearEntries, self);
    for (u32 slot = 0; (s32)slot <= 1; slot++) {
        const u32 per_slot = self + slot * 4;
        g_w32(ctx, per_slot + MDL_PROBE, guest_call(ctx, F_MemCard_Probe, slot));
        if (g_u32(ctx, per_slot + MDL_PROBE) != 0 && guest_call(ctx, F_MemCard_Mount, slot) == 0)
            g_w32(ctx, per_slot + MDL_MOUNT_STATUS, guest_call(ctx, F_MemCard_GetLastStatus, slot));

        if (guest_call(ctx, F_CARDCheckEx, slot, sp + SCAN_XFER_BYTES) != 0)
            continue;

        for (u32 file = 0; (s32)file < MC_DIR_ENTRIES; file++) {
            s32 verdict = FILE_NOT_OURS;
            g_w8(ctx, sp + SCAN_FILE_NAME, 0);
            if (guest_call(ctx, F_CARDGetStatus, slot, file, sp + SCAN_STAT) == 0) {
                const u32 suffix = guest_call(ctx, F_Lang_GetFileSuffix, 5);
                int ours = 0;
                if (guest_call(ctx, F_strncmp, sp + SCAN_STAT, S_MapFilePrefix, 8) == 0
                    && guest_call(ctx, F_strlen, sp + SCAN_STAT) >= MC_NAME_MIN_LEN
                    && g_s8(ctx, sp + SCAN_STAT_SUFFIX) == g_s8(ctx, suffix + 1))
                    ours = 1;
                if (ours) {
                    verdict = (g_u32(ctx, sp + SCAN_STAT_ICON) == 0xFFFFFFFFu) ? FILE_OURS_BAD : FILE_OURS_OK;
                    guest_call(ctx, F_strcpy, sp + SCAN_FILE_NAME, sp + SCAN_STAT);
                }
            }

            if (g_s32(ctx, self + MDL_COUNT) >= MDL_MAX_ENTRIES)
                break;

            int add = 0, stop = 0;
            if (verdict == FILE_OURS_BAD) {
                g_w32(ctx, per_slot + MDL_DELETED_BAD, 1);
                if (guest_call(ctx, F_CARDDelete, slot, sp + SCAN_FILE_NAME) != 0)
                    g_w32(ctx, per_slot + MDL_DELETE_FAIL, 1);
            } else if (verdict == FILE_NOT_OURS) {
                /* skip */
            } else if (verdict == FILE_OURS_OK) {
                if (guest_call(ctx, F_MemCard_ReadFile, slot, sp + SCAN_FILE_NAME,
                               g_u32(ctx, self + MDL_FILE_BUF)) == 0) {
                    while (guest_call(ctx, F_MemCard_FinishAndClose, slot) != 0)
                        ;
                    if (guest_call(ctx, F_MapDL_DecodeMapFile, self, sp + SCAN_MAP_HEADER) != 0) {
                        /* append when no entry has this map id */
                        const s32 count = g_s32(ctx, self + MDL_COUNT);
                        const u32 id = g_u32(ctx, sp + SCAN_MAP_ID);
                        s32 i = 0;
                        if (count > 0)
                            for (; i < count; i++)
                                if (g_u32(ctx, self + MDL_ENTRIES + MDL_ENTRY_MAPID + (u32)i * MDL_ENTRY_SIZE) == id)
                                    break;
                        if (i == count)
                            add = 1;
                    } else {
                        g_w32(ctx, per_slot + MDL_DELETED_BAD, 1);
                        if (guest_call(ctx, F_CARDDelete, slot, sp + SCAN_FILE_NAME) != 0)
                            g_w32(ctx, per_slot + MDL_DELETE_FAIL, 1);
                    }
                }
            } else {
                stop = 1;                                   /* unreachable: verdict is one of the three */
            }
            if (stop)
                break;

            if (add) {
                const u32 e = self + MDL_ENTRIES + g_u32(ctx, self + MDL_COUNT) * MDL_ENTRY_SIZE;
                g_w8(ctx, e, slot);
                guest_call(ctx, F_strcpy, e + MDL_ENTRY_NAME, sp + SCAN_FILE_NAME);
                g_w32(ctx, e + MDL_ENTRY_MAPID, g_u32(ctx, sp + SCAN_MAP_ID));
                g_w32(ctx, self + MDL_COUNT, g_u32(ctx, self + MDL_COUNT) + 1);
            }
        }
    }
    const u32 scans = g_u32(ctx, self + MDL_SCAN_COUNT);
    g_w32(ctx, self + MDL_SCAN_COUNT, scans + 1);
    ctx->gpr[3] = scans;
    port_frame_leave(ctx, 0x5AE0);
}

/* =====================================================================================
 * PSO3_TAeLayer_Create_Thunk(obj)  (original 0x802F21BC, 20 instructions)
 * Creates layer 0x6C (Japanese) or 0x70 (other languages), kind 8, of the Ae package at obj+0x20.
 * Result: the new layer, or 0 when obj has no package.
 */
void port_TAeLayer_Create_Thunk(CPUState* ctx) {
    const u32 pkg = g_u32(ctx, ctx->gpr[3] + ACTDISP_PKG);
    if (pkg == 0) {
        ctx->gpr[3] = 0;
        return;
    }
    const u32 layer = g_s32(ctx, G_Language) == 0 ? AELAYER_JP : AELAYER_OTHER;
    ctx->gpr[3] = guest_call(ctx, F_TAeLayer_Create, pkg, layer, AELAYER_KIND_8);
}

/* =====================================================================================
 * Auction display objects: +0x1C object, +0x20 Ae package, +0x28 layout layer, +0x2C card view
 * (result display: +0x1C package, +0x24 layout layer, +0x30 card view).
 */
enum { DISP_CARDVIEW_SIZE = 0xF4, LAYOUT_ELEM = 0x1C };

/* Creates the card view (DeckCardView, 0xF4 bytes, parent self) into *view_field and, if it exists,
 * attaches its sprite to layout element `elem` of the layer at self+layer_field. Shared tail of both
 * State_Build functions (the originals inline the same sequence). */
static void rp2c_build_card_view(CPUState* ctx, u32 self, u32 view_field, u32 layer_field, u32 elem) {
    u32 view = guest_call(ctx, F_Heap_Alloc, DISP_CARDVIEW_SIZE);
    if (view != 0)
        view = guest_call(ctx, F_DeckCardView_Ctor, view, self, 0, 0);
    g_w32(ctx, self + view_field, view);
    if (g_u32(ctx, self + view_field) != 0) {
        guest_call(ctx, F_CardSpriteFlags_Thunk, g_u32(ctx, self + view_field));
        u32 sprite = guest_call(ctx, F_Object_GetField24IfFlag, g_u32(ctx, self + view_field));
        if (sprite != 0)
            sprite += LAYOUT_ELEM;
        const u32 layer = g_u32(ctx, self + layer_field);
        guest_call(ctx, F_LayoutElem_SetAeSprite, layer + LAYOUT_ELEM, elem, sprite, 0, layer);
    }
}

/* PSO3_TCCAuctionActDisp_State_Build(TCCAuctionActDisp* self)  (original 0x802F25E8, 77 instructions)
 * Build state of the auction display. Creates the Ae package on first use (name at r13-0x66B0, language
 * r13-0x5A04) and its layers; once the package is loaded and the auction layers exist, creates the text
 * boxes (failure -> state 2), attaches a card object to each of the 8 active auction entries, creates
 * the card view with its sprite on element 0x51, and moves to state 1.
 * Result r3: 0 while waiting for the package / layers, else self.
 */
void port_TCCAuctionActDisp_State_Build(CPUState* ctx) {
    const u32 self = ctx->gpr[3];

    if (g_u32(ctx, self + ACTDISP_PKG) == 0) {
        g_w32(ctx, self + ACTDISP_PKG, guest_call(ctx, F_AePackage_CreateForLang, self,
                                           g_u32(ctx, G_ActDispPkgName), 0, g_u32(ctx, G_Language)));
        guest_call(ctx, F_AePackage_Create, self);
    }
    const u32 pkg = g_u32(ctx, self + ACTDISP_PKG);
    if (pkg == 0) { ctx->gpr[3] = 0; return; }
    const u32 loaded = guest_call(ctx, F_Field28_Bit1, pkg);
    if (loaded == 0) { ctx->gpr[3] = 0; return; }
    if (guest_call(ctx, F_AuctionUi_EnsureLayers, loaded) == 0) { ctx->gpr[3] = 0; return; }

    if (guest_call(ctx, F_LayoutElem_CreateTextBoxAe, self) == 0) {
        guest_call(ctx, F_ActDisp_SetState, self, DISP_STATE_FAILED);
        ctx->gpr[3] = self;
        return;
    }
    for (u32 i = 0; (s32)i < 8; i++) {
        guest_call(ctx, F_Object_Get64, g_u32(ctx, self + ACTDISP_OBJ));   /* result unused */
        const u32 entry = guest_call(ctx, F_Table_GetActiveEntry, i);
        if (entry != 0)
            guest_call(ctx, F_AeObjCard_AttachToLiveCard, self, entry);
    }
    rp2c_build_card_view(ctx, self, ACTDISP_CARDVIEW, ACTDISP_LAYER, ACTDISP_CARD_ELEM);
    guest_call(ctx, F_ActDisp_SetState, self, DISP_STATE_RUN);
    ctx->gpr[3] = self;
}

/* PSO3_TCCAuctionRsltDisp_State_Build(TCCAuctionRsltDisp* self)  (original 0x802F35EC, 60 instructions)
 * Build state of the auction result display: creates the Ae package on first use (name at r13-0x66A8),
 * once it is loaded creates the players' point bars (failure -> state 2), the card view with its sprite
 * on element 0x20, and moves to state 1.
 * Result r3: 0 while waiting for the package, else self.
 */
void port_TCCAuctionRsltDisp_State_Build(CPUState* ctx) {
    const u32 self = ctx->gpr[3];

    if (g_u32(ctx, self + RSLTDISP_PKG) == 0)
        g_w32(ctx, self + RSLTDISP_PKG, guest_call(ctx, F_AePackage_CreateForLang, self,
                                           g_u32(ctx, G_RsltDispPkgName), 0, g_u32(ctx, G_Language)));
    const u32 pkg = g_u32(ctx, self + RSLTDISP_PKG);
    if (pkg == 0) { ctx->gpr[3] = 0; return; }
    if (guest_call(ctx, F_Field28_Bit1, pkg) == 0) { ctx->gpr[3] = 0; return; }

    if (guest_call(ctx, F_PointBar_CreateForPlayer, self) == 0) {
        guest_call(ctx, F_RsltDisp_SetState, self, DISP_STATE_FAILED);
        ctx->gpr[3] = self;
        return;
    }
    rp2c_build_card_view(ctx, self, RSLTDISP_CARDVIEW, RSLTDISP_LAYER, RSLTDISP_CARD_ELEM);
    guest_call(ctx, F_RsltDisp_SetState, self, DISP_STATE_RUN);
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * PSO3_TAdMcSelectMcCard_Ctor(TAdMcSelectMcCard* self, TObject* parent)  (original 0x802F814C, 91 instructions)
 * Constructs the "select memory card" window: TObject base (parent = the caller's r4), vtable, name,
 * registers itself as the singleton, hides three UI objects (flag 0x10), loads its Ae package
 * (language 5 = current), creates layer 5 (kind 0) and layer 3 (kind 0x10), sets texts 6 and 7, clears
 * the state words, creates the two memory-card check objects (slots 0, 1), clears element 8, stops the
 * cursor animation and links the cursor layer into element 9.
 * Result: self.
 */
enum {
    SMC_PKG     = 0x1C,   /* u32 -> Ae package */
    SMC_LAYER   = 0x20,   /* u32 -> main layout layer (layer 5) */
    SMC_CURSOR  = 0x24,   /* u32 -> cursor layer (layer 3) */
    SMC_W28     = 0x28, SMC_W2C = 0x2C, SMC_W30 = 0x30, SMC_W34 = 0x34, SMC_W3C = 0x3C, SMC_W40 = 0x40,
    OBJ_NAME    = 0x00, OBJ_VTABLE = 0x18,
};

void port_TAdMcSelectMcCard_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];

    guest_call(ctx, F_TObject_Ctor, self, ctx->gpr[4]);
    g_w32(ctx, self + OBJ_VTABLE, D_SelectMcCardVtbl);
    g_w32(ctx, self + OBJ_NAME, g_u32(ctx, G_SelectMcCardName));
    g_w32(ctx, G_SelectMcCardInst, self);
    guest_call(ctx, F_UIObject_SetFlag0x10, g_u32(ctx, G_UiObjA));
    guest_call(ctx, F_UIObject_SetFlag0x10, g_u32(ctx, G_UiObjB));
    guest_call(ctx, F_UIObject_SetFlag0x10, g_u32(ctx, G_UiObjC));

    g_w32(ctx, self + SMC_PKG, guest_call(ctx, F_AePackage_CreateForLang, self, S_SelectMcCardPkg, 1, 5));
    g_w32(ctx, self + SMC_CURSOR, 0);
    g_w32(ctx, self + SMC_LAYER, guest_call(ctx, F_TAeLayer_Create, g_u32(ctx, self + SMC_PKG), 5, 0));
    g_w32(ctx, self + SMC_CURSOR, guest_call(ctx, F_TAeLayer_Create, g_u32(ctx, self + SMC_PKG), 3, 0x10));
    guest_call(ctx, F_CardObjFlags_Set80, g_u32(ctx, self + SMC_CURSOR) + LAYOUT_ELEM);
    guest_call(ctx, F_LayoutElem_SetTextByIndex, g_u32(ctx, self + SMC_LAYER) + LAYOUT_ELEM, 6, 0);
    guest_call(ctx, F_LayoutElem_SetTextByIndex, g_u32(ctx, self + SMC_LAYER) + LAYOUT_ELEM, 7, 0);

    g_w32(ctx, self + SMC_W40, 0);
    g_w32(ctx, self + SMC_W34, 0);
    g_w32(ctx, self + SMC_W3C, 0);
    g_w32(ctx, self + SMC_W28, 0);
    g_w32(ctx, self + SMC_W2C, 0);
    g_w32(ctx, self + SMC_W30, g_u32(ctx, self + SMC_W2C));

    for (u32 slot = 0; (s32)slot < 2; slot++)
        guest_call(ctx, F_TAdMcCheckGC_Create, self, slot);

    guest_call(ctx, F_LayoutElem_Clear, g_u32(ctx, self + SMC_LAYER) + LAYOUT_ELEM, 8);
    guest_call(ctx, F_AeAnim_SetMode, g_u32(ctx, self + SMC_CURSOR) + LAYOUT_ELEM, 0);
    guest_call(ctx, F_AeFlags4_Clear161, g_u32(ctx, self + SMC_CURSOR) + LAYOUT_ELEM);
    u32 cursor = g_u32(ctx, self + SMC_CURSOR);
    if (cursor != 0)
        cursor += LAYOUT_ELEM;
    guest_call(ctx, F_LayoutElem_SetKind4, g_u32(ctx, self + SMC_LAYER) + LAYOUT_ELEM, 9, cursor, 0);
    ctx->gpr[3] = self;
}
