/* rp1d.c - readable ports of the PAL memory-card check / quest-list window helpers (0x801BE908 .. 0x801BFD0C).
 *
 * These functions differ between the PAL, USA and Japan discs, so the release builder needs them as readable
 * ports of the PAL code. They belong to the TCheckMemoryCard task (the boot-time / menu memory-card check):
 *   0x801BE908 PSO3_MemCard_LoadSlotWithVerify          0x801BEB84 PSO3_TCheckMemoryCard_HandleFormatPrompt
 *   0x801BEFA4 PSO3_Window_CloseIfAliveChainB           0x801BEFF4 PSO3_Window_BuildQuestList
 *   0x801BF4A4 PSO3_Global_Store2                       0x801BF7CC PSO3_Window_ShowSceneMessage
 *   0x801BFD0C PSO3_TCheckMemoryCard_ShowPromptForScene
 *
 * Every callee goes through guest_call in the original order with the original arguments. The originals' frames
 * hold no locals that are handed to callees, so the port wrapper's prologue replay is all the stack they need.
 * r3 is left as the original leaves it on every path (the last callee's result, or the value the original
 * last loaded into r3).
 */
#include "port.h"

/* ---- globals ---- */
static const u32 K_MenuFlags        = SMALL_DATA_BELOW(0x4AE8);  /* u32; bit 0 = a memory-card message window is up */
static const u32 K_TaskParent       = G_GAME_OBJ_ROOT_E;  /* the task the "format done" follow-up task hangs under */
static const u32 K_Store2Pair       = G_CRYPT_SEEDS;       /* two u32 words Global_Store2 sets to the same value */
static const u32 K_MsgWindowPos     = G_MSG_WINDOW_POS;       /* vec2: position of the message window */
static const u32 K_MsgWindowSize    = G_MSG_WINDOW_SIZE;       /* vec2: size of the message window */
static const u32 K_QuestMenuPos     = G_QUEST_MENU_POS;       /* vec2: position of the quest-list menu */
static const u32 K_SceneMsgTable    = G_SCENE_MSG_TABLE;       /* 12-byte records: text collection, id, id when the
                                                          * previous scene is 0x0F */
static const u32 K_QuestMenuScroll  = GUEST_R2 - 0x4E38u; /* f32: initial scroll top of the quest-list menu */
static const u32 K_FormatDoneTaskFn = PSO3_Scene_RequestB;       /* the follow-up task's update function */

/* ---- callees ---- */
static const u32 FN_MemCard_FinishAndClose   = PSO3_MemCard_FinishAndClose;
static const u32 FN_GetGlobal5404_Field118   = PSO3_GetGlobal5404_Field118;
static const u32 FN_Global_Store2            = PSO3_Global_Store2;
static const u32 FN_SysAlloc                 = PSO3_SysAlloc_8002C654;
static const u32 FN_InitAllSlots             = PSO3_InitAllSlots;
static const u32 FN_memmove                  = SDK_memmove;
static const u32 FN_DecryptBlock             = PSO3_DecryptBlock;
static const u32 FN_SaveImage_VerifyCRC      = PSO3_SaveImage_VerifyCRC;
static const u32 FN_QuestList_GetEntry       = PSO3_QuestList_GetEntry;  /* (id) -> a quest-list / menu string */
static const u32 FN_TWindow_AddLine          = PSO3_TWindow_AddLine;
static const u32 FN_Window_BuildQuestList    = PSO3_Window_BuildQuestList;
static const u32 FN_SaveSlotArray7_Dtor      = PSO3_SaveSlotArray7_Dtor;
static const u32 FN_SaveImage_GetBase        = PSO3_SaveImage_GetBase;
static const u32 FN_GetCurrentGameData       = PSO3_GetCurrentGameData;
static const u32 FN_GetGameDataPtr           = PSO3_GetGameDataPtr;
static const u32 FN_ValidateSlot             = PSO3_ValidateSlot;
static const u32 FN_QuestMenu_CreateTwoChoice = PSO3_QuestMenu_CreateTwoChoice;
static const u32 FN_EncryptBlock             = PSO3_EncryptBlock;
static const u32 FN_CreateFileEntry          = PSO3_CreateFileEntry;
static const u32 FN_Object_Check3cIs1        = PSO3_Object_Check3cIs1;
static const u32 FN_UIObject_MarkForDelete   = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 FN_TWindowMessage_NewScaledSize = PSO3_TWindowMessage_NewScaledSize;
static const u32 FN_Object_Get44E            = PSO3_Object_Get44E;
static const u32 FN_Window_CloseIfAliveChainA = PSO3_Window_CloseIfAliveChainA;
static const u32 FN_Window_CloseIfAliveChainB = PSO3_Window_CloseIfAliveChainB;
static const u32 FN_Heap_Alloc               = PSO3_Heap_Alloc_80134514;
static const u32 FN_TTask80438f98_Ctor       = PSO3_TTask80438f98_Ctor;
static const u32 FN_TObject_IsAliveChain     = PSO3_TObject_IsAliveChain_8013453C;
static const u32 FN_Window_Close             = PSO3_Window_Close;
static const u32 FN_TWindowMenu_Create4      = PSO3_TWindowMenu_Create4;
static const u32 FN_TWindow_AddItem          = PSO3_TWindow_AddItem;
static const u32 FN_TWindow_SetScrollTop     = PSO3_TWindow_SetScrollTop;
static const u32 FN_Scene_GetPrevious        = PSO3_Scene_GetPrevious;
static const u32 FN_Text_GetString           = PSO3_Text_GetString_8008DBDC;
static const u32 FN_TWindowMessage_CreateWithEntries = PSO3_TWindowMessage_CreateWithEntries;
static const u32 FN_QuestMenu_CloseAndMessage = PSO3_QuestMenu_CloseAndMessage;

