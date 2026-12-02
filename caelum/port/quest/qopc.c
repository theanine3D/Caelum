/* qopc.c - readable ports of PSO Ep.III quest-VM opcode handlers (PSO3_QOp_*).
 *
 * The quest VM runs a quest script as a stream of opcodes. Each opcode has an argument decoder
 * (table at questvm_table.json) and a handler. The decoder leaves the decoded arguments either in
 * the registers r3.. (the handlers that take "r3, r4, r5") or in the argument buffer at
 * 0x804A6438 (u32 slots, args[0] at +0). A register argument is the INDEX of a VM register; the
 * VM register file is a u32[256] reached through a pointer in the small-data area.
 *
 * VM state used by this file (all r13 = 0x80581F20 relative):
 *   r13-0x5508  u32 -> VM register file, u32[256]   (a register index is masked with 0xFF)
 *   r13-0x550C  u32 -> label table, u32 script addresses (a label is a 16-bit index)
 *   r13-0x54F0  u32    script position (the "program counter" of the running script)
 *   r13-0x54F4  s32    call-stack depth; the stack itself is u32[] at 0x804A6458
 *   r13-0x54E8  s32    VM run state (1 / 2 = end of script, 3 / 4 / 5 / 8 = waiting for a window,
 *                      a fade, a thread, ... - the handlers below only ever store it)
 *   r13-0x5504  u32 -> the quest message window ("window_msg"), 0 = none
 *   r13-0x5500  u32 -> the quest-board message window ("disp_msg_qb"), 0 = none
 *   r13-0x54E0  s32    the id of the message the script opened (window_msg_end closes by it)
 *   r13-0x5BB8  s32    the local player's slot (arg of PSO3_TObjPlayer_GetBySlot)
 *
 * Several handlers convert an s32 VM register to f32 the way the compiler did: the integer is
 * stored xor 0x80000000 under the high word 0x43300000 in a stack temp and read back as a double.
 * The original leaves those temp words in its frame, so the ports write them at the same stack
 * offsets (qop_int_to_f32).
 */
#include "port.h"

/* ---- small-data addresses (r13 = 0x80581F20) ---- */
static const u32 K_QOPC_RegsPtr     = G_QOPC_REGS_PTR;  /* r13-0x5508: -> u32[256] VM registers */
static const u32 K_QOPC_LabelsPtr   = G_QOPC_LABELS_PTR;  /* r13-0x550C: -> u32 label table */
static const u32 K_QOPC_ScriptPos   = G_QOPC_SCRIPT_POS;  /* r13-0x54F0: script position */
static const u32 K_QOPC_StackDepth  = G_QOPC_STACK_DEPTH;  /* r13-0x54F4: call stack depth */
static const u32 K_QOPC_VmState     = G_QOPC_VM_STATE;  /* r13-0x54E8: VM run state */
static const u32 K_QOPC_MsgWindow   = G_QOPC_MSG_WINDOW;  /* r13-0x5504: quest message window */
static const u32 K_QOPC_QbWindow    = G_QOPC_QB_WINDOW;  /* r13-0x5500: quest-board message window */
static const u32 K_QOPC_MsgId       = G_QOPC_MSG_ID;  /* r13-0x54E0: id of the open message */
static const u32 K_QOPC_LocalPlayer = G_GAME_HUD_SEAT;  /* r13-0x5BB8: local player slot */
static const u32 K_QOPC_Args        = G_ARG_SLOTS;  /* decoded argument buffer, u32[] */
static const u32 K_QOPC_BoardTable  = G_QOPC_BOARD_TABLE;  /* quest board handler table, 6 x 0x24 bytes */
static const u32 K_QOPC_SeTable     = G_QOPC_SE_TABLE;  /* u32[]: sound effect id by script index */
static const u32 K_QOPC_BgmTable    = G_QOPC_BGM_TABLE;  /* u32[]: char* ADX file name by script index */
static const u32 K_QOPC_QbSize      = G_QOPC_QB_SIZE;  /* 8 bytes: window size of the quest-board message */
static const u32 K_QOPC_NpcJumpTab  = G_QOPC_NPC_JUMP_TAB;  /* u32[14]: switch targets of the npc_param kind (data) */
static const u32 K_QOPC_R2          = G_QOPC_R2;  /* r2: float constant pool */

