/* online3.c - online / lobby / chat functions: the TQuestVmDownLoadServer state machine (the
 * "download a quest to the memory card" flow), the hunter-guild online task, the chat window and a few
 * small online getters.
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All
 * callees go through guest_call (ported or not). Void functions leave r3 untouched. */

#include "port.h"

#include "layout.h"

#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

void port_TQuestVmDownLoadServer_StateAskQuit(CPUState* ctx);
void port_TQuestVmDownLoadServer_CloseBanner(CPUState* ctx);
void port_TQuestVmDownLoadServer_PollCards(CPUState* ctx);
void port_TQuestVmDownLoadServer_StateExit(CPUState* ctx);
void port_TQuestVmDownLoadServer_StateBuildFile3(CPUState* ctx);
void port_TQuestVmDownLoadServer_StateWaitWrite1(CPUState* ctx);
void port_TQuestVmDownLoadServer_StateWriteFile1(CPUState* ctx);
void port_TQuestVmDownLoadServer_StateBuildFile1(CPUState* ctx);
void port_TQuestVmDownLoadServer_StateMakeFileNames(CPUState* ctx);
void port_TQuestVmDownLoadServer_StateConfirmSave(CPUState* ctx);
void port_TQuestVmDownLoadServer_StateCheckCard(CPUState* ctx);
void port_TQuestVmDownLoadServer_StatePromptInsert(CPUState* ctx);
void port_TQuestVmDownLoadServer_StateOpenMenu(CPUState* ctx);
void port_TQuestVmDownLoadServer_StateReset(CPUState* ctx);
void port_TQuestVmDownLoadServer_StateComputeSizes(CPUState* ctx);
void port_TQuestVmDownLoadServer_Update(CPUState* ctx);
void port_TQuestVmDownLoadServer_Dtor(CPUState* ctx);
void port_TQuestVmDownLoadServer_Ctor(CPUState* ctx);
void port_Lobby_LoadGuildCardSlots(CPUState* ctx);
void port_OnlineLosses_Get(CPUState* ctx);
void port_OnlineWins_Get(CPUState* ctx);
void port_THunterGuildSeqOnlineTask_Update(CPUState* ctx);
void port_THunterGuildSeqOnlineTask_Dtor(CPUState* ctx);
void port_THunterGuildSeqOnlineTask_Ctor(CPUState* ctx);
void port_SysInit_OnlineQuestMenu_Init(CPUState* ctx);
void port_TCardServer_ClearPlayerGlobal(CPUState* ctx);
void port_TCardServerBase_ClearGlobal82c8(CPUState* ctx);
void port_SndCh_SetParam(CPUState* ctx);
void port_TChatBalloonBase_Dtor(CPUState* ctx);
void port_TWindowChat_Close(CPUState* ctx);
void port_TWindowChat_CreateInputWidget_Thunk(CPUState* ctx);
void port_TWindowChat_ResetAndCreateInput(CPUState* ctx);
void port_TWindowChat_CloseInputWidgets(CPUState* ctx);
void port_TWindowChat_CreateInputWidget(CPUState* ctx);

/* ---- callees ---- */
static const u32 K_memset                  = SDK_memset;
static const u32 K_memmove                 = SDK_memmove;
static const u32 K_strncpy                 = SDK_strncpy;
static const u32 K_sprintf                 = SDK_sprintf;
static const u32 K_UIObject_MarkForDelete  = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 K_Window_Close            = PSO3_Window_Close;
static const u32 K_Mc_CheckSlotStatus      = PSO3_Pad_IsPressed;   /* (status object, event mask) -> nonzero if the event is set */
static const u32 K_Mc_Fn_801B5CEC          = PSO3_Object_ProcessP;
static const u32 K_Mc_Fn_801B5D2C          = PSO3_Object_ProcessN;
static const u32 K_Mc_Fn_801B5D0C          = PSO3_Object_ProcessO;
static const u32 K_Text_Get                = PSO3_Text_GetString_8008DBDC;   /* (group, index) -> string */
static const u32 K_Text_GetOne             = PSO3_QuestList_GetEntry;   /* (index) -> string */
static const u32 K_QVm_ShowMessage         = PSO3_TQuestVmDownLoadServer_ShowMessage;   /* (this, str, 1) */
static const u32 K_QVm_Fn_8010E728         = PSO3_TWindowBase_ClearFlag2;
static const u32 K_QVm_Fn_8010E7AC         = PSO3_Global_Set538cOne;
static const u32 K_QVm_Fn_8010E184         = PSO3_TMCFormatSequence_Ctor;
static const u32 K_QVm_Fn_8010F520         = PSO3_Global_Clear538c;
static const u32 K_QVm_StateShowError      = PSO3_TQuestVmDownLoadServer_StateShowError;
static const u32 K_QVm_StateAllocFail      = PSO3_TQuestVmDownLoadServer_StateAllocFail;
static const u32 K_QVm_StateNoticeAck      = PSO3_TQuestVmDownLoadServer_StateNoticeAck;
static const u32 K_QVm_StateErrorAck       = PSO3_TQuestVmDownLoadServer_StateErrorAck;
static const u32 K_QVm_WaitConfirm         = PSO3_TQuestVmDownLoadServer_WaitConfirm;
static const u32 K_QVm_StateBuildFile2     = PSO3_TQuestVmDownLoadServer_StateBuildFile2;
static const u32 K_QVm_StateWriteFile2     = PSO3_TQuestVmDownLoadServer_StateWriteFile2;
static const u32 K_QVm_StateWaitWrite2     = PSO3_TQuestVmDownLoadServer_StateWaitWrite2;
static const u32 K_QVm_StateWriteFile3     = PSO3_TQuestVmDownLoadServer_StateWriteFile3;
static const u32 K_QVm_StateWaitWrite3     = PSO3_TQuestVmDownLoadServer_StateWaitWrite3;
static const u32 K_QVm_StateWaitWrite1     = PSO3_TQuestVmDownLoadServer_StateWaitWrite1;
static const u32 K_QVm_StateWriteFile1     = PSO3_TQuestVmDownLoadServer_StateWriteFile1;
static const u32 K_QVm_StateBuildFile1     = PSO3_TQuestVmDownLoadServer_StateBuildFile1;
static const u32 K_QVm_StateMakeFileNames  = PSO3_TQuestVmDownLoadServer_StateMakeFileNames;
static const u32 K_QVm_StateConfirmSave    = PSO3_TQuestVmDownLoadServer_StateConfirmSave;
static const u32 K_QVm_StateCheckCard      = PSO3_TQuestVmDownLoadServer_StateCheckCard;
static const u32 K_QVm_StatePromptInsert   = PSO3_TQuestVmDownLoadServer_StatePromptInsert;
static const u32 K_QVm_StateOpenMenu       = PSO3_TQuestVmDownLoadServer_StateOpenMenu;
static const u32 K_QVm_StateReset          = PSO3_TQuestVmDownLoadServer_StateReset;
static const u32 K_QVm_StateComputeSizes   = PSO3_TQuestVmDownLoadServer_StateComputeSizes;
static const u32 K_QVm_StateBuildFile3     = PSO3_TQuestVmDownLoadServer_StateBuildFile3;
static const u32 K_QVm_StateAskQuit        = PSO3_TQuestVmDownLoadServer_StateAskQuit;
static const u32 K_QVm_StateExit           = PSO3_TQuestVmDownLoadServer_StateExit;
static const u32 K_QVm_CloseBanner         = PSO3_TQuestVmDownLoadServer_CloseBanner;
static const u32 K_QVm_PollCards           = PSO3_TQuestVmDownLoadServer_PollCards;
static const u32 K_Mem_Free                = PSO3_SysFreeIfNotNull_8002C674;
static const u32 K_Mem_Alloc               = PSO3_SysAlloc2_8002C6BC;
static const u32 K_Mc_Fn_800FA6B0          = PSO3_MemCard_Probe;   /* (channel) -> nonzero if a card is there */
static const u32 K_Mc_Fn_800FA3C8          = PSO3_MemCard_FinishAndClose;
static const u32 K_Mc_Fn_800F9D30          = PSO3_MemCard_SetFileBannerIcon;
static const u32 K_Mc_Fn_800F9D2C          = PSO3_Stub_Nop_CE;
static const u32 K_Mc_Fn_800FA048          = PSO3_MemCard_BuildFile;
static const u32 K_Mc_Fn_800F9D84          = PSO3_MemCard_GetLastStatus;
static const u32 K_Mc_Fn_800F9D6C          = PSO3_Math_RoundUp8k;
static const u32 K_Mc_Fn_800F9578          = PSO3_MemCard_Mount;
static const u32 K_Mc_Fn_800FAE28          = PSO3_MemCard_GetFreeBlocks;
static const u32 K_Mc_Fn_800FA8C0          = PSO3_MemCard_OpenByName;
static const u32 K_Mc_Fn_800FAA94          = PSO3_MemCard_CheckMountStatus;
static const u32 K_Mc_Fn_800F9798          = PSO3_Card_FreeBlocks;
static const u32 K_Fn_801BE3A8             = PSO3_Global_SetFFFF;
static const u32 K_Fn_801BE3B8             = PSO3_Global_Set4aec;
static const u32 K_Fn_8014E448             = PSO3_MemCard_WriteFileWithDate;
static const u32 K_Fn_80021620             = PSO3_TWindowBase_GetFlag2;
static const u32 K_Fn_8016BD28             = PSO3_Window_GetCurrentEntry;
static const u32 K_Fn_80096038             = PSO3_TWindowBase_GetFlag4;
static const u32 K_Fn_80018210             = PSO3_TAdDrawLineTask_SetFlag4;
static const u32 K_Fn_80018220             = PSO3_TAdDrawLineTask_ClearFlag10_80018220;
static const u32 K_Fn_80018538             = PSO3_UIObject_SetFlag0x10_80018538;
static const u32 K_Fn_8002E7A8             = PSO3_Flags4_ClearBit1;
static const u32 K_Fn_80110580             = PSO3_QuestDl_ResetAll;
static const u32 K_Fn_80134514             = PSO3_Heap_Alloc_80134514;
static const u32 K_Fn_802F7D8C             = PSO3_TAdMcSelectMcCard_Create;
static const u32 K_UiLayout_GetWidgetPos   = PSO3_UiLayout_GetWidgetPos;
static const u32 K_Fn_8016C754             = PSO3_TWindowMenu_CreateYesNo_Thunk;
static const u32 K_Fn_8012E698             = PSO3_Window_CloseViaThunk7;
static const u32 K_Fn_8012E808             = PSO3_TTextBuf200_Dtor;
static const u32 K_Fn_8012E870             = PSO3_TTextBuf200_Ctor;
static const u32 K_Fn_80134944             = PSO3_TObject_Dtor;
static const u32 K_Fn_801344EC             = PSO3_Heap_Free;
static const u32 K_Fn_80134A60             = PSO3_TObject_Ctor_80134A60;

