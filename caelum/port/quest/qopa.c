/* qopa.c - readable ports of 73 PSO Ep.III quest-VM opcode handlers (PSO3_QOp_*).
 * See port.h for the rules of a port. Every guest address constant here is file-local (K_..., R13_...).
 *
 * The quest script VM (see pso_ep3_quest.md): the dispatcher decodes an opcode's operands into the
 * argument slots at 0x804A6438 (word i = operand i) and calls the handler. Handlers of the
 * "register" kind get operand register INDICES in r3, r4, r5 (entry registers); the others read their
 * operands from the argument slots. The script registers are an array of 32-bit words whose guest
 * address is stored at r13-0x5508; register indices are masked to 8 bits (index*4 & 0x3FC). Results
 * go into registers; -1 is the usual "not available" result. No handler here returns a value in r3
 * that the dispatcher uses (a few leave a callee's result there). */
#include "port.h"

/* ---- r13-relative globals (r13 = 0x80581F20), by their negative offset ---- */
#define R13_ADDR(off) (0x80581F20u - (off))
enum {
    R13_REGS          = 0x5508, /* pointer to the script register array */
    R13_WINDOW        = 0x5504, /* the quest message window object (or 0) */
    R13_UI_MODE       = 0x54E8, /* word: 4 after a chat box opens, 0xC after an item chooser opens */
    R13_CHOSEN_REG    = 0x54F8, /* byte: register index that receives the chosen item id */
    R13_ITEM_WND_ON   = 0x54C0, /* nonzero while the item-select window exists */
    R13_ITEM_WND      = 0x54C4, /* the item-select window object */
    R13_LOCAL_SLOT    = 0x5BB8, /* word: this machine's player slot */
    R13_OWNER_OBJ     = 0x506C, /* parent object handed to the capture / overlay constructors */
    R13_CONTROL_A     = 0x5064, /* object with a 16-bit flags word at +4 (bit 3 = frozen) */
    R13_CONTROL_B     = 0x5058, /* the same kind of object (the enemies' freeze control) */
    R13_VA_NEXT       = 0x54F0, /* the "current script address" the va_* opcodes save and restore */
    R13_VA_FLAG       = 0x54DC, /* word cleared by va_start / va_call */
    R13_SCRIPT_BASES  = 0x550C, /* array of 16-bit-indexed script entry addresses */
    R13_FLAGBUF_TIME  = 0x54BC, /* the flag-buffer word loaded by F8BA */
    R13_GBA_PROG_PTR  = 0x4B98, /* GBA download program: source pointer */
    R13_GBA_PROG_LEN  = 0x4B90, /* GBA download program: length */
    R13_GBA_STATE_B68 = 0x4B68,
    R13_GBA_STATE_B70 = 0x4B70,
    R13_DL_GRAPH      = 0x4B94, /* the download-progress graph object */
    R13_TASK_PARENT   = 0x5074, /* parent object of the qexit task */
    R13_GLOBAL_54A8   = 0x54A8,
    R13_LOBBY_OBJ     = 0x5408,
    R13_GLOBAL_5B00   = 0x5B00,
};

static const u32 K_ArgSlots   = G_ARG_SLOTS; /* operand i of the running opcode = word at K_ArgSlots + 4*i */
static const u32 K_AngleScale = G_ANGLE_SCALE; /* double multiplier atan2_int applies to the radian result */
static const u32 K_FloorTable = G_FLOOR_TABLE; /* 18 words used by initial_floor */
static const u32 K_GbaStatusTable = G_GBA_STATUS_TABLE; /* 5 words used by GbaStatus */
static const u32 K_RingBufferDest = G_AREA_REF; /* the ring buffer initial_floor re-initialises */
static const u32 K_FreezeAll  = G_GAME_SPECIALCAM_OBJ;     /* the "everything" freeze control (unfreeze/toggle) */
static const u32 K_HackProbe  = 0x8C007220u;     /* 0xC0 words check_for_hacking tests for nonzero */
static const u32 K_QExitTask  = PSO3_Scene_Transition0C;     /* task callback handed to the qexit task constructor */

/* callees */
static const u32 K_RingBuffer_Init            = PSO3_RingBuffer_Init;
static const u32 K_TItem_FindById             = PSO3_TItem_FindById;
static const u32 K_TObjPlayer_GetItemStackLimit = PSO3_TObjPlayer_GetItemStackLimit;
static const u32 K_TRecordHolder_Create       = PSO3_TRecordHolder_Create;
static const u32 K_TRecordHolder_ResetRecord  = PSO3_TRecordHolder_ResetRecord_Thunk;
static const u32 K_memmove                    = SDK_memmove;
static const u32 K_TObjPlayer_GetBySlot       = PSO3_TObjPlayer_GetBySlot_800D7910;
static const u32 K_WordFilter_FindFirstMatch  = PSO3_WordFilter_FindFirstMatch;
static const u32 K_TOChatSensorCapture_Create = PSO3_TOChatSensorCapture_Create;
static const u32 K_Array_AppendGlobal         = PSO3_Array_AppendGlobal;
static const u32 K_QOp_stack_popm             = PSO3_QOp_45_stack_popm;
static const u32 K_QOp_stack_pushm            = PSO3_QOp_44_stack_pushm;
static const u32 K_Window_Close               = PSO3_Window_Close;
static const u32 K_TWindowMessageScroll_Create = PSO3_TWindowMessageScroll_Create;
static const u32 K_TWindowMessageQuest_New    = PSO3_TWindowMessageQuest_New;
static const u32 K_Object_Set94               = PSO3_Object_Set94;
static const u32 K_TWindow_AddLineToEntry     = PSO3_TWindow_AddLineToEntry;
static const u32 K_Object_SetFloat98          = PSO3_Object_SetFloat98;
static const u32 K_Object_TrySetGlobal        = PSO3_Object_TrySetGlobal;
static const u32 K_Object_SetStateBit2        = PSO3_Object_SetStateBit2;
static const u32 K_Window_ApplyPreset         = PSO3_Window_ApplyPreset8045af18_Thunk;
static const u32 K_ShortCut_CallIfActive      = PSO3_ShortCut_Call1547d4IfActive;
static const u32 K_TGroupEditor_SetOptionFlag2 = PSO3_TGroupEditor_SetOptionFlag2;
static const u32 K_Heap_Alloc                 = PSO3_Heap_Alloc_80134514;
static const u32 K_Object_CreateWithChatBlock = PSO3_Object_CreateWithChatBlock;
static const u32 K_TWindow_GetEntryThunk2     = PSO3_TWindow_GetEntryAndWEntry1C_Thunk2;
static const u32 K_GetCurrentGameData         = PSO3_GetCurrentGameData;
static const u32 K_ClearCardEventData         = PSO3_ClearCardEventData;
static const u32 K_ItemCode_MatchesByClass    = PSO3_ItemCode_MatchesByClass_Thunk;
static const u32 K_Vec3_DistXZSq              = PSO3_Vec3_DistXZSq_b;
static const u32 K_TObjPlayer_Get3E0          = PSO3_TObjPlayer_Get3E0;
static const u32 K_Obj_GetIdForScene          = PSO3_Obj_GetIdForScene;
static const u32 K_TObj_GetMaxHP              = PSO3_TObj_GetMaxHP;
static const u32 K_TObjEnemyBase_GetS16_32C   = PSO3_TObjEnemyBase_GetS16_32C;
static const u32 K_Object_GetSignedHalf2ba    = PSO3_Object_GetSignedHalf2ba;
static const u32 K_TObj_GetS16_32E            = PSO3_TObj_GetS16_32E;
static const u32 K_Object_GetSigned88c        = PSO3_Object_GetSigned88c;
static const u32 K_Global_SetB7fPair          = PSO3_Global_SetB7fPair;
static const u32 K_TObjPlayer_GetMeseta       = PSO3_TObjPlayer_GetMeseta;
static const u32 K_Lobby_CountValidPlayerSlots = PSO3_Lobby_CountValidPlayerSlots;
static const u32 K_Object_CtorThunk2          = PSO3_Object_CtorThunk2;
static const u32 K_TDLGraph_ReportProgress    = PSO3_TDLGraph_ReportProgress_Thunk;
static const u32 K_Object_MarkForDelete6      = PSO3_Object_MarkForDelete_Thunk6;
static const u32 K_TDLGraph_CreateWithFlags   = PSO3_TDLGraph_CreateWithFlags;
static const u32 K_TObjPlayer_SyncStatus550   = PSO3_TObjPlayer_SyncStatus550;
static const u32 K_TObjPlayer_ClearStatus550  = PSO3_TObjPlayer_ClearStatus550;
static const u32 K_TObjPlayer_GetIfState1ViaThunk2 = PSO3_TObjPlayer_GetIfState1ViaThunk2;
static const u32 K_TObjPlayer_GetIfState1AndTest = PSO3_TObjPlayer_GetIfState1AndTest;
static const u32 K_TObjPlayer_ClearFlagIfState1A = PSO3_TObjPlayer_ClearFlagIfState1A;
static const u32 K_TObjPlayer_ClearFlagIfState1B = PSO3_TObjPlayer_ClearFlagIfState1B;
static const u32 K_TObjPlayer_SetFlagIfState1A = PSO3_TObjPlayer_SetFlagIfState1A;
static const u32 K_TObjPlayer_SetFlagIfState1B = PSO3_TObjPlayer_SetFlagIfState1B;
static const u32 K_TObjPlayer_GetIfState1ViaThunk = PSO3_TObjPlayer_GetIfState1ViaThunk;
static const u32 K_TObjControl_ClearFlag8     = PSO3_TObjControl_ClearFlag8;
static const u32 K_Flags4_Toggle8             = PSO3_Flags4_Toggle8;
static const u32 K_TObjControl_ClearFlag8_Thunk = PSO3_TObjControl_ClearFlag8_Thunk;
static const u32 K_Flags4_Toggle8_Thunk2      = PSO3_Flags4_Toggle8_Thunk2;
static const u32 K_TObjPlayer_GetGameData444  = PSO3_TObjPlayer_GetGameData444;
static const u32 K_atan2f                     = PSO3_atan2f_8001594C;
static const u32 K_Nj_Cos                     = PSO3_Nj_Cos_8038479C;
static const u32 K_Nj_Sin                     = PSO3_Nj_Sin_80384780;
static const u32 K_Global_GetOffseted         = PSO3_Global_GetOffseted;
static const u32 K_Table12x30_SetById         = PSO3_Table12x30_SetById;
static const u32 K_ByteSwap4U32               = PSO3_ByteSwap4U32;
static const u32 K_Math_BezierSample          = PSO3_Math_BezierSample;
static const u32 K_Path_EvalPosition          = PSO3_Path_EvalPosition;
static const u32 K_Vec3_Copy_ThunkI           = PSO3_Vec3_Copy_ThunkI;
static const u32 K_Vec3_Copy_ThunkG           = PSO3_Vec3_Copy_ThunkG;
static const u32 K_FieldObj_MatchField0AndId  = PSO3_FieldObj_MatchField0AndId;
static const u32 K_TObjFieldBase_CopyPosTo    = PSO3_TObjFieldBase_CopyPosTo;
static const u32 K_Window_CloseIfAliveChain   = PSO3_Window_CloseIfAliveChain;
static const u32 K_Global_Set5cccBit4         = PSO3_Global_Set5cccBit4;
static const u32 K_Global_SetFieldAndBit2     = PSO3_Global_SetFieldAndBit2;
static const u32 K_TObjPlayer_ClearU32ForSlot = PSO3_TObjPlayer_ClearU32ForSlot;
static const u32 K_TItemMag_SetU32ForPlayer   = PSO3_TItemMag_SetU32ForPlayer;
static const u32 K_TObjPlayer_ConsumeLookRequestForSlot = PSO3_TObjPlayer_ConsumeLookRequestForSlot;
static const u32 K_TObjPlayer_RequestLookAtForSlot = PSO3_TObjPlayer_RequestLookAtForSlot;
static const u32 K_GetGlobal54A8              = PSO3_GetGlobal54A8_8001FAA0;
static const u32 K_TTask_Ctor                 = PSO3_TTask80438f98_Ctor;
static const u32 K_Gba_Update                 = PSO3_Gba_Update;
static const u32 K_Global_Get4b8c             = PSO3_Global_Get4b8c;
static const u32 K_Gba_LoadProgramFromAram    = PSO3_Gba_LoadProgramFromAram;
static const u32 K_Gba_SetProgram             = PSO3_Gba_SetProgram;
static const u32 K_Global_Get4b68             = PSO3_Global_Get4b68;
static const u32 K_Global_Get4b70             = PSO3_Global_Get4b70;
static const u32 K_Area_SetCurrent            = PSO3_Area_SetCurrent;
static const u32 K_QOp_F8A4_WriteFlagBuf      = PSO3_QOp_F8A4_write_flag_buf_to_event_flags;
static const u32 K_Lobby_GetObject            = PSO3_Lobby_GetObject;
static const u32 K_Stub_Return0_T             = PSO3_Stub_Return0_T;
static const u32 K_Stub_Return0_U             = PSO3_Stub_Return0_U;
static const u32 K_Global_Get5b00             = PSO3_Global_Get5b00;
static const u32 K_Field_Load                 = PSO3_Field_Load;