/* ---- game functions ---- */
static const u32 K_QOPC_SysState_Get5404     = PSO3_SysState_Get5404; /* () -> object holding the event flag bytes (+0x10..) */
static const u32 K_QOPC_GetBySlot            = PSO3_TObjPlayer_GetBySlot_800D7910; /* (slot) -> player object or 0 */
static const u32 K_QOPC_Flags_AndNot_13      = PSO3_Flags_AndNot_Thunk13; /* (player) */
static const u32 K_QOPC_Flags_AndNot_12      = PSO3_Flags_AndNotViaThunk12; /* (player) */
static const u32 K_QOPC_Bits32_Set_11        = PSO3_Bits32_SetViaThunk11; /* (player) */
static const u32 K_QOPC_Bits32_Set_2Alt      = PSO3_Bits32_SetViaThunk2Alt; /* (player) */
static const u32 K_QOPC_Window_Preset_Off    = PSO3_Window_ApplyPreset8045af18_8015536C; /* (player) disable main menu */
static const u32 K_QOPC_Window_Preset_B      = PSO3_Window_ApplyPreset_b; /* (player) enable main menu */
static const u32 K_QOPC_Store_ExitSet        = PSO3_Global_Store3AtC; /* (v) quest exit value  */
static const u32 K_QOPC_Store_CancelSet      = PSO3_Global_Store3At8; /* (v) quest cancel value */
static const u32 K_QOPC_Store_SuccessSet     = PSO3_Global_Store3At4C; /* (v) quest success value */
static const u32 K_QOPC_Store_FailureSet     = PSO3_Global_Store3At0; /* (v) quest failure value */
static const u32 K_QOPC_memset               = SDK_memset;
static const u32 K_QOPC_strncpy              = SDK_strncpy;
static const u32 K_QOPC_GetMTime             = 0x8038D970u; /* () -> OS time scaled (reads the clock) */
static const u32 K_QOPC_TimerSetText         = PSO3_TournamentTimer_SetText_Thunk; /* (value) */
static const u32 K_QOPC_TimerClose           = PSO3_Window_Close_Thunk8;
static const u32 K_QOPC_TimerCreate          = PSO3_TWindowTimer_Create_Thunk;
static const u32 K_QOPC_Clear56b8            = PSO3_Global_Clear56b8;
static const u32 K_QOPC_Clear5648            = PSO3_Global_Clear5648;
static const u32 K_QOPC_Set56b8One           = PSO3_Global_Set56b8One;
static const u32 K_QOPC_Set5648One           = PSO3_Global_Set5648One;
static const u32 K_QOPC_Table69e8_SetType    = PSO3_Table69e8_SetTypeSimple; /* (type, a, b, c) */
static const u32 K_QOPC_FieldObjReleaseMatch = PSO3_FieldObj_ReleaseIfMatch_Thunk; /* (id) */
static const u32 K_QOPC_AddMeseta            = PSO3_TObjPlayer_AddMeseta; /* (player, amount) */
static const u32 K_QOPC_Table_ResetEntry     = PSO3_Table_ResetEntry; /* (floor) */
static const u32 K_QOPC_Table_SetEntry       = PSO3_Table_SetEntry; /* (floor, handler) */
static const u32 K_QOPC_Clear5678            = PSO3_Global_Clear5678;
static const u32 K_QOPC_Area_ClearViaThunk   = PSO3_Area_LookupViaThunk; /* (area) */
static const u32 K_QOPC_GameFlagBit_Set      = PSO3_GameFlagBit_Set; /* (area) */
static const u32 K_QOPC_Set5670              = PSO3_Global_Set5670; /* (area) */
static const u32 K_QOPC_Set5518              = PSO3_Global_Set5518; /* (v) */
static const u32 K_QOPC_Switch_Clear         = PSO3_TSwitch_ClearForCurrentScene; /* (switch id) */
static const u32 K_QOPC_Switch_Set           = PSO3_TSwitch_SetForCurrentScene; /* (switch id) */
static const u32 K_QOPC_NpcTalkKillSet       = PSO3_Obj1844ee3c_SetGlobal; /* (v) */
static const u32 K_QOPC_Scene_Current_Thunk  = PSO3_Scene_GetCurrent_Thunk; /* (player) */
static const u32 K_QOPC_NpcTable_Clear       = PSO3_NpcTable_Clear;
static const u32 K_QOPC_AdTask_SetFlag4      = PSO3_TAdDrawLineTask_SetFlag4_Thunk;
static const u32 K_QOPC_Stub_Nop             = PSO3_Stub_Nop_EC;
static const u32 K_QOPC_Flags4_ClearBit1     = PSO3_Flags4_ClearBit1_Thunk2;
static const u32 K_QOPC_ReadFromMemCard      = PSO3_DownloadData_ReadFromMemCard;
static const u32 K_QOPC_MsgLineTable_Set     = PSO3_MsgLineTable_Set; /* (line, text) */
static const u32 K_QOPC_Letterbox_Out        = PSO3_TCineCtrl_StartLetterboxOut; /* (0) */
static const u32 K_QOPC_Letterbox_In         = PSO3_TCineCtrl_StartLetterboxIn; /* (0) */
static const u32 K_QOPC_Hud_ShowPreset       = PSO3_Window_ApplyPreset_ThunkA; /* (player) */
static const u32 K_QOPC_Hud_ClearFlag10      = PSO3_TAdDrawLineTask_ClearFlag10_Thunk;
static const u32 K_QOPC_Hud_HidePreset       = PSO3_Window_ApplyPreset_ThunkB; /* (player) */
static const u32 K_QOPC_Hud_SetFlag10        = PSO3_UIObject_SetFlag0x10_Thunk;
static const u32 K_QOPC_GetCalendarTime      = PSO3_GetCalendarTime; /* (out calendar) */
static const u32 K_QOPC_TimeToSeconds        = PSO3_Time_ToSecondsSince2000; /* (calendar, out secs) */
static const u32 K_QOPC_Scene_EnemyCount     = PSO3_Scene_GetCurrentSceneObj_Thunk; /* () -> count */
static const u32 K_QOPC_Scene_ZoneClear      = PSO3_Scene_GetCurrentSceneObj_Thunk4; /* (scene, flag id) -> 1 when clear */
static const u32 K_QOPC_Player_ClearFlags334 = PSO3_TObjPlayer_ClearFlags334_Thunk; /* (player) */
static const u32 K_QOPC_Player_AndNotVia8    = PSO3_Flags_AndNotViaThunk8; /* (player) */
static const u32 K_QOPC_Player_OrFlags334    = PSO3_TObjPlayer_OrFlags334_Thunk; /* (player) */
static const u32 K_QOPC_Player_BitsSetVia8   = PSO3_Bits32_SetViaThunk8; /* (player) */
static const u32 K_QOPC_PosPipe_Create       = PSO3_TObjPlayer_GetBySlot_Thunk5; /* (slot, &vec3) */
static const u32 K_QOPC_Pipe_Create          = PSO3_TObjPlayer_GetBySlot_Thunk7; /* (slot) */
static const u32 K_QOPC_Obj_State324Is6      = PSO3_Object_Check324Is6; /* (player) */
static const u32 K_QOPC_Player_State324Is3   = PSO3_TObjPlayer_IsState324Eq3; /* (player) */
static const u32 K_QOPC_Bits32_Test_9        = PSO3_Bits32_Test_Thunk9; /* (player) */
static const u32 K_QOPC_Enemy_GetS16_32C     = PSO3_TObjEnemyBase_GetS16_32C; /* (obj) -> s16 current HP */
static const u32 K_QOPC_Obj_GetMaxHP         = PSO3_TObj_GetMaxHP; /* (obj) -> s16 */
static const u32 K_QOPC_GetBattleStats       = PSO3_GetBattleStats; /* (0) -> stats record or 0 */
static const u32 K_QOPC_Stats_Unscramble     = PSO3_BattleStats_Unscramble; /* (stats) */
static const u32 K_QOPC_CardCount_Add        = PSO3_CardCount_Add; /* (stats, card) */
static const u32 K_QOPC_CardCount_Remove     = PSO3_CardCount_Remove; /* (stats, card) */
static const u32 K_QOPC_Stats_SyncCardSlots  = PSO3_BattleStats_SyncCardSlots; /* (player slot) */
static const u32 K_QOPC_Stats_Scramble       = PSO3_BattleStats_Scramble; /* (stats) */
static const u32 K_QOPC_FieldObj_FindById    = PSO3_FieldObj_FindById_800B0D30; /* (id) -> object or 0 */
static const u32 K_QOPC_Vec3_Copy            = PSO3_Vec3_Copy_8000EF4C; /* (dst, src) */
static const u32 K_QOPC_Particle_NewById     = PSO3_ParticleCtrl_NewById; /* (&pos, id, 0, param) -> particle or 0 */
static const u32 K_QOPC_Object_Or2c          = PSO3_Object_Or2c; /* (obj, bits) */
static const u32 K_QOPC_Global5640_Set       = PSO3_Global_Set5640One;
static const u32 K_QOPC_Global5640_Clear     = PSO3_Global_Clear5640;
static const u32 K_QOPC_NpcTalk_On           = PSO3_Global_Clear49d8Bit0;
static const u32 K_QOPC_NpcTalk_Off          = PSO3_Global_Set49d8Bit1;
static const u32 K_QOPC_Camera_SetFlag104    = PSO3_Camera_SetFlag104;
static const u32 K_QOPC_Camera_Reset         = PSO3_Camera_ResetIfMode0;
static const u32 K_QOPC_Camera_ProbeAlt      = PSO3_Collision_ProbeProjectedPointAlt;
static const u32 K_QOPC_Camera_SetShake      = PSO3_TCameraCtrl_SetShake; /* (strength 0..2) */
static const u32 K_QOPC_Camera_FaceTarget    = PSO3_Obj_CreateFacingTargetWithAlloc; /* (&pos, a, b) */
static const u32 K_QOPC_AiParams_Copy        = PSO3_TNpcPlayer_AiParams_Copy_Thunk; /* (&params, npc kind) */
static const u32 K_QOPC_Window_Close         = PSO3_Window_Close; /* (window) */
static const u32 K_QOPC_ClearStateBitsB      = PSO3_Object_ClearStateBitsB;
static const u32 K_QOPC_ShortCut_Clear       = PSO3_ShortCut_Call15481cIfActive;
static const u32 K_QOPC_GroupEditor_Clear2   = PSO3_TGroupEditor_ClearOptionFlag2;
static const u32 K_QOPC_Window_CloseChain    = PSO3_Window_CloseIfAliveChain; /* (u16 id) */
static const u32 K_QOPC_Registry_CountLow    = PSO3_FieldObjRegistry_CountLow;
static const u32 K_QOPC_Global_Get56e0       = PSO3_Global_Get56e0;
static const u32 K_QOPC_Registry_At          = PSO3_FieldObjRegistry_At; /* (i) -> object */
static const u32 K_QOPC_Field_GetU16_1C      = PSO3_TObjFieldBase_GetU16_1C_8000F0E0; /* (obj) -> u16 */
static const u32 K_QOPC_Object_Get3ac        = PSO3_Object_Get3ac; /* (obj) */
static const u32 K_QOPC_Object_GetD4         = PSO3_Object_GetD4B; /* (obj) */
static const u32 K_QOPC_UiLayout_WidgetPos   = PSO3_UiLayout_GetWidgetPos; /* (widget id) -> pos */
static const u32 K_QOPC_Window_NewScaled     = PSO3_TWindowMessage_NewScaledSize; /* (pos, &size) -> window */
static const u32 K_QOPC_Window_AddLine       = PSO3_TWindow_AddLine; /* (window, text id, 3) */
static const u32 K_QOPC_Window_SetPriority   = PSO3_TWindowBase_SetPriorityAndReinsert; /* (window), f1 = priority */
static const u32 K_QOPC_MsgQuest_Create      = PSO3_TWindowMessageQuest_CreateAtWidgetPos; /* () -> window */
static const u32 K_QOPC_Window_AddLineEntry  = PSO3_TWindow_AddLineToEntry; /* (window, text id, 3) */
static const u32 K_QOPC_SetStateBit2         = PSO3_Object_SetStateBit2;
static const u32 K_QOPC_Preset_8045af18_Thk  = PSO3_Window_ApplyPreset8045af18_Thunk; /* (player) */
static const u32 K_QOPC_ShortCut_Set         = PSO3_ShortCut_Call1547d4IfActive;
static const u32 K_QOPC_GroupEditor_Set2     = PSO3_TGroupEditor_SetOptionFlag2;
static const u32 K_QOPC_Adx_StartFile        = PSO3_Adx_StartFile; /* (file name) */
static const u32 K_QOPC_SE_Play              = PSO3_SE_Play_80130608; /* (id, pos, ...) */
static const u32 K_QOPC_State_SetMode2       = PSO3_State_SetMode2; /* (0) fade out */
static const u32 K_QOPC_State_SetMode1       = PSO3_State_SetMode1; /* (0) fade in */
static const u32 K_QOPC_Stack_Pop            = PSO3_Stack_Pop; /* () -> value */
static const u32 K_QOPC_Array_Append         = PSO3_Array_AppendGlobal; /* (value) push on the call stack */
static const u32 K_QOPC_QOp_28_jmp           = PSO3_QOp_28_jmp; /* (label) */
static const u32 K_QOPC_QOp_29_call          = PSO3_QOp_29_call; /* (label) */
static const u32 K_QOPC_GFlag_Test           = PSO3_GlobalFlag_Test; /* (id) */
static const u32 K_QOPC_GFlag_Set            = PSO3_GlobalFlag_Set; /* (id) */
static const u32 K_QOPC_GFlag_Clear          = PSO3_GlobalFlag_Clear; /* (id) */
static const u32 K_QOPC_Thread_Spawn         = PSO3_QuestThread_SpawnForTrigger; /* (trigger) */
static const u32 K_QOPC_Thread_Create        = PSO3_QuestThread_Create; /* (entry) */

/* ---- offsets inside game structures ---- */
enum {
    QOPC_SYSSTATE_EVENTFLAGS = 0x10,    /* SysState object: u8 event flags [0x100] */
    QOPC_EVENTFLAG_COUNT     = 0x100,
    QOPC_BOARD_ENTRY_SIZE    = 0x24,    /* quest board handler entry: name[0x20] + u32 value at +0x20 */
    QOPC_BOARD_NAME_SIZE     = 0x20,
    QOPC_BOARD_VALUE         = 0x20,
    QOPC_BOARD_ENTRIES       = 6,
    QOPC_PLAYER_FLAGS30      = 0x30,    /* player object u32 flags */
    QOPC_PLAYER_FLAG30_DEAD  = 0x800,   /* bit tested by p_dead in state 3 */
    QOPC_FIELDOBJ_POS        = 0x38,    /* field object: vec3 position */
    QOPC_PARTICLE_FLAG_OR    = 0x40,    /* bits or'd into particle +0x2C after creation */
    QOPC_MSG_ID_REGISTRY_MIN = 100,     /* message ids below this are window ids themselves */
    QOPC_TYPE_REGISTRY_SPLIT = 0x4000,  /* field object ids >= this key their message at +0xD4 */
};