/* TQuestVmDownLoadServer fields */
enum {
    Q_TOTAL = 0x230, Q_MASK = 0x234, Q_MASK_PREV = 0x238, Q_CARD = 0x25C, Q_BUF = 0x260,
    Q_SIZE1 = 0x264, Q_SIZE0 = 0x268, Q_SIZE2 = 0x26C, Q_NAME = 0x270, Q_MENU_WIN = 0x28C,
    Q_WIN = 0x290, Q_BANNER = 0x294, Q_FILECOUNT = 0x298, Q_OBJ = 0x29C, Q_STATE = 0x2A0
};
/* Other TQuestVmDownLoadServer offsets (the object embeds a TTextBuf200 at +0x1C) */
enum { Q_VTABLE = 0x18, Q_TEXTBUF = 0x1C, Q_UNK22C = 0x22C, Q_NAME2 = 0x27D };
/* Update() state machine values stored at Q_STATE (the handler of each is port_..._State<Name>) */
enum {
    QS_COMPUTE_SIZES = 0x00, QS_RESET = 0x01, QS_OPEN_MENU = 0x02, QS_SHOW_ERROR = 0x03,
    QS_PROMPT_INSERT = 0x04, QS_CHECK_CARD = 0x05, QS_CONFIRM_SAVE = 0x06, QS_MAKE_FILE_NAMES = 0x07,
    QS_BUILD_FILE1 = 0x08, QS_WRITE_FILE1 = 0x09, QS_WAIT_WRITE1 = 0x0A, QS_BUILD_FILE2 = 0x0B,
    QS_WRITE_FILE2 = 0x0C, QS_WAIT_WRITE2 = 0x0D, QS_BUILD_FILE3 = 0x0E, QS_WRITE_FILE3 = 0x0F,
    QS_WAIT_WRITE3 = 0x10, QS_ALLOC_FAIL = 0x11, QS_NOTICE_ACK = 0x12, QS_ASK_QUIT = 0x13,
    QS_ERROR_ACK = 0x14, QS_EXIT = 0x15, QS_CLOSE_BANNER = 0x16, QS_WAIT_CONFIRM = 0x17
};
/* Save-info record (0x3C bytes each, three of them from 0x804A6F40): name text, block count, size */
enum { SI_NAME = 0x10, SI_COUNT = 0x34, SI_SIZE_LO = 0x38, SI_STRIDE = 0x3C };
enum { QTXT_MC_GROUP = 0x21 };     /* text group of the memory-card messages */
enum { QVM_NAME_LEN = 0xD };       /* size of each file-name buffer (Q_NAME, Q_NAME2) */
enum {                             /* sp slot of the 0x60-byte file header block, and its fields (same names as sys/loc.c) */
    STK_HDR = 8, STK_HDR_SIZE = 0x60, STK_HDR_NAME2 = 0x1A, STK_HDR_DATA = 0x3C, STK_HDR_DATA_SIZE = 0x10,
    STK_HDR_FIELD_4C = 0x4C, STK_HDR_FIELD_50 = 0x50, STK_HDR_FIELD_54 = 0x54, STK_HDR_FIELD_56 = 0x56,
    STK_HDR_FIELD_58 = 0x58, STK_HDR_FIELD_5C = 0x5C, STK_HDR_BUFFER = 0x60, STK_HDR_LENGTH = 0x64
};
enum { MCSEQ_PTR_1C = 0x1C, MCSEQ_PTR_20 = 0x20 };   /* two guest pointers stored into the new TMCFormatSequence notice */
enum { Q_TEXTBUF_VT_OFS = 0x18, Q_FIRST_WORD = 0x00 };   /* vtable of the embedded TTextBuf200 sits 0x18 into the server vtable block; word 0 */
/* small-data globals used by the server (r13-relative) */
#define QVM_G_RETRY_PENDING G_QVM_G_RETRY_PENDING   /* set while a write is being retried / asked about */
#define QVM_G_WRITING       G_QVM_G_WRITING   /* 1 while a card write is in flight */
#define QVM_G_HUD_OBJ      G_QVM_G_HUD_OBJ   /* HUD object hidden while the menu is open */
#define QVM_G_FREEZE        G_QVM_G_FREEZE   /* nonzero: UI frozen, only poke the objects */
#define QVM_G_INSTANCE      SMALL_DATA(-0x5454)   /* the live server instance */
#define MC_STATUS_OBJ     (LISADDI(-0x7fb6, 0x2918) + 0x20u)    /* 0x804A2938 */
#define QVM_SAVEINFO      LISADDI(-0x7fb6, 0x6FB8)
#define QVM_SAVEINFO1     LISADDI(-0x7fb6, 0x6F7C)
#define QVM_SAVEINFO_BASE LISADDI(-0x7fb6, 0x6F40)

static inline void qvm_set_state(CPUState* ctx, u32 this, u32 st) { g_w32(ctx, this + Q_STATE, st); }
/* Text_GetOne(idx) then ShowMessage(this, str, 1) */
static void qvm_say1(CPUState* ctx, u32 this, u32 idx)
{
    const u32 s = guest_call(ctx, K_Text_GetOne, idx);
    guest_call(ctx, K_QVm_ShowMessage, this, s, 1u);
}
/* Text_Get(group, idx) then ShowMessage(this, str, 1) */
static void qvm_sayg(CPUState* ctx, u32 this, u32 grp, u32 idx)
{
    const u32 s = guest_call(ctx, K_Text_Get, grp, idx);
    guest_call(ctx, K_QVm_ShowMessage, this, s, 1u);
}
/* close the window at this+0x290 if there is one and clear the slot */
static void qvm_close_win(CPUState* ctx, u32 this)
{
    const u32 w = g_u32(ctx, this + Q_WIN);
    if (w != 0) {
        guest_call(ctx, K_Window_Close, w);
        g_w32(ctx, this + Q_WIN, 0);
    }
}

/* =====================================================================================
 * 0x8010E384  PSO3_TQuestVmDownLoadServer_StateAskQuit  (44 instructions)
 * State 0x13: clears the global at -0x5460(r13); if the card-status object reports event 4 shows
 * message (0x21,1) and goes to state 4; then (always) if it reports event 2 shows message 0x42 and
 * goes to state 0x14.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_StateAskQuit(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    g_w32(ctx, QVM_G_RETRY_PENDING, 0);
    if (guest_call(ctx, K_Mc_CheckSlotStatus, MC_STATUS_OBJ, 4u) != 0) {
        guest_call(ctx, K_Mc_Fn_801B5CEC);
        qvm_sayg(ctx, this, QTXT_MC_GROUP, 1);
        qvm_set_state(ctx, this, QS_PROMPT_INSERT);
    }
    if (guest_call(ctx, K_Mc_CheckSlotStatus, MC_STATUS_OBJ, 2u) != 0) {
        guest_call(ctx, K_Mc_Fn_801B5D2C);
        qvm_say1(ctx, this, 0x42);
        qvm_set_state(ctx, this, QS_ERROR_ACK);
    }
}

/* =====================================================================================
 * 0x8010E4D4  PSO3_TQuestVmDownLoadServer_CloseBanner  (17 instructions)
 * If the banner pointer at +0x294 is set, calls the banner-hide function on this+0x1C and clears it.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_CloseBanner(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    if (g_u32(ctx, this + Q_BANNER) != 0) {
        guest_call(ctx, K_Fn_8012E698, this + Q_TEXTBUF);
        g_w32(ctx, this + Q_BANNER, 0);
    }
}

/* =====================================================================================
 * 0x8010E598  PSO3_TQuestVmDownLoadServer_PollCards  (68 instructions)
 * Every frame: unless the state is 0, 0x15 or 0x16, refreshes the card-present mask (one bit per
 * channel 0..7 from 0x800FA6B0). When the mask changes: if the global -0x5460 is set it shows
 * message 0xB and goes to state 0x12, otherwise it goes to state 1.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_PollCards(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    const s32 st = g_s32(ctx, this + Q_STATE);
    if (st == QS_COMPUTE_SIZES || st == QS_EXIT || st == QS_CLOSE_BANNER) return;
    if (g_s32(ctx, QVM_G_FREEZE) != 0) {
        const u32 o = g_u32(ctx, this + Q_OBJ);
        if (o != 0) guest_call(ctx, K_Fn_80018210, o);
        return;
    }
    const u32 o = g_u32(ctx, this + Q_OBJ);
    if (o != 0) guest_call(ctx, K_Fn_8002E7A8, o);
    g_w32(ctx, this + Q_MASK, 0);
    for (u32 i = 0; i < 8; i++) {
        if (guest_call(ctx, K_Mc_Fn_800FA6B0, i) != 0)
            g_w32(ctx, this + Q_MASK, g_u32(ctx, this + Q_MASK) | (1u << i));
    }
    const u32 mask = g_u32(ctx, this + Q_MASK);
    if (mask == g_u32(ctx, this + Q_MASK_PREV)) return;
    g_w32(ctx, this + Q_MASK_PREV, mask);
    if (g_s32(ctx, QVM_G_RETRY_PENDING) != 0) {
        g_w32(ctx, QVM_G_RETRY_PENDING, 0);
        qvm_say1(ctx, this, 0xB);
        qvm_set_state(ctx, this, QS_NOTICE_ACK);
        g_w32(ctx, QVM_G_WRITING, 0);
    } else {
        qvm_set_state(ctx, this, QS_RESET);
    }
}

/* =====================================================================================
 * 0x8010E764  PSO3_TQuestVmDownLoadServer_StateExit  (18 instructions)
 * State 0x15: runs 0x8010E7AC(this), hides the object at -0x5954(r13) if any, calls 0x80110580 and
 * marks this task for deletion.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_StateExit(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    guest_call(ctx, K_QVm_Fn_8010E7AC, this);
    const u32 o = g_u32(ctx, QVM_G_HUD_OBJ);
    if (o != 0) guest_call(ctx, K_Fn_80018220, o);
    guest_call(ctx, K_Fn_80110580);
    guest_call(ctx, K_UIObject_MarkForDelete, this);
}

/* The text block BuildFile1 / BuildFile3 fill in at sp+8 (0x60 bytes) and hand to 0x800F9D30(blk, 3).
 * `info` is the save-info record (0x804A6FB8 for file 3, 0x804A6F7C for file 1). */