/* ---- small helpers shared by the handlers ---- */

/* guest address of script register `idx` (the index is masked to 8 bits, as the original's rlwinm does) */
static u32 qa_reg_addr(CPUState* ctx, u32 idx) { return g_u32(ctx, R13_ADDR(R13_REGS)) + ((idx << 2) & 0x3FCu); }
static u32 qa_reg(CPUState* ctx, u32 idx) { return g_u32(ctx, qa_reg_addr(ctx, idx)); }
static void qa_set_reg(CPUState* ctx, u32 idx, u32 v) { g_w32(ctx, qa_reg_addr(ctx, idx), v); }
/* operand i of the running opcode */
static u32 qa_arg(CPUState* ctx, u32 i) { return g_u32(ctx, K_ArgSlots + 4u * i); }
static u32 qa_r13(CPUState* ctx, u32 off) { return g_u32(ctx, R13_ADDR(off)); }

static f64 qa_f64(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4);
    return x.d;
}
static u32 qa_f32_bits(f32 f) { union { u32 u; f32 f; } x; x.f = f; return x.u; }
static void qa_w_f32(CPUState* ctx, u32 a, f32 f) { g_w32(ctx, a, qa_f32_bits(f)); }
static f32 qa_r2f(CPUState* ctx, u32 off) { return g_f32(ctx, GUEST_R2 - off); }
/* the 0x43300000 / (v ^ 0x80000000) double the int -> float idiom leaves in the frame at `at` */
static void qa_magic(CPUState* ctx, u32 at, u32 v) { g_w32(ctx, at, 0x43300000u); g_w32(ctx, at + 4, v ^ 0x80000000u); }
/* fctiwz: truncate to int, the result double word left at `at` (stfd); returns the low word */
static u32 qa_fctiwz_at(CPUState* ctx, f64 x, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(ctx, x, true, &r)) port_branch("qopa: float conversion refused");
    g_w32(ctx, at, (u32)(r >> 32));
    g_w32(ctx, at + 4, (u32)r);
    return (u32)r;
}
static void qa_set_float_arg(CPUState* ctx, u32 n, f32 v) { ctx->fpr[n] = (f64)v; ctx->ps1[n] = (f64)v; }

/* the finish shared by the item chooser and the chat box: marks the UI state bit, applies the window
 * preset of the local slot, then the shortcut and option flag refresh */
static void qa_refresh_ui(CPUState* ctx) {
    guest_call(ctx, K_Object_SetStateBit2);
    guest_call(ctx, K_Window_ApplyPreset, qa_r13(ctx, R13_LOCAL_SLOT));
    guest_call(ctx, K_ShortCut_CallIfActive);
    guest_call(ctx, K_TGroupEditor_SetOptionFlag2);
}

/* Stack slots of the window-rectangle frame (offsets from sp) and the float constants it uses. */
enum {
    STK_RECT_BR_X   = 0x08, /* f32: rectangle right/size X */
    STK_RECT_BR_Y   = 0x0C, /* f32: rectangle bottom/size Y */
    STK_RECT_POS_X  = 0x10, /* f32: top-left X */
    STK_RECT_POS_Y  = 0x14, /* f32: top-left Y */
    STK_CONV_X      = 0x18, /* int -> float conversion double for x */
    STK_CONV_Y      = 0x20, /* ... for y */
    STK_CONV_W      = 0x28, /* ... for w*18 */
    STK_CONV_H      = 0x30, /* ... for h*20 */
    WINDOW_CELL_W   = 0x12, /* a window column is 18 units wide */
    WINDOW_CELL_H   = 0x14, /* a window row is 20 units high */
    CP_WINDOW_W_PAD = 0x6784, /* r2 - x: f32 8.0, padding added to the width */
    CP_WINDOW_H_ADD = 0x6780, /* r2 - x: f32 20.0, added to the height */
    CP_WINDOW_H_SUB = 0x677C, /* r2 - x: f32 2.0, subtracted from the height */
    CP_ZERO_F32     = 0x6778, /* r2 - x: f32 0.0 (the point's Y) */
    GAMEDATA_ANY_SLOT = 0xFFFF /* GetCurrentGameData argument: the current player's data */
};

/* the 2D rectangle a message window is created at, in the frame at sp:
 *   sp+0x10 = (f32)x, sp+0x14 = (f32)y, sp+8 = c(-0x6784) + (f32)(w*18), sp+0xC = c(-0x6780) + (f32)(h*20) - c(-0x677C)
 * (c(...) = float constants at r2 - offset). Also leaves the conversion words the original leaves. */