/* ---- the TCheckMemoryCard task object ---- */
enum {
    CMC_SAVE_BUFFER = 0x20,   /* u32: the raw save image read from the card (the slot data starts at +0x2048) */
    CMC_CARD_OP     = 0x24,   /* u32: the memory-card operation handle FinishAndClose waits on */
    CMC_FLAGS       = 0x28,   /* u32: bit 0x20 = the card needs formatting (selects the prompt text) */
    CMC_STATE       = 0x2C,   /* u32: state machine step */
    CMC_MSG_WINDOW  = 0x38,   /* u32: the message window (TWindowMessage) */
    CMC_MENU_WINDOW = 0x3C,   /* u32: the quest-list / choice menu window */
    CMC_PROMPT      = 0x40,   /* u32: the yes/no format prompt object */
};
enum { CMC_FLAG_NEEDS_FORMAT = 0x20u };

/* CMC_STATE values these functions set (the task's state machine step) */
enum {
    CMC_STATE_NONE             = 0,     /* no prompt pending */
    CMC_STATE_FORMAT_YES       = 2,     /* "format" answered yes: message window opened */
    CMC_STATE_SAVE_OK          = 4,     /* the save image matched the current game: file entry created */
    CMC_STATE_CRC_BAD          = 0x0B,  /* the save image failed its CRC check */
    CMC_STATE_SAVE_MISMATCH    = 0x0C,  /* the save image is valid but is not this game's save */
    CMC_STATE_FORMAT_NO        = 0x0E,  /* "format" answered no: windows closed, follow-up task started */
};

/* quest-list string ids (FN_QuestList_GetEntry) */
enum {
    QL_TEXT_MISMATCH = 0x0A,   /* message for a save that does not match / previous scene is the quest scene */
    QL_TEXT_MENU_ITEM = 0x0E,  /* the single quest-list menu item (also the second prompt line) */
    QL_TEXT_PROMPT = 0x62,     /* the plain memory-card prompt */
    QL_TEXT_CRC_BAD = 0x6D,    /* the corrupt-save / needs-format message */
};

/* other constants */
enum {
    TEXT_COLLECTION_EXTRA = 0x14,    /* text collection the optional extra strings come from */
    MENU_COLUMNS = 2,                /* column count of the quest-list menu */
    MENU_ITEM_KIND_6 = 6,            /* TWindow_AddItem item kind used for the quest-list entry */
    TASK_OBJECT_BYTES = 0x28,        /* size of the follow-up task object (Heap_Alloc) */
    VALIDATE_SAME_SAVE = 7,          /* ValidateSlot result: the save is this game's own */
    VALIDATE_QUEST_LIST = 6,         /* ValidateSlot result: show the quest-list menu */
    SLOT_ALL_FF = 0xFFFF,            /* GetCurrentGameData argument: current slot */
};