static void qvm_fill_header(CPUState* ctx, u32 sp, u32 info)
{
    guest_call(ctx, K_memset, sp + STK_HDR, 0u, STK_HDR_SIZE);
    guest_call(ctx, K_strncpy, sp + STK_HDR, LISADDI(-0x7fbb, 0x5030), 0x12u);
    guest_call(ctx, K_strncpy, sp + STK_HDR_NAME2, info + SI_NAME, 0x22u);
    guest_call(ctx, K_memmove, sp + STK_HDR_DATA, LISADDI(-0x7fbb, 0x5438), STK_HDR_DATA_SIZE);
    const u32 r5 = g_u32(ctx, info + SI_SIZE_LO);
    const u32 r0 = g_u32(ctx, info + SI_COUNT);
    g_w16(ctx, sp + STK_HDR_FIELD_54, 1);
    g_w32(ctx, sp + STK_HDR_FIELD_4C, LISADDI(-0x7fa8, 0xcc8));
    g_w32(ctx, sp + STK_HDR_FIELD_50, LISADDI(-0x7fa8, 0xccc));
    g_w16(ctx, sp + STK_HDR_FIELD_56, 1);
    g_w32(ctx, sp + STK_HDR_FIELD_58, 0);
    g_w16(ctx, sp + STK_HDR_FIELD_5C, 1);
    g_w32(ctx, sp + STK_HDR_BUFFER, r5);
    g_w32(ctx, sp + STK_HDR_LENGTH, r0);
    guest_call(ctx, K_Mc_Fn_800F9D30, sp + STK_HDR, 3u);
}

/* =====================================================================================
 * 0x8010E8EC  PSO3_TQuestVmDownLoadServer_StateBuildFile3  (118 instructions)
 * State 0xE: builds the third save file. If the byte at -0x5468(r13) is not 1 shows message 0x41 and
 * goes to state 0x13. Otherwise (card index >= 0, save info count > 0, card not busy, size > 0) it
 * (re)allocates the file buffer (size << 13), fills a 0x60-byte header at sp+8, asks 0x800FA048 to
 * build the file into the buffer; -0x100 = failure -> state 0x11; else stores the returned size and
 * goes to state 0xF. Every failure path goes to state 0x11. Frame 0x70.
 * ===================================================================================== */
enum { BF_FRAME = 0x70 };
void port_TQuestVmDownLoadServer_StateBuildFile3(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, BF_FRAME);
    if (g_u8(ctx, G_QUEST_DL_HEADER_FLAG) != 1) {
        qvm_say1(ctx, this, 0x41);
        qvm_set_state(ctx, this, QS_ASK_QUIT);
    } else if (g_s32(ctx, this + Q_CARD) < 0) {
        qvm_set_state(ctx, this, QS_ALLOC_FAIL);
    } else if (g_s32(ctx, QVM_SAVEINFO + SI_COUNT) <= 0) {
        qvm_set_state(ctx, this, QS_ALLOC_FAIL);
    } else if (guest_call(ctx, K_Mc_Fn_800FA3C8, g_u32(ctx, this + Q_CARD)) != 0) {
        /* card still busy: stay in this state */
    } else if (g_s32(ctx, this + Q_SIZE2) <= 0) {
        qvm_set_state(ctx, this, QS_ALLOC_FAIL);
    } else {
        if (g_u32(ctx, this + Q_BUF) != 0) {
            guest_call(ctx, K_Mem_Free, g_u32(ctx, this + Q_BUF));
            g_w32(ctx, this + Q_BUF, 0);
        }
        g_w32(ctx, this + Q_BUF, guest_call(ctx, K_Mem_Alloc, g_u32(ctx, this + Q_SIZE2) << 13));
        if (g_u32(ctx, this + Q_BUF) == 0) {
            qvm_set_state(ctx, this, QS_ALLOC_FAIL);
        } else {
            qvm_fill_header(ctx, sp, QVM_SAVEINFO);
            const s32 r = (s32)guest_call(ctx, K_Mc_Fn_800FA048, g_u32(ctx, this + Q_BUF), sp + STK_HDR, 0u);
            guest_call(ctx, K_Mc_Fn_800F9D2C, sp + STK_HDR);
            if (r == -0x100) {
                qvm_set_state(ctx, this, QS_ALLOC_FAIL);
            } else {
                if (r != g_s32(ctx, this + Q_SIZE2)) g_w32(ctx, this + Q_SIZE2, (u32)r);
                qvm_set_state(ctx, this, QS_WRITE_FILE3);
            }
        }
    }
    port_frame_leave(ctx, BF_FRAME);
}

/* =====================================================================================
 * 0x8010ED64  PSO3_TQuestVmDownLoadServer_StateWaitWrite1  (38 instructions)
 * State 0xA: when the card is no longer busy: calls 0x801BE3A8, frees the buffer, goes to state 0xB and
 * clears -0x5ecc(r13); then if 0x800F9D84(card) is nonzero shows message (0x21,5) and goes to state 0x12.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_StateWaitWrite1(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    if (guest_call(ctx, K_Mc_Fn_800FA3C8, g_u32(ctx, this + Q_CARD)) != 0) return;
    guest_call(ctx, K_Fn_801BE3A8);
    if (g_u32(ctx, this + Q_BUF) != 0) {
        guest_call(ctx, K_Mem_Free, g_u32(ctx, this + Q_BUF));
        g_w32(ctx, this + Q_BUF, 0);
    }
    qvm_set_state(ctx, this, QS_BUILD_FILE2);
    g_w32(ctx, QVM_G_WRITING, 0);
    if (guest_call(ctx, K_Mc_Fn_800F9D84, g_u32(ctx, this + Q_CARD)) != 0) {
        qvm_sayg(ctx, this, QTXT_MC_GROUP, 5);
        qvm_set_state(ctx, this, QS_NOTICE_ACK);
    }
}

/* =====================================================================================
 * 0x8010EDFC  PSO3_TQuestVmDownLoadServer_StateWriteFile1  (47 instructions)
 * State 9: starts writing the first file (0x8014E448(card, name, buf, size)). On success (or when the
 * card reports 0x800F9D84 != 0) shows message (0x21,2), state 0x17; otherwise state 0xA with message
 * 0xC and sets -0x5460(r13) = 1.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_StateWriteFile1(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    guest_call(ctx, K_Fn_801BE3B8, g_u32(ctx, this + Q_CARD));
    g_w32(ctx, QVM_G_WRITING, 1);
    const u32 r = guest_call(ctx, K_Fn_8014E448, g_u32(ctx, this + Q_CARD), this + Q_NAME,
                             g_u32(ctx, this + Q_BUF), g_u32(ctx, this + Q_SIZE1));
    if (r == 0 && guest_call(ctx, K_Mc_Fn_800F9D84, g_u32(ctx, this + Q_CARD)) == 0) {
        qvm_set_state(ctx, this, QS_WAIT_WRITE1);
        qvm_say1(ctx, this, 0xC);
        g_w32(ctx, QVM_G_RETRY_PENDING, 1);
    } else {
        qvm_sayg(ctx, this, QTXT_MC_GROUP, 2);
        qvm_set_state(ctx, this, QS_WAIT_CONFIRM);
        g_w32(ctx, QVM_G_WRITING, 0);
    }
}

/* =====================================================================================
 * 0x8010EEB8  PSO3_TQuestVmDownLoadServer_StateBuildFile1  (98 instructions)
 * State 8: like BuildFile3 for the first file (save info 0x804A6F7C, size at +0x264); next state 9,
 * failures go to state 0x11. Frame 0x70.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_StateBuildFile1(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, BF_FRAME);
    if (g_s32(ctx, this + Q_CARD) < 0) {
        qvm_set_state(ctx, this, QS_ALLOC_FAIL);
    } else if (guest_call(ctx, K_Mc_Fn_800FA3C8, g_u32(ctx, this + Q_CARD)) != 0) {
        /* card busy: stay */
    } else if (g_s32(ctx, this + Q_SIZE1) <= 0) {
        qvm_set_state(ctx, this, QS_ALLOC_FAIL);
    } else {
        if (g_u32(ctx, this + Q_BUF) != 0) {
            guest_call(ctx, K_Mem_Free, g_u32(ctx, this + Q_BUF));
            g_w32(ctx, this + Q_BUF, 0);
        }
        g_w32(ctx, this + Q_BUF, guest_call(ctx, K_Mem_Alloc, g_u32(ctx, this + Q_SIZE1) << 13));
        if (g_u32(ctx, this + Q_BUF) == 0) {
            qvm_set_state(ctx, this, QS_ALLOC_FAIL);
        } else {
            qvm_fill_header(ctx, sp, QVM_SAVEINFO1);
            const s32 r = (s32)guest_call(ctx, K_Mc_Fn_800FA048, g_u32(ctx, this + Q_BUF), sp + STK_HDR, 0u);
            guest_call(ctx, K_Mc_Fn_800F9D2C, sp + STK_HDR);
            if (r == -0x100) {
                qvm_set_state(ctx, this, QS_ALLOC_FAIL);
            } else {
                if (r != g_s32(ctx, this + Q_SIZE1)) g_w32(ctx, this + Q_SIZE1, (u32)r);
                qvm_set_state(ctx, this, QS_WRITE_FILE1);
            }
        }
    }
    port_frame_leave(ctx, BF_FRAME);
}