static void qa_build_window_rect(CPUState* ctx, u32 sp, s32 x, s32 y, s32 w, s32 h) {
    /* pixel size = cell count * cell size; the int->float conversion words are left in the frame */
    const s32 h20 = (s32)((u32)h * WINDOW_CELL_H), w18 = (s32)((u32)w * WINDOW_CELL_W);
    qa_magic(ctx, sp + STK_CONV_H, (u32)h20);
    qa_magic(ctx, sp + STK_CONV_W, (u32)w18);
    qa_magic(ctx, sp + STK_CONV_X, (u32)x);
    qa_magic(ctx, sp + STK_CONV_Y, (u32)y);
    const f32 c6784 = qa_r2f(ctx, CP_WINDOW_W_PAD), c6780 = qa_r2f(ctx, CP_WINDOW_H_ADD), c677c = qa_r2f(ctx, CP_WINDOW_H_SUB);
    /* top-left position, then the size fields */
    qa_w_f32(ctx, sp + STK_RECT_POS_X, (f32)x);
    qa_w_f32(ctx, sp + STK_RECT_POS_Y, (f32)y);
    qa_w_f32(ctx, sp + STK_RECT_BR_X, c6784 + (f32)w18);
    qa_w_f32(ctx, sp + STK_RECT_BR_Y, (c6780 + (f32)h20) - c677c);
}

/* ====================================================================================== */

/* PSO3_QOp_F945_initial_floor (0x800FF63C, 29 instructions, 0x50 frame).
 * Copies an 18-word table to the frame and, when operand 0 <= 0x11 (unsigned), re-initialises the ring
 * buffer at 0x804A9F20 with RingBuffer_Init(buf, table[operand0], 0). Operand 0 is read from the args. */
void port_QOp_F945_initial_floor(CPUState* ctx) {
    enum { FRAME = 0x50, TABLE_AT = 8, ENTRIES = 18, MAX_INDEX = 0x11 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    for (u32 i = 0; i < ENTRIES; i++) g_w32(ctx, sp + TABLE_AT + 4 * i, g_u32(ctx, K_FloorTable + 4 * i));
    const u32 which = qa_arg(ctx, 0);
    if (which <= MAX_INDEX)
        guest_call(ctx, K_RingBuffer_Init, K_RingBufferDest, g_u32(ctx, sp + TABLE_AT + 4 * which), 0);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F944_get_item_stackability (0x800FF6B0, 34 instructions).
 * Operands: 0 = item id, 1 = result register. Result: -1 when no such item, else 1 if the item's kind
 * can stack (GetItemStackLimit != 0), else 0. */
void port_QOp_F944_get_item_stackability(CPUState* ctx) {
    const u32 item_id = qa_arg(ctx, 0);
    const u32 out = qa_arg(ctx, 1) & 0xFFu;
    const u32 item = guest_call(ctx, K_TItem_FindById, item_id);
    if (item == 0) {
        qa_set_reg(ctx, out, 0xFFFFFFFFu);
    } else if (guest_call(ctx, K_TObjPlayer_GetItemStackLimit, item) != 0) {
        qa_set_reg(ctx, out, 1);
    } else {
        qa_set_reg(ctx, out, 0);
    }
}

/* PSO3_QOp_F943_create_symbol_chat_capture_buffer (0x800FF738, 9 instructions).
 * Creates the symbol-chat record holder (TRecordHolder_Create) under the owner object r13-0x506C. */
void port_QOp_F943_create_symbol_chat_capture_buffer(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TRecordHolder_Create, qa_r13(ctx, R13_OWNER_OBJ));
}

/* PSO3_QOp_F942_get_recent_symbol_chat (0x800FF75C, 23 instructions, 0x50 frame).
 * Operands: 0 = record index (16 bit), 1 = first result register. Resets/fetches that record into a
 * 60-byte frame buffer and memmoves it into 15 consecutive registers starting at the result register. */
void port_QOp_F942_get_recent_symbol_chat(CPUState* ctx) {
    enum { FRAME = 0x50, BUF = 8, RECORD_BYTES = 0x3C };
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 record = qa_arg(ctx, 0) & 0xFFFFu;
    const u32 out = qa_arg(ctx, 1) & 0xFFu;
    guest_call(ctx, K_TRecordHolder_ResetRecord, record, sp + BUF);
    guest_call(ctx, K_memmove, qa_reg_addr(ctx, out), sp + BUF, RECORD_BYTES);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F941_get_guildcard_num (0x800FF7B8, 26 instructions).
 * Operands: 0 = player slot (16 bit), 1 = result register. Result = the player's guild card number
 * (word at player+0xDB0), or -1 when the slot has no player. */
void port_QOp_F941_get_guildcard_num(CPUState* ctx) {
    enum { PLAYER_GUILDCARD = 0xDB0 };
    const u32 slot = qa_arg(ctx, 0) & 0xFFFFu;
    const u32 out = qa_arg(ctx, 1) & 0xFFu;
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
    qa_set_reg(ctx, out, player != 0 ? g_u32(ctx, player + PLAYER_GUILDCARD) : 0xFFFFFFFFu);
}

/* PSO3_QOp_F940_check_for_keyword (0x800FF820, 28 instructions).
 * Operands: 0 = result register, 1 = word filter slot (16 bit), 2 = text pointer. Result = 1 when
 * WordFilter_FindFirstMatch(slot, text) is nonzero, else 0. */
void port_QOp_F940_check_for_keyword(CPUState* ctx) {
    const u32 out = qa_arg(ctx, 0) & 0xFFu;
    const u32 filter = qa_arg(ctx, 1) & 0xFFFFu;
    const u32 text = qa_arg(ctx, 2);
    const u32 hit = guest_call(ctx, K_WordFilter_FindFirstMatch, filter, text);
    qa_set_reg(ctx, out, hit != 0 ? 1u : 0u);
}

/* PSO3_QOp_F93F_enable_keyword_detect (0x800FF890, 9 instructions).
 * Creates the chat-keyword capture object (TOChatSensorCapture_Create) under r13-0x506C. */
void port_QOp_F93F_enable_keyword_detect(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TOChatSensorCapture_Create, qa_r13(ctx, R13_OWNER_OBJ));
}

/* PSO3_QOp_07_va_call (0x800FFA1C, 40 instructions).
 * Entry r3 = script entry index (16 bit). Clears the va flag, copies the seven operand slots into
 * registers 1..7, appends the current script address (r13-0x54F0) to the global call array, then
 * switches the current script address to entry `r3` of the script-base table at r13-0x550C. */
void port_QOp_07_va_call(CPUState* ctx) {
    enum { PASSED = 7 };
    const u32 entry = ctx->gpr[3];
    g_w32(ctx, R13_ADDR(R13_VA_FLAG), 0);
    for (u32 i = 0; i < PASSED; i++) g_w32(ctx, g_u32(ctx, R13_ADDR(R13_REGS)) + 4u * (i + 1), qa_arg(ctx, i));
    guest_call(ctx, K_Array_AppendGlobal, qa_r13(ctx, R13_VA_NEXT));
    const u32 base = qa_r13(ctx, R13_SCRIPT_BASES);
    g_w32(ctx, R13_ADDR(R13_VA_NEXT), g_u32(ctx, base + ((entry << 2) & 0x3FFFCu)));
}

/* PSO3_QOp_06_va_end (0x800FFABC, 10 instructions): pops 7 values from the quest stack into
 * registers 1..7 (QOp_45_stack_popm(1, 7)). */
void port_QOp_06_va_end(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_QOp_stack_popm, 1, 7);
}

/* PSO3_QOp_05_va_start (0x800FFAE4, 12 instructions): clears the va flag (r13-0x54DC) and pushes
 * registers 1..7 on the quest stack (QOp_44_stack_pushm(1, 7)). */
void port_QOp_05_va_start(CPUState* ctx) {
    g_w32(ctx, R13_ADDR(R13_VA_FLAG), 0);
    ctx->gpr[3] = guest_call(ctx, K_QOp_stack_pushm, 1, 7);
}

/* PSO3_QOp_F934_scroll_text (0x800FFB14, 79 instructions, 0x70 frame).
 * Operands: 0 x, 1 y, 2 w, 3 h (window rect, see qa_build_window_rect), 4 value for window+0x94,
 * 5 float stored at window+0x98, 6 register index whose address is the creation parameter, 7 text id
 * (entry line). Closes the current quest window (r13-0x5504) if any, creates a scrolling message
 * window, adds the line and stores the new window in r13-0x5504. HOST EFFECT: creates/destroys UI. */