static const u32 SAVE_IMAGE_BYTES  = 0x194B0u;   /* size of one decoded save image (7 slots) */
static const u32 SAVE_SLOT_OFFSET  = 0x2048u;    /* where the image starts in the raw card buffer */
static const u32 SCENE_PREV_QUEST  = 0x0Fu;      /* previous scene id that picks the alternate texts */

/** PSO3_MemCard_LoadSlotWithVerify(task): once the card read has finished (FinishAndClose returns 0), copy
 * the save image out of the card buffer into a fresh 7-slot array, decrypt it and check its CRC.
 *   - CRC bad: clear the message-window flag, add quest-list line 0x6D to the message window, state 0x0B,
 *     rebuild the quest-list menu;
 *   - CRC good: validate the slot against the current game data. Result 7 (same save): store
 *     Global5404->+0x118 in the Store2 pair again, re-encrypt the save image in memory and create the file
 *     entry (1), state 4. Any other result: state 0x0C, clear the flag, add line 0x0A, then the quest-list
 *     menu (result 6) or the two-choice menu (other results).
 * The temporary slot array is destroyed (and freed) at the end of both CRC paths.
 * Original 0x801BE908, 102 instructions. */
void port_MemCard_LoadSlotWithVerify(CPUState* ctx)
{
    const u32 task = ctx->gpr[3];

    if (guest_call(ctx, FN_MemCard_FinishAndClose, g_u32(ctx, task + CMC_CARD_OP)) != 0)
        return;                                         /* still busy: r3 = its result */

    guest_call(ctx, FN_Global_Store2, guest_call(ctx, FN_GetGlobal5404_Field118));
    const u32 card_buffer = g_u32(ctx, task + CMC_SAVE_BUFFER);
    u32 image = guest_call(ctx, FN_SysAlloc, SAVE_IMAGE_BYTES);
    if (image != 0)
        image = guest_call(ctx, FN_InitAllSlots, image);
    guest_call(ctx, FN_memmove, image, card_buffer + SAVE_SLOT_OFFSET, SAVE_IMAGE_BYTES);
    guest_call(ctx, FN_DecryptBlock, image);

    if (guest_call(ctx, FN_SaveImage_VerifyCRC, image) == 0) {
        /* the save image is corrupt */
        g_w32(ctx, K_MenuFlags, g_u32(ctx, K_MenuFlags) & ~1u);
        const u32 text = guest_call(ctx, FN_QuestList_GetEntry, QL_TEXT_CRC_BAD);
        guest_call(ctx, FN_TWindow_AddLine, g_u32(ctx, task + CMC_MSG_WINDOW), text, 1);
        g_w32(ctx, task + CMC_STATE, CMC_STATE_CRC_BAD);
        guest_call(ctx, FN_Window_BuildQuestList, task);
    } else {
        const u32 base = guest_call(ctx, FN_SaveImage_GetBase);
        const u32 current = guest_call(ctx, FN_GetCurrentGameData, (u32)SLOT_ALL_FF);
        const u32 slot = guest_call(ctx, FN_GetGameDataPtr, image);
        const s32 verdict = (s32)guest_call(ctx, FN_ValidateSlot, slot, current, image, base);
        if (verdict == VALIDATE_SAME_SAVE) {
            guest_call(ctx, FN_Global_Store2, guest_call(ctx, FN_GetGlobal5404_Field118));
            guest_call(ctx, FN_EncryptBlock, guest_call(ctx, FN_SaveImage_GetBase));
            guest_call(ctx, FN_CreateFileEntry, 1);
            g_w32(ctx, task + CMC_STATE, CMC_STATE_SAVE_OK);
        } else {
            g_w32(ctx, task + CMC_STATE, CMC_STATE_SAVE_MISMATCH);
            g_w32(ctx, K_MenuFlags, g_u32(ctx, K_MenuFlags) & ~1u);
            const u32 text = guest_call(ctx, FN_QuestList_GetEntry, QL_TEXT_MISMATCH);
            guest_call(ctx, FN_TWindow_AddLine, g_u32(ctx, task + CMC_MSG_WINDOW), text, 1);
            if (verdict == VALIDATE_QUEST_LIST)
                guest_call(ctx, FN_Window_BuildQuestList, task);
            else
                guest_call(ctx, FN_QuestMenu_CreateTwoChoice, task);
        }
    }
    if (image != 0)
        guest_call(ctx, FN_SaveSlotArray7_Dtor, image, 1);
}