/* =====================================================================================
 * 0x8010F040  PSO3_TQuestVmDownLoadServer_StateMakeFileNames  (27 instructions)
 * State 7: clears the two 13-byte name buffers at +0x270 and +0x27D, formats the first name with
 * sprintf(+0x270, fmt 0x803F00F4, 0x804A6F7C) and goes to state 8.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_StateMakeFileNames(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    guest_call(ctx, K_memset, this + Q_NAME, 0u, QVM_NAME_LEN);
    guest_call(ctx, K_memset, this + Q_NAME2, 0u, QVM_NAME_LEN);
    guest_call(ctx, K_sprintf, this + Q_NAME, LISADDI(-0x7fc1, 0xf4), QVM_SAVEINFO1);
    qvm_set_state(ctx, this, QS_BUILD_FILE1);
}

/* shared tail of ConfirmSave: close the window, hide the menu window object, show message (0x21,1), state 4 */
static void qvm_confirm_accept(CPUState* ctx, u32 this)
{
    qvm_close_win(ctx, this);
    const u32 m = g_u32(ctx, this + Q_MENU_WIN);
    if (m != 0) guest_call(ctx, K_QVm_Fn_8010E728, m);
    guest_call(ctx, K_Mc_Fn_801B5CEC);
    qvm_sayg(ctx, this, QTXT_MC_GROUP, 1);
    qvm_set_state(ctx, this, QS_PROMPT_INSERT);
}

/* =====================================================================================
 * 0x8010F0AC  PSO3_TQuestVmDownLoadServer_StateConfirmSave  (76 instructions)
 * State 6: waits for the answer of the confirm window at +0x290. 0x80021620(win) != 0 and
 * 0x8016BD28(win) == 0 means "no" (close the window, state 7); == 1 means "cancel" (see
 * qvm_confirm_accept); anything else asks 0x80096038(win) and, if it is nonzero, does the cancel path.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_StateConfirmSave(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    if (g_u32(ctx, this + Q_WIN) == 0) return;
    if (guest_call(ctx, K_Fn_80021620, g_u32(ctx, this + Q_WIN)) != 0) {
        const u32 a = guest_call(ctx, K_Fn_8016BD28, g_u32(ctx, this + Q_WIN));
        if (a == 0) {
            qvm_close_win(ctx, this);
            qvm_set_state(ctx, this, QS_MAKE_FILE_NAMES);
            return;
        }
        if (a == 1) {
            qvm_confirm_accept(ctx, this);
            return;
        }
    }
    if (guest_call(ctx, K_Fn_80096038, g_u32(ctx, this + Q_WIN)) != 0)
        qvm_confirm_accept(ctx, this);
}

/* =====================================================================================
 * 0x8010F1DC  PSO3_TQuestVmDownLoadServer_StateCheckCard  (138 instructions)
 * State 5: looks at the card in the channel returned by 0x801B5D0C. No card (or not formatted):
 * if event 2 is set on the status object shows message (0x21,1) and goes to state 4. With a card, asks
 * 0x800FAE28(chan, 0): -0xFD creates a new notice object (0x48 bytes) and goes to state 0x16;
 * -0xFF / -1 do nothing; a free-block count below +0x230 formats the file name and checks it
 * (0x800FA8C0, 0x800FAA94), possibly showing message 0x45 and state 0x12; too few files
 * (0x800F9798 < +0x298) shows message 0x60, state 0x12; otherwise opens the confirm window and goes to
 * state 6 with the channel stored at +0x25C.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_StateCheckCard(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    const u32 chan = guest_call(ctx, K_Mc_Fn_801B5D0C);
    if (guest_call(ctx, K_Mc_Fn_800FA6B0, chan) == 0 || guest_call(ctx, K_Mc_Fn_800F9578, chan) == 0) {
        if (guest_call(ctx, K_Mc_CheckSlotStatus, MC_STATUS_OBJ, 2u) != 0) {
            guest_call(ctx, K_Mc_Fn_801B5CEC);
            qvm_sayg(ctx, this, QTXT_MC_GROUP, 1);
            qvm_set_state(ctx, this, QS_PROMPT_INSERT);
        }
        return;
    }
    const s32 r = (s32)guest_call(ctx, K_Mc_Fn_800FAE28, chan, 0u);
    if (r == -0xFD) {
        u32 obj = guest_call(ctx, K_Fn_80134514, 0x48u);
        if (obj != 0) obj = guest_call(ctx, K_QVm_Fn_8010E184, obj, this, chan);
        g_w32(ctx, obj + MCSEQ_PTR_1C, 0x80110000u - 0x1d58u);
        g_w32(ctx, obj + MCSEQ_PTR_20, 0x80110000u - 0x1d70u);
        qvm_set_state(ctx, this, QS_CLOSE_BANNER);
        return;
    }
    if (r == -0xFF || r == -1) return;
    if (r < g_s32(ctx, this + Q_TOTAL)) {
        u32 flag = 1;
        guest_call(ctx, K_sprintf, this + Q_NAME, LISADDI(-0x7fc1, 0xf4), QVM_SAVEINFO1);
        if (guest_call(ctx, K_Mc_Fn_800FA8C0, chan, this + Q_NAME, 1u) == 0) {
            const s32 n = (s32)guest_call(ctx, K_Mc_Fn_800FAA94, chan, this + Q_NAME);
            if (n > 0 && n >= g_s32(ctx, this + Q_TOTAL)) flag = 0;
        }
        if (flag != 0) {
            qvm_say1(ctx, this, 0x45);
            qvm_set_state(ctx, this, QS_NOTICE_ACK);
            return;
        }
    }
    if ((s32)guest_call(ctx, K_Mc_Fn_800F9798, chan) < g_s32(ctx, this + Q_FILECOUNT)) {
        qvm_say1(ctx, this, 0x60);
        qvm_set_state(ctx, this, QS_NOTICE_ACK);
        return;
    }
    qvm_close_win(ctx, this);
    const u32 pos = guest_call(ctx, K_UiLayout_GetWidgetPos, 0x2Bu);
    g_w32(ctx, this + Q_WIN, guest_call(ctx, K_Fn_8016C754, pos));
    qvm_say1(ctx, this, 0x40);
    g_w32(ctx, this + Q_CARD, chan);
    qvm_set_state(ctx, this, QS_CONFIRM_SAVE);
}

/* =====================================================================================
 * 0x8010F404  PSO3_TQuestVmDownLoadServer_StatePromptInsert  (36 instructions)
 * State 4: if the status object reports event 4 -> 0x801B5D2C, state 5. Else if it reports event 2 ->
 * 0x801B5D2C, message 0x42, state 0x14.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_StatePromptInsert(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    if (guest_call(ctx, K_Mc_CheckSlotStatus, MC_STATUS_OBJ, 4u) != 0) {
        guest_call(ctx, K_Mc_Fn_801B5D2C);
        qvm_set_state(ctx, this, QS_CHECK_CARD);
    } else if (guest_call(ctx, K_Mc_CheckSlotStatus, MC_STATUS_OBJ, 2u) != 0) {
        guest_call(ctx, K_Mc_Fn_801B5D2C);
        qvm_say1(ctx, this, 0x42);
        qvm_set_state(ctx, this, QS_ERROR_ACK);
    }
}

/* =====================================================================================
 * 0x8010F494  PSO3_TQuestVmDownLoadServer_StateOpenMenu  (35 instructions)
 * State 2: if the object at +0x29C does not exist yet: 0x8010F520(this), hides the object at -0x5954,
 * and creates a 0x1C-byte object with 0x802F7D8C(obj, *(-0x5064(r13))) stored at +0x29C. Then shows
 * message (0x21,1) and goes to state 4.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_StateOpenMenu(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    if (g_u32(ctx, this + Q_OBJ) == 0) {
        guest_call(ctx, K_QVm_Fn_8010F520, this);
        const u32 o = g_u32(ctx, QVM_G_HUD_OBJ);
        if (o != 0) guest_call(ctx, K_Fn_80018538, o);
        u32 r = guest_call(ctx, K_Fn_80134514, 0x1Cu);
        if (r != 0) r = guest_call(ctx, K_Fn_802F7D8C, r, g_u32(ctx, G_ADLINE_TREE_A));
        g_w32(ctx, this + Q_OBJ, r);
    }
    qvm_set_state(ctx, this, QS_PROMPT_INSERT);
    qvm_sayg(ctx, this, QTXT_MC_GROUP, 1);
}

/* =====================================================================================
 * 0x8010F6FC  PSO3_TQuestVmDownLoadServer_StateReset  (26 instructions)
 * State 1: state := 2, closes the window at +0x290, closes the banner, clears +0x22C and, if the object
 * at +0x29C exists, calls 0x801B5CEC.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_StateReset(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    qvm_set_state(ctx, this, QS_OPEN_MENU);
    qvm_close_win(ctx, this);
    guest_call(ctx, K_QVm_CloseBanner, this);
    g_w32(ctx, this + Q_UNK22C, 0);
    if (g_u32(ctx, this + Q_OBJ) != 0) guest_call(ctx, K_Mc_Fn_801B5CEC);
}

/* one of the three size probes of ComputeSizes: 0x800F9D6C(1, 0, count) for the record at `rec`;
 * returns 1 when it reported the failure value -0x100 */