void port_QOp_F934_scroll_text(CPUState* ctx) {
    enum { FRAME = 0x70, RECT = 8, RECT_POS = 0x10, ENTRY_KIND_SCROLL = 0x13 };
    const s32 x = (s32)qa_arg(ctx, 0), y = (s32)qa_arg(ctx, 1), w = (s32)qa_arg(ctx, 2), h = (s32)qa_arg(ctx, 3);
    const u32 mode94 = qa_arg(ctx, 4);
    const f32 f98 = g_f32(ctx, K_ArgSlots + 0x14);
    const u32 reg_idx = qa_arg(ctx, 6), line = qa_arg(ctx, 7);
    const u32 sp = port_frame_enter(ctx, FRAME);

    const u32 old = qa_r13(ctx, R13_WINDOW);
    if (old != 0) guest_call(ctx, K_Window_Close, old);
    qa_build_window_rect(ctx, sp, x, y, w, h);
    const u32 param = g_u32(ctx, R13_ADDR(R13_REGS)) + (reg_idx << 2);
    const u32 wnd = guest_call(ctx, K_TWindowMessageScroll_Create, sp + RECT_POS, sp + RECT, param);
    guest_call(ctx, K_Object_Set94, wnd, mode94);
    guest_call(ctx, K_TWindow_AddLineToEntry, wnd, line, ENTRY_KIND_SCROLL);
    qa_set_float_arg(ctx, 1, f98);
    guest_call(ctx, K_Object_SetFloat98, wnd);
    g_w32(ctx, R13_ADDR(R13_WINDOW), wnd);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F932_delayed_switch_episode (0x800FFC50, 21 instructions).
 * Entry r3 = register index. If that register holds 0 or 1, calls Object_TrySetGlobal(value) (sets
 * the pending-episode global r13-0x79A8 when it is still -1); other values do nothing. */
void port_QOp_F932_delayed_switch_episode(CPUState* ctx) {
    const s32 episode = (s32)qa_reg(ctx, ctx->gpr[3]);
    if (episode == 1) guest_call(ctx, K_Object_TrySetGlobal, 1);
    else if (episode == 0) guest_call(ctx, K_Object_TrySetGlobal, 0);
}

/* PSO3_QOp_F930_chat_box (0x800FFD7C, 72 instructions, 0x50 frame).
 * Operands: 0 x, 1 y, 2 w, 3 h, 4 value for window+0x94, 5 text id. Closes the current quest window,
 * creates a quest message window, adds the text line (kind 3), sets the UI mode word r13-0x54E8 = 4 and
 * refreshes the UI state. HOST EFFECT: creates/destroys UI. */
void port_QOp_F930_chat_box(CPUState* ctx) {
    enum { FRAME = 0x50, RECT = 8, RECT_POS = 0x10, ENTRY_KIND_QUEST = 3, UI_MODE_CHAT = 4 };
    const s32 x = (s32)qa_arg(ctx, 0), y = (s32)qa_arg(ctx, 1), w = (s32)qa_arg(ctx, 2), h = (s32)qa_arg(ctx, 3);
    const u32 mode94 = qa_arg(ctx, 4), line = qa_arg(ctx, 5);
    const u32 sp = port_frame_enter(ctx, FRAME);

    const u32 old = qa_r13(ctx, R13_WINDOW);
    if (old != 0) guest_call(ctx, K_Window_Close, old);
    qa_build_window_rect(ctx, sp, x, y, w, h);
    const u32 wnd = guest_call(ctx, K_TWindowMessageQuest_New, sp + RECT_POS, sp + RECT);
    g_w32(ctx, R13_ADDR(R13_WINDOW), wnd);
    guest_call(ctx, K_Object_Set94, wnd, mode94);
    guest_call(ctx, K_TWindow_AddLineToEntry, qa_r13(ctx, R13_WINDOW), line, ENTRY_KIND_QUEST);
    g_w32(ctx, R13_ADDR(R13_UI_MODE), UI_MODE_CHAT);
    qa_refresh_ui(ctx);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F92D_add_color_overlay (0x800FFE9C, 27 instructions).
 * Operands: 0..2 = colour bytes, 3 = byte, 4 = word. Allocates 0x30 bytes and, if that succeeded,
 * builds the colour-overlay object: CreateWithChatBlock(obj, r13-0x506C, 0, op4, op3&FF, op0&FF,
 * op1&FF, op2&FF). HOST EFFECT: creates an on-screen overlay object. */
void port_QOp_F92D_add_color_overlay(CPUState* ctx) {
    enum { OBJ_BYTES = 0x30 };
    const u32 a0 = qa_arg(ctx, 0), a1 = qa_arg(ctx, 1), a2 = qa_arg(ctx, 2), a3 = qa_arg(ctx, 3), a4 = qa_arg(ctx, 4);
    const u32 obj = guest_call(ctx, K_Heap_Alloc, OBJ_BYTES);
    if (obj != 0)
        guest_call(ctx, K_Object_CreateWithChatBlock, obj, qa_r13(ctx, R13_OWNER_OBJ), 0, a4,
                   a3 & 0xFFu, a0 & 0xFFu, a1 & 0xFFu, a2 & 0xFFu);
}

/* PSO3_QOp_F92C_get_chosen_item_id (0x800FFF08, 19 instructions).
 * Entry r3 = register index that will receive the chosen item id. Pre-sets it to -1, remembers the
 * register index in the byte r13-0x54F8, sets the UI mode word r13-0x54E8 = 0xC (item chooser) and
 * refreshes the UI state. */
void port_QOp_F92C_get_chosen_item_id(CPUState* ctx) {
    enum { UI_MODE_ITEM_CHOOSER = 0xC };
    const u32 idx = ctx->gpr[3];
    qa_set_reg(ctx, idx, 0xFFFFFFFFu);
    g_w8(ctx, R13_ADDR(R13_CHOSEN_REG), idx);
    g_w32(ctx, R13_ADDR(R13_UI_MODE), UI_MODE_ITEM_CHOOSER);
    qa_refresh_ui(ctx);
}

/* PSO3_QOp_F92B_prevent_item_select (0x800FFF54, 15 instructions).
 * Entry r3 = register index. While the item-select window exists (r13-0x54C0 != 0), tells it
 * (TWindow_GetEntryAndWEntry1C_Thunk2) about the item whose id is in that register. */
void port_QOp_F92B_prevent_item_select(CPUState* ctx) {
    const u32 idx = ctx->gpr[3];
    if (qa_r13(ctx, R13_ITEM_WND_ON) != 0)
        ctx->gpr[3] = guest_call(ctx, K_TWindow_GetEntryThunk2, qa_r13(ctx, R13_ITEM_WND), qa_reg(ctx, idx));
}

/* PSO3_QOp_F928_get_players_present (0x801000A4, 28 instructions).
 * Entry r3 = first result register. For slots 0..3 stores 1 (a player object exists) or 0 into
 * consecutive registers. */
void port_QOp_F928_get_players_present(CPUState* ctx) {
    u32 idx = ctx->gpr[3];
    for (u32 slot = 0; slot < 4; slot++, idx++) {
        const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
        qa_set_reg(ctx, idx, player != 0 ? 1u : 0u);
    }
}

/* PSO3_QOp_F927_find_bank_item (0x80100114, 49 instructions, 0x30 frame).
 * Entry r3 = first of four registers holding an item code (bytes 0, 1, 2 and 4 of an 8-byte item
 * record), r4 = result register. Result: -1 when there is no game data; else 1 when
 * ItemCode_MatchesByClass(gamedata, record) is nonzero, else 0. */
void port_QOp_F927_find_bank_item(CPUState* ctx) {
    enum { FRAME = 0x30, REC = 8, REC_B0 = 0, REC_B1 = 1, REC_B2 = 2, REC_B4 = 4 };
    const u32 first = ctx->gpr[3], out = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    qa_set_reg(ctx, out, 0xFFFFFFFFu);
    const u32 data = guest_call(ctx, K_GetCurrentGameData, GAMEDATA_ANY_SLOT);
    if (data != 0) {
        guest_call(ctx, K_ClearCardEventData, sp + REC);
        g_w8(ctx, sp + REC + REC_B0, qa_reg(ctx, first));
        g_w8(ctx, sp + REC + REC_B1, qa_reg(ctx, first + 1));
        g_w8(ctx, sp + REC + REC_B2, qa_reg(ctx, first + 2));
        g_w8(ctx, sp + REC + REC_B4, qa_reg(ctx, first + 3));
        const u32 hit = guest_call(ctx, K_ItemCode_MatchesByClass, data, sp + REC);
        qa_set_reg(ctx, out, hit != 0 ? 1u : 0u);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F926_write_counter (0x801001D8, 24 instructions).
 * Operands: 0 = counter index, 1 = value. Writes game-data counter[index] (word at gamedata+0x12B4+4*i)
 * when game data exists and 0 <= index < 0x30 (signed). */
void port_QOp_F926_write_counter(CPUState* ctx) {
    enum { COUNTERS = 0x12B4, COUNT = 0x30 };
    const s32 index = (s32)qa_arg(ctx, 0);
    const u32 value = qa_arg(ctx, 1);
    const u32 data = guest_call(ctx, K_GetCurrentGameData, GAMEDATA_ANY_SLOT);
    if (data != 0 && index >= 0 && index < COUNT) g_w32(ctx, data + COUNTERS + 4u * (u32)index, value);
}

/* PSO3_QOp_F925_read_counter (0x80100238, 34 instructions).
 * Operands: 0 = counter index, 1 = result register. Without game data the result is -1; with game
 * data it is counter[index] for 0 <= index < 0x30 (otherwise the register is left untouched). */
void port_QOp_F925_read_counter(CPUState* ctx) {
    enum { COUNTERS = 0x12B4, COUNT = 0x30 };
    const s32 index = (s32)qa_arg(ctx, 0);
    const u32 out = qa_arg(ctx, 1) & 0xFFu;
    const u32 data = guest_call(ctx, K_GetCurrentGameData, GAMEDATA_ANY_SLOT);
    if (data == 0) qa_set_reg(ctx, out, 0xFFFFFFFFu);
    else if (index >= 0 && index < COUNT) qa_set_reg(ctx, out, g_u32(ctx, data + COUNTERS + 4u * (u32)index));
}

/* PSO3_QOp_F924_get_coord_player_detect (0x801002C0, 67 instructions, 0x60 frame).
 * Entry r3 = first of three registers (x, z, radius; ints), r4 = first of four result registers.
 * Builds the point (x, const, z) in the frame and, for player slots 0..3, stores 1 into result[slot]
 * when that player exists and its XZ distance squared to the point is < radius^2, else 0. */
void port_QOp_F924_get_coord_player_detect(CPUState* ctx) {
    enum { FRAME = 0x60, POINT = 8, PLAYER_POS = 0x38 };
    const u32 first = ctx->gpr[3];
    u32 out = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const s32 x = (s32)qa_reg(ctx, first), z = (s32)qa_reg(ctx, first + 1), radius = (s32)qa_reg(ctx, first + 2);
    /* int -> float conversion words for x, z, radius stay in the frame */
    qa_magic(ctx, sp + STK_CONV_X, (u32)x);
    qa_w_f32(ctx, sp + POINT + 4, qa_r2f(ctx, CP_ZERO_F32));
    qa_w_f32(ctx, sp + POINT, (f32)x);
    qa_magic(ctx, sp + STK_CONV_Y, (u32)z);
    qa_w_f32(ctx, sp + POINT + 8, (f32)z);
    qa_magic(ctx, sp + STK_CONV_W, (u32)radius);
    const f32 radius_f = (f32)radius;
    const f32 radius_sq = radius_f * radius_f;
    /* per player slot: 1 when the player is within the radius (XZ distance squared < radius^2) */
    for (u32 slot = 0; slot < 4; slot++, out++) {
        qa_set_reg(ctx, out, 0);
        const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
        if (player == 0) continue;
        guest_call(ctx, K_Vec3_DistXZSq, player + PLAYER_POS, sp + POINT);
        if ((f32)ctx->fpr[1] < radius_sq) qa_set_reg(ctx, out, 1);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F923_get_player_room (0x801003CC, 39 instructions).
 * Operands: 0 = player slot, 1 = first of two result registers. With a player: result[0] = the
 * player's word at +0x3E0, result[1] = Obj_GetIdForScene(player) sign-extended from 16 bits.
 * Without a player both are -1. */
void port_QOp_F923_get_player_room(CPUState* ctx) {
    const u32 slot = qa_arg(ctx, 0);
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
    const u32 out = qa_arg(ctx, 1) & 0xFFu;
    if (player != 0) {
        qa_set_reg(ctx, out, guest_call(ctx, K_TObjPlayer_Get3E0, player));
        qa_set_reg(ctx, out + 1, (u32)(s32)(s16)guest_call(ctx, K_Obj_GetIdForScene, player));
    } else {
        qa_set_reg(ctx, out, 0xFFFFFFFFu);
        qa_set_reg(ctx, out + 1, 0xFFFFFFFFu);
    }
}

/* PSO3_QOp_F922_get_player_hp_tp (0x80100468, 62 instructions).
 * Operands: 0 = player slot, 1 = first of four result registers. With a player: max HP (s16 +0x2B8),
 * s16 +0x32C, s16 +0x2BA, s16 +0x32E in that order; without a player all four are -1. */
void port_QOp_F922_get_player_hp_tp(CPUState* ctx) {
    const u32 slot = qa_arg(ctx, 0);
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
    u32 out = qa_arg(ctx, 1) & 0xFFu;
    if (player != 0) {
        qa_set_reg(ctx, out++, (u32)(s32)(s16)guest_call(ctx, K_TObj_GetMaxHP, player));
        qa_set_reg(ctx, out++, (u32)(s32)(s16)guest_call(ctx, K_TObjEnemyBase_GetS16_32C, player));
        qa_set_reg(ctx, out++, (u32)(s32)(s16)guest_call(ctx, K_Object_GetSignedHalf2ba, player));
        qa_set_reg(ctx, out, (u32)(s32)(s16)guest_call(ctx, K_TObj_GetS16_32E, player));
    } else {
        for (u32 i = 0; i < 4; i++) qa_set_reg(ctx, out + i, 0xFFFFFFFFu);
    }
}

/* PSO3_QOp_F921_get_section_id (0x80100560, 28 instructions).
 * Operands: 0 = player slot, 1 = result register. Result = the player's signed byte at +0x88C
 * (section id), or -1 without a player. */
void port_QOp_F921_get_section_id(CPUState* ctx) {
    const u32 slot = qa_arg(ctx, 0);
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
    const u32 out = qa_arg(ctx, 1) & 0xFFu;
    qa_set_reg(ctx, out, player != 0 ? guest_call(ctx, K_Object_GetSigned88c, player) : 0xFFFFFFFFu);
}

/* PSO3_QOp_F92F_gba_write_identifiers (0x801005D0, 12 instructions).
 * Operands: 0, 1. Stores byte r13-0x4B7F = op1 and halfword r13-0x4B7E = op0 + 1 (SetB7fPair). */
void port_QOp_F92F_gba_write_identifiers(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Global_SetB7fPair, qa_arg(ctx, 0), qa_arg(ctx, 1));
}

/* PSO3_QOp_F91F_get_slot_meseta (0x80100690, 39 instructions).
 * Entry r3 = first of two result registers. result[0] = meseta of the local slot's player (-1 when
 * absent); result[1] = game-data word +0x44C (-1 when there is no game data). Note result[1] is
 * addressed as register(index & 0xFF) + 1 word, without a second mask. */
void port_QOp_F91F_get_slot_meseta(CPUState* ctx) {
    enum { GAMEDATA_WORD = 0x44C };
    const u32 idx = ctx->gpr[3];
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, qa_r13(ctx, R13_LOCAL_SLOT));
    qa_set_reg(ctx, idx, player != 0 ? guest_call(ctx, K_TObjPlayer_GetMeseta, player) : 0xFFFFFFFFu);
    const u32 data = guest_call(ctx, K_GetCurrentGameData, GAMEDATA_ANY_SLOT);
    g_w32(ctx, qa_reg_addr(ctx, idx) + 4, data != 0 ? g_u32(ctx, data + GAMEDATA_WORD) : 0xFFFFFFFFu);
}

/* PSO3_QOp_F91E_get_guildcard_total (0x8010072C, 14 instructions).
 * Entry r3 = result register. Result = Lobby_CountValidPlayerSlots(). */
void port_QOp_F91E_get_guildcard_total(CPUState* ctx) {
    const u32 idx = ctx->gpr[3];
    qa_set_reg(ctx, idx, guest_call(ctx, K_Lobby_CountValidPlayerSlots));
}

/* PSO3_QOp_F91D_get_time_played (0x80100764, 24 instructions).
 * Entry r3 = result register. Result = game-data word +0xC (time played), -1 without game data. */
void port_QOp_F91D_get_time_played(CPUState* ctx) {
    enum { GAMEDATA_TIME_PLAYED = 0xC };
    const u32 idx = ctx->gpr[3];
    const u32 data = guest_call(ctx, K_GetCurrentGameData, GAMEDATA_ANY_SLOT);
    qa_set_reg(ctx, idx, data != 0 ? g_u32(ctx, data + GAMEDATA_TIME_PLAYED) : 0xFFFFFFFFu);
}

/* PSO3_QOp_F938_add_damage_to (0x80100AB0, 35 instructions, 0x30 frame).
 * Operands: 0 = player slot (16 bit), 1 = damage (int, converted to float). Allocates 0x24 bytes and
 * constructs the damage object Object_CtorThunk2(obj, slot, r13-0x5064, (f32)damage).
 * HOST EFFECT: creates a game object. */
void port_QOp_F938_add_damage_to(CPUState* ctx) {
    enum { FRAME = 0x30, OBJ_BYTES = 0x24 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 slot = qa_arg(ctx, 0) & 0xFFFFu;
    const s32 damage = (s32)qa_arg(ctx, 1);
    qa_magic(ctx, sp + 8, (u32)damage);
    const u32 obj = guest_call(ctx, K_Heap_Alloc, OBJ_BYTES);
    if (obj != 0) {
        qa_set_float_arg(ctx, 1, (f32)damage);
        guest_call(ctx, K_Object_CtorThunk2, obj, slot, qa_r13(ctx, R13_CONTROL_A));
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F937_gba_update_dl_graph (0x80100B3C, 8 instructions): TDLGraph_ReportProgress_Thunk()
 * (reads the GBA download progress and updates the graph). HOST EFFECT: UI/GBA link. */
void port_QOp_F937_gba_update_dl_graph(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TDLGraph_ReportProgress);
}

/* PSO3_QOp_F936_gba_destroy_dl_graph (0x80100B5C, 8 instructions): Object_MarkForDelete_Thunk6()
 * (destroys the download graph object r13-0x4B94). */
void port_QOp_F936_gba_destroy_dl_graph(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Object_MarkForDelete6);
}

/* PSO3_QOp_F935_gba_create_dl_graph (0x80100B7C, 8 instructions): TDLGraph_CreateWithFlags()
 * (creates the download graph object unless one exists). */
void port_QOp_F935_gba_create_dl_graph(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TDLGraph_CreateWithFlags);
}

/* PSO3_QOp_F91C_enable_movement2 (0x80100B9C, 14 instructions).
 * Operand 0 = player slot (16 bit). If the player exists: TObjPlayer_SyncStatus550(player). */
void port_QOp_F91C_enable_movement2(CPUState* ctx) {
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, qa_arg(ctx, 0) & 0xFFFFu);
    if (player != 0) guest_call(ctx, K_TObjPlayer_SyncStatus550, player);
}

/* PSO3_QOp_F91B_disable_movement2 (0x80100BD4, 14 instructions).
 * Operand 0 = player slot (16 bit). If the player exists: TObjPlayer_ClearStatus550(player). */
void port_QOp_F91B_disable_movement2(CPUState* ctx) {
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, qa_arg(ctx, 0) & 0xFFFFu);
    if (player != 0) guest_call(ctx, K_TObjPlayer_ClearStatus550, player);
}

/* PSO3_QOp_F91A_get_palettex_enabled (0x80100C0C, 19 instructions).
 * Operands: 0 = player slot (16 bit), 2 = result register. Result = GetIfState1ViaThunk2(slot). */
void port_QOp_F91A_get_palettex_enabled(CPUState* ctx) {
    const u32 slot = qa_arg(ctx, 0) & 0xFFFFu;
    const u32 out = qa_arg(ctx, 2) & 0xFFu;
    qa_set_reg(ctx, out, guest_call(ctx, K_TObjPlayer_GetIfState1ViaThunk2, slot));
}

/* PSO3_QOp_F919_get_palettex_activated (0x80100C58, 19 instructions).
 * Operands: 0 = player slot (16 bit), 1 = result register. Result = GetIfState1AndTest(slot). */
void port_QOp_F919_get_palettex_activated(CPUState* ctx) {
    const u32 slot = qa_arg(ctx, 0) & 0xFFFFu;
    const u32 out = qa_arg(ctx, 1) & 0xFFu;
    qa_set_reg(ctx, out, guest_call(ctx, K_TObjPlayer_GetIfState1AndTest, slot));
}

/* PSO3_QOp_F918_disable_palettex (0x80100CA4, 11 instructions): ClearFlagIfState1A(op0 & 0xFFFF). */
void port_QOp_F918_disable_palettex(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_ClearFlagIfState1A, qa_arg(ctx, 0) & 0xFFFFu);
}

/* PSO3_QOp_F917_restore_palettex (0x80100CD0, 11 instructions): ClearFlagIfState1B(op0 & 0xFFFF). */
void port_QOp_F917_restore_palettex(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_ClearFlagIfState1B, qa_arg(ctx, 0) & 0xFFFFu);
}