/* ---- stack slots (offsets from the frame pointer `sp`), constants ---- */
enum {
    /* vec3 built on the frame (pos pipe, particles, cam_pan), f32 x / y / z */
    QOPC_STK_VEC_X = 0x08, QOPC_STK_VEC_Y = 0x0C, QOPC_STK_VEC_Z = 0x10,
    /* s32 -> f32 conversion temps (8-byte double slots) for x / y / z */
    QOPC_STK_CVT_X = 0x18, QOPC_STK_CVT_Y = 0x20, QOPC_STK_CVT_Z = 0x28,
    QOPC_STK_SECONDS = 0x08,            /* gettime: seconds since 2000 */
    QOPC_STK_CALENDAR = 0x0C,           /* gettime: calendar record */
    QOPC_STK_HP_TMP_A = 0x08,           /* p_hpstat: int->float temps */
    QOPC_STK_HP_TMP_B = 0x10,
    QOPC_STK_FCTIWZ_HI = 0x18,          /* particle2: fctiwz result as double, high / low word */
    QOPC_STK_FCTIWZ_LO = 0x1C,
    QOPC_STK_QB_SIZE0 = 0x08,           /* quest-board window size record (2 words) */
    QOPC_STK_QB_SIZE1 = 0x0C,
    QOPC_STK_NPCP_BLOCK = 0x08,         /* npc_param: the AI parameter block */
    QOPC_STK_NPCP_CVT0 = 0x30, QOPC_STK_NPCP_CVT1 = 0x38, QOPC_STK_NPCP_CVT2 = 0x40,
    QOPC_STK_NPCP_CVT3 = 0x48, QOPC_STK_NPCP_CVT4 = 0x50, QOPC_STK_NPCP_CVT5 = 0x58,
    QOPC_STK_NPCP_CVT6 = 0x60,
    /* npc_param block fields (block starts at QOPC_STK_NPCP_BLOCK) */
    QOPC_NPCP_SHORT0 = 0x08, QOPC_NPCP_SHORT1 = 0x0A, QOPC_NPCP_FLAGS = 0x0C,
    QOPC_NPCP_F0 = 0x10, QOPC_NPCP_F1 = 0x14, QOPC_NPCP_F2 = 0x18,
    QOPC_NPCP_F3 = 0x1C, QOPC_NPCP_F4 = 0x20, QOPC_NPCP_F5 = 0x24,
    QOPC_NPCP_BYTE0 = 0x28, QOPC_NPCP_BYTE1 = 0x29, QOPC_NPCP_BYTE2 = 0x2A, QOPC_NPCP_BYTE3 = 0x2B,
    QOPC_NPCP_F6 = 0x2C,
    /* float constant pool, offsets below r2 */
    QOPC_R2_ZERO = 0x6778,              /* f32 0.0 */
    QOPC_R2_ONE = 0x676C,               /* f32 1.0 */
    QOPC_R2_QB_PRIORITY = 0x6768,       /* f32 50000.0: quest-board message window priority */
    QOPC_WIDGET_QB_MSG = 0x79,          /* UI layout widget id of the quest-board message position */
};
#define QOPC_CVT_HI_WORD 0x43300000u    /* high word of the 2^52 magic double used for s32 -> f32 */

/* ---- VM register file and argument helpers ---- */

/* guest address of VM register `idx` (index masked to 0..255 like `rlwinm r,r,2,22,29`) */
static u32 qop_reg_addr(CPUState* ctx, u32 idx) {
    return g_u32(ctx, K_QOPC_RegsPtr) + ((idx << 2) & 0x3FCu);
}
static u32 qop_reg(CPUState* ctx, u32 idx) { return g_u32(ctx, qop_reg_addr(ctx, idx)); }
static void qop_set_reg(CPUState* ctx, u32 idx, u32 v) { g_w32(ctx, qop_reg_addr(ctx, idx), v); }

/* register address with an UNMASKED index (`slwi r,r,2`) - p_dead, p_hpstat, particle2 do this */
static u32 qop_reg_addr_raw(CPUState* ctx, u32 idx) { return g_u32(ctx, K_QOPC_RegsPtr) + (idx << 2); }

/* args[i]: the i-th decoded argument slot (word) */
static u32 qop_arg(CPUState* ctx, u32 i) { return g_u32(ctx, K_QOPC_Args + 4 * i); }

/* the s32 -> f32 conversion through a stack temp: hi word 0x43300000, lo word v ^ 0x80000000 */
static f32 qop_int_to_f32(CPUState* ctx, u32 tmp, u32 v) {
    g_w32(ctx, tmp, QOPC_CVT_HI_WORD);
    g_w32(ctx, tmp + 4, v ^ 0x80000000u);
    return (f32)(s32)v;
}

static void qop_w_f32(CPUState* ctx, u32 a, f32 f) {
    union { f32 f; u32 u; } x;
    x.f = f;
    g_w32(ctx, a, x.u);
}

/* the player object of `slot`, or 0 (PSO3_TObjPlayer_GetBySlot) */
static u32 qop_player(CPUState* ctx, u32 slot) { return guest_call(ctx, K_QOPC_GetBySlot, slot); }

/* ====================================================================================
 * Event flags
 * ==================================================================================== */

/* set one event flag byte: args[0] = flag number (must be < 0x100), args[1] = value (low byte).
 * Does nothing when the system state object (r13-0x5404) is not there. */
static void qop_set_eventflag(CPUState* ctx) {
    const u32 flag = qop_arg(ctx, 0);
    const u32 value = qop_arg(ctx, 1);
    const u32 sys = guest_call(ctx, K_QOPC_SysState_Get5404);
    if (sys != 0 && flag < QOPC_EVENTFLAG_COUNT)
        g_w8(ctx, sys + flag + QOPC_SYSSTATE_EVENTFLAGS, value);
}

/* PSO3_QOp_E8_set_eventflag2 (0x80105858, 19 instructions): args[0] flag, args[1] value. */
void port_QOp_E8_set_eventflag2(CPUState* ctx) { qop_set_eventflag(ctx); }

/* PSO3_QOp_D8_set_eventflag (0x801058A4, 19 instructions): identical code to E8. */
void port_QOp_D8_set_eventflag(CPUState* ctx) { qop_set_eventflag(ctx); }

/* ====================================================================================
 * Battle BGM / main menu: toggle player flags and window presets, no operands
 * ==================================================================================== */

/* PSO3_QOp_D5_end_battlebgm (0x801058F0, 16 instructions): when the local player exists, run
 * the "flags and-not" thunk pair on it. */
void port_QOp_D5_end_battlebgm(CPUState* ctx) {
    const u32 p = qop_player(ctx, g_u32(ctx, K_QOPC_LocalPlayer));
    if (p != 0) {
        guest_call(ctx, K_QOPC_Flags_AndNot_13, p);
        guest_call(ctx, K_QOPC_Flags_AndNot_12, p);
    }
}

/* PSO3_QOp_D4_start_battlebgm (0x80105930, 16 instructions): the "bits set" thunk pair. */
void port_QOp_D4_start_battlebgm(CPUState* ctx) {
    const u32 p = qop_player(ctx, g_u32(ctx, K_QOPC_LocalPlayer));
    if (p != 0) {
        guest_call(ctx, K_QOPC_Bits32_Set_11, p);
        guest_call(ctx, K_QOPC_Bits32_Set_2Alt, p);
    }
}

/* PSO3_QOp_D3_disable_mainmenu (0x80105970, 9 instructions) */
void port_QOp_D3_disable_mainmenu(CPUState* ctx) {
    guest_call(ctx, K_QOPC_Window_Preset_Off, g_u32(ctx, K_QOPC_LocalPlayer));
}

/* PSO3_QOp_D2_enable_mainmenu (0x80105994, 9 instructions) */
void port_QOp_D2_enable_mainmenu(CPUState* ctx) {
    guest_call(ctx, K_QOPC_Window_Preset_B, g_u32(ctx, K_QOPC_LocalPlayer));
}

/* ====================================================================================
 * Quest result / exit values (four global words at 0x804A81D0 + 0 / 4 / 8 / 0xC)
 * ==================================================================================== */

/* PSO3_QOp_BB_clr_qt_exit (0x801059BC, 9 instructions): quest exit value := -1. */
void port_QOp_BB_clr_qt_exit(CPUState* ctx) { guest_call(ctx, K_QOPC_Store_ExitSet, 0xFFFFFFFFu); }

/* PSO3_QOp_BA_set_qt_exit (0x801059F0, 9 instructions): r3 (u16) = value. */
void port_QOp_BA_set_qt_exit(CPUState* ctx) { guest_call(ctx, K_QOPC_Store_ExitSet, ctx->gpr[3] & 0xFFFFu); }

/* PSO3_QOp_A6_clr_qt_cancel (0x80106508, 9 instructions) */
void port_QOp_A6_clr_qt_cancel(CPUState* ctx) { guest_call(ctx, K_QOPC_Store_CancelSet, 0xFFFFFFFFu); }

/* PSO3_QOp_A4_clr_qt_success (0x8010653C, 9 instructions) */
void port_QOp_A4_clr_qt_success(CPUState* ctx) { guest_call(ctx, K_QOPC_Store_SuccessSet, 0xFFFFFFFFu); }

/* PSO3_QOp_A3_clr_qt_failure (0x80106570, 9 instructions) */
void port_QOp_A3_clr_qt_failure(CPUState* ctx) { guest_call(ctx, K_QOPC_Store_FailureSet, 0xFFFFFFFFu); }

/* PSO3_QOp_A5_set_qt_cancel (0x801065A0, 9 instructions): r3 (u16) = value. */
void port_QOp_A5_set_qt_cancel(CPUState* ctx) { guest_call(ctx, K_QOPC_Store_CancelSet, ctx->gpr[3] & 0xFFFFu); }

/* PSO3_QOp_A2_set_qt_success (0x801065C4, 9 instructions): r3 (u16) = value. */
void port_QOp_A2_set_qt_success(CPUState* ctx) { guest_call(ctx, K_QOPC_Store_SuccessSet, ctx->gpr[3] & 0xFFFFu); }

/* PSO3_QOp_A1_set_qt_failure (0x801065E8, 9 instructions): r3 (u16) = value. */
void port_QOp_A1_set_qt_failure(CPUState* ctx) { guest_call(ctx, K_QOPC_Store_FailureSet, ctx->gpr[3] & 0xFFFFu); }

/* ====================================================================================
 * Quest board handlers: 6 entries of { char name[0x20]; u32 value } at 0x804A6E10
 * ==================================================================================== */

/* PSO3_QOp_CC_clear_quest_board_handler (0x80105A98, 18 instructions): args[0] = entry (0..5,
 * unsigned compare); zero the 0x24-byte entry. */