/** PSO3_TCheckMemoryCard_HandleFormatPrompt(task): polls the yes/no format prompt.
 *   - no prompt: state 0 (r3 = 0);
 *   - answered "yes" (prompt +0x3C == 1): delete the prompt, state 2, open a message window
 *     (NewScaledSize at K_MsgWindowPos / K_MsgWindowSize) into +0x38 and set the message-window flag;
 *   - answered "no" (prompt +0x44 == 1): delete the prompt, state 0x0E, close the message and menu windows and
 *     start the follow-up task (Heap_Alloc(0x28) + TTask80438f98 ctor under K_TaskParent with K_FormatDoneTaskFn).
 * Original 0x801BEB84, 57 instructions. */
void port_TCheckMemoryCard_HandleFormatPrompt(CPUState* ctx)
{
    const u32 task = ctx->gpr[3];
    const u32 prompt = g_u32(ctx, task + CMC_PROMPT);

    if (prompt == 0) {
        g_w32(ctx, task + CMC_STATE, CMC_STATE_NONE);
        ctx->gpr[3] = 0;
        return;
    }
    if ((s32)guest_call(ctx, FN_Object_Check3cIs1, prompt) == 1) {
        guest_call(ctx, FN_UIObject_MarkForDelete, g_u32(ctx, task + CMC_PROMPT));
        g_w32(ctx, task + CMC_PROMPT, 0);
        g_w32(ctx, task + CMC_STATE, CMC_STATE_FORMAT_YES);
        g_w32(ctx, task + CMC_MSG_WINDOW,
              guest_call(ctx, FN_TWindowMessage_NewScaledSize, K_MsgWindowPos, K_MsgWindowSize));
        g_w32(ctx, K_MenuFlags, g_u32(ctx, K_MenuFlags) | 1u);
        return;                                         /* r3 = the new window */
    }
    if ((s32)guest_call(ctx, FN_Object_Get44E, g_u32(ctx, task + CMC_PROMPT)) != 1)
        return;                                         /* r3 = prompt +0x44 */

    guest_call(ctx, FN_UIObject_MarkForDelete, g_u32(ctx, task + CMC_PROMPT));
    g_w32(ctx, task + CMC_PROMPT, 0);
    g_w32(ctx, task + CMC_STATE, CMC_STATE_FORMAT_NO);
    guest_call(ctx, FN_Window_CloseIfAliveChainA, task);
    guest_call(ctx, FN_Window_CloseIfAliveChainB, task);
    const u32 mem = guest_call(ctx, FN_Heap_Alloc, TASK_OBJECT_BYTES);
    if (mem != 0)
        guest_call(ctx, FN_TTask80438f98_Ctor, mem, g_u32(ctx, K_TaskParent), K_FormatDoneTaskFn);
}

/** PSO3_Window_CloseIfAliveChainB(task): if the menu window at +0x3C exists and it and all its parents are
 * alive, close it and clear +0x3C. r3 = 0 when nothing was closed, else Window_Close's result.
 * Original 0x801BEFA4, 20 instructions. */
void port_Window_CloseIfAliveChainB(CPUState* ctx)
{
    const u32 task = ctx->gpr[3];
    const u32 window = g_u32(ctx, task + CMC_MENU_WINDOW);

    if (window == 0) {
        ctx->gpr[3] = 0;
        return;
    }
    if (guest_call(ctx, FN_TObject_IsAliveChain, window) == 0)
        return;                                         /* r3 = 0 */
    guest_call(ctx, FN_Window_Close, g_u32(ctx, task + CMC_MENU_WINDOW));
    g_w32(ctx, task + CMC_MENU_WINDOW, 0);
}

/** PSO3_Window_BuildQuestList(task): replace the menu window at +0x3C with a new 2-column menu at
 * K_QuestMenuPos holding the single item "quest-list entry 0x0E" (item kind 6, value 1), scrolled to the
 * constant at r2-0x4E38. Original 0x801BEFF4, 26 instructions. */
void port_Window_BuildQuestList(CPUState* ctx)
{
    const u32 task = ctx->gpr[3];

    guest_call(ctx, FN_Window_CloseIfAliveChainB, task);
    g_w32(ctx, task + CMC_MENU_WINDOW, guest_call(ctx, FN_TWindowMenu_Create4, K_QuestMenuPos, MENU_COLUMNS));
    const u32 text = guest_call(ctx, FN_QuestList_GetEntry, QL_TEXT_MENU_ITEM);
    guest_call(ctx, FN_TWindow_AddItem, g_u32(ctx, task + CMC_MENU_WINDOW), text, MENU_ITEM_KIND_6, 1);
    const f64 scroll = (f64)g_f32(ctx, K_QuestMenuScroll);   /* lfs: both lanes */
    ctx->fpr[1] = scroll;
    ctx->ps1[1] = scroll;
    guest_call(ctx, FN_TWindow_SetScrollTop, g_u32(ctx, task + CMC_MENU_WINDOW));
}