/* PSO3_QOp_F916_enable_palettex (0x80100CFC, 11 instructions): SetFlagIfState1A(op0 & 0xFFFF). */
void port_QOp_F916_enable_palettex(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_SetFlagIfState1A, qa_arg(ctx, 0) & 0xFFFFu);
}

/* PSO3_QOp_F915_activate_palettex (0x80100D28, 11 instructions): SetFlagIfState1B(op0 & 0xFFFF). */
void port_QOp_F915_activate_palettex(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_SetFlagIfState1B, qa_arg(ctx, 0) & 0xFFFFu);
}

/* PSO3_QOp_F914_set_palettex_callback (0x80100D54, 14 instructions):
 * GetIfState1ViaThunk(op0 & 0xFFFF, op1 & 0xFFFF). */
void port_QOp_F914_set_palettex_callback(CPUState* ctx) {
    const u32 slot = qa_arg(ctx, 0) & 0xFFFFu, value = qa_arg(ctx, 1) & 0xFFFFu;
    ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_GetIfState1ViaThunk, slot, value);
}

/* PSO3_QOp_F913_thaw_and_show_equip (0x80100D8C, 11 instructions):
 * if the control object r13-0x5064 exists, clears its flag bit 3 (TObjControl_ClearFlag8). */
void port_QOp_F913_thaw_and_show_equip(CPUState* ctx) {
    const u32 control = qa_r13(ctx, R13_CONTROL_A);
    if (control != 0) ctx->gpr[3] = guest_call(ctx, K_TObjControl_ClearFlag8, control);
}