void port_QOp_CC_clear_quest_board_handler(CPUState* ctx) {
    const u32 n = qop_arg(ctx, 0);
    if (n <= QOPC_BOARD_ENTRIES - 1)
        guest_call(ctx, K_QOPC_memset, K_QOPC_BoardTable + n * QOPC_BOARD_ENTRY_SIZE, 0, QOPC_BOARD_ENTRY_SIZE);
}

/* PSO3_QOp_CB_set_quest_board_handler (0x80105AE0, 20 instructions): args[0] = entry (signed
 * compare, > 5 ignored), args[1] = value word, args[2] = name pointer (copied with strncpy, 0x20). */
void port_QOp_CB_set_quest_board_handler(CPUState* ctx) {
    const s32 n = (s32)qop_arg(ctx, 0);
    const u32 value = qop_arg(ctx, 1);
    const u32 name = qop_arg(ctx, 2);
    if (n <= (s32)QOPC_BOARD_ENTRIES - 1) {
        const u32 entry = K_QOPC_BoardTable + (u32)n * QOPC_BOARD_ENTRY_SIZE;
        g_w32(ctx, entry + QOPC_BOARD_VALUE, value);
        guest_call(ctx, K_QOPC_strncpy, entry, name, QOPC_BOARD_NAME_SIZE);
    }
}

/* ====================================================================================
 * Timer window
 * ==================================================================================== */

/* PSO3_QOp_CA_getmtime (0x80105B30, 14 instructions): r3 = register; register := the scaled OS
 * time (HOST SIDE: reads the clock, not repeatable). */
void port_QOp_CA_getmtime(CPUState* ctx) {
    const u32 reg = ctx->gpr[3];
    const u32 t = guest_call(ctx, K_QOPC_GetMTime);
    qop_set_reg(ctx, reg, t);
}

/* PSO3_QOp_C9_winset_time (0x80105B68, 11 instructions): r3 = register holding the time value;
 * write it to the tournament timer window text. */
void port_QOp_C9_winset_time(CPUState* ctx) {
    guest_call(ctx, K_QOPC_TimerSetText, qop_reg(ctx, ctx->gpr[3]));
}

/* PSO3_QOp_C8_hide_timer (0x80105B94, 8 instructions) */
void port_QOp_C8_hide_timer(CPUState* ctx) { guest_call(ctx, K_QOPC_TimerClose); }

/* PSO3_QOp_C7_show_timer (0x80105BB4, 8 instructions) */
void port_QOp_C7_show_timer(CPUState* ctx) { guest_call(ctx, K_QOPC_TimerCreate); }

/* PSO3_QOp_C6_masterkey_off (0x80105BD4, 9 instructions): clear the two master-key globals. */
void port_QOp_C6_masterkey_off(CPUState* ctx) {
    guest_call(ctx, K_QOPC_Clear56b8);
    guest_call(ctx, K_QOPC_Clear5648);
}

/* PSO3_QOp_C5_masterkey_on (0x80105BF8, 9 instructions): set the two master-key globals to 1. */
void port_QOp_C5_masterkey_on(CPUState* ctx) {
    guest_call(ctx, K_QOPC_Set56b8One);
    guest_call(ctx, K_QOPC_Set5648One);
}

/* PSO3_QOp_C4_map_designate (0x80105C34, 21 instructions): r3 = first of four consecutive
 * registers { id, type, b, c }; call Table69e8_SetTypeSimple(type as s16, id, b, c). */
void port_QOp_C4_map_designate(CPUState* ctx) {
    const u32 idx = ctx->gpr[3];
    const u32 id = qop_reg(ctx, idx);
    const u32 type = qop_reg(ctx, idx + 1);
    const u32 b = qop_reg(ctx, idx + 2);
    const u32 c = qop_reg(ctx, idx + 3);
    guest_call(ctx, K_QOPC_Table69e8_SetType, (u32)(s32)(s16)type, id, b, c);
}

/* PSO3_QOp_B2_del_obj_param (0x80106450, 11 instructions): r3 = register holding an object id;
 * release the matching field object. */
void port_QOp_B2_del_obj_param(CPUState* ctx) {
    guest_call(ctx, K_QOPC_FieldObjReleaseMatch, qop_reg(ctx, ctx->gpr[3]));
}

/* PSO3_QOp_EE_pl_add_meseta2 (0x8010647C, 17 instructions): args[0] = amount; the LOCAL player
 * gets the meseta. */
void port_QOp_EE_pl_add_meseta2(CPUState* ctx) {
    const u32 amount = qop_arg(ctx, 0);
    const u32 p = qop_player(ctx, g_u32(ctx, K_QOPC_LocalPlayer));
    if (p != 0) guest_call(ctx, K_QOPC_AddMeseta, p, amount);
}

/* PSO3_QOp_B0_pl_add_meseta (0x801064C0, 18 instructions): args[0] = player slot, args[1] = amount. */
void port_QOp_B0_pl_add_meseta(CPUState* ctx) {
    const u32 amount = qop_arg(ctx, 1);
    const u32 p = qop_player(ctx, qop_arg(ctx, 0));
    if (p != 0) guest_call(ctx, K_QOPC_AddMeseta, p, amount);
}

/* ====================================================================================
 * Floor handler table / main warp / switches / misc globals (args[0], args[1])
 * ==================================================================================== */

/* PSO3_QOp_96_clr_floor_handler (0x8010660C, 11 instructions): args[0] = floor. */
void port_QOp_96_clr_floor_handler(CPUState* ctx) { guest_call(ctx, K_QOPC_Table_ResetEntry, qop_arg(ctx, 0)); }

/* PSO3_QOp_95_set_floor_handler (0x80106638, 13 instructions): args[0] = floor, args[1] = handler (u16). */
void port_QOp_95_set_floor_handler(CPUState* ctx) {
    guest_call(ctx, K_QOPC_Table_SetEntry, qop_arg(ctx, 0), qop_arg(ctx, 1) & 0xFFFFu);
}

/* PSO3_QOp_F890_clear_mainwarp_all (0x80106784, 8 instructions) */
void port_QOp_F890_clear_mainwarp_all(CPUState* ctx) { guest_call(ctx, K_QOPC_Clear5678); }

/* PSO3_QOp_E1_clear_mainwarp (0x801067A4, 11 instructions): args[0] = area. */
void port_QOp_E1_clear_mainwarp(CPUState* ctx) { guest_call(ctx, K_QOPC_Area_ClearViaThunk, qop_arg(ctx, 0)); }

/* PSO3_QOp_93_set_mainwarp (0x801067D0, 16 instructions): args[0] = area; set its warp bit, then
 * remember it in global 0x5670. */
void port_QOp_93_set_mainwarp(CPUState* ctx) {
    const u32 area = qop_arg(ctx, 0);
    guest_call(ctx, K_QOPC_GameFlagBit_Set, area);
    guest_call(ctx, K_QOPC_Set5670, area);
}

/* PSO3_QOp_92_playbgm_epi (0x80106844, 11 instructions): args[0] -> global 0x5518 (epilogue BGM). */
void port_QOp_92_playbgm_epi(CPUState* ctx) { guest_call(ctx, K_QOPC_Set5518, qop_arg(ctx, 0)); }

/* PSO3_QOp_91_switch_off (0x80106870, 11 instructions): args[0] (u16) = switch id. */
void port_QOp_91_switch_off(CPUState* ctx) { guest_call(ctx, K_QOPC_Switch_Clear, qop_arg(ctx, 0) & 0xFFFFu); }

/* PSO3_QOp_90_switch_on (0x8010689C, 11 instructions): args[0] (u16) = switch id. */
void port_QOp_90_switch_on(CPUState* ctx) { guest_call(ctx, K_QOPC_Switch_Set, qop_arg(ctx, 0) & 0xFFFFu); }

/* PSO3_QOp_7A_npc_talk_kill (0x801068C8, 11 instructions): args[0] -> global (0x80581F20-0x7B48). */
void port_QOp_7A_npc_talk_kill(CPUState* ctx) { guest_call(ctx, K_QOPC_NpcTalkKillSet, qop_arg(ctx, 0)); }

/* PSO3_QOp_78_p_talk_guild (0x80106A34, 14 instructions): args[0] = player slot; when that
 * player exists run Scene_GetCurrent_Thunk on it (creates the hunter-guild sequence object). */
void port_QOp_78_p_talk_guild(CPUState* ctx) {
    const u32 p = qop_player(ctx, qop_arg(ctx, 0));
    if (p != 0) guest_call(ctx, K_QOPC_Scene_Current_Thunk, p);
}

/* PSO3_QOp_CF_npc_text_clear_all (0x80106AA0, 8 instructions) */
void port_QOp_CF_npc_text_clear_all(CPUState* ctx) { guest_call(ctx, K_QOPC_NpcTable_Clear); }

/* PSO3_QOp_DD_load_midi (0x80106AC0, 10 instructions): set draw-task flag 4, (stub nop),
 * clear flag bit 1. */
void port_QOp_DD_load_midi(CPUState* ctx) {
    guest_call(ctx, K_QOPC_AdTask_SetFlag4);
    guest_call(ctx, K_QOPC_Stub_Nop);
    guest_call(ctx, K_QOPC_Flags4_ClearBit1);
}

/* PSO3_QOp_DC_load_pvr (0x80106AE8, 10 instructions): like DD but reads the download-data PVR
 * from the memory card. HOST SIDE: memory card access; the callee spins on frame updates until the
 * card operation finishes (may not terminate on a stuck card). */
void port_QOp_DC_load_pvr(CPUState* ctx) {
    guest_call(ctx, K_QOPC_AdTask_SetFlag4);
    guest_call(ctx, K_QOPC_ReadFromMemCard);
    guest_call(ctx, K_QOPC_Flags4_ClearBit1);
}

/* PSO3_QOp_C1_npc_text (0x80106B10, 12 instructions): args[0] = line, args[1] = text pointer. */
void port_QOp_C1_npc_text(CPUState* ctx) {
    const u32 line = qop_arg(ctx, 0);
    const u32 text = qop_arg(ctx, 1);
    guest_call(ctx, K_QOPC_MsgLineTable_Set, line, text);
}