static int qvm_probe_size(CPUState* ctx, u32 this, u32 rec, u32 field)
{
    const u32 cnt = g_u32(ctx, rec + SI_COUNT);
    if ((s32)cnt <= 0) return 0;
    const u32 r = guest_call(ctx, K_Mc_Fn_800F9D6C, 1u, 0u, cnt);
    if (r == 0xFFFFFF00u) return 1;
    g_w32(ctx, this + Q_TOTAL, g_u32(ctx, this + Q_TOTAL) + r);
    g_w32(ctx, this + field, r);
    g_w32(ctx, this + Q_FILECOUNT, g_u32(ctx, this + Q_FILECOUNT) + 1);
    return 0;
}

/* =====================================================================================
 * 0x8010F764  PSO3_TQuestVmDownLoadServer_StateComputeSizes  (89 instructions)
 * State 0: clears the total (+0x230), the three sizes (+0x264/+0x268/+0x26C) and the file count
 * (+0x298), then for each of the three save-info records (0x804A6F40, +0x3C, +0x78) with a positive
 * count asks 0x800F9D6C(1, 0, count) for its size, accumulating it and counting the file. A -0x100
 * answer goes to state 0x15; at the end state 1 if the total is positive else state 0x15.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_StateComputeSizes(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    const u32 base = QVM_SAVEINFO_BASE;
    g_w32(ctx, this + Q_TOTAL, 0);
    g_w32(ctx, this + Q_SIZE1, 0);
    g_w32(ctx, this + Q_SIZE0, 0);
    g_w32(ctx, this + Q_SIZE2, 0);
    g_w32(ctx, this + Q_FILECOUNT, 0);
    if (qvm_probe_size(ctx, this, base, Q_SIZE0)) { qvm_set_state(ctx, this, QS_EXIT); return; }
    if (qvm_probe_size(ctx, this, base + SI_STRIDE, Q_SIZE1)) { qvm_set_state(ctx, this, QS_EXIT); return; }
    if (qvm_probe_size(ctx, this, base + 2 * SI_STRIDE, Q_SIZE2)) { qvm_set_state(ctx, this, QS_EXIT); return; }
    qvm_set_state(ctx, this, g_s32(ctx, this + Q_TOTAL) > 0 ? (u32)QS_RESET : (u32)QS_EXIT);
}

/* =====================================================================================
 * 0x8010F8C8  PSO3_TQuestVmDownLoadServer_Update  (115 instructions)
 * Per-frame update: PollCards, then dispatches on the state (+0x2A0, 0..0x17; larger = nothing) to
 * the state handlers. State 3 clears -0x5ecc and runs ShowError; state 4 clears -0x5ecc and either
 * (flag -0x596c set) pokes the window / object with 0x80018210, or (not set) with 0x8002E7A8 and runs
 * PromptInsert.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_Update(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    guest_call(ctx, K_QVm_PollCards, this);
    const u32 st = g_u32(ctx, this + Q_STATE);
    switch (st) {
    case QS_COMPUTE_SIZES: guest_call(ctx, K_QVm_StateComputeSizes, this); break;
    case QS_RESET: guest_call(ctx, K_QVm_StateReset, this); break;
    case QS_OPEN_MENU: guest_call(ctx, K_QVm_StateOpenMenu, this); break;
    case QS_SHOW_ERROR:
        g_w32(ctx, QVM_G_WRITING, 0);
        guest_call(ctx, K_QVm_StateShowError, this);
        break;
    case QS_PROMPT_INSERT: {
        const u32 flag = g_u32(ctx, QVM_G_FREEZE);
        g_w32(ctx, QVM_G_WRITING, 0);
        if (flag != 0) {
            if (g_u32(ctx, this + Q_WIN) != 0) guest_call(ctx, K_Fn_80018210, g_u32(ctx, this + Q_WIN));
            if (g_u32(ctx, this + Q_OBJ) != 0) guest_call(ctx, K_Fn_80018210, g_u32(ctx, this + Q_OBJ));
        } else {
            if (g_u32(ctx, this + Q_WIN) != 0) guest_call(ctx, K_Fn_8002E7A8, g_u32(ctx, this + Q_WIN));
            if (g_u32(ctx, this + Q_OBJ) != 0) guest_call(ctx, K_Fn_8002E7A8, g_u32(ctx, this + Q_OBJ));
            guest_call(ctx, K_QVm_StatePromptInsert, this);
        }
        break;
    }
    case QS_CHECK_CARD: guest_call(ctx, K_QVm_StateCheckCard, this); break;
    case QS_CONFIRM_SAVE: guest_call(ctx, K_QVm_StateConfirmSave, this); break;
    case QS_MAKE_FILE_NAMES: guest_call(ctx, K_QVm_StateMakeFileNames, this); break;
    case QS_BUILD_FILE1: guest_call(ctx, K_QVm_StateBuildFile1, this); break;
    case QS_WRITE_FILE1: guest_call(ctx, K_QVm_StateWriteFile1, this); break;
    case QS_WAIT_WRITE1: guest_call(ctx, K_QVm_StateWaitWrite1, this); break;
    case QS_BUILD_FILE2: guest_call(ctx, K_QVm_StateBuildFile2, this); break;
    case QS_WRITE_FILE2: guest_call(ctx, K_QVm_StateWriteFile2, this); break;
    case QS_WAIT_WRITE2: guest_call(ctx, K_QVm_StateWaitWrite2, this); break;
    case QS_BUILD_FILE3: guest_call(ctx, K_QVm_StateBuildFile3, this); break;
    case QS_WRITE_FILE3: guest_call(ctx, K_QVm_StateWriteFile3, this); break;
    case QS_WAIT_WRITE3: guest_call(ctx, K_QVm_StateWaitWrite3, this); break;
    case QS_ALLOC_FAIL: guest_call(ctx, K_QVm_StateAllocFail, this); break;
    case QS_NOTICE_ACK: guest_call(ctx, K_QVm_StateNoticeAck, this); break;
    case QS_ASK_QUIT: guest_call(ctx, K_QVm_StateAskQuit, this); break;
    case QS_ERROR_ACK: guest_call(ctx, K_QVm_StateErrorAck, this); break;
    case QS_EXIT: guest_call(ctx, K_QVm_StateExit, this); break;
    case QS_CLOSE_BANNER: guest_call(ctx, K_QVm_CloseBanner, this); break;
    case QS_WAIT_CONFIRM: guest_call(ctx, K_QVm_WaitConfirm, this); break;
    default: break;
    }
}

/* =====================================================================================
 * 0x8010FA94  PSO3_TQuestVmDownLoadServer_Dtor  (57 instructions)
 * r3 = this (may be 0), r4 = delete flags. Resets the vtable words (+0x18, +0x1C), frees the buffer,
 * deletes the object / windows it owns, closes the banner, clears the two globals, tears down the
 * base parts and, when the flags (as a signed halfword) are positive, frees the object. Returns this.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_Dtor(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    const u32 flags = ctx->gpr[4];
    if (this != 0) {
        const u32 vt = LISADDI(-0x7fbb, 0x50B4);
        g_w32(ctx, this + Q_VTABLE, vt);
        g_w32(ctx, this + Q_TEXTBUF, vt + Q_TEXTBUF_VT_OFS);
        if (g_u32(ctx, this + Q_BUF) != 0) {
            guest_call(ctx, K_Mem_Free, g_u32(ctx, this + Q_BUF));
            g_w32(ctx, this + Q_BUF, 0);
        }
        if (g_u32(ctx, this + Q_OBJ) != 0) {
            guest_call(ctx, K_UIObject_MarkForDelete, g_u32(ctx, this + Q_OBJ));
            g_w32(ctx, this + Q_OBJ, 0);
        }
        qvm_close_win(ctx, this);
        if (g_u32(ctx, this + Q_MENU_WIN) != 0) {
            guest_call(ctx, K_Window_Close, g_u32(ctx, this + Q_MENU_WIN));
            g_w32(ctx, this + Q_MENU_WIN, 0);
        }
        guest_call(ctx, K_QVm_CloseBanner, this);
        g_w32(ctx, QVM_G_INSTANCE, 0);
        g_w32(ctx, QVM_G_RETRY_PENDING, 0);
        guest_call(ctx, K_Fn_8012E808, this + Q_TEXTBUF, 0u);
        guest_call(ctx, K_Fn_80134944, this, 0u);
        if ((int16_t)(flags & 0xFFFFu) > 0) guest_call(ctx, K_Fn_801344EC, this);
    }
    ctx->gpr[3] = this;
}

/* =====================================================================================
 * 0x8010FB78  PSO3_TQuestVmDownLoadServer_Ctor  (47 instructions)
 * r3 = this. Runs the base constructors (0x80134A60(this), 0x8012E870(this+0x1C)), sets the vtable
 * words, the first word from -0x79F0(r13), state 0, card -1, clears the counters / pointers and the
 * name buffers, registers itself in -0x5454(r13), file count 2, clears -0x5460. Returns this.
 * ===================================================================================== */