/** PSO3_Global_Store2(value): store `value` in both words of the pair at 0x804A7D28 (+4 first, then +0).
 * r3 is unchanged. Original 0x801BF4A4, 5 instructions (leaf). */
void port_Global_Store2(CPUState* ctx)
{
    const u32 value = ctx->gpr[3];
    g_w32(ctx, K_Store2Pair + 4, value);
    g_w32(ctx, K_Store2Pair + 0, value);
}

/** PSO3_Window_ShowSceneMessage(task, msg, arg5, extra_a, extra_b): look up message record `msg` in the
 * 12-byte table at 0x80413754 (text collection, id; the third word replaces the id when the previous scene is
 * 0x0F), fetch that text, and pick an extra string from collection 0x14: extra_b's if extra_b >= 0, else
 * extra_a's if extra_a >= 0, else none (0) - both are fetched when both are >= 0. Then open the message window:
 * TWindowMessage_CreateWithEntries(task, text, arg5, extra, 0). Original 0x801BF7CC, 49 instructions. */
void port_Window_ShowSceneMessage(CPUState* ctx)
{
    const u32 task = ctx->gpr[3];
    const u32 record = K_SceneMsgTable + ctx->gpr[4] * 12u;
    const u32 arg5 = ctx->gpr[5];
    const s32 extra_a = (s32)ctx->gpr[6], extra_b = (s32)ctx->gpr[7];
    const u32 collection = g_u32(ctx, record + 0);
    u32 id = g_u32(ctx, record + 4);
    u32 extra = 0;

    if ((s32)guest_call(ctx, FN_Scene_GetPrevious) == (s32)SCENE_PREV_QUEST)
        id = g_u32(ctx, record + 8);
    const u32 text = guest_call(ctx, FN_Text_GetString, collection, id);
    if (extra_a >= 0)
        extra = guest_call(ctx, FN_Text_GetString, TEXT_COLLECTION_EXTRA, (u32)extra_a);
    if (extra_b >= 0)
        extra = guest_call(ctx, FN_Text_GetString, TEXT_COLLECTION_EXTRA, (u32)extra_b);
    guest_call(ctx, FN_TWindowMessage_CreateWithEntries, task, text, arg5, extra, 0);
}

/** PSO3_TCheckMemoryCard_ShowPromptForScene(task): close the menus and show the memory-card prompt:
 * quest-list texts 0x0A + 0x0E when the previous scene is 0x0F; otherwise 0x62 + 0x0E, or 0x6D + 0x0E when the
 * task's needs-format flag (+0x28 bit 0x20) is set (0x62 / 0x0E are fetched first either way).
 * QuestMenu_CloseAndMessage(task, text, -2, second, 0). Original 0x801BFD0C, 47 instructions. */
void port_TCheckMemoryCard_ShowPromptForScene(CPUState* ctx)
{
    const u32 task = ctx->gpr[3];
    u32 text, second;

    if ((s32)guest_call(ctx, FN_Scene_GetPrevious) == (s32)SCENE_PREV_QUEST) {
        text = guest_call(ctx, FN_QuestList_GetEntry, QL_TEXT_MISMATCH);
        second = guest_call(ctx, FN_QuestList_GetEntry, QL_TEXT_MENU_ITEM);
    } else {
        text = guest_call(ctx, FN_QuestList_GetEntry, QL_TEXT_PROMPT);
        second = guest_call(ctx, FN_QuestList_GetEntry, QL_TEXT_MENU_ITEM);
        if (g_u32(ctx, task + CMC_FLAGS) & CMC_FLAG_NEEDS_FORMAT) {
            text = guest_call(ctx, FN_QuestList_GetEntry, QL_TEXT_CRC_BAD);
            second = guest_call(ctx, FN_QuestList_GetEntry, QL_TEXT_MENU_ITEM);
        }
    }
    guest_call(ctx, FN_QuestMenu_CloseAndMessage, task, text, (u32)-2, second, 0);
}