/* PSO3_QOp_9B_cine_disable (0x80106BF0, 9 instructions): start the letterbox moving out. */
void port_QOp_9B_cine_disable(CPUState* ctx) { guest_call(ctx, K_QOPC_Letterbox_Out, 0); }

/* PSO3_QOp_9A_cine_enable (0x80106C14, 9 instructions): start the letterbox moving in. */
void port_QOp_9A_cine_enable(CPUState* ctx) { guest_call(ctx, K_QOPC_Letterbox_In, 0); }

/* PSO3_QOp_99_hud_show (0x80106C38, 10 instructions) */
void port_QOp_99_hud_show(CPUState* ctx) {
    guest_call(ctx, K_QOPC_Hud_ShowPreset, g_u32(ctx, K_QOPC_LocalPlayer));
    guest_call(ctx, K_QOPC_Hud_ClearFlag10);
}

/* PSO3_QOp_98_hud_hide (0x80106C60, 10 instructions) */
void port_QOp_98_hud_hide(CPUState* ctx) {
    guest_call(ctx, K_QOPC_Hud_HidePreset, g_u32(ctx, K_QOPC_LocalPlayer));
    guest_call(ctx, K_QOPC_Hud_SetFlag10);
}

/* ====================================================================================
 * Time / scene queries (result into a VM register)
 * ==================================================================================== */

/* PSO3_QOp_5D_gettime (0x80107364, 19 instructions): r3 = register; register := seconds since
 * 2000 of the current calendar time. HOST SIDE: reads the wall clock. Frame 0x20: calendar
 * record at +0xC, seconds at +8. */
void port_QOp_5D_gettime(CPUState* ctx) {
    const u32 reg = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_QOPC_GetCalendarTime, sp + QOPC_STK_CALENDAR);
    guest_call(ctx, K_QOPC_TimeToSeconds, sp + QOPC_STK_CALENDAR, sp + QOPC_STK_SECONDS);
    qop_set_reg(ctx, reg, g_u32(ctx, sp + QOPC_STK_SECONDS));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_QOp_89_chk_ene_num (0x80107448, 14 instructions): r3 = register; register := the number
 * of live enemies in the scene. */
void port_QOp_89_chk_ene_num(CPUState* ctx) {
    const u32 reg = ctx->gpr[3];
    const u32 n = guest_call(ctx, K_QOPC_Scene_EnemyCount);
    qop_set_reg(ctx, reg, n);
}

/* PSO3_QOp_88_if_zone_clear (0x80107480, 29 instructions): r3 = result register, r4 = first of
 * two registers { scene, zone id (s16) }; result := 1 when Scene_ZoneClear(scene, id) is nonzero,
 * else 0. */
void port_QOp_88_if_zone_clear(CPUState* ctx) {
    const u32 dst = ctx->gpr[3];
    const u32 src = ctx->gpr[4];
    const u32 zone = qop_reg(ctx, src + 1);
    const u32 scene = qop_reg(ctx, src);
    const u32 clear = guest_call(ctx, K_QOPC_Scene_ZoneClear, scene, (u32)(s32)(s16)zone);
    qop_set_reg(ctx, dst, clear != 0 ? 1u : 0u);
}

/* ====================================================================================
 * Player action enable/disable
 * ==================================================================================== */

/* PSO3_QOp_71_p_action_enable (0x801074F4, 16 instructions): local player: clear its action
 * lock flags (0x400 in +0x334) and the sub-object flag. */
void port_QOp_71_p_action_enable(CPUState* ctx) {
    const u32 p = qop_player(ctx, g_u32(ctx, K_QOPC_LocalPlayer));
    if (p != 0) {
        guest_call(ctx, K_QOPC_Player_ClearFlags334, p);
        guest_call(ctx, K_QOPC_Player_AndNotVia8, p);
    }
}

/* PSO3_QOp_70_p_action_disable (0x80107534, 16 instructions): the opposite - set the lock flags. */
void port_QOp_70_p_action_disable(CPUState* ctx) {
    const u32 p = qop_player(ctx, g_u32(ctx, K_QOPC_LocalPlayer));
    if (p != 0) {
        guest_call(ctx, K_QOPC_Player_OrFlags334, p);
        guest_call(ctx, K_QOPC_Player_BitsSetVia8, p);
    }
}

/* ====================================================================================
 * Pipes (warp effect)
 * ==================================================================================== */

/* PSO3_QOp_87_pos_pipe (0x80107574, 44 instructions): r3 = first of four registers
 * { x, y, z (s32 -> f32), player slot (u16) }; build the vec3 on the stack (frame 0x30: vec at
 * +8, int->float temps at +0x18..+0x2C) and create the pipe at that position. */