void port_TQuestVmDownLoadServer_Ctor(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    guest_call(ctx, K_Fn_80134A60, this);
    guest_call(ctx, K_Fn_8012E870, this + Q_TEXTBUF);
    const u32 vt = LISADDI(-0x7fbb, 0x50B4);
    g_w32(ctx, this + Q_VTABLE, vt);
    g_w32(ctx, this + Q_TEXTBUF, vt + Q_TEXTBUF_VT_OFS);
    g_w32(ctx, this + Q_FIRST_WORD, g_u32(ctx, G_PTR_CLASSNAME_TQUESTVMDOWNLOADSERVER));
    g_w32(ctx, this + Q_STATE, 0);
    g_w32(ctx, this + Q_UNK22C, 0);
    g_w32(ctx, this + Q_TOTAL, 0);
    g_w32(ctx, this + Q_MASK, 0);
    g_w32(ctx, this + Q_MASK_PREV, 0);
    g_w32(ctx, this + Q_CARD, 0xFFFFFFFFu);
    g_w32(ctx, this + Q_BUF, 0);
    guest_call(ctx, K_memset, this + Q_NAME, 0u, QVM_NAME_LEN);
    guest_call(ctx, K_memset, this + Q_NAME2, 0u, QVM_NAME_LEN);
    g_w32(ctx, this + Q_MENU_WIN, 0);
    g_w32(ctx, this + Q_WIN, 0);
    g_w32(ctx, this + Q_BANNER, 0);
    g_w32(ctx, this + Q_OBJ, 0);
    g_w32(ctx, QVM_G_INSTANCE, this);
    g_w32(ctx, this + Q_FILECOUNT, 2);
    g_w32(ctx, QVM_G_RETRY_PENDING, 0);
    ctx->gpr[3] = this;
}

/* ---- names for the functions below ---- */
enum { OBJ_VTABLE = 0x18, OBJ_FIRST_WORD = 0x00 };   /* vtable pointer of a game object; word 0 */
enum {
    GCS_BUF_SIZE = 0xE28C,    /* work buffer for the guild-card file */
    GCS_RECORDS = 0xD2,       /* guild-card records in the file and in the live table */
    GCS_REC_SIZE = 0x100,     /* bytes per record */
    GCS_KEY = 0xC4            /* offset of the record's name key inside a record */
};
#define GCS_G_ENABLED   (-0x541f)   /* byte: guild-card merge enabled */
#define GCS_G_TABLE     (-0x5408)   /* pointer to the live guild-card table */
enum { ONLREC_WINS = 0x1148, ONLREC_LOSSES = 0x114A };   /* u16 online win/loss counters of a player record */
#define OQM_G_WINDOW    (-0x51d4)   /* the online quest-menu window (0 when closed) */
#define OQM_G_TASK_SEED (-0x7970)   /* word copied into the first word of a THunterGuildSeqOnlineTask */
enum { OQM_EVENT_ACCEPT = 4, OQM_EVENT_CANCEL = 2 };   /* card-status events that close the window */
enum { CARDSRV_PLAYER_MAX = 0xC7, CARDSRV_SLOT_MAX = 9, CARDSRV_MODE_MAX = 3, CARDSRV_VTBL_LEVEL = 0x40 };
#define CARDSRV_G_LEVEL  (-0x516c)  /* 1 + the player's level, clamped to 1..199 */
#define CARDSRV_G_SLOT   (-0x5170)  /* clamped to 0..9 */
#define CARDSRV_G_MODE   (-0x5168)  /* clamped to 0..3 */
#define CARDSRV_G_UNK5164 (-0x5164)
#define CARDSRV_G_MODE_SRC (-0x59f8)
enum { SNDCH_COUNT = 0x20, SNDCH_STRIDE = 0xA0, SNDCH_SCALE_SHIFT = 13, SNDCH_DIVISOR = 0xC00 };
/* TWindowChat fields */
enum {
    WCHAT_MODE = 0x1C,        /* s8: 0 text entry, 1 symbol-chat picker, 2 keyboard, 3 pop-up */
    WCHAT_FLAGS = 0x1E,       /* u16 */
    WCHAT_POPUP = 0x20,       /* pop-up scroll menu (mode 3) */
    WCHAT_LISTS = 0x24,       /* object whose lists are reset when the mode changes */
    WCHAT_TEXT_WIN = 0x28,    /* soft-keyboard text entry window (mode 0) */
    WCHAT_OBJ_2C = 0x2C,      /* object that gets flag 0x100 / 64-bit flags when the input changes */
    WCHAT_KEYBOARD = 0x30,    /* chat symbol menu (mode 2) */
    WCHAT_PICKER = 0x34,      /* TWindowDD symbol-chat picker (mode 1) */
    WCHAT_STATE = 0x3C,       /* pointer to the state block whose first word is the mode (1..4) */
    WCHAT_LISTS_POS = 0x34,   /* position of the list object, set from the widget position */
    WCHAT_LISTS_MODE = 0x54
};
#define WCHAT_FLAG_CLOSING   1u      /* the window is being closed */
#define WCHAT_FLAG_NOINPUT   2u      /* no input widget: only the title text is shown */
#define WCHAT_FLAG_DIRTY10   0x10u   /* cleared by ResetAndCreateInput */
#define WCHAT_FLAG_DIRTY20   0x20u   /* cleared by CreateInputWidget_Thunk */
#define WCHAT_FLAG_FOCUS400  0x400u  /* extra flag passed on to the new widget */
enum { WCHAT_TITLE_WIDGET = 0xC3, WCHAT_ENTRY_WIDGET = 0xC4 };   /* UI layout widget ids */
enum { WCHAT_SZ_KEYBOARD = 0x74, WCHAT_SZ_PICKER = 0x108, WCHAT_SZ_SYMBOL = 0x24, WCHAT_SZ_POPUP = 0x20 };

/* =====================================================================================
 * 0x80113708  PSO3_Lobby_LoadGuildCardSlots  (80 instructions)
 * If the byte at -0x541F(r13) is set: allocates a 0xE28C-byte work buffer, fills it with
 * 0x80113848() and, when that succeeds, merges its 0xD2 records (0x100 bytes each, name hash/key at
 * +0xC4): for every used source record that has no match in the table at -0x5408(r13), copies it into
 * the first free slot. Then writes the table back (0x80119BD4) and frees the buffer. Frame 0x30.
 * ===================================================================================== */
void port_Lobby_LoadGuildCardSlots(CPUState* ctx)
{
    if ((int8_t)g_u8(ctx, SMALL_DATA(GCS_G_ENABLED)) == 0) return;
    const u32 buf = guest_call(ctx, K_Mem_Alloc, GCS_BUF_SIZE);
    if (guest_call(ctx, PSO3_MemCard_ReadGuildCardFile) != 0) {
        for (s32 i = 0; i < GCS_RECORDS; i++) {
            const u32 src = buf + (u32)(i * GCS_REC_SIZE) + GCS_KEY;
            if (guest_call(ctx, PSO3_LobbySlot_IsValid, src) == 0) continue;
            s32 found = 0;
            for (s32 j = 0; j < GCS_RECORDS; j++) {
                /* look for the same guild card in the live table */
                const u32 k = guest_call(ctx, PSO3_RoomSlot_GetGuildCard, g_u32(ctx, SMALL_DATA(GCS_G_TABLE)) + (u32)(j * GCS_REC_SIZE) + GCS_KEY);
                if (guest_call(ctx, PSO3_RoomSlot_GetGuildCard, src) == k) { found = 1; break; }
            }
            if (found) continue;
            for (s32 j = 0; j < GCS_RECORDS; j++) {
                const u32 dst = g_u32(ctx, SMALL_DATA(GCS_G_TABLE)) + (u32)(j * GCS_REC_SIZE) + GCS_KEY;
                if (guest_call(ctx, PSO3_LobbySlot_IsValid, dst) == 0) {
                    guest_call(ctx, PSO3_LobbySlot_FillFromEntry, dst, src);
                    const u32 v = guest_call(ctx, PSO3_Object_GetAt94, src);
                    guest_call(ctx, PSO3_Str_CopyN9, dst, v);
                    break;
                }
            }
        }
        guest_call(ctx, PSO3_CRC32, g_u32(ctx, SMALL_DATA(GCS_G_TABLE)), GCS_BUF_SIZE);
    }
    guest_call(ctx, K_Mem_Free, buf);
}

/* =====================================================================================
 * 0x8011498C  PSO3_OnlineLosses_Get  (14 instructions)
 * r3 = player index (16 bits). Looks up the player record with 0x8011B514 and returns its u16 at
 * +0x114A (0 when there is no record).
 * ===================================================================================== */
void port_OnlineLosses_Get(CPUState* ctx)
{
    const u32 rec = guest_call(ctx, PSO3_GetCurrentGameData, ctx->gpr[3] & 0xFFFFu);
    ctx->gpr[3] = rec != 0 ? g_u16(ctx, rec + ONLREC_LOSSES) : 0;
}

/* =====================================================================================
 * 0x801149C4  PSO3_OnlineWins_Get  (14 instructions)
 * Same as OnlineLosses_Get but returns the u16 at +0x1148.
 * ===================================================================================== */
void port_OnlineWins_Get(CPUState* ctx)
{
    const u32 rec = guest_call(ctx, PSO3_GetCurrentGameData, ctx->gpr[3] & 0xFFFFu);
    ctx->gpr[3] = rec != 0 ? g_u16(ctx, rec + ONLREC_WINS) : 0;
}

/* =====================================================================================
 * 0x8012989C  PSO3_THunterGuildSeqOnlineTask_Update  (31 instructions)
 * If the online quest-menu window (-0x51D4(r13)) is open and the card-status object reports event 4 or
 * event 2: closes the window, clears the global and calls 0x8015572C(*(-0x5BB8(r13))).
 * ===================================================================================== */