/* PSO3_QOp_F912_toggle_freeze_and_hide_equip (0x80100DB8, 11 instructions):
 * if the control object r13-0x5064 exists, toggles its flag bit 3 (Flags4_Toggle8). */
void port_QOp_F912_toggle_freeze_and_hide_equip(CPUState* ctx) {
    const u32 control = qa_r13(ctx, R13_CONTROL_A);
    if (control != 0) ctx->gpr[3] = guest_call(ctx, K_Flags4_Toggle8, control);
}

/* PSO3_QOp_F910_get_total_deaths (0x80100E84, 21 instructions).
 * Operands: 0 = player slot, 1 = result register. If the player exists, result = GetGameData444(player);
 * otherwise the register is NOT written. */
void port_QOp_F910_get_total_deaths(CPUState* ctx) {
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, qa_arg(ctx, 0));
    const u32 out = qa_arg(ctx, 1) & 0xFFu;
    if (player != 0) qa_set_reg(ctx, out, guest_call(ctx, K_TObjPlayer_GetGameData444, player));
}

/* PSO3_QOp_F949_atan2_int (0x80100ED8, 24 instructions, 0x20 frame).
 * Operands: 0 = result register, 1 = y (float), 2 = x (float). Result = (int)(atan2f(y, x) * K) where
 * K is the double at 0x803EFF80 (radians -> the game's integer angle units), truncated. */
void port_QOp_F949_atan2_int(CPUState* ctx) {
    enum { FRAME = 0x20, CONV = 8 };
    const u32 out = qa_arg(ctx, 0) & 0xFFu;
    const f32 y = g_f32(ctx, K_ArgSlots + 4), x = g_f32(ctx, K_ArgSlots + 8);
    const u32 sp = port_frame_enter(ctx, FRAME);
    qa_set_float_arg(ctx, 1, y);
    qa_set_float_arg(ctx, 2, x);
    guest_call(ctx, K_atan2f);
    const f64 angle = qa_f64(ctx, K_AngleScale) * ctx->fpr[1];
    const u32 as_int = qa_fctiwz_at(ctx, angle, sp + CONV);
    qa_set_reg(ctx, out, as_int);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F948_tan (0x80100F38, 28 instructions, 0x30 frame).
 * Operands: 0 = result register, 1 = angle (int). Result = float bits of sin(angle) / cos(angle),
 * from the game's sine table (Nj_Sin / Nj_Cos). */
void port_QOp_F948_tan(CPUState* ctx) {
    enum { FRAME = 0x30, TMP = 8 };
    const u32 out = qa_arg(ctx, 0) & 0xFFu;
    const u32 angle = qa_arg(ctx, 1);
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Nj_Cos, angle);
    const f32 cosine = (f32)ctx->fpr[1];
    guest_call(ctx, K_Nj_Sin, angle);
    const f32 sine = (f32)ctx->fpr[1];
    const f32 t = sine / cosine;
    qa_w_f32(ctx, sp + TMP, t);
    qa_set_reg(ctx, out, qa_f32_bits(t));
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F947_cos (0x80100FA8, 19 instructions, 0x20 frame).
 * Operands: 0 = result register, 1 = angle (int). Result = float bits of Nj_Cos(angle). */
void port_QOp_F947_cos(CPUState* ctx) {
    enum { FRAME = 0x20, TMP = 8 };
    const u32 out = qa_arg(ctx, 0) & 0xFFu;
    const u32 angle = qa_arg(ctx, 1);
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Nj_Cos, angle);
    const f32 v = (f32)ctx->fpr[1];
    qa_w_f32(ctx, sp + TMP, v);
    qa_set_reg(ctx, out, qa_f32_bits(v));
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F946_sin (0x80100FF4, 19 instructions, 0x20 frame).
 * Operands: 0 = result register, 1 = angle (int). Result = float bits of Nj_Sin(angle). */
void port_QOp_F946_sin(CPUState* ctx) {
    enum { FRAME = 0x20, TMP = 8 };
    const u32 out = qa_arg(ctx, 0) & 0xFFu;
    const u32 angle = qa_arg(ctx, 1);
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Nj_Sin, angle);
    const f32 v = (f32)ctx->fpr[1];
    qa_w_f32(ctx, sp + TMP, v);
    qa_set_reg(ctx, out, qa_f32_bits(v));
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F8E2_unfreeze_everything (0x801019A4, 10 instructions): TObjControl_ClearFlag8_Thunk on the
 * global control block at 0x804AA294. */
void port_QOp_F8E2_unfreeze_everything(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TObjControl_ClearFlag8_Thunk, K_FreezeAll);
}

/* PSO3_QOp_F8E1_toggle_freeze_everything (0x801019CC, 10 instructions): Flags4_Toggle8_Thunk2 on the
 * global control block at 0x804AA294. */
void port_QOp_F8E1_toggle_freeze_everything(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Flags4_Toggle8_Thunk2, K_FreezeAll);
}

/* PSO3_QOp_F8E0_unfreeze_enemies (0x801019F4, 11 instructions): if the control object r13-0x5058
 * exists, TObjControl_ClearFlag8 on it. */