void port_QOp_87_pos_pipe(CPUState* ctx) {
    const u32 idx = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 vx = qop_reg(ctx, idx);
    const u32 vy = qop_reg(ctx, idx + 1);
    const u32 vz = qop_reg(ctx, idx + 2);
    const u32 slot = qop_reg(ctx, idx + 3);
    qop_w_f32(ctx, sp + QOPC_STK_VEC_X, qop_int_to_f32(ctx, sp + QOPC_STK_CVT_X, vx));
    qop_w_f32(ctx, sp + QOPC_STK_VEC_Y, qop_int_to_f32(ctx, sp + QOPC_STK_CVT_Y, vy));
    qop_w_f32(ctx, sp + QOPC_STK_VEC_Z, qop_int_to_f32(ctx, sp + QOPC_STK_CVT_Z, vz));
    guest_call(ctx, K_QOPC_PosPipe_Create, slot & 0xFFFFu, sp + QOPC_STK_VEC_X);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_QOp_68_create_pipe (0x80107624, 11 instructions): args[0] (u16) = player slot. */
void port_QOp_68_create_pipe(CPUState* ctx) {
    guest_call(ctx, K_QOPC_Pipe_Create, qop_arg(ctx, 0) & 0xFFFFu);
}

/* ====================================================================================
 * Player state queries
 * ==================================================================================== */

/* PSO3_QOp_6A_p_dead (0x801077FC, 43 instructions): args[0] = result register (UNMASKED
 * index), args[1] = player slot. Result 1 when the player exists, is not in state 6 and either
 * (state 3 and flag 0x800 of +0x30 set) or (not state 3 and the Bits32_Test_Thunk9 test is true);
 * else 0. */
void port_QOp_6A_p_dead(CPUState* ctx) {
    const u32 dst = qop_arg(ctx, 0);
    const u32 p = qop_player(ctx, qop_arg(ctx, 1));
    u32 result = 0;
    if (p != 0 && guest_call(ctx, K_QOPC_Obj_State324Is6, p) == 0) {
        if (guest_call(ctx, K_QOPC_Player_State324Is3, p) != 0) {
            if ((g_u32(ctx, p + QOPC_PLAYER_FLAGS30) & QOPC_PLAYER_FLAG30_DEAD) != 0) result = 1;
        } else if (guest_call(ctx, K_QOPC_Bits32_Test_9, p) != 0) {
            result = 1;
        }
    }
    g_w32(ctx, qop_reg_addr_raw(ctx, dst), result);
}

/* PSO3_QOp_69_p_hpstat (0x801078A8, 76 instructions): args[0] = register (UNMASKED index) that
 * holds a divisor value n on entry, args[1] = player slot. When n converts to the float constant
 * at r2-0x6778 (0.0) the register becomes 0. Otherwise limit = K(r2-0x676C) / n and the register
 * becomes 1 when hp / maxHP < limit (a false / NaN comparison gives 0). Frame 0x40: int->float
 * temps at +8..+0x17. */
void port_QOp_69_p_hpstat(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 reg = qop_arg(ctx, 0);
    const u32 slot = qop_arg(ctx, 1);
    const u32 addr = qop_reg_addr_raw(ctx, reg);
    const f32 zero = g_f32(ctx, K_QOPC_R2 - QOPC_R2_ZERO);
    const f32 n = qop_int_to_f32(ctx, sp + QOPC_STK_HP_TMP_A, g_u32(ctx, addr));
    u32 result;
    if (zero == n) {
        result = 0;
    } else {
        const f32 limit = g_f32(ctx, K_QOPC_R2 - QOPC_R2_ONE) / n;
        const u32 p = qop_player(ctx, slot);
        result = 0;
        if (p != 0) {
            const u32 hp = guest_call(ctx, K_QOPC_Enemy_GetS16_32C, p);
            const f32 hpf = qop_int_to_f32(ctx, sp + QOPC_STK_HP_TMP_A, (u32)(s32)(s16)hp);
            const u32 maxhp = guest_call(ctx, K_QOPC_Obj_GetMaxHP, p);
            const f32 maxf = qop_int_to_f32(ctx, sp + QOPC_STK_HP_TMP_B, (u32)(s32)(s16)maxhp);
            const f32 ratio = hpf / maxf;
            if (ratio < limit) result = 1;
        }
    }
    g_w32(ctx, qop_reg_addr_raw(ctx, reg), result);
    port_frame_leave(ctx, 0x40);
}

/* ====================================================================================
 * Cards and particles
 * ==================================================================================== */

/* PSO3_QOp_F94D_give_or_take_card (0x80107AF4, 33 instructions): r3 = first of two registers
 * { card id (s16), amount }. Amount >= 0 adds the card to the player's battle stats, negative
 * removes it (and resyncs the card slots of the local player). The stats record is unscrambled
 * for the edit and scrambled again afterwards. */
void port_QOp_F94D_give_or_take_card(CPUState* ctx) {
    const u32 idx = ctx->gpr[3];
    const u32 card = qop_reg(ctx, idx);
    const u32 amount = qop_reg(ctx, idx + 1);
    const u32 stats = guest_call(ctx, K_QOPC_GetBattleStats, 0);
    if (stats != 0) {
        guest_call(ctx, K_QOPC_Stats_Unscramble, stats);
        if ((s32)amount >= 0) {
            guest_call(ctx, K_QOPC_CardCount_Add, stats, (u32)(s32)(s16)card);
        } else {
            guest_call(ctx, K_QOPC_CardCount_Remove, stats, (u32)(s32)(s16)card);
            guest_call(ctx, K_QOPC_Stats_SyncCardSlots, g_u32(ctx, K_QOPC_LocalPlayer));
        }
        guest_call(ctx, K_QOPC_Stats_Scramble, stats);
    }
}

/* shared body of F94C / CD: particle at an existing object (player or field object) plus a height
 * offset. r3 = first of four registers { particle id (s16), param, object id (u16), dy (s32 -> f32) }.
 * Frame 0x40: vec3 at +8, int->float temp at +0x18. `or_flags` = F94C also ORs 0x40 into the
 * new particle's +0x2C. */
static void qop_particle_at_object(CPUState* ctx, int or_flags) {
    const u32 idx = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 particle = qop_reg(ctx, idx);
    const u32 param = qop_reg(ctx, idx + 1);
    const u32 obj_id = qop_reg(ctx, idx + 2);
    const u32 dy_raw = qop_reg(ctx, idx + 3);
    const f32 dy = qop_int_to_f32(ctx, sp + QOPC_STK_CVT_X, dy_raw);
    const u32 obj = guest_call(ctx, K_QOPC_FieldObj_FindById, obj_id & 0xFFFFu);
    if (obj != 0) {
        guest_call(ctx, K_QOPC_Vec3_Copy, sp + QOPC_STK_VEC_X, obj + QOPC_FIELDOBJ_POS);
        qop_w_f32(ctx, sp + QOPC_STK_VEC_Y, g_f32(ctx, sp + QOPC_STK_VEC_Y) + dy);
        const u32 pc = guest_call(ctx, K_QOPC_Particle_NewById, sp + QOPC_STK_VEC_X, (u32)(s32)(s16)particle, 0, param);
        if (or_flags && pc != 0) guest_call(ctx, K_QOPC_Object_Or2c, pc, QOPC_PARTICLE_FLAG_OR);
    }
    port_frame_leave(ctx, 0x40);
}

/* PSO3_QOp_F94C_player_effect_nc (0x80107B78, 54 instructions): particle at an object, with
 * flag 0x40 or'd into the particle afterwards. */
void port_QOp_F94C_player_effect_nc(CPUState* ctx) { qop_particle_at_object(ctx, 1); }

/* PSO3_QOp_CD_particle_id (0x80107C50, 50 instructions): same without the flag or. */
void port_QOp_CD_particle_id(CPUState* ctx) { qop_particle_at_object(ctx, 0); }

/* shared body of F94B / C0: particle at an explicit position. r3 = first of five registers
 * { x, y, z (s32 -> f32), particle id (s16), param }. Frame 0x30: vec3 at +8, temps at +0x18..+0x2C. */
static void qop_particle_at_pos(CPUState* ctx, int or_flags) {
    const u32 idx = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 x = qop_reg(ctx, idx);
    const u32 y = qop_reg(ctx, idx + 1);
    const u32 z = qop_reg(ctx, idx + 2);
    const u32 particle = qop_reg(ctx, idx + 3);
    const u32 param = qop_reg(ctx, idx + 4);
    qop_w_f32(ctx, sp + QOPC_STK_VEC_X, qop_int_to_f32(ctx, sp + QOPC_STK_CVT_X, x));
    qop_w_f32(ctx, sp + QOPC_STK_VEC_Y, qop_int_to_f32(ctx, sp + QOPC_STK_CVT_Y, y));
    qop_w_f32(ctx, sp + QOPC_STK_VEC_Z, qop_int_to_f32(ctx, sp + QOPC_STK_CVT_Z, z));
    const u32 pc = guest_call(ctx, K_QOPC_Particle_NewById, sp + QOPC_STK_VEC_X, (u32)(s32)(s16)particle, 0, param);
    if (or_flags && pc != 0) guest_call(ctx, K_QOPC_Object_Or2c, pc, QOPC_PARTICLE_FLAG_OR);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_QOp_F94B_particle_effect_nc (0x80107D18, 53 instructions): with the flag-or. */
void port_QOp_F94B_particle_effect_nc(CPUState* ctx) { qop_particle_at_pos(ctx, 1); }

/* PSO3_QOp_C0_particle (0x80107DEC, 49 instructions): without the flag-or. */
void port_QOp_C0_particle(CPUState* ctx) { qop_particle_at_pos(ctx, 0); }

/* PSO3_QOp_F8F3_particle2 (0x80107EB0, 31 instructions): args[0] = first of three f32 registers
 * (UNMASKED index) holding the position, args[1] = particle id (not sign-reduced), args[2] =
 * float, converted with fctiwz to the particle's param. Frame 0x20: vec3 at +8, the fctiwz result
 * as a double at +0x18 (high word 0xFFF80000, or 0xFFF80001 for a -0.0 -> 0 result). */
void port_QOp_F8F3_particle2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 a0 = qop_arg(ctx, 0);
    const u32 pid = qop_arg(ctx, 1);
    const u32 base = qop_reg_addr_raw(ctx, a0);
    const f32 pf = g_f32(ctx, K_QOPC_Args + 8);
    /* fctiwz of the f32 argument, as the recompiled cpu does it (saturate, NaN -> min) */
    s32 param;
    u32 hi = 0xFFF80000u;
    if (pf != pf) param = (s32)0x80000000;
    else if (pf >= 2147483648.0f) param = 0x7FFFFFFF;
    else if (pf < -2147483648.0f) param = (s32)0x80000000;
    else param = (s32)pf;
    if (param == 0 && (g_u32(ctx, K_QOPC_Args + 8) & 0x80000000u) != 0) hi |= 1u;
    g_w32(ctx, sp + QOPC_STK_VEC_X, g_u32(ctx, base));
    g_w32(ctx, sp + QOPC_STK_FCTIWZ_HI, hi);
    g_w32(ctx, sp + QOPC_STK_FCTIWZ_LO, (u32)param);
    g_w32(ctx, sp + QOPC_STK_VEC_Y, g_u32(ctx, base + 4));
    g_w32(ctx, sp + QOPC_STK_VEC_Z, g_u32(ctx, base + 8));
    const u32 pc = guest_call(ctx, K_QOPC_Particle_NewById, sp + QOPC_STK_VEC_X, pid, 0, (u32)param);
    if (pc != 0) guest_call(ctx, K_QOPC_Object_Or2c, pc, QOPC_PARTICLE_FLAG_OR);
    port_frame_leave(ctx, 0x20);
}

/* ====================================================================================
 * Unused flag / NPC talk / camera
 * ==================================================================================== */

/* PSO3_QOp_75_set_unused_flag_75 (0x80108048, 8 instructions) */
void port_QOp_75_set_unused_flag_75(CPUState* ctx) { guest_call(ctx, K_QOPC_Global5640_Set); }

/* PSO3_QOp_74_clear_unused_flag_74 (0x80108068, 8 instructions) */
void port_QOp_74_clear_unused_flag_74(CPUState* ctx) { guest_call(ctx, K_QOPC_Global5640_Clear); }

/* PSO3_QOp_65_npc_talk_on (0x801080E0, 8 instructions): clear bit 0 of the talk-control word. */
void port_QOp_65_npc_talk_on(CPUState* ctx) { guest_call(ctx, K_QOPC_NpcTalk_On); }

/* PSO3_QOp_64_npc_talk_off (0x80108100, 8 instructions): set bit 1 of the talk-control word. */
void port_QOp_64_npc_talk_off(CPUState* ctx) { guest_call(ctx, K_QOPC_NpcTalk_Off); }

/* PSO3_QOp_81_cam_adj (0x8010814C, 8 instructions) */
void port_QOp_81_cam_adj(CPUState* ctx) { guest_call(ctx, K_QOPC_Camera_SetFlag104); }

/* PSO3_QOp_84_cam_pan (0x8010816C, 47 instructions): r3 = first of five registers
 * { x, y, z (s32 -> f32), a, b }; build the vec3 on the stack (frame 0x30, vec at +8, temps at
 * +0x18..+0x2C) and create the facing-target camera object with (vec, a, b). */
void port_QOp_84_cam_pan(CPUState* ctx) {
    const u32 idx = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 x = qop_reg(ctx, idx);
    const u32 y = qop_reg(ctx, idx + 1);
    const u32 z = qop_reg(ctx, idx + 2);
    const u32 a = qop_reg(ctx, idx + 3);
    const u32 b = qop_reg(ctx, idx + 4);
    qop_w_f32(ctx, sp + QOPC_STK_VEC_X, qop_int_to_f32(ctx, sp + QOPC_STK_CVT_X, x));
    qop_w_f32(ctx, sp + QOPC_STK_VEC_Y, qop_int_to_f32(ctx, sp + QOPC_STK_CVT_Y, y));
    qop_w_f32(ctx, sp + QOPC_STK_VEC_Z, qop_int_to_f32(ctx, sp + QOPC_STK_CVT_Z, z));
    guest_call(ctx, K_QOPC_Camera_FaceTarget, sp + QOPC_STK_VEC_X, a, b);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_QOp_83_cam_zmout (0x80108230, 8 instructions) */
void port_QOp_83_cam_zmout(CPUState* ctx) { guest_call(ctx, K_QOPC_Camera_Reset); }

/* PSO3_QOp_82_cam_zmin (0x80108250, 8 instructions) */
void port_QOp_82_cam_zmin(CPUState* ctx) { guest_call(ctx, K_QOPC_Camera_ProbeAlt); }

/* PSO3_QOp_80_cam_quake (0x80108270, 9 instructions): shake strength 2. */
void port_QOp_80_cam_quake(CPUState* ctx) { guest_call(ctx, K_QOPC_Camera_SetShake, 2); }

/* ====================================================================================
 * NPC AI parameters
 * ==================================================================================== */

/* PSO3_QOp_DF_npc_param (0x801089F0, 129 instructions): args[0] = first of 14 consecutive
 * registers, args[1] = NPC kind. Registers: [0] s16 -> params+0, [1] s16 -> params+2, [2] kind
 * selector 0..13 -> params+4 (u32 flag word from the table below; selector 4..9 and > 13 keep
 * whatever r7 held on entry), [3..8] s32 -> f32 at +8..+0x1C, [9..12] bytes at +0x20..+0x23,
 * [13] s32 -> f32 at +0x24. The block is built on the frame (0x70, params at +8) and passed to
 * AiParams_Copy_Thunk(&params, kind). Selector table: 0->0x40, 1->4, 2->8, 3->0xC0, 10->0xC0,
 * 11->0x84, 12->0x88, 13->0x90. */
void port_QOp_DF_npc_param(CPUState* ctx) {
    const u32 r7_on_entry = ctx->gpr[7];     /* the default of the switch: caller's r7 */
    const u32 sp = port_frame_enter(ctx, 0x70);
    const u32 idx = qop_arg(ctx, 0);
    const u32 kind = qop_arg(ctx, 1);
    u32 flags;
    u32 sel;

    g_w16(ctx, sp + QOPC_NPCP_SHORT0, qop_reg(ctx, idx));
    g_w16(ctx, sp + QOPC_NPCP_SHORT1, qop_reg(ctx, idx + 1));
    sel = qop_reg(ctx, idx + 2);
    flags = r7_on_entry;
    if (sel <= 13) {
        const u32 target = g_u32(ctx, K_QOPC_NpcJumpTab + sel * 4);
        switch (target) {
        case 0x80108A60u: flags = 0x40; break;
        case 0x80108A68u: flags = 0x04; break;
        case 0x80108A70u: flags = 0x08; break;
        case 0x80108A78u: flags = 0xC0; break;
        case 0x80108A80u: flags = 0x84; break;
        case 0x80108A88u: flags = 0x88; break;
        case 0x80108A90u: flags = 0x90; break;
        default: break;                      /* 0x80108A94: leave the register as it was */
        }
    }
    g_w32(ctx, sp + QOPC_NPCP_FLAGS, flags);
    /* six float fields, in the original's order (each int->float temp pair at +0x30 + 8k) */
    qop_w_f32(ctx, sp + QOPC_NPCP_F0, qop_int_to_f32(ctx, sp + QOPC_STK_NPCP_CVT0, qop_reg(ctx, idx + 3)));
    qop_w_f32(ctx, sp + QOPC_NPCP_F1, qop_int_to_f32(ctx, sp + QOPC_STK_NPCP_CVT1, qop_reg(ctx, idx + 4)));
    qop_w_f32(ctx, sp + QOPC_NPCP_F2, qop_int_to_f32(ctx, sp + QOPC_STK_NPCP_CVT2, qop_reg(ctx, idx + 5)));
    qop_w_f32(ctx, sp + QOPC_NPCP_F3, qop_int_to_f32(ctx, sp + QOPC_STK_NPCP_CVT3, qop_reg(ctx, idx + 6)));
    qop_w_f32(ctx, sp + QOPC_NPCP_F4, qop_int_to_f32(ctx, sp + QOPC_STK_NPCP_CVT4, qop_reg(ctx, idx + 7)));
    qop_w_f32(ctx, sp + QOPC_NPCP_F5, qop_int_to_f32(ctx, sp + QOPC_STK_NPCP_CVT5, qop_reg(ctx, idx + 8)));
    g_w8(ctx, sp + QOPC_NPCP_BYTE0, qop_reg(ctx, idx + 9));
    g_w8(ctx, sp + QOPC_NPCP_BYTE1, qop_reg(ctx, idx + 10));
    g_w8(ctx, sp + QOPC_NPCP_BYTE2, qop_reg(ctx, idx + 11));
    g_w8(ctx, sp + QOPC_NPCP_BYTE3, qop_reg(ctx, idx + 12));
    qop_w_f32(ctx, sp + QOPC_NPCP_F6, qop_int_to_f32(ctx, sp + QOPC_STK_NPCP_CVT6, qop_reg(ctx, idx + 13)));
    guest_call(ctx, K_QOPC_AiParams_Copy, sp + QOPC_STK_NPCP_BLOCK, kind);
    port_frame_leave(ctx, 0x70);
}

/* ====================================================================================
 * Message windows
 * ==================================================================================== */

/* close and forget the quest message window (r13-0x5504) when there is one */
static void qop_close_msg_window(CPUState* ctx) {
    const u32 w = g_u32(ctx, K_QOPC_MsgWindow);
    if (w != 0) {
        guest_call(ctx, K_QOPC_Window_Close, w);
        g_w32(ctx, K_QOPC_MsgWindow, 0);
    }
}

/* PSO3_QOp_5E_window_msg_end (0x80108C2C, 18 instructions): close the message window and restore
 * the HUD state (state bits, window preset, shortcut, group editor option). */
void port_QOp_5E_window_msg_end(CPUState* ctx) {
    qop_close_msg_window(ctx);
    guest_call(ctx, K_QOPC_ClearStateBitsB);
    guest_call(ctx, K_QOPC_Window_Preset_B, g_u32(ctx, K_QOPC_LocalPlayer));
    guest_call(ctx, K_QOPC_ShortCut_Clear);
    guest_call(ctx, K_QOPC_GroupEditor_Clear2);
}

/* PSO3_QOp_5C_message_end (0x80108C74, 46 instructions): restore the HUD, then close the message
 * window the script opened, found by the id in r13-0x54E0: ids below 100 are window ids
 * (CloseIfAliveChain directly); otherwise scan the field object registry (CountLow ..
 * CountLow + Global56e0) for the object whose key (u16 id < 0x4000 ? +0x3AC : +0xD4) equals the id
 * and close the window of its u16 id. The scan is bounded by the registry size. */
void port_QOp_5C_message_end(CPUState* ctx) {
    guest_call(ctx, K_QOPC_Window_Preset_B, g_u32(ctx, K_QOPC_LocalPlayer));
    guest_call(ctx, K_QOPC_ShortCut_Clear);
    guest_call(ctx, K_QOPC_GroupEditor_Clear2);
    const s32 id = g_s32(ctx, K_QOPC_MsgId);
    if (id < QOPC_MSG_ID_REGISTRY_MIN) {
        guest_call(ctx, K_QOPC_Window_CloseChain, (u32)id & 0xFFFFu);
        return;
    }
    const s32 first = (s32)guest_call(ctx, K_QOPC_Registry_CountLow);
    const s32 last = first + (s32)guest_call(ctx, K_QOPC_Global_Get56e0);
    for (s32 i = first; i < last; i++) {
        const u32 obj = guest_call(ctx, K_QOPC_Registry_At, (u32)i);
        if (obj == 0) continue;
        const u32 oid = guest_call(ctx, K_QOPC_Field_GetU16_1C, obj) & 0xFFFFu;
        const u32 key = (oid < QOPC_TYPE_REGISTRY_SPLIT)
                            ? guest_call(ctx, K_QOPC_Object_Get3ac, obj)
                            : guest_call(ctx, K_QOPC_Object_GetD4, obj);
        if ((s32)key == id) {
            guest_call(ctx, K_QOPC_Window_CloseChain, oid);
            break;
        }
    }
}

/* PSO3_QOp_D7_close_msg_qb (0x80108DA4, 13 instructions): close the quest-board message window. */
void port_QOp_D7_close_msg_qb(CPUState* ctx) {
    const u32 w = g_u32(ctx, K_QOPC_QbWindow);
    if (w != 0) {
        guest_call(ctx, K_QOPC_Window_Close, w);
        g_w32(ctx, K_QOPC_QbWindow, 0);
    }
}

/* PSO3_QOp_D6_disp_msg_qb (0x80108DD8, 36 instructions): args[0] = text id. Close any old
 * quest-board window, create a new scaled message window at widget position 0x79 with the
 * 8-byte size record from 0x803EFD00 (copied to the frame at +8, frame 0x20), add the text, set the
 * priority to the float at r2-0x6768 and the VM state to 5. */
void port_QOp_D6_disp_msg_qb(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 size0 = g_u32(ctx, K_QOPC_QbSize);
    const u32 size1 = g_u32(ctx, K_QOPC_QbSize + 4);
    g_w32(ctx, sp + QOPC_STK_QB_SIZE0, size0);
    const u32 text = qop_arg(ctx, 0);
    g_w32(ctx, sp + QOPC_STK_QB_SIZE1, size1);
    const u32 old = g_u32(ctx, K_QOPC_QbWindow);
    if (old != 0) {
        guest_call(ctx, K_QOPC_Window_Close, old);
        g_w32(ctx, K_QOPC_QbWindow, 0);
    }
    const u32 pos = guest_call(ctx, K_QOPC_UiLayout_WidgetPos, QOPC_WIDGET_QB_MSG);
    const u32 w = guest_call(ctx, K_QOPC_Window_NewScaled, pos, sp + QOPC_STK_QB_SIZE0);
    g_w32(ctx, K_QOPC_QbWindow, w);
    guest_call(ctx, K_QOPC_Window_AddLine, w, text, 3);
    const f32 prio = g_f32(ctx, K_QOPC_R2 - QOPC_R2_QB_PRIORITY);
    ctx->fpr[1] = prio;
    ctx->ps1[1] = prio;
    guest_call(ctx, K_QOPC_Window_SetPriority, g_u32(ctx, K_QOPC_QbWindow));
    g_w32(ctx, K_QOPC_VmState, 5);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_QOp_5A_window_msg (0x80108E68, 27 instructions): args[0] = text id. Close the old message
 * window (the stored pointer is NOT cleared here, it is overwritten below), create the quest
 * message window, add the text, VM state := 4, then set state bit 2, the main-menu preset,
 * the shortcut and the group editor option. */
void port_QOp_5A_window_msg(CPUState* ctx) {
    const u32 text = qop_arg(ctx, 0);
    const u32 old = g_u32(ctx, K_QOPC_MsgWindow);
    if (old != 0) guest_call(ctx, K_QOPC_Window_Close, old);
    const u32 w = guest_call(ctx, K_QOPC_MsgQuest_Create);
    g_w32(ctx, K_QOPC_MsgWindow, w);
    guest_call(ctx, K_QOPC_Window_AddLineEntry, w, text, 3);
    g_w32(ctx, K_QOPC_VmState, 4);
    guest_call(ctx, K_QOPC_SetStateBit2);
    guest_call(ctx, K_QOPC_Preset_8045af18_Thk, g_u32(ctx, K_QOPC_LocalPlayer));
    guest_call(ctx, K_QOPC_ShortCut_Set);
    guest_call(ctx, K_QOPC_GroupEditor_Set2);
}

/* ====================================================================================
 * Sound / fades
 * ==================================================================================== */

/* PSO3_QOp_55_bgm (0x80108ED4, 14 instructions): args[0] = index into the ADX file name table;
 * start that file. HOST SIDE: starts streamed audio. */
void port_QOp_55_bgm(CPUState* ctx) {
    const u32 name = g_u32(ctx, K_QOPC_BgmTable + qop_arg(ctx, 0) * 4);
    guest_call(ctx, K_QOPC_Adx_StartFile, name);
}

/* PSO3_QOp_54_sound_effect (0x80108F0C, 18 instructions): args[0] = index into the sound effect
 * id table; play it with no position / no params. HOST SIDE: plays a sound. */
void port_QOp_54_sound_effect(CPUState* ctx) {
    const u32 se = g_u32(ctx, K_QOPC_SeTable + qop_arg(ctx, 0) * 4);
    guest_call(ctx, K_QOPC_SE_Play, se, 0, 0, 0);
}

/* PSO3_QOp_53_fadeout (0x80108F54, 11 instructions): fade mode 2, VM state := 8. */
void port_QOp_53_fadeout(CPUState* ctx) {
    guest_call(ctx, K_QOPC_State_SetMode2, 0);
    g_w32(ctx, K_QOPC_VmState, 8);
}

/* PSO3_QOp_52_fadein (0x80108F80, 11 instructions): fade mode 1, VM state := 8. */
void port_QOp_52_fadein(CPUState* ctx) {
    guest_call(ctx, K_QOPC_State_SetMode1, 0);
    g_w32(ctx, K_QOPC_VmState, 8);
}

/* ====================================================================================
 * Call stack and jumps
 * ==================================================================================== */

/* PSO3_QOp_45_stack_popm (0x801091D8, 21 instructions): r3 = first register, r4 = count (signed);
 * pop `count` values and store them from the register (first + count - 1) downwards. */
void port_QOp_45_stack_popm(CPUState* ctx) {
    s32 count = (s32)ctx->gpr[4];
    u32 reg = (ctx->gpr[3] + ctx->gpr[4]) & 0xFFu;
    while (count > 0) {
        const u32 v = guest_call(ctx, K_QOPC_Stack_Pop);
        reg = reg - 1;
        qop_set_reg(ctx, reg, v);
        count--;
    }
}

/* PSO3_QOp_44_stack_pushm (0x8010922C, 21 instructions): r3 = first register, r4 = count
 * (signed); push registers first .. first + count - 1 in order. */
void port_QOp_44_stack_pushm(CPUState* ctx) {
    u32 reg = ctx->gpr[3];
    const s32 count = (s32)ctx->gpr[4];
    for (s32 i = 0; i < count; i++) {
        guest_call(ctx, K_QOPC_Array_Append, qop_reg(ctx, reg));
        reg++;
    }
}

/* PSO3_QOp_43_stack_pop (0x80109280, 14 instructions): r3 = register := pop. */
void port_QOp_43_stack_pop(CPUState* ctx) {
    const u32 reg = ctx->gpr[3];
    const u32 v = guest_call(ctx, K_QOPC_Stack_Pop);
    qop_set_reg(ctx, reg, v);
}

/* PSO3_QOp_42_stack_push (0x801092B8, 11 instructions): push register r3. */
void port_QOp_42_stack_push(CPUState* ctx) {
    guest_call(ctx, K_QOPC_Array_Append, qop_reg(ctx, ctx->gpr[3]));
}

/* PSO3_QOp_41_switch_call (0x801092E4, 18 instructions): r3 = register holding the case,
 * r4 = case count (u8), r5 = u16 label array (script address). When 0 <= case < count call
 * label[case] (opcode 29). */
void port_QOp_41_switch_call(CPUState* ctx) {
    const s32 v = (s32)qop_reg(ctx, ctx->gpr[3]);
    const u32 count = ctx->gpr[4] & 0xFFu;
    const u32 table = ctx->gpr[5];
    if (v < (s32)count && v >= 0)
        guest_call(ctx, K_QOPC_QOp_29_call, g_u16(ctx, table + (u32)v * 2));
}

/* PSO3_QOp_40_switch_jmp (0x8010932C, 18 instructions): same as 41 but jumps (opcode 28). */
void port_QOp_40_switch_jmp(CPUState* ctx) {
    const s32 v = (s32)qop_reg(ctx, ctx->gpr[3]);
    const u32 count = ctx->gpr[4] & 0xFFu;
    const u32 table = ctx->gpr[5];
    if (v < (s32)count && v >= 0)
        guest_call(ctx, K_QOPC_QOp_28_jmp, g_u16(ctx, table + (u32)v * 2));
}

/* script position := label table entry of a 16-bit label index */
static void qop_goto_label(CPUState* ctx, u32 label) {
    g_w32(ctx, K_QOPC_ScriptPos, g_u32(ctx, g_u32(ctx, K_QOPC_LabelsPtr) + ((label << 2) & 0x3FFFCu)));
}

/* PSO3_QOp_2B_jmp_off (0x801096E4, 20 instructions): r3 = label, r4 = count (u8), r5 -> `count`
 * register indices (bytes). Jump when ALL listed registers are zero (count 0 also jumps). */
void port_QOp_2B_jmp_off(CPUState* ctx) {
    u32 count = ctx->gpr[4];
    u32 list = ctx->gpr[5];
    u32 all_zero = 1;
    while ((count & 0xFFu) != 0) {
        const u32 reg = g_u8(ctx, list);
        count--;
        list++;
        all_zero &= (qop_reg(ctx, reg) == 0) ? 1u : 0u;
    }
    if (all_zero != 0) qop_goto_label(ctx, ctx->gpr[3]);
}

/* PSO3_QOp_2A_jmp_on (0x80109734, 16 instructions): same, but jump only when ALL listed
 * registers are non-zero (stops at the first zero one). */
void port_QOp_2A_jmp_on(CPUState* ctx) {
    u32 count = ctx->gpr[4] & 0xFFu;
    u32 list = ctx->gpr[5];
    while (count != 0) {
        const u32 reg = g_u8(ctx, list);
        list++;
        if (qop_reg(ctx, reg) == 0) return;
        count--;
    }
    qop_goto_label(ctx, ctx->gpr[3]);
}

/* PSO3_QOp_29_call (0x80109774, 16 instructions): r3 = label; push the script position on the
 * call stack and jump to the label. */
void port_QOp_29_call(CPUState* ctx) {
    const u32 label = ctx->gpr[3];
    guest_call(ctx, K_QOPC_Array_Append, g_u32(ctx, K_QOPC_ScriptPos));
    qop_goto_label(ctx, label);
}

/* PSO3_QOp_01_ret (0x80109BF4, 20 instructions): with a non-empty call stack (depth > 0) pop the
 * return position into the script position; otherwise end the script (VM state := 2). */
void port_QOp_01_ret(CPUState* ctx) {
    if ((s32)g_u32(ctx, K_QOPC_StackDepth) > 0) {
        const u32 pos = guest_call(ctx, K_QOPC_Stack_Pop);
        g_w32(ctx, K_QOPC_ScriptPos, pos);
    } else {
        g_w32(ctx, K_QOPC_VmState, 2);
    }
}

/* ====================================================================================
 * Global (quest-wide) flags
 * ==================================================================================== */

/* PSO3_QOp_17_gget (0x80109998, 23 instructions): r3 = flag id (u16), r4 = register := flag value. */
void port_QOp_17_gget(CPUState* ctx) {
    const u32 dst = ctx->gpr[4];
    const u32 set = guest_call(ctx, K_QOPC_GFlag_Test, ctx->gpr[3] & 0xFFFFu);
    qop_set_reg(ctx, dst, set != 0 ? 1u : 0u);
}

/* PSO3_QOp_16_glet (0x801099F4, 17 instructions): r3 = flag id (u16), r4 = register; set the flag
 * when the register is non-zero, else clear it. */
void port_QOp_16_glet(CPUState* ctx) {
    const u32 id = ctx->gpr[3] & 0xFFFFu;
    if (qop_reg(ctx, ctx->gpr[4]) != 0) guest_call(ctx, K_QOPC_GFlag_Set, id);
    else guest_call(ctx, K_QOPC_GFlag_Clear, id);
}

/* PSO3_QOp_15_grev (0x80109A38, 19 instructions): r3 = flag id (u16); toggle the flag. */
void port_QOp_15_grev(CPUState* ctx) {
    const u32 id = ctx->gpr[3] & 0xFFFFu;
    if (guest_call(ctx, K_QOPC_GFlag_Test, id) != 0) guest_call(ctx, K_QOPC_GFlag_Clear, id);
    else guest_call(ctx, K_QOPC_GFlag_Set, id);
}

/* PSO3_QOp_14_gclear (0x80109A84, 9 instructions): r3 = flag id (u16). */
void port_QOp_14_gclear(CPUState* ctx) { guest_call(ctx, K_QOPC_GFlag_Clear, ctx->gpr[3] & 0xFFFFu); }

/* PSO3_QOp_13_gset (0x80109AA8, 9 instructions): r3 = flag id (u16). */
void port_QOp_13_gset(CPUState* ctx) { guest_call(ctx, K_QOPC_GFlag_Set, ctx->gpr[3] & 0xFFFFu); }

/* ====================================================================================
 * Threads
 * ==================================================================================== */

/* PSO3_QOp_B1_thread_stg (0x80109B94, 9 instructions): r3 (u16) = trigger; spawn a quest thread
 * for it. */
void port_QOp_B1_thread_stg(CPUState* ctx) { guest_call(ctx, K_QOPC_Thread_Spawn, ctx->gpr[3] & 0xFFFFu); }

/* PSO3_QOp_04_thread (0x80109BB8, 9 instructions): r3 (u16) = script entry; create a thread. */
void port_QOp_04_thread(CPUState* ctx) { guest_call(ctx, K_QOPC_Thread_Create, ctx->gpr[3] & 0xFFFFu); }