void port_THunterGuildSeqOnlineTask_Update(CPUState* ctx)
{
    if (g_u32(ctx, SMALL_DATA(OQM_G_WINDOW)) == 0) return;
    if (guest_call(ctx, K_Mc_CheckSlotStatus, MC_STATUS_OBJ, OQM_EVENT_ACCEPT) == 0 &&
        guest_call(ctx, K_Mc_CheckSlotStatus, MC_STATUS_OBJ, OQM_EVENT_CANCEL) == 0) return;
    guest_call(ctx, K_Window_Close, g_u32(ctx, SMALL_DATA(OQM_G_WINDOW)));
    const u32 slot = g_u32(ctx, G_GAME_HUD_SEAT);
    g_w32(ctx, SMALL_DATA(OQM_G_WINDOW), 0);
    guest_call(ctx, PSO3_Window_ApplyPreset_ThunkA, slot);
}

/* =====================================================================================
 * 0x80129918  PSO3_THunterGuildSeqOnlineTask_Dtor  (22 instructions)
 * r3 = this (may be 0), r4 = delete flags. Sets the vtable word +0x18, runs the base destructor
 * 0x80134944(this, 0) and, when the flags as a signed halfword are positive, frees the object.
 * Returns this.
 * ===================================================================================== */
void port_THunterGuildSeqOnlineTask_Dtor(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    const u32 flags = ctx->gpr[4];
    if (this != 0) {
        g_w32(ctx, this + OBJ_VTABLE, LISADDI(-0x7fbb, 0x61C8));
        guest_call(ctx, K_Fn_80134944, this, 0u);
        if ((int16_t)(flags & 0xFFFFu) > 0) guest_call(ctx, K_Fn_801344EC, this);
    }
    ctx->gpr[3] = this;
}

/* =====================================================================================
 * 0x80129970  PSO3_THunterGuildSeqOnlineTask_Ctor  (17 instructions)
 * r3 = this. Base constructor 0x80134A60(this), vtable word +0x18, first word from -0x7970(r13).
 * Returns this.
 * ===================================================================================== */
void port_THunterGuildSeqOnlineTask_Ctor(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    guest_call(ctx, K_Fn_80134A60, this);
    g_w32(ctx, this + OBJ_VTABLE, LISADDI(-0x7fbb, 0x61C8));
    g_w32(ctx, this + OBJ_FIRST_WORD, g_u32(ctx, SMALL_DATA(OQM_G_TASK_SEED)));
    ctx->gpr[3] = this;
}

/* =====================================================================================
 * 0x8012A160  PSO3_SysInit_OnlineQuestMenu_Init  (28 instructions)
 * Clears the online quest-menu globals (-0x51D8, -0x51D4, -0x51D0, -0x51CC, -0x51E0, -0x51DC,
 * -0x51C8, -0x51C4) and the two 0x3C-byte tables at 0x804A81F0 and 0x804A822C.
 * ===================================================================================== */
void port_SysInit_OnlineQuestMenu_Init(CPUState* ctx)
{
    g_w32(ctx, G_OQM_LOADING_WINDOW, 0);
    g_w32(ctx, SMALL_DATA(OQM_G_WINDOW), 0);
    g_w32(ctx, G_OQM_READY_WINDOW, 0);
    g_w32(ctx, G_OQM_DOWNLOAD_ACTIVE, 0);
    guest_call(ctx, K_memset, LISADDI(-0x7fb5, -0x7e10), 0u, 0x3Cu);
    guest_call(ctx, K_memset, LISADDI(-0x7fb5, -0x7dd4), 0u, 0x3Cu);
    g_w32(ctx, G_OQM_FILE_B_DONE, 0);
    g_w32(ctx, G_OQM_FILE_A_DONE, 0);
    g_w32(ctx, G_OQM_BYTES_TOTAL, 0);
    g_w32(ctx, G_OQM_BYTES_RECEIVED, 0);
}

/* =====================================================================================
 * 0x8012DEA4  PSO3_TCardServer_ClearPlayerGlobal  (60 instructions)
 * Recomputes the card-server globals: -0x516C = 1 + (result of vtable slot 0x40 of the local player
 * object, or 0 when there is none) clamped to 1..199; -0x5170 = 0x80053B18(0x80497980) clamped to
 * 0..9; -0x5168 = *(-0x59F8) clamped to 0..3; then ClearGlobal82c8, 0x801263C0, 0x8012F360 and
 * -0x5164 = 0.
 * ===================================================================================== */
void port_TCardServer_ClearPlayerGlobal(CPUState* ctx)
{
    const u32 pl = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
    if (pl != 0) {
        const u32 fn = g_u32(ctx, g_u32(ctx, pl + OBJ_VTABLE) + CARDSRV_VTBL_LEVEL);
        const u32 r = guest_call(ctx, fn, pl);
        g_w32(ctx, SMALL_DATA(CARDSRV_G_LEVEL), r);
        g_w32(ctx, SMALL_DATA(CARDSRV_G_LEVEL), r + 1);
    } else {
        g_w32(ctx, SMALL_DATA(CARDSRV_G_LEVEL), 1);
    }
    if (g_s32(ctx, SMALL_DATA(CARDSRV_G_LEVEL)) < 1) g_w32(ctx, SMALL_DATA(CARDSRV_G_LEVEL), 1);
    if (g_s32(ctx, SMALL_DATA(CARDSRV_G_LEVEL)) > CARDSRV_PLAYER_MAX) g_w32(ctx, SMALL_DATA(CARDSRV_G_LEVEL), CARDSRV_PLAYER_MAX);

    const s32 v = (s32)guest_call(ctx, PSO3_Object_Get4L, LISADDI(-0x7fb7, 0x7980));
    g_w32(ctx, SMALL_DATA(CARDSRV_G_SLOT), (u32)v);
    if (v < 0) g_w32(ctx, SMALL_DATA(CARDSRV_G_SLOT), 0);
    if (g_s32(ctx, SMALL_DATA(CARDSRV_G_SLOT)) > CARDSRV_SLOT_MAX) g_w32(ctx, SMALL_DATA(CARDSRV_G_SLOT), CARDSRV_SLOT_MAX);

    const s32 w = g_s32(ctx, SMALL_DATA(CARDSRV_G_MODE_SRC));
    g_w32(ctx, SMALL_DATA(CARDSRV_G_MODE), (u32)w);
    if (w < 0) g_w32(ctx, SMALL_DATA(CARDSRV_G_MODE), 0);
    if (g_s32(ctx, SMALL_DATA(CARDSRV_G_MODE)) > CARDSRV_MODE_MAX) g_w32(ctx, SMALL_DATA(CARDSRV_G_MODE), CARDSRV_MODE_MAX);

    guest_call(ctx, PSO3_TCardServerBase_ClearGlobal82c8);
    guest_call(ctx, PSO3_Mem_ZeroThunkI);
    guest_call(ctx, PSO3_Mem_ZeroThunkH);
    g_w32(ctx, SMALL_DATA(CARDSRV_G_UNK5164), 0);
}

/* =====================================================================================
 * 0x8012F4AC  PSO3_TCardServerBase_ClearGlobal82c8  (12 instructions)
 * Clears the 0x10-byte table at 0x804A82C8.
 * ===================================================================================== */
void port_TCardServerBase_ClearGlobal82c8(CPUState* ctx)
{
    guest_call(ctx, K_memset, LISADDI(-0x7fb5, -0x7d38), 0u, 0x10u);
}

/* =====================================================================================
 * 0x8014B48C  PSO3_SndCh_SetParam  (20 instructions)
 * r3 = channel (0..31, otherwise nothing), r4 = value. Calls 0x8014C6F8(channel record, value*8192/3072)
 * where the record is channel * 0xA0 + 0x804AA56C and the division is the signed divw.
 * ===================================================================================== */
void port_SndCh_SetParam(CPUState* ctx)
{
    const s32 ch = (s32)ctx->gpr[3];
    if (ch < 0 || ch >= SNDCH_COUNT) return;
    const s32 v = port_div((s32)(ctx->gpr[4] << SNDCH_SCALE_SHIFT), SNDCH_DIVISOR);
    guest_call(ctx, PSO3_Object_SetMagic, LISADDI(-0x7fb5, -0x5a94) + (u32)(ch * SNDCH_STRIDE), (u32)v);
}

/* =====================================================================================
 * 0x8014E7A4  PSO3_TChatBalloonBase_Dtor  (22 instructions)
 * r3 = this (may be 0), r4 = delete flags. Sets the vtable word +0x18, runs 0x801510CC(this, 0) and,
 * when the flags as a signed halfword are positive, frees the object. Returns this.
 * ===================================================================================== */
void port_TChatBalloonBase_Dtor(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    const u32 flags = ctx->gpr[4];
    if (this != 0) {
        g_w32(ctx, this + OBJ_VTABLE, LISADDI(-0x7fba, -0x59a8));
        guest_call(ctx, PSO3_TWindowEntryBase_Dtor, this, 0u);
        if ((int16_t)(flags & 0xFFFFu) > 0) guest_call(ctx, K_Fn_801344EC, this);
    }
    ctx->gpr[3] = this;
}

/* =====================================================================================
 * 0x80151BAC  PSO3_TWindowChat_Close  (45 instructions)
 * Unless 0x80151D18(this) says it is already closed: sets flag 1 in the halfword +0x1E, runs
 * ResetAndCreateInput and CreateInputWidget_Thunk, then (when the local player's chat object exists
 * and flag 2 is clear and 0x80151B8C says so) tells the chat object to leave
 * (0x80155878 / 0x802EA71C / 0x80155510); finally 0x80163B54(*(+0x24)), CloseInputWidgets and
 * 0x8008C61C(*(+0x2C)).
 * ===================================================================================== */