void port_QOp_F8E0_unfreeze_enemies(CPUState* ctx) {
    const u32 control = qa_r13(ctx, R13_CONTROL_B);
    if (control != 0) ctx->gpr[3] = guest_call(ctx, K_TObjControl_ClearFlag8, control);
}

/* PSO3_QOp_F8DF_toggle_freeze_enemies (0x80101A20, 11 instructions): if the control object r13-0x5058
 * exists, Flags4_Toggle8 on it. */
void port_QOp_F8DF_toggle_freeze_enemies(CPUState* ctx) {
    const u32 control = qa_r13(ctx, R13_CONTROL_B);
    if (control != 0) ctx->gpr[3] = guest_call(ctx, K_Flags4_Toggle8, control);
}

/* PSO3_QOp_F8DC_npc_text_id (0x80101A4C, 22 instructions).
 * Entry r3, r4 = register indices (text id, value), r5 = global-array entry index. Looks the entry up
 * (Global_GetOffseted(r5)) and, if found, Table12x30_SetById(entry, regs[r4], regs[r3] & 0xFFFF). */
void port_QOp_F8DC_npc_text_id(CPUState* ctx) {
    const u32 reg_a = ctx->gpr[3], reg_b = ctx->gpr[4], entry_idx = ctx->gpr[5];
    const u32 text_id = qa_reg(ctx, reg_a) & 0xFFFFu;
    const u32 value = qa_reg(ctx, reg_b);
    const u32 entry = guest_call(ctx, K_Global_GetOffseted, entry_idx);
    if (entry != 0) ctx->gpr[3] = guest_call(ctx, K_Table12x30_SetById, entry, value, text_id);
}

/* The two curve opcodes share this body (they differ only in the sampling callee).
 * Operands: 0 = point count (signed), 1 = parameter t (float), 2 = value converted to int for the
 * callee (float), 3 = int passed through, 4 = first result register (UNMASKED word index: x, y, z go to
 * regs[4], regs[4]+1, +2 and the callee's return value to regs[4]+3), 5 = global array entry (16 bit).
 * The points (16 bytes each, 4 words) are byte-swapped in place before the sampling and swapped back
 * after it. NB: the loops run `count` times with no upper bound on garbage input. */
static void qa_curve_sample(CPUState* ctx, int bezier) {
    enum { FRAME = 0x60, VEC = 8, INT_AT = 0x18, POINT_BYTES = 0x10, STEPS = 0x64 };
    const s32 count = (s32)qa_arg(ctx, 0);
    const f32 t = g_f32(ctx, K_ArgSlots + 4), scale = g_f32(ctx, K_ArgSlots + 8);
    const u32 arg3 = qa_arg(ctx, 3), out = qa_arg(ctx, 4), entry_idx = qa_arg(ctx, 5) & 0xFFFFu;
    const u32 sp = port_frame_enter(ctx, FRAME);

    const u32 points = guest_call(ctx, K_Global_GetOffseted, entry_idx);
    if (points != 0) {
        for (s32 i = 0; i < count; i++) guest_call(ctx, K_ByteSwap4U32, points + (u32)i * POINT_BYTES);
        const u32 as_int = qa_fctiwz_at(ctx, (f64)scale, sp + INT_AT);
        qa_set_float_arg(ctx, 1, t);
        u32 result;
        if (bezier)
            result = guest_call(ctx, K_Math_BezierSample, points, (u32)count, as_int, arg3, sp + VEC, STEPS);
        else
            result = guest_call(ctx, K_Path_EvalPosition, points, (u32)count, as_int, arg3, sp + VEC);
        const u32 dst = g_u32(ctx, R13_ADDR(R13_REGS)) + (out << 2);
        g_w32(ctx, dst, g_u32(ctx, sp + VEC));
        g_w32(ctx, dst + 4, g_u32(ctx, sp + VEC + 4));
        g_w32(ctx, dst + 8, g_u32(ctx, sp + VEC + 8));
        g_w32(ctx, g_u32(ctx, R13_ADDR(R13_REGS)) + ((out + 3) << 2), result);
        for (s32 i = 0; i < count; i++) guest_call(ctx, K_ByteSwap4U32, points + (u32)i * POINT_BYTES);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F8F2_compute_bezier_curve_point (0x80101AA4, 70 instructions, 0x60 frame): see
 * qa_curve_sample; samples with Math_BezierSample(points, count, int(op2), op3, &out, 100). */
void port_QOp_F8F2_compute_bezier_curve_point(CPUState* ctx) { qa_curve_sample(ctx, 1); }

/* PSO3_QOp_F8DB_get_vector_from_path (0x80101C00, 91 instructions incl. padding, 0x60 frame): see
 * qa_curve_sample; samples with Path_EvalPosition(points, count, int(op2), op3, &out). */
void port_QOp_F8DB_get_vector_from_path(CPUState* ctx) { qa_curve_sample(ctx, 0); }

/* PSO3_QOp_F8D7_fleti_locked_camera (0x80101D8C, 23 instructions, 0x20 frame).
 * Operands: 0 = camera mode (16 bit), 1 = first of three registers holding a float vector (UNMASKED
 * word index). Copies the vector into the frame and calls Vec3_Copy_ThunkI(&vec, mode). */
void port_QOp_F8D7_fleti_locked_camera(CPUState* ctx) {
    enum { FRAME = 0x20, VEC = 8 };
    const u32 mode = qa_arg(ctx, 0) & 0xFFFFu;
    const u32 src = g_u32(ctx, R13_ADDR(R13_REGS)) + (qa_arg(ctx, 1) << 2);
    const u32 sp = port_frame_enter(ctx, FRAME);
    for (u32 i = 0; i < 3; i++) g_w32(ctx, sp + VEC + 4 * i, g_u32(ctx, src + 4 * i));
    ctx->gpr[3] = guest_call(ctx, K_Vec3_Copy_ThunkI, sp + VEC, mode);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F8D6_fleti_fixed_camera (0x80101DE8, 28 instructions, 0x20 frame).
 * Operand 0 = first of six registers holding two float vectors (UNMASKED word index): the first goes
 * to frame+0x14, the second to frame+8; then Vec3_Copy_ThunkG(frame+0x14, frame+8). */
void port_QOp_F8D6_fleti_fixed_camera(CPUState* ctx) {
    enum { FRAME = 0x20, VEC_A = 0x14, VEC_B = 8 };
    const u32 src = g_u32(ctx, R13_ADDR(R13_REGS)) + (qa_arg(ctx, 0) << 2);
    const u32 sp = port_frame_enter(ctx, FRAME);
    for (u32 i = 0; i < 3; i++) g_w32(ctx, sp + VEC_A + 4 * i, g_u32(ctx, src + 4 * i));
    for (u32 i = 0; i < 3; i++) g_w32(ctx, sp + VEC_B + 4 * i, g_u32(ctx, src + 0xC + 4 * i));
    ctx->gpr[3] = guest_call(ctx, K_Vec3_Copy_ThunkG, sp + VEC_A, sp + VEC_B);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F8E6_move_coords_object (0x80101E58, 45 instructions, 0x30 frame).
 * Entry r3 = register holding the field object id (16 bit), r4 = first of three registers holding
 * integer x, y, z (converted to float). Finds the field object with that id
 * (FieldObj_MatchField0AndId) and, if found, copies the position to it (TObjFieldBase_CopyPosTo). */
void port_QOp_F8E6_move_coords_object(CPUState* ctx) {
    enum { FRAME = 0x30, POS = 8 };
    const u32 id_reg = ctx->gpr[3], first = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* each coordinate: read the register, leave its conversion words, store the float */
    const s32 x = (s32)qa_reg(ctx, first);
    qa_magic(ctx, sp + STK_CONV_X, (u32)x);
    qa_w_f32(ctx, sp + POS, (f32)x);
    const s32 y = (s32)qa_reg(ctx, first + 1);
    qa_magic(ctx, sp + STK_CONV_Y, (u32)y);
    qa_w_f32(ctx, sp + POS + 4, (f32)y);
    const s32 z = (s32)qa_reg(ctx, first + 2);
    qa_magic(ctx, sp + STK_CONV_W, (u32)z);
    qa_w_f32(ctx, sp + POS + 8, (f32)z);
    const u32 obj_id = qa_reg(ctx, id_reg) & 0xFFFFu;
    const u32 obj = guest_call(ctx, K_FieldObj_MatchField0AndId, obj_id);
    if (obj != 0) guest_call(ctx, K_TObjFieldBase_CopyPosTo, obj, sp + POS);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F8E5_close_chat_bubble (0x80101F0C, 12 instructions).
 * Entry r3 = register holding the window id (16 bit): Window_CloseIfAliveChain(id). HOST EFFECT: UI. */
void port_QOp_F8E5_close_chat_bubble(CPUState* ctx) {
    const u32 id = qa_reg(ctx, ctx->gpr[3]) & 0xFFFFu;
    ctx->gpr[3] = guest_call(ctx, K_Window_CloseIfAliveChain, id);
}

/* PSO3_QOp_F8DA_set_screen_bw (0x80101F3C, 8 instructions): Global_Set5cccBit4() (sets bit 0x10 of
 * the byte r13-0x5CCC: black-and-white screen). */
void port_QOp_F8DA_set_screen_bw(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Global_Set5cccBit4);
}

/* PSO3_QOp_F8D9_set_motion_blur (0x80101F6C, 9 instructions): Global_SetFieldAndBit2(0x8F) (stores
 * 0x8F in the byte r13-0x7F60 and sets bit 2 of r13-0x5CCC: motion blur). */
void port_QOp_F8D9_set_motion_blur(CPUState* ctx) {
    enum { BLUR_STRENGTH = 0x8F };
    ctx->gpr[3] = guest_call(ctx, K_Global_SetFieldAndBit2, BLUR_STRENGTH);
}

/* PSO3_QOp_F8CB_clear_slot_invincible (0x801021D0, 12 instructions).
 * Entry r3 = register holding the player slot (16 bit): TObjPlayer_ClearU32ForSlot(slot). */
void port_QOp_F8CB_clear_slot_invincible(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_ClearU32ForSlot, qa_reg(ctx, ctx->gpr[3]) & 0xFFFFu);
}

/* PSO3_QOp_F8CA_set_slot_invincible (0x80102200, 14 instructions).
 * Entry r3 = register holding the player slot (16 bit), r4 = register holding the value:
 * TItemMag_SetU32ForPlayer(slot, value). */
void port_QOp_F8CA_set_slot_invincible(CPUState* ctx) {
    const u32 slot = qa_reg(ctx, ctx->gpr[3]) & 0xFFFFu;
    const u32 value = qa_reg(ctx, ctx->gpr[4]);
    ctx->gpr[3] = guest_call(ctx, K_TItemMag_SetU32ForPlayer, slot, value);
}

/* PSO3_QOp_F8C8_stop_animation (0x8010230C, 12 instructions).
 * Entry r3 = register holding the player slot (16 bit): TObjPlayer_ConsumeLookRequestForSlot(slot). */
void port_QOp_F8C8_stop_animation(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_ConsumeLookRequestForSlot, qa_reg(ctx, ctx->gpr[3]) & 0xFFFFu);
}

/* PSO3_QOp_F8C7_use_animation (0x8010233C, 15 instructions).
 * Entry r3 = register holding the player slot (16 bit), r4 = register holding the animation id (taken
 * as signed 16 bit): TObjPlayer_RequestLookAtForSlot(slot, id). */
void port_QOp_F8C7_use_animation(CPUState* ctx) {
    const u32 slot = qa_reg(ctx, ctx->gpr[3]) & 0xFFFFu;
    const u32 anim = (u32)(s32)(s16)qa_reg(ctx, ctx->gpr[4]);
    ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_RequestLookAtForSlot, slot, anim);
}

/* PSO3_QOp_F8C6_qexit (0x801023A4, 18 instructions).
 * If the global r13-0x54A8 is 1: allocates 0x28 bytes and constructs the quit task
 * (TTask_Ctor(obj, r13-0x5074, 0x80102378)). HOST EFFECT: creates a game task. */
void port_QOp_F8C6_qexit(CPUState* ctx) {
    enum { TASK_BYTES = 0x28 };
    if ((s32)guest_call(ctx, K_GetGlobal54A8) != 1) return;
    const u32 obj = guest_call(ctx, K_Heap_Alloc, TASK_BYTES);
    if (obj != 0) ctx->gpr[3] = guest_call(ctx, K_TTask_Ctor, obj, qa_r13(ctx, R13_TASK_PARENT), K_QExitTask);
}

/* PSO3_QOp_F8C3_GbaStatus (0x801023F4, 40 instructions, 0x30 frame).
 * Entry r3 = result register. Copies a 5-word table to the frame, runs Gba_Update(), and stores
 * table[Global_Get4b8c()] when the GBA state is 0..4, else 2. HOST EFFECT: Gba_Update drives the GBA link. */
void port_QOp_F8C3_GbaStatus(CPUState* ctx) {
    enum { FRAME = 0x30, TABLE_AT = 8, ENTRIES = 5 };
    const u32 out = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    for (u32 i = 0; i < ENTRIES; i++) g_w32(ctx, sp + TABLE_AT + 4 * i, g_u32(ctx, K_GbaStatusTable + 4 * i));
    guest_call(ctx, K_Gba_Update);
    const s32 state = (s32)guest_call(ctx, K_Global_Get4b8c);
    if (state >= 0 && state < ENTRIES) qa_set_reg(ctx, out, g_u32(ctx, sp + TABLE_AT + 4u * (u32)state));
    else qa_set_reg(ctx, out, 2);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_QOp_F8C2_GbaBootCached (0x8010249C, 12 instructions): Gba_LoadProgramFromAram(0), then
 * Gba_SetProgram(r13-0x4B98, r13-0x4B90). HOST EFFECT: GBA link state. */
void port_QOp_F8C2_GbaBootCached(CPUState* ctx) {
    guest_call(ctx, K_Gba_LoadProgramFromAram, 0);
    ctx->gpr[3] = guest_call(ctx, K_Gba_SetProgram, qa_r13(ctx, R13_GBA_PROG_PTR), qa_r13(ctx, R13_GBA_PROG_LEN));
}

/* PSO3_QOp_F8C1_get_dl_status (0x801024CC, 30 instructions).
 * Entry r3 = result register. Result: 0 if Global_Get4b68() != 0, else 2 if Global_Get4b70() != 0,
 * else 1. */
void port_QOp_F8C1_get_dl_status(CPUState* ctx) {
    const u32 out = ctx->gpr[3];
    u32 status;
    if (guest_call(ctx, K_Global_Get4b68) != 0) status = 0;
    else if (guest_call(ctx, K_Global_Get4b70) != 0) status = 2;
    else status = 1;
    qa_set_reg(ctx, out, status);
}

/* PSO3_QOp_F8BC_set_episode (0x8010259C, 21 instructions).
 * Entry r3 = episode number. Area_SetCurrent(1) when it is 1, otherwise Area_SetCurrent(0). */
void port_QOp_F8BC_set_episode(CPUState* ctx) {
    const s32 episode = (s32)ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, K_Area_SetCurrent, episode == 1 ? 1u : 0u);
}

/* PSO3_QOp_F8BB_write_flag_buf_to_event_flags2 (0x801025F0, 8 instructions): tail call of
 * QOp_F8A4_write_flag_buf_to_event_flags with the entry r3 (register index) passed through. */
void port_QOp_F8BB_write_flag_buf_to_event_flags2(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_QOp_F8A4_WriteFlagBuf, ctx->gpr[3]);
}

/* PSO3_QOp_F8BA_load_guild_card_file_creation_time_to_flag_buf (0x80102610, 15 instructions).
 * r13-0x54BC = word at lobbyobject+0x10000-0x1D7C (0 when there is no lobby object). */
void port_QOp_F8BA_load_guild_card_file_creation_time_to_flag_buf(CPUState* ctx) {
    enum { CREATION_TIME_OFF = 0x10000 - 0x1D7C };
    const u32 lobby = guest_call(ctx, K_Lobby_GetObject);
    g_w32(ctx, R13_ADDR(R13_FLAGBUF_TIME), lobby != 0 ? g_u32(ctx, lobby + CREATION_TIME_OFF) : 0u);
}

/* PSO3_QOp_F8B6_check_for_hacking (0x80102658, 62 instructions).
 * Entry r3 = result register. Builds a bitmask: bit 0 when any of the 0xC0 words at 0x8C007220 is
 * nonzero; bit 1 / bit 2 when the two stub functions return 1; bit 3 when Global_Get5b00() == 1;
 * bit 4 when the local-slot player exists and Field_Load(player + 0x41C) != 0. The register is
 * zeroed first and each bit is OR-ed in. */
void port_QOp_F8B6_check_for_hacking(CPUState* ctx) {
    enum { PROBE_WORDS = 0xC0, BIT_PROBE = 1, BIT_STUB_T = 2, BIT_STUB_U = 4, BIT_GLOBAL = 8, BIT_FIELD = 0x10,
           PLAYER_FIELD = 0x41C };
    const u32 out = ctx->gpr[3];
    qa_set_reg(ctx, out, 0);
    for (u32 i = 0; i < PROBE_WORDS; i++)
        if (mem_read32(ctx, K_HackProbe + 4 * i) != 0) qa_set_reg(ctx, out, qa_reg(ctx, out) | BIT_PROBE);
    if (guest_call(ctx, K_Stub_Return0_T) == 1) qa_set_reg(ctx, out, qa_reg(ctx, out) | BIT_STUB_T);
    if (guest_call(ctx, K_Stub_Return0_U) == 1) qa_set_reg(ctx, out, qa_reg(ctx, out) | BIT_STUB_U);
    if (guest_call(ctx, K_Global_Get5b00) == 1) qa_set_reg(ctx, out, qa_reg(ctx, out) | BIT_GLOBAL);
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, qa_r13(ctx, R13_LOCAL_SLOT));
    if (player != 0 && guest_call(ctx, K_Field_Load, player + PLAYER_FIELD) != 0)
        qa_set_reg(ctx, out, qa_reg(ctx, out) | BIT_FIELD);
}