void port_TWindowChat_Close(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TWindowChat_IsClosing, this) != 0) return;
    g_w16(ctx, this + WCHAT_FLAGS, g_u16(ctx, this + WCHAT_FLAGS) | WCHAT_FLAG_CLOSING);
    guest_call(ctx, PSO3_TWindowChat_ResetAndCreateInput, this);
    guest_call(ctx, PSO3_TWindowChat_CreateInputWidget_Thunk, this);
    const u32 chat = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, g_u32(ctx, G_GAME_HUD_SEAT));
    if (chat != 0 && (g_u16(ctx, this + WCHAT_FLAGS) & WCHAT_FLAG_NOINPUT) == 0) {
        if (guest_call(ctx, PSO3_TWindowChat_IsLobbyChat, this) != 0) {
            if (guest_call(ctx, PSO3_Object_GetFlag, g_u32(ctx, G_GAME_HUD_SEAT)) == 0)
                guest_call(ctx, PSO3_TObjPlayer_GetBySlot_Thunk2, chat);
            guest_call(ctx, PSO3_Window_ApplyPreset_ThunkD, g_u32(ctx, G_GAME_HUD_SEAT));
        }
    }
    guest_call(ctx, PSO3_TWindowChat_ResetLists, g_u32(ctx, this + WCHAT_LISTS));
    guest_call(ctx, PSO3_TWindowChat_CloseInputWidgets, this);
    guest_call(ctx, PSO3_Object_Set64Bit200, g_u32(ctx, this + WCHAT_OBJ_2C));
}

/* =====================================================================================
 * 0x80151C60  PSO3_TWindowChat_CreateInputWidget_Thunk  (18 instructions)
 * If 0x80151CA8(this) is nonzero: clears flag 0x20 of the halfword +0x1E and calls CreateInputWidget.
 * ===================================================================================== */
void port_TWindowChat_CreateInputWidget_Thunk(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Object_Get1eBit4, this) != 0) {
        g_w16(ctx, this + WCHAT_FLAGS, g_u16(ctx, this + WCHAT_FLAGS) & ~WCHAT_FLAG_DIRTY20);
        guest_call(ctx, PSO3_TWindowChat_CreateInputWidget, this);
    }
}

/* =====================================================================================
 * 0x80151CB4  PSO3_TWindowChat_ResetAndCreateInput  (22 instructions)
 * If 0x80151D0C(this) is nonzero: clears flag 0x10 of the halfword +0x1E, calls 0x80163B18 on the
 * object at +0x24 (when there is one) and then CreateInputWidget.
 * ===================================================================================== */
void port_TWindowChat_ResetAndCreateInput(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Object_Get1eBit3, this) != 0) {
        g_w16(ctx, this + WCHAT_FLAGS, g_u16(ctx, this + WCHAT_FLAGS) & ~WCHAT_FLAG_DIRTY10);
        const u32 o = g_u32(ctx, this + WCHAT_LISTS);
        if (o != 0) guest_call(ctx, PSO3_TWindowChat_ResetLists_Thunk, o);
        guest_call(ctx, PSO3_TWindowChat_CreateInputWidget, this);
    }
}

/* =====================================================================================
 * 0x80151F44  PSO3_TWindowChat_CloseInputWidgets  (36 instructions)
 * Calls 0x80165BF4(*(+0x2C)), then marks the objects at +0x30, +0x34 and +0x20 for deletion (clearing
 * the slots) and closes the window at +0x28.
 * ===================================================================================== */
void port_TWindowChat_CloseInputWidgets(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    guest_call(ctx, PSO3_Object_SetFlag100, g_u32(ctx, this + WCHAT_OBJ_2C));
    static const u32 offs[3] = { WCHAT_KEYBOARD, WCHAT_PICKER, WCHAT_POPUP };
    for (int i = 0; i < 3; i++) {
        const u32 o = g_u32(ctx, this + offs[i]);
        if (o != 0) {
            guest_call(ctx, K_UIObject_MarkForDelete, o);
            g_w32(ctx, this + offs[i], 0);
        }
    }
    const u32 w = g_u32(ctx, this + WCHAT_TEXT_WIN);
    if (w != 0) {
        guest_call(ctx, K_Window_Close, w);
        g_w32(ctx, this + WCHAT_TEXT_WIN, 0);
    }
}

/* =====================================================================================
 * 0x80152408  PSO3_TWindowChat_CreateInputWidget  (128 instructions)
 * Builds the input widget for the current mode (signed byte +0x1C: 0 text entry, 1 symbol-chat
 * picker, 2 keyboard, 3 pop-up; other values do nothing). With flag 2 of the halfword +0x1E set it
 * only writes mode word 1 into the state block (+0x3C) and sets the title text 0xC3. The state block's
 * first word records the mode (1..4); the sub-objects are stored at +0x28, +0x34, +0x30 and +0x20.
 * ===================================================================================== */
void port_TWindowChat_CreateInputWidget(CPUState* ctx)
{
    const u32 this = ctx->gpr[3];
    if ((g_u16(ctx, this + WCHAT_FLAGS) & WCHAT_FLAG_NOINPUT) != 0) {
        g_w32(ctx, g_u32(ctx, this + WCHAT_STATE), 1);
        const u32 s = guest_call(ctx, K_UiLayout_GetWidgetPos, WCHAT_TITLE_WIDGET);
        guest_call(ctx, PSO3_Vec2_Copy_8002AE98, g_u32(ctx, this + WCHAT_LISTS) + WCHAT_LISTS_POS, s);
        g_w32(ctx, g_u32(ctx, this + WCHAT_LISTS) + WCHAT_LISTS_MODE, 3);
        return;
    }
    const int8_t mode = (int8_t)g_u8(ctx, this + WCHAT_MODE);
    if (mode == 0) {
        g_w32(ctx, g_u32(ctx, this + WCHAT_STATE), 1);
        u32 r = guest_call(ctx, K_Fn_80134514, WCHAT_SZ_KEYBOARD);
        if (r != 0) r = guest_call(ctx, PSO3_TWindowKeyBoardSoft_Ctor, r, g_u32(ctx, this + WCHAT_LISTS), g_u32(ctx, G_GAME_HUD_SEAT));
        g_w32(ctx, this + WCHAT_TEXT_WIN, r);
        guest_call(ctx, PSO3_Object_Set64Bit1, g_u32(ctx, this + WCHAT_TEXT_WIN));
        const u32 s = guest_call(ctx, K_UiLayout_GetWidgetPos, WCHAT_ENTRY_WIDGET);
        guest_call(ctx, PSO3_Vec2_Copy_8002AE98, g_u32(ctx, this + WCHAT_LISTS) + WCHAT_LISTS_POS, s);
        g_w32(ctx, g_u32(ctx, this + WCHAT_LISTS) + WCHAT_LISTS_MODE, 3);
        guest_call(ctx, PSO3_Object_SetFlag100, g_u32(ctx, this + WCHAT_OBJ_2C));
    } else if (mode == 1) {
        guest_call(ctx, PSO3_TWindowChat_ResetLists, g_u32(ctx, this + WCHAT_LISTS));
        g_w32(ctx, g_u32(ctx, this + WCHAT_STATE), 2);
        u32 r = guest_call(ctx, K_Fn_80134514, WCHAT_SZ_PICKER);
        if (r != 0) r = guest_call(ctx, PSO3_TWindowDD_Ctor, r, this, g_u32(ctx, this + WCHAT_STATE) + 4);
        g_w32(ctx, this + WCHAT_PICKER, r);
        guest_call(ctx, PSO3_Object_SetFlag100, g_u32(ctx, this + WCHAT_OBJ_2C));
    } else if (mode == 2) {
        guest_call(ctx, PSO3_TWindowChat_ResetLists, g_u32(ctx, this + WCHAT_LISTS));
        g_w32(ctx, g_u32(ctx, this + WCHAT_STATE), 3);
        u32 r = guest_call(ctx, K_Fn_80134514, WCHAT_SZ_SYMBOL);
        if (r != 0) r = guest_call(ctx, PSO3_TWindowChatSymbol_BuildMenu, r, this);
        g_w32(ctx, this + WCHAT_KEYBOARD, r);
        if ((g_u16(ctx, this + WCHAT_FLAGS) & WCHAT_FLAG_FOCUS400) != 0) guest_call(ctx, PSO3_TWindow_SetFlag30Bit19_Thunk2, g_u32(ctx, this + WCHAT_KEYBOARD));
        guest_call(ctx, PSO3_Object_SetFlag100, g_u32(ctx, this + WCHAT_OBJ_2C));
    } else if (mode == 3) {
        guest_call(ctx, PSO3_TWindowChat_ResetLists, g_u32(ctx, this + WCHAT_LISTS));
        g_w32(ctx, g_u32(ctx, this + WCHAT_STATE), 4);
        const u32 p = g_u32(ctx, this + WCHAT_POPUP);
        if (p == 0) {
            u32 r = guest_call(ctx, K_Fn_80134514, WCHAT_SZ_POPUP);
            if (r != 0) r = guest_call(ctx, PSO3_TWindow_BuildScrollMenuWithScrollBottom, r, this);
            g_w32(ctx, this + WCHAT_POPUP, r);
        } else {
            guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh_Thunk, p);
        }
        if ((g_u16(ctx, this + WCHAT_FLAGS) & WCHAT_FLAG_FOCUS400) != 0) guest_call(ctx, PSO3_TWindow_SetFlag30Bit19_Thunk3, g_u32(ctx, this + WCHAT_POPUP));
        guest_call(ctx, PSO3_Object_SetFlag100, g_u32(ctx, this + WCHAT_OBJ_2C));
    }
}
