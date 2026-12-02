/* qopb.c - readable ports of 73 quest-VM opcode handlers (PSO3_QOp_*)
 * (0x80102808 .. 0x80105678). See port.h for the rules of a port.
 *
 * A quest-script handler is entered by the VM dispatcher with its decoded operands in r3, r4, ...
 * Two kinds of operand exist:
 *   - a register operand: r3 is the INDEX of a quest-VM register; the registers are a u32[256]
 *     array reached through the pointer at r13 - 0x5508 (an index is wrapped with (i << 2) & 0x3FC,
 *     i.e. i & 0xFF, at every access, and "register i+1" is the next index, again wrapped);
 *   - an immediate operand: the handler reads it from the operand words at 0x804A6438 (word 0, word 1).
 * Most handlers fetch a few operands, test or set a flag, call one helper and store a result into a
 * register. The handlers here never loop except the fixed 12-slot player scan of F883.
 * Every address constant is file-local (static const) so other drafts may define the same names. */
#include "port.h"

/* ---- quest VM state ---- */
static const u32 K_VmRegsPtr = 0x80581F20u - 0x5508u;  /* r13 = 0x80581F20 */
#define UNUSED_MARK  /* u32 -> the quest-VM register file (u32[256]) */
static const u32 K_QopArgs  = G_ARG_SLOTS;             /* the immediate operand words of the current opcode */
static const u32 K_BaRules  = G_BA_RULES;             /* the Battle-Arena rules block (0x2C bytes, F811 clears it) */
static const u32 K_ShrinkName = G_SHRINK_NAME;           /* 16-byte job-name buffer filled by F882 */
static const u32 K_LocalSlot = 0x80581F20u - 0x5BB8u;  /* s32: the local player's slot number */
static const u32 K_UiParent = 0x80581F20u - 0x506Cu;   /* u32: owner object handed to the award-item UI constructors */
static const u32 K_Task1Parent = 0x80581F20u - 0x5054u;/* u32: parent task passed to TQuestBgmCtrl_Ctor */
static const u32 K_AwardOkWin  = 0x80581F20u - 0x54C8u;/* u32 -> the "item OK" window object (F86C) */
static const u32 K_AwardSelect = 0x80581F20u - 0x54CCu;/* u32 -> the item-name select object (F866) */
static const u32 K_AwardEntry  = 0x80581F20u - 0x54D0u;/* u32 -> the item-name entry object (F865) */
static const u32 K_AwardState  = 0x80581F20u - 0x54E8u;/* u32: award-item UI state (9 name, 0xA select, 0xB ok) */
static const u32 K_AwardRegIdx = 0x80581F20u - 0x54F8u;/* u8: register index the OK window answers into */
static const u32 K_FlagBuf     = 0x80581F20u - 0x54BCu;/* u32: the 4-byte flag buffer (serial number / event flag word) */
static const u32 K_ImageBuf    = 0x80581F20u - 0x5ED0u;/* u32 -> scratch buffer for decompressed image data (F8EE) */
static const u32 K_StrSomeone  = G_QOPC_R2 - 0x6798u;/* the string F8AF compares the global text against */
static const u32 K_ConstRandScale = G_QOPC_R2 - 0x6774u; /* f32 scale applied to rand() in F89A */
static const u32 K_BaFloorTable = 0x803F0000u - 0x2F8u;/* u32[18]: ring-buffer sizes by Battle-Arena floor (F810) */
static const u32 K_BaRingBuf   = 0x804B0000u - 0x60E0u;/* the ring buffer F810 initialises */
static const u32 K_CharVisualDst = G_CHAR_VISUAL_DST;        /* the NPC visual block F841 fills */

/* ---- game functions called from here ---- */
static const u32 K_rand                = SDK_rand; /* () -> int */
static const u32 K_strcmp              = SDK_strcmp; /* (a, b) */
static const u32 K_strncpy             = SDK_strncpy; /* (dst, src, n) */
static const u32 K_memset              = SDK_memset; /* (p, byte, n) */
static const u32 K_memmove             = SDK_memmove; /* (dst, src, n) */
static const u32 K_MemCopy             = PSO3_Nj_MemCopy_8038CED4; /* (dst, src, n) */
static const u32 K_Global_Get4f64      = PSO3_Global_Get4f64; /* () -> u32 pointer (text) */
static const u32 K_FieldObjCountLow    = PSO3_FieldObjRegistry_CountLow; /* () -> count */
static const u32 K_GetCurrentGameData  = PSO3_GetCurrentGameData; /* (id) -> game data object */
static const u32 K_TObjPlayer_GetBySlot = PSO3_TObjPlayer_GetBySlot_800D7910; /* (slot) -> player object or 0 */
static const u32 K_IsState324Eq2       = PSO3_TObjPlayer_IsState324Eq2; /* (player) -> 1 when s16 +0x324 == 2 */
static const u32 K_Object_SetFloat8    = PSO3_Object_SetFloat8; /* (obj + 0x5B0, f1) */
static const u32 K_SysState_Get5404    = PSO3_SysState_Get5404; /* () -> save/system block pointer (event flags at +0x10) */
static const u32 K_Serial_GetKeyA      = PSO3_Serial_GetKeyA;
static const u32 K_Serial_GetKeyB      = PSO3_Serial_GetKeyB;
static const u32 K_Global_GetOffseted  = PSO3_Global_GetOffseted; /* (n) -> pointer into the quest's data blob */
static const u32 K_ByteSwap32InPlace_C = PSO3_ByteSwap32InPlace_ThunkC; /* (p) swap 12 words of a record */
static const u32 K_TextSlot_SetAll3    = PSO3_TextSlot_SetAll3Global; /* (rec) */
static const u32 K_BattleParam_SwapMovement = PSO3_BattleParam_SwapMovement; /* (rec) */
static const u32 K_TextSlot_SetAll2    = PSO3_TextSlot_SetAll2Global; /* (rec) */
static const u32 K_BattleParam_SwapResist = PSO3_BattleParam_SwapResist; /* (rec) */
static const u32 K_TextSlot_SetAll1    = PSO3_TextSlot_SetAll1Global; /* (rec) */
static const u32 K_BattleParam_SwapAttack = PSO3_BattleParam_SwapAttack; /* (rec) */
static const u32 K_TextSlot_SetAll0    = PSO3_TextSlot_SetAll0Global; /* (rec) */
static const u32 K_Global_Set5df4      = PSO3_Global_Set5df4; /* (value) */
static const u32 K_Audio_PauseIfPlaying = PSO3_Audio_PauseIfPlaying;
static const u32 K_Adx_Pause_Thunk     = PSO3_Adx_Pause_Thunk;
static const u32 K_PRS_Decompress      = PSO3_PRS_Decompress; /* (src, dst) */
static const u32 K_Nj_LoadTextureFromMemory = PSO3_Nj_LoadTextureFromMemory; /* (data, size) */
static const u32 K_Object_GetB0Bit3    = PSO3_Object_GetB0Bit3; /* (obj) */
static const u32 K_QuestList_GetEntryThunk = PSO3_QuestList_GetEntry_Thunk; /* (flags) -> name string */
static const u32 K_TOMineTrap_SetGlobalRadius = PSO3_TOMineTrap_SetGlobalRadius; /* (f1) */
static const u32 K_TOMineTrap_SetFriendlyFire = PSO3_TOMineTrap_SetFriendlyFire; /* (flag) */
static const u32 K_TOMineTrap_SetGlobalDamage = PSO3_TOMineTrap_SetGlobalDamage; /* (flag) */
static const u32 K_NewDeferredFlagTask = PSO3_TObjPlayer_NewDeferredFlagTask; /* (player) */
static const u32 K_Lobby_GetObject     = PSO3_Lobby_GetObject; /* () -> lobby object */
static const u32 K_Player_SubFromStat20 = PSO3_Player_SubFromStat20; /* (player, amount) -> 1 when enough was there */
static const u32 K_Bits32_Set_Thunk3   = PSO3_Bits32_Set_Thunk3; /* (player + 0x428) */
static const u32 K_ClearBit2At10       = PSO3_TObjPlayer_ClearBit2At10; /* (player + 0x428) */
static const u32 K_ItemOKWindow_Create = PSO3_TObjItemOKWindow_Create; /* (parent) -> object */
static const u32 K_ItemNameSelect_Create = PSO3_TObjItemNameSelect_Create; /* (parent) -> object */
static const u32 K_ItemNameEntry_Create = PSO3_TObjItemNameEntry_Create; /* (parent) -> object */
static const u32 K_ItemDropSub_Create  = PSO3_TItemDropSub_Create; /* (value) */
static const u32 K_Get3E0              = PSO3_TObjPlayer_Get3E0; /* (player) -> u32 at +0x3E0 */
static const u32 K_Vec3_DistSq         = PSO3_Vec3_DistSq; /* (a, b) -> f1 */
static const u32 K_ItemSlot1_Get       = PSO3_TObjFieldBase_GetItemSlot1; /* (player) -> slot item (the mag) */
static const u32 K_Mag_GetDef          = PSO3_TItemMag_GetDef; /* (mag) */
static const u32 K_Mag_GetPow          = PSO3_TItemMag_GetPow;
static const u32 K_Mag_GetDex          = PSO3_TItemMag_GetDex;
static const u32 K_Mag_GetMind         = PSO3_TItemMag_GetMind;
static const u32 K_ItemMenuCtrl_Create = PSO3_TItemMenuCtrl_Create; /* (flags) */
static const u32 K_Scene_GetCurrentThunk = PSO3_Scene_GetCurrent_Thunk; /* (player) */
static const u32 K_Global_Clear5384    = PSO3_Global_Clear5384;
static const u32 K_Global_Set5384One   = PSO3_Global_Set5384One;
static const u32 K_Global_Clear5618    = PSO3_Global_Clear5618;
static const u32 K_Global_Set5618One   = PSO3_Global_Set5618One;
static const u32 K_Global_Set5388      = PSO3_Global_Set5388; /* (value) */
static const u32 K_Global_Set79bc      = PSO3_Global_Set79bc; /* (value) */
static const u32 K_Return3E6           = PSO3_TObjPlayer_Return3E6; /* () -> 0x3E6 */
static const u32 K_CharVisual_Copy     = PSO3_CharVisual_Copy; /* (dst, src) */
static const u32 K_Global_Set56e4One   = PSO3_Global_Set56e4One;
static const u32 K_Nop_dd974           = PSO3_TPlyOnCountOver_Nop_dd974; /* (p) -> p, does nothing */
static const u32 K_Vec3_Copy_ThunkQ    = PSO3_Vec3_Copy_ThunkQ; /* (dst, src) */
static const u32 K_TSwitch_TestForSceneBool = PSO3_TSwitch_TestForSceneBool; /* (switch u16, scene s16) -> bool */
static const u32 K_TSwitch_CheckForScene = PSO3_TSwitch_CheckForScene; /* (switch u16) -> bool */
static const u32 K_Object_SetHalf11a   = PSO3_Object_SetHalf11a; /* (player, value) */
static const u32 K_StackCount_GetS16_11A = PSO3_TItemStackCount_GetS16_11A; /* (player) -> s16 */
static const u32 K_RingBuffer_Init     = PSO3_RingBuffer_Init; /* (ring, size, 0) */
static const u32 K_Table69e8_SetType   = PSO3_Table69e8_SetType; /* (type s16, index, a, b, c) */
static const u32 K_Global_Set5434      = PSO3_Global_Set5434; /* (flag) */
static const u32 K_ActiveList12_Count  = PSO3_ActiveList12_Count; /* () -> count */
static const u32 K_Heap_Alloc          = PSO3_Heap_Alloc_80134514; /* (size) */
static const u32 K_QuestBgmCtrl_Ctor   = PSO3_TQuestBgmCtrl_Ctor; /* (obj, parent) */
static const u32 K_Global_Clear7ac0    = PSO3_Global_Clear7ac0;
static const u32 K_Global_Set7ac0One   = PSO3_Global_Set7ac0One;
static const u32 K_ClearCardEventData  = PSO3_ClearCardEventData; /* (rec) clears a 0x14-byte record */
static const u32 K_Mode_GetVariantWithClearCardEvent = PSO3_Mode_GetVariantWithClearCardEvent; /* (rec, 0) -> found */
static const u32 K_Set_3B0_ThunkA      = PSO3_TObjPlayer_Set_3B0_ThunkA; /* (player) */
static const u32 K_Set_3B0_ThunkB      = PSO3_TObjPlayer_Set_3B0_ThunkB; /* (player) */
static const u32 K_Vec3_Copy_ThunkR    = PSO3_Vec3_Copy_ThunkR; /* (dst, src) */
static const u32 K_GetPosPtr           = PSO3_TObjFieldBase_GetPosPtr; /* (player) -> player + 0x38 */

/* ---- player object fields (offsets from TObjPlayer) ---- */
enum {
    PL_CLASS_FLAGS  = 0x890, /* u32: race/gender/class bits (see F87A/F879) and the job id used by F882 */
    PL_TECH_BITS    = 0x428, /* the word group F878/F877 set/clear bit 2 of (at +0x10) */
    PL_CAMERA_1     = 0x5C8, /* vec3 set by F83A */
    PL_CAMERA_2     = 0x5D4, /* vec3 set by F83B */
    PL_SHRINK_SIZE  = 0x5B0, /* the float object F8A7 sets */
    PLAYER_POS       = 0x38   /* f32[3] world position (x, y, z) */
};

/* ---- class-flag bits of PL_CLASS_FLAGS (F879 / F87A) ---- */
enum {
    CLS_GENDER_0 = 0x01, CLS_GENDER_1 = 0x02,                    /* F879: first / second gender value */
    CLS_GRP1_0 = 0x04, CLS_GRP1_1 = 0x08, CLS_GRP1_2 = 0x10,    /* F87A: first class group, values 0..2 */
    CLS_GRP2_0 = 0x20, CLS_GRP2_1 = 0x40, CLS_GRP2_2 = 0x80     /* F87A: second class group, values 0..2 */
};

/* ---- system block (PSO3_SysState_Get5404) event-flag area ---- */
enum {
    SYS_EVENT_FLAGS     = 0x10,   /* event flags start here; the offset operand is added to it */
    EVENT_FLAG32_LIMIT  = 0xFD,   /* 32-bit flag offsets must be below this */
    EVENT_FLAG16_LIMIT  = 0xFF,   /* 16-bit flag offsets must be below this */
    EVENT_FLAG8_LIMIT   = 0x100   /* byte flag offsets must be below this */
};

/* ---- Battle-Arena rules block (K_BaRules) and floor table ---- */
enum {
    BA_RULES_SIZE       = 0x2C,   /* bytes, cleared by F811 */
    BA_RULES_CHAR_LEVEL = 0x20,   /* u32 set by F871 */
    BA_FLOOR_COUNT      = 18,     /* words in the floor table */
    BA_LAST_FLOOR       = 0x11    /* highest valid floor index */
};

/* ---- award-item UI states stored in K_AwardState ---- */
enum { AWARD_STATE_NAME = 9, AWARD_STATE_SELECT = 0xA, AWARD_STATE_OK = 0xB };

/* ---- misc sizes / offsets ---- */
enum {
    LOBBY_BLOCK_END     = 0x10000,   /* F87C reads the guild-card-file creation time this far ... */
    LOBBY_GC_TIME_BELOW = 0x1D7C,    /* ... minus this, from the lobby object */
    BGM_CTRL_SIZE       = 0x1C       /* bytes allocated for TQuestBgmCtrl */
};

/* ---- stack slots (offsets from the port frame's sp) ---- */
enum {
    STK_BUF         = 8,     /* scratch buffer: flag word / copied record / fixed-camera target vec3 */
    STK_EYE         = 0x14,  /* F1: fixed-camera eye vec3 */
    STK_CAM_NEW     = 8,     /* F83A/F83B: new camera vec3 (x at +0, y at +4, z at +8) */
    STK_CAM_NEW_Y   = 0xC,
    STK_CAM_NEW_Z   = 0x10
};

/* ---- quest-VM helpers ---- */
/* byte offset of register `i` in the register file (the original's rlwinm i, 2, 22, 29) */
static inline u32 vm_off(u32 i) { return (i << 2) & 0x3FCu; }
/* guest address of register `i` (the file pointer is re-read at each access, as the original does) */
static inline u32 vm_reg_addr(CPUState* ctx, u32 i) { return g_u32(ctx, K_VmRegsPtr) + vm_off(i); }
static inline u32 vm_get(CPUState* ctx, u32 i) { return g_u32(ctx, vm_reg_addr(ctx, i)); }
static inline void vm_set(CPUState* ctx, u32 i, u32 v) { g_w32(ctx, vm_reg_addr(ctx, i), v); }

/* int -> single through the frame: the original converts with the 0x43300000 / 0x80000000 bias trick,
 * leaving the double's two words at `at`; the result is the s32 rounded to a single. */
static f32 s32_to_f32_spill(CPUState* ctx, u32 at, u32 v) {
    g_w32(ctx, at, 0x43300000u);
    g_w32(ctx, at + 4, v ^ 0x80000000u);
    return (f32)(s32)v;
}

/* fctiwz of `x`, the double word left at `at` by the original's stfd; returns the low word */
static u32 fctiwz_spill(CPUState* ctx, f64 x, u32 at) {
    union { f64 d; u64 u; } v;
    u64 bits;
    v.d = x;
    if (ppc_fctiw(ctx, x, true, &bits)) v.u = bits;
    g_w32(ctx, at, (u32)(v.u >> 32));
    g_w32(ctx, at + 4, (u32)v.u);
    return (u32)v.u;
}

/* the bit pattern of a single float */
static u32 f32_bits(f32 f) { union { f32 f; u32 u; } x; x.f = f; return x.u; }

/* set the float argument registers f1 (both lanes) */
static void set_fpr(CPUState* ctx, f32 f) { ctx->fpr[1] = f; ctx->ps1[1] = f; }

/* The guest pointer to player slot `slot`, or 0 (PSO3_TObjPlayer_GetBySlot). */
static u32 player_by_slot(CPUState* ctx, u32 slot) { return guest_call(ctx, K_TObjPlayer_GetBySlot, slot); }

/* ==================================================================================== */
/* 0x80102808 PSO3_QOp_F8AF_someone_has_spoken (24 instructions)
 *   r3 dest register. reg[dest] = 0 when the global text equals the fixed string, else 1. */
void port_QOp_F8AF_someone_has_spoken(CPUState* ctx) {
    const u32 dest = ctx->gpr[3];
    const u32 text = guest_call(ctx, K_Global_Get4f64);
    const u32 cmp = guest_call(ctx, K_strcmp, text, K_StrSomeone);
    vm_set(ctx, dest, cmp == 0 ? 0u : 1u);
}

/* 0x8010286C PSO3_QOp_F8AD_get_number_of_players2 (14 instructions)
 *   r3 dest register. reg[dest] = the low-field-object registry count. */
void port_QOp_F8AD_get_number_of_players2(CPUState* ctx) {
    const u32 dest = ctx->gpr[3];
    const u32 n = guest_call(ctx, K_FieldObjCountLow);
    vm_set(ctx, dest, n);
}

/* 0x801028A8 PSO3_QOp_F8AB_get_ba_record (10 instructions)
 *   No operands: the original is only a tail call that returns the current game-data object for
 *   id 0xFFFF (its result stays in r3; nothing is written to a register). */
void port_QOp_F8AB_get_ba_record(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_GetCurrentGameData, 0xFFFFu);
}

/* 0x801028F8 PSO3_QOp_F8A7_set_shrink_size (61 instructions), frame 0x30
 *   r3 register holding a player slot, r4 first of three registers (whole, numerator, denominator).
 *   If the slot has a player whose s16 +0x324 is not 2, sets its shrink-size float (+0x5B0) to
 *   whole + numerator / denominator (just whole when the denominator is not positive). */
void port_QOp_F8A7_set_shrink_size(CPUState* ctx) {
    const u32 slot_reg = ctx->gpr[3], first = ctx->gpr[4];
    u32 sp = port_frame_enter(ctx, 0x30);
    const u32 player = player_by_slot(ctx, vm_get(ctx, slot_reg));
    if (player != 0 && guest_call(ctx, K_IsState324Eq2, player) == 0) {
        const u32 whole = vm_get(ctx, first);
        const u32 num   = vm_get(ctx, first + 1);
        const u32 den   = vm_get(ctx, first + 2);
        f32 size;
        if ((s32)den > 0) {
            const f32 q = s32_to_f32_spill(ctx, sp + 0x10, num) / s32_to_f32_spill(ctx, sp + 0x18, den);
            size = s32_to_f32_spill(ctx, sp + 0x8, whole) + q;
        } else {
            size = s32_to_f32_spill(ctx, sp + 0x20, whole);
        }
        set_fpr(ctx, size);
        guest_call(ctx, K_Object_SetFloat8, player + PL_SHRINK_SIZE);
    }
    port_frame_leave(ctx, 0x30);
}

/* 0x80102C60 PSO3_QOp_F8A4_write_flag_buf_to_event_flags (24 instructions)
 *   r3 register holding an event-flag offset. Copies the 4-byte flag buffer to the system block at
 *   +0x10 + offset when the offset is in [0, 0xFD). */
void port_QOp_F8A4_write_flag_buf_to_event_flags(CPUState* ctx) {
    const s32 off = (s32)vm_get(ctx, ctx->gpr[3]);
    const u32 sys = guest_call(ctx, K_SysState_Get5404);
    if (sys != 0 && off >= 0 && off < EVENT_FLAG32_LIMIT)
        guest_call(ctx, K_MemCopy, sys + (u32)off + SYS_EVENT_FLAGS, K_FlagBuf, 4u);
}

/* 0x80102CC0 PSO3_QOp_F8A3_load_serial_number_to_flag_buf (13 instructions)
 *   Stores serial key A into the flag buffer, or key B when key A is 0. */
void port_QOp_F8A3_load_serial_number_to_flag_buf(CPUState* ctx) {
    u32 key = guest_call(ctx, K_Serial_GetKeyA);
    g_w32(ctx, K_FlagBuf, key);
    if (key == 0) {
        key = guest_call(ctx, K_Serial_GetKeyB);
        g_w32(ctx, K_FlagBuf, key);
    }
    ctx->gpr[3] = key;
}

/* 0x80102DCC PSO3_QOp_F89A_get_random (42 instructions), frame 0x30
 *   r3 first of two registers (minimum, maximum), r4 dest register.
 *   reg[dest] = max(min, trunc(rand() * scale * max)). */
void port_QOp_F89A_get_random(CPUState* ctx) {
    const u32 first = ctx->gpr[3], dest = ctx->gpr[4];
    u32 sp = port_frame_enter(ctx, 0x30);
    const s32 minv = (s32)vm_get(ctx, first);
    const u32 maxv = vm_get(ctx, first + 1);
    const u32 r = guest_call(ctx, K_rand);
    const f32 rf = s32_to_f32_spill(ctx, sp + 8, r);
    const f32 scale = g_f32(ctx, K_ConstRandScale);
    const f32 t = scale * rf;
    const f32 m = s32_to_f32_spill(ctx, sp + 0x10, maxv);
    const f32 v = m * t;
    s32 res = (s32)fctiwz_spill(ctx, (f64)v, sp + 0x18);
    if (res < minv) res = minv;
    vm_set(ctx, dest, (u32)res);
    port_frame_leave(ctx, 0x30);
}

/* 0x80102EB4 PSO3_QOp_F897_get_eventflag32 (32 instructions), frame 0x20
 *   r3 register holding the flag offset, r4 dest register. reg[dest] = the 32-bit event flag word at
 *   system block + 0x10 + offset (0 when no block or the offset is outside [0, 0xFD)). */
void port_QOp_F897_get_eventflag32(CPUState* ctx) {
    const u32 off_reg = ctx->gpr[3], dest = ctx->gpr[4];
    u32 sp = port_frame_enter(ctx, 0x20);
    vm_set(ctx, dest, 0);
    const u32 sys = guest_call(ctx, K_SysState_Get5404);
    if (sys != 0) {
        const s32 off = (s32)vm_get(ctx, off_reg);
        if (off >= 0 && off < EVENT_FLAG32_LIMIT) {
            guest_call(ctx, K_memmove, sp + STK_BUF, sys + (u32)off + SYS_EVENT_FLAGS, 4u);
            vm_set(ctx, dest, g_u32(ctx, sp + STK_BUF));
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* 0x80102F34 PSO3_QOp_F896_get_eventflag16 (32 instructions), frame 0x20
 *   As F897 with a 16-bit flag (sign-extended) and offsets in [0, 0xFF). */
void port_QOp_F896_get_eventflag16(CPUState* ctx) {
    const u32 off_reg = ctx->gpr[3], dest = ctx->gpr[4];
    u32 sp = port_frame_enter(ctx, 0x20);
    vm_set(ctx, dest, 0);
    const u32 sys = guest_call(ctx, K_SysState_Get5404);
    if (sys != 0) {
        const s32 off = (s32)vm_get(ctx, off_reg);
        if (off >= 0 && off < EVENT_FLAG16_LIMIT) {
            guest_call(ctx, K_memmove, sp + STK_BUF, sys + (u32)off + SYS_EVENT_FLAGS, 2u);
            vm_set(ctx, dest, (u32)g_s16(ctx, sp + STK_BUF));
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* The four enemy-data setters F895..F892 share one shape: take the quest-blob pointer for operand
 * r3 (PSO3_Global_GetOffseted), copy a record of `words` words to the frame at sp + 8, byte-swap
 * it with `swap`, and hand it to the TextSlot setter `set`. Nothing happens when the blob is 0. */
static void qop_enemy_data(CPUState* ctx, u32 frame, u32 words, u32 swap, u32 set) {
    const u32 idx = ctx->gpr[3];
    u32 sp = port_frame_enter(ctx, frame);
    const u32 src = guest_call(ctx, K_Global_GetOffseted, idx);
    if (src != 0) {
        for (u32 i = 0; i < words; i++) g_w32(ctx, sp + STK_BUF + 4 * i, g_u32(ctx, src + 4 * i));
        guest_call(ctx, swap, sp + STK_BUF);
        guest_call(ctx, set, sp + STK_BUF);
    }
    port_frame_leave(ctx, frame);
}

/* 0x80102FB4 PSO3_QOp_F895_set_enemy_movement_data (23 instructions), frame 0x40
 *   r3 data index. Copies 12 words, swaps them (ThunkC: 6 + 6 words), TextSlot_SetAll3Global. */
void port_QOp_F895_set_enemy_movement_data(CPUState* ctx) {
    qop_enemy_data(ctx, 0x40, 12, K_ByteSwap32InPlace_C, K_TextSlot_SetAll3);
}

/* 0x80103064 PSO3_QOp_F894_set_enemy_resist_data (23 instructions), frame 0x30
 *   r3 data index. Copies 8 words, BattleParam_SwapMovement, TextSlot_SetAll2Global. */
void port_QOp_F894_set_enemy_resist_data(CPUState* ctx) {
    qop_enemy_data(ctx, 0x30, 8, K_BattleParam_SwapMovement, K_TextSlot_SetAll2);
}

/* 0x801030C0 PSO3_QOp_F893_set_enemy_attack_data (23 instructions), frame 0x40
 *   r3 data index. Copies 12 words, BattleParam_SwapResist, TextSlot_SetAll1Global. */
void port_QOp_F893_set_enemy_attack_data(CPUState* ctx) {
    qop_enemy_data(ctx, 0x40, 12, K_BattleParam_SwapResist, K_TextSlot_SetAll1);
}

/* 0x8010311C PSO3_QOp_F892_set_enemy_physical_data (25 instructions), frame 0x30
 *   r3 data index. Copies 9 words, BattleParam_SwapAttack, TextSlot_SetAll0Global. */
void port_QOp_F892_set_enemy_physical_data(CPUState* ctx) {
    qop_enemy_data(ctx, 0x30, 9, K_BattleParam_SwapAttack, K_TextSlot_SetAll0);
}

/* 0x80103180 PSO3_QOp_F891_set_override_enemy_bp_index (11 instructions)
 *   Sets the global enemy battle-param override index to operand word 0. */
void port_QOp_F891_set_override_enemy_bp_index(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Global_Set5df4, g_u32(ctx, K_QopArgs));
}

/* 0x8010341C PSO3_QOp_F88A_get_player_state (132 instructions)
 *   r3 register holding a player slot, r4 dest register. reg[dest] = the number (1..12) of the first
 *   action-mask test that holds for the player, 0 if none or there is no player. */
void port_QOp_F88A_get_player_state(CPUState* ctx) {
    static const struct { u32 fn; u32 state; } tests[12] = {
        { PSO3_TObjPlayer_ActionMaskTest_Thunk4, 1 },  { PSO3_TObjPlayer_ActionMaskTest_Thunk5, 2 },  { PSO3_TObjPlayer_ActionMaskTest_Thunk6, 3 },  { PSO3_TObjPlayer_ActionMaskTest_Thunk7, 4 },
        { PSO3_TObjPlayer_ActionMaskTest_Thunk8, 5 },  { PSO3_TObjPlayer_ActionMaskTest_Thunk9, 6 },  { PSO3_TObjPlayer_ActionMaskTest_Thunk10, 7 },  { PSO3_TObjPlayer_ActionMaskTest_Thunk11, 8 },
        { PSO3_TObjPlayer_ActionMaskTest_Thunk3, 9 },  { PSO3_TObjPlayer_ActionMaskTest_Thunk12, 10 }, { PSO3_TObjPlayer_ActionMaskTest_Thunk13, 11 }, { PSO3_TObjPlayer_ActionMaskTest_Thunk14, 12 },
    };
    const u32 slot_reg = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 player = player_by_slot(ctx, vm_get(ctx, slot_reg));
    u32 state = 0;
    if (player != 0) {
        for (int i = 0; i < 12; i++) {
            if (guest_call(ctx, tests[i].fn, player) != 0) { state = tests[i].state; break; }
        }
    }
    vm_set(ctx, dest, state);
}

/* 0x801037F0 PSO3_QOp_F885_set_eventflag32 (24 instructions), frame 0x20
 *   Operand words: offset, value. Writes the 32-bit value to system block + 0x10 + offset when the
 *   block exists and offset < 0xFD (unsigned). */
void port_QOp_F885_set_eventflag32(CPUState* ctx) {
    const u32 off = g_u32(ctx, K_QopArgs), val = g_u32(ctx, K_QopArgs + 4);
    u32 sp = port_frame_enter(ctx, 0x20);
    g_w32(ctx, sp + STK_BUF, val);
    const u32 sys = guest_call(ctx, K_SysState_Get5404);
    if (sys != 0 && off < EVENT_FLAG32_LIMIT)
        guest_call(ctx, K_MemCopy, sys + off + SYS_EVENT_FLAGS, sp + STK_BUF, 4u);
    port_frame_leave(ctx, 0x20);
}

/* 0x80103850 PSO3_QOp_F8F1_turn_on_bgm_p2 (8 instructions): calls PSO3_Audio_PauseIfPlaying.
 * Host side effect: ADX stream pause calls. */
void port_QOp_F8F1_turn_on_bgm_p2(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Audio_PauseIfPlaying);
}

/* 0x80103870 PSO3_QOp_F8F0_turn_off_bgm_p2 (8 instructions): calls PSO3_Adx_Pause_Thunk.
 * Host side effect: ADX stream pause calls. */
void port_QOp_F8F0_turn_off_bgm_p2(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Adx_Pause_Thunk);
}

/* 0x80103894 PSO3_QOp_F8EE_call_image_data (22 instructions)
 *   Operand words: size, blob index (low 16 bits). Decompresses the quest-blob image into the image
 *   scratch buffer and loads it as a texture. Host side effect: texture upload. */
void port_QOp_F8EE_call_image_data(CPUState* ctx) {
    const u32 size = g_u32(ctx, K_QopArgs);
    const u32 index = g_u32(ctx, K_QopArgs + 4) & 0xFFFFu;
    const u32 blob = guest_call(ctx, K_Global_GetOffseted, index);
    if (blob != 0) {
        guest_call(ctx, K_PRS_Decompress, blob, g_u32(ctx, K_ImageBuf));
        ctx->gpr[3] = guest_call(ctx, K_Nj_LoadTextureFromMemory, g_u32(ctx, K_ImageBuf), size);
    } else {
        ctx->gpr[3] = blob;
    }
}

/* 0x801038EC PSO3_QOp_F8ED_animation_check (21 instructions)
 *   r3 register holding a player slot (low 16 bits), r4 dest register. When the player exists,
 *   reg[dest] = bit 3 (from the LSB, bit 4 counted from 0) of the object's flag word at +0xB0. */
void port_QOp_F8ED_animation_check(CPUState* ctx) {
    const u32 slot_reg = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 player = player_by_slot(ctx, vm_get(ctx, slot_reg) & 0xFFFFu);
    if (player != 0) {
        const u32 bit = guest_call(ctx, K_Object_GetB0Bit3, player);
        vm_set(ctx, dest, bit);
    }
}

/* 0x80103940 PSO3_QOp_F884_set_eventflag16 (24 instructions), frame 0x20
 *   As F885 for a 16-bit value and offset < 0xFF. */
void port_QOp_F884_set_eventflag16(CPUState* ctx) {
    const u32 off = g_u32(ctx, K_QopArgs), val = g_u32(ctx, K_QopArgs + 4);
    u32 sp = port_frame_enter(ctx, 0x20);
    g_w16(ctx, sp + STK_BUF, val);
    const u32 sys = guest_call(ctx, K_SysState_Get5404);
    if (sys != 0 && off < EVENT_FLAG16_LIMIT)
        guest_call(ctx, K_MemCopy, sys + off + SYS_EVENT_FLAGS, sp + STK_BUF, 2u);
    port_frame_leave(ctx, 0x20);
}

/* 0x801039A0 PSO3_QOp_F882_get_pl_job (33 instructions)
 *   r3 register holding a player slot and receiving the result. When the player exists, copies the
 *   quest-list name of its class flags (+0x890) into the 16-byte job-name buffer, terminates it
 *   and sets reg = 1; otherwise reg = 0. (strncpy source may be 0 when no list entry matches.) */
void port_QOp_F882_get_pl_job(CPUState* ctx) {
    const u32 reg = ctx->gpr[3];
    const u32 player = player_by_slot(ctx, vm_get(ctx, reg));
    if (player != 0) {
        const u32 name = guest_call(ctx, K_QuestList_GetEntryThunk, g_u32(ctx, player + PL_CLASS_FLAGS));
        guest_call(ctx, K_strncpy, K_ShrinkName, name, 0xFu);
        g_w8(ctx, K_ShrinkName + 0xF, 0);
        vm_set(ctx, reg, 1);
    } else {
        vm_set(ctx, reg, 0);
    }
}

/* 0x80103AB0 PSO3_QOp_F880_set_trap_damage (37 instructions), frame 0x20
 *   r3 first of three registers (whole, numerator, denominator). Sets the mine-trap global radius to
 *   whole + numerator / denominator as single floats (a zero denominator yields inf / NaN). */
void port_QOp_F880_set_trap_damage(CPUState* ctx) {
    const u32 first = ctx->gpr[3];
    u32 sp = port_frame_enter(ctx, 0x20);
    const u32 whole = vm_get(ctx, first);
    const u32 num   = vm_get(ctx, first + 1);
    const u32 den   = vm_get(ctx, first + 2);
    const f32 n = s32_to_f32_spill(ctx, sp + 0x10, num);
    const f32 d = s32_to_f32_spill(ctx, sp + 0x18, den);
    const f32 w = s32_to_f32_spill(ctx, sp + 0x8, whole);
    set_fpr(ctx, w + n / d);
    guest_call(ctx, K_TOMineTrap_SetGlobalRadius);
    port_frame_leave(ctx, 0x20);
}

/* 0x80103B44 PSO3_QOp_F87F_get_eventflag (25 instructions)
 *   r3 register holding a byte offset, r4 dest register. reg[dest] = the byte at system block + 0x10
 *   + offset when the block exists and offset is in [0, 0x100); otherwise the register is untouched. */
void port_QOp_F87F_get_eventflag(CPUState* ctx) {
    const u32 off_reg = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 sys = guest_call(ctx, K_SysState_Get5404);
    if (sys != 0) {
        const s32 off = (s32)vm_get(ctx, off_reg);
        if (off >= 0 && off < EVENT_FLAG8_LIMIT)
            vm_set(ctx, dest, g_u8(ctx, sys + (u32)off + SYS_EVENT_FLAGS));
    }
}

/* 0x80103BA8 PSO3_QOp_F87E_get_serial_number (21 instructions)
 *   r3 dest register. reg = serial key A, or key B when A is 0. */
void port_QOp_F87E_get_serial_number(CPUState* ctx) {
    const u32 dest = ctx->gpr[3];
    vm_set(ctx, dest, guest_call(ctx, K_Serial_GetKeyA));
    if (vm_get(ctx, dest) == 0)
        vm_set(ctx, dest, guest_call(ctx, K_Serial_GetKeyB));
}

/* 0x80103BFC PSO3_QOp_F87D_kill_player (14 instructions)
 *   r3 register holding a player slot. If the player exists, queues the deferred "kill" flag task.
 *   Host side effect: allocates a game task. */
void port_QOp_F87D_kill_player(CPUState* ctx) {
    const u32 player = player_by_slot(ctx, vm_get(ctx, ctx->gpr[3]));
    if (player != 0)
        ctx->gpr[3] = guest_call(ctx, K_NewDeferredFlagTask, player);
    else
        ctx->gpr[3] = player;
}

/* 0x80103C34 PSO3_QOp_F87C_get_guild_card_file_creation_time (23 instructions)
 *   r3 dest register. reg = the u32 at lobby object + 0x10000 - 0x1D7C, or 0 without a lobby. */
void port_QOp_F87C_get_guild_card_file_creation_time(CPUState* ctx) {
    const u32 dest = ctx->gpr[3];
    const u32 lobby = guest_call(ctx, K_Lobby_GetObject);
    if (lobby != 0)
        vm_set(ctx, dest, g_u32(ctx, lobby + LOBBY_BLOCK_END - LOBBY_GC_TIME_BELOW));
    else
        vm_set(ctx, dest, 0);
}

/* 0x80103C90 PSO3_QOp_F87B_take_slot_meseta (40 instructions)
 *   r3 first of two registers (slot, amount), r4 dest register. When the player exists, removes the
 *   amount from its stat at +0x20 of the block at +0x2B0 and sets reg[dest] = 1 when it was enough,
 *   else 0. Without a player the original stores 0 into register dest + 1 (not dest) - kept. */
void port_QOp_F87B_take_slot_meseta(CPUState* ctx) {
    const u32 first = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 player = player_by_slot(ctx, vm_get(ctx, first));
    if (player != 0) {
        const u32 ok = guest_call(ctx, K_Player_SubFromStat20, player, vm_get(ctx, first + 1));
        vm_set(ctx, dest, ok != 0 ? 1u : 0u);
    } else {
        vm_set(ctx, (dest & 0xFFu) + 1, 0);
    }
}

/* 0x80103D30 PSO3_QOp_F87A_get_chara_class (80 instructions)
 *   r3 register holding a player slot, r4 first of two dest registers. From the class flags at +0x890:
 *   reg[dest]   = 0 if bit 0x04, 1 if 0x08, 2 if 0x10, else 3;
 *   reg[dest+1] = 0 if bit 0x20, 1 if 0x40, 2 if 0x80, else 3.
 *   Both are 3 when there is no player. */
void port_QOp_F87A_get_chara_class(CPUState* ctx) {
    const u32 slot_reg = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 player = player_by_slot(ctx, vm_get(ctx, slot_reg));
    if (player == 0) {
        vm_set(ctx, dest, 3);
        vm_set(ctx, dest + 1, 3);
        return;
    }
    const u32 f = g_u32(ctx, player + PL_CLASS_FLAGS);
    vm_set(ctx, dest, (f & CLS_GRP1_0) ? 0u : (f & CLS_GRP1_1) ? 1u : (f & CLS_GRP1_2) ? 2u : 3u);
    vm_set(ctx, dest + 1, (f & CLS_GRP2_0) ? 0u : (f & CLS_GRP2_1) ? 1u : (f & CLS_GRP2_2) ? 2u : 3u);
}

/* 0x80103E70 PSO3_QOp_F879_get_gender (40 instructions)
 *   r3 register holding a player slot, r4 dest register. reg[dest] = 0 if class-flag bit 0x01,
 *   1 if 0x02, else 2; 2 when there is no player. */
void port_QOp_F879_get_gender(CPUState* ctx) {
    const u32 slot_reg = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 player = player_by_slot(ctx, vm_get(ctx, slot_reg));
    u32 g = 2;
    if (player != 0) {
        const u32 f = g_u32(ctx, player + PL_CLASS_FLAGS);
        g = (f & CLS_GENDER_0) ? 0u : (f & CLS_GENDER_1) ? 1u : 2u;
    }
    vm_set(ctx, dest, g);
}

/* 0x80103F10 PSO3_QOp_F878_disable_techs (15 instructions)
 *   r3 register holding a player slot. Sets bit 2 of the word at player + 0x438. */
void port_QOp_F878_disable_techs(CPUState* ctx) {
    const u32 player = player_by_slot(ctx, vm_get(ctx, ctx->gpr[3]));
    if (player != 0)
        ctx->gpr[3] = guest_call(ctx, K_Bits32_Set_Thunk3, player + PL_TECH_BITS);
    else
        ctx->gpr[3] = player;
}

/* 0x80103F74 PSO3_QOp_F877_enable_techs (15 instructions)
 *   r3 register holding a player slot. Clears bit 2 of the word at player + 0x438. */
void port_QOp_F877_enable_techs(CPUState* ctx) {
    const u32 player = player_by_slot(ctx, vm_get(ctx, ctx->gpr[3]));
    if (player != 0)
        ctx->gpr[3] = guest_call(ctx, K_ClearBit2At10, player + PL_TECH_BITS);
    else
        ctx->gpr[3] = player;
}

/* 0x80104058 PSO3_QOp_F86E_ba_clear_trapself (9 instructions): mine-trap friendly fire off. */
void port_QOp_F86E_ba_clear_trapself(CPUState* ctx) {
    guest_call(ctx, K_TOMineTrap_SetFriendlyFire, 0u);
}

/* 0x8010407C PSO3_QOp_F86D_ba_set_trapself (9 instructions): mine-trap friendly fire on. */
void port_QOp_F86D_ba_set_trapself(CPUState* ctx) {
    guest_call(ctx, K_TOMineTrap_SetFriendlyFire, 1u);
}

/* 0x801040A0 PSO3_QOp_F86C_award_item_ok (20 instructions)
 *   r3 register that will receive the window's answer. Creates the "item OK" window, remembers it,
 *   clears that register, records the register's index byte and sets the award UI state to 0xB.
 *   Host side effect: creates a UI object. */
void port_QOp_F86C_award_item_ok(CPUState* ctx) {
    const u32 reg = ctx->gpr[3];
    const u32 win = guest_call(ctx, K_ItemOKWindow_Create, g_u32(ctx, K_UiParent));
    g_w32(ctx, K_AwardOkWin, win);
    vm_set(ctx, reg, 0);
    g_w8(ctx, K_AwardRegIdx, reg);
    g_w32(ctx, K_AwardState, AWARD_STATE_OK);
}

/* 0x801040F0 PSO3_QOp_F86B_ba_set_box_drop_area (11 instructions)
 *   r3 register holding the area value; passes it to the item-drop sub-task creator. */
void port_QOp_F86B_ba_set_box_drop_area(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_ItemDropSub_Create, vm_get(ctx, ctx->gpr[3]));
}

/* 0x80104124 PSO3_QOp_F883_get_player_proximity (59 instructions), frame 0x40
 *   r3 first of two registers (slot, radius), r4 dest register. reg[dest] = the number of OTHER
 *   players (slots 0..11) with the same +0x3E0 value as the slot's player whose squared distance to
 *   it is below radius^2 (as single floats). reg[dest] = 0 when the slot has no player. */
void port_QOp_F883_get_player_proximity(CPUState* ctx) {
    const u32 first = ctx->gpr[3], dest = ctx->gpr[4];
    u32 sp = port_frame_enter(ctx, 0x40);
    const u32 radius_raw = vm_get(ctx, first + 1);
    const u32 slot = vm_get(ctx, first);
    vm_set(ctx, dest, 0);
    f32 radius = s32_to_f32_spill(ctx, sp + 8, radius_raw);
    const u32 player = player_by_slot(ctx, slot);
    if (player != 0) {
        const u32 group = guest_call(ctx, K_Get3E0, player);
        radius = radius * radius;
        for (u32 i = 0; i < 12; i++) {
            if (i == slot) continue;
            const u32 other = player_by_slot(ctx, i);
            if (other == 0) continue;
            if (guest_call(ctx, K_Get3E0, other) != group) continue;
            guest_call(ctx, K_Vec3_DistSq, player + PLAYER_POS, other + PLAYER_POS);
            if (ctx->fpr[1] < (f64)radius)
                vm_set(ctx, dest, vm_get(ctx, dest) + 1);
        }
    }
    port_frame_leave(ctx, 0x40);
}

/* 0x80104218 PSO3_QOp_F866_award_item_select (12 instructions)
 *   Creates the item-name select object, remembers it, sets the award UI state to 0xA.
 *   Host side effect: creates a UI object. */
void port_QOp_F866_award_item_select(CPUState* ctx) {
    g_w32(ctx, K_AwardSelect, guest_call(ctx, K_ItemNameSelect_Create, g_u32(ctx, K_UiParent)));
    g_w32(ctx, K_AwardState, AWARD_STATE_SELECT);
}

/* 0x80104248 PSO3_QOp_F865_award_item_name (13 instructions)
 *   Creates the item-name entry object, remembers it, sets the award UI state to 9.
 *   Host side effect: creates a UI object. */
void port_QOp_F865_award_item_name(CPUState* ctx) {
    g_w32(ctx, K_AwardEntry, guest_call(ctx, K_ItemNameEntry_Create, g_u32(ctx, K_UiParent)));
    g_w32(ctx, K_AwardState, AWARD_STATE_NAME);
}

/* 0x8010427C PSO3_QOp_F863_get_mag_levels (43 instructions)
 *   r3 first of four dest registers. When the local player has an item in slot 1 (the mag), writes
 *   its DEF, POW, DEX and MIND levels (sign-extended s16) to the four registers. */
void port_QOp_F863_get_mag_levels(CPUState* ctx) {
    const u32 first = ctx->gpr[3];
    const u32 player = player_by_slot(ctx, g_u32(ctx, K_LocalSlot));
    if (player == 0) return;
    const u32 mag = guest_call(ctx, K_ItemSlot1_Get, player);
    if (mag == 0) return;
    vm_set(ctx, first,     (u32)(s32)(s16)guest_call(ctx, K_Mag_GetDef, mag));
    vm_set(ctx, first + 1, (u32)(s32)(s16)guest_call(ctx, K_Mag_GetPow, mag));
    vm_set(ctx, first + 2, (u32)(s32)(s16)guest_call(ctx, K_Mag_GetDex, mag));
    vm_set(ctx, first + 3, (u32)(s32)(s16)guest_call(ctx, K_Mag_GetMind, mag));
}

/* 0x8010441C PSO3_QOp_F85D_set_allow_item_flags (11 instructions)
 *   Operand word 0 = the allowed-item flags; passes it to TItemMenuCtrl_Create.
 *   Host side effect: may create the item menu controller. */
void port_QOp_F85D_set_allow_item_flags(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_ItemMenuCtrl_Create, g_u32(ctx, K_QopArgs));
}

/* 0x80104448 PSO3_QOp_F85C_p_talk_guild_local (12 instructions)
 *   When the local player exists, creates the guild-counter sequence for the current scene
 *   (PSO3_Scene_GetCurrent_Thunk(player)). Host side effect: may create a scene object. */
void port_QOp_F85C_p_talk_guild_local(CPUState* ctx) {
    const u32 player = player_by_slot(ctx, g_u32(ctx, K_LocalSlot));
    if (player != 0)
        ctx->gpr[3] = guest_call(ctx, K_Scene_GetCurrentThunk, player);
    else
        ctx->gpr[3] = player;
}

/* 0x80104528 PSO3_QOp_F859_ba_hide_self_traps (9 instructions): mine-trap global damage flag 0. */
void port_QOp_F859_ba_hide_self_traps(CPUState* ctx) {
    guest_call(ctx, K_TOMineTrap_SetGlobalDamage, 0u);
}

/* 0x8010454C PSO3_QOp_F858_ba_show_self_traps (9 instructions): mine-trap global damage flag 1. */
void port_QOp_F858_ba_show_self_traps(CPUState* ctx) {
    guest_call(ctx, K_TOMineTrap_SetGlobalDamage, 1u);
}

/* 0x80104574 PSO3_QOp_F856_unset_ult_map (8 instructions): clears the ultimate-map global. */
void port_QOp_F856_unset_ult_map(CPUState* ctx) { guest_call(ctx, K_Global_Clear5384); }

/* 0x80104594 PSO3_QOp_F855_set_ult_map (8 instructions): sets the ultimate-map global to 1. */
void port_QOp_F855_set_ult_map(CPUState* ctx) { guest_call(ctx, K_Global_Set5384One); }

/* 0x801045C0 PSO3_QOp_F854_restore_warp_dest_floor (8 instructions): clears the warp-floor override. */
void port_QOp_F854_restore_warp_dest_floor(CPUState* ctx) { guest_call(ctx, K_Global_Clear5618); }

/* 0x801045E0 PSO3_QOp_F853_override_warp_dest_floor (8 instructions): sets the warp-floor override to 1. */
void port_QOp_F853_override_warp_dest_floor(CPUState* ctx) { guest_call(ctx, K_Global_Set5618One); }

/* 0x8010460C PSO3_QOp_F83E_set_current_area_number (11 instructions): global 5388 = operand word 0. */
void port_QOp_F83E_set_current_area_number(CPUState* ctx) {
    guest_call(ctx, K_Global_Set5388, g_u32(ctx, K_QopArgs));
}

/* 0x80104640 PSO3_QOp_F83D_set_area_total (11 instructions): global 79BC = operand word 0. */
void port_QOp_F83D_set_area_total(CPUState* ctx) {
    guest_call(ctx, K_Global_Set79bc, g_u32(ctx, K_QopArgs));
}

/* 0x801046EC PSO3_QOp_F871_ba_set_char_level (18 instructions)
 *   Stores operand word 0 into the Battle-Arena rules block at +0x20, or 0 when it exceeds 0x3E6. */
void port_QOp_F871_ba_set_char_level(CPUState* ctx) {
    u32 level = g_u32(ctx, K_QopArgs);
    const u32 limit = guest_call(ctx, K_Return3E6);
    if (level > limit) level = 0;
    g_w32(ctx, K_BaRules + BA_RULES_CHAR_LEVEL, level);
    ctx->gpr[3] = K_BaRules;
}

/* 0x80104818 PSO3_QOp_F841_prepare_npc_visual (14 instructions)
 *   r3 data index. When the quest blob has that record, copies it into the NPC visual block. */
void port_QOp_F841_prepare_npc_visual(CPUState* ctx) {
    const u32 src = guest_call(ctx, K_Global_GetOffseted, ctx->gpr[3]);
    if (src != 0)
        ctx->gpr[3] = guest_call(ctx, K_CharVisual_Copy, K_CharVisualDst, src);
    else
        ctx->gpr[3] = src;
}

/* 0x80104850 PSO3_QOp_F840_enable_npc_visual (8 instructions): sets the NPC-visual global to 1. */
void port_QOp_F840_enable_npc_visual(CPUState* ctx) { guest_call(ctx, K_Global_Set56e4One); }

/* F83B/F83A: move a player camera vector by an integer offset. */
static void qop_shrink_cam(CPUState* ctx, u32 cam_off) {
    const u32 first = ctx->gpr[3];
    u32 sp = port_frame_enter(ctx, 0x40);
    const u32 player = player_by_slot(ctx, vm_get(ctx, first));
    if (player != 0) {
        const u32 cam = guest_call(ctx, K_Nop_dd974, player + cam_off);
        if (cam != 0) {
            const u32 rx = vm_get(ctx, first + 1);
            const f32 x = g_f32(ctx, cam) + s32_to_f32_spill(ctx, sp + 0x18, rx);
            g_w32(ctx, sp + STK_CAM_NEW, f32_bits(x));
            const u32 ry = vm_get(ctx, first + 2);
            const f32 y = g_f32(ctx, cam + 4) + s32_to_f32_spill(ctx, sp + 0x20, ry);
            g_w32(ctx, sp + STK_CAM_NEW_Y, f32_bits(y));
            const u32 rz = vm_get(ctx, first + 3);
            const f32 z = g_f32(ctx, cam + 8) + s32_to_f32_spill(ctx, sp + 0x28, rz);
            g_w32(ctx, sp + STK_CAM_NEW_Z, f32_bits(z));
            guest_call(ctx, K_Vec3_Copy_ThunkQ, player + cam_off, sp + STK_CAM_NEW);
        }
    }
    port_frame_leave(ctx, 0x40);
}

/* 0x80104870 PSO3_QOp_F83B_set_shrink_cam2 (60 instructions), frame 0x40
 *   r3 first of four registers (slot, dx, dy, dz). The player's second camera vector (+0x5D4)
 *   becomes itself + (dx, dy, dz) as single floats. */
void port_QOp_F83B_set_shrink_cam2(CPUState* ctx) { qop_shrink_cam(ctx, PL_CAMERA_2); }

/* 0x80104980 PSO3_QOp_F83A_set_shrink_cam1 (60 instructions), frame 0x40
 *   As F83B for the first camera vector (+0x5C8). */
void port_QOp_F83A_set_shrink_cam1(CPUState* ctx) { qop_shrink_cam(ctx, PL_CAMERA_1); }

/* 0x80104B10 PSO3_QOp_F82E_read_switch_flag_on_floor (21 instructions)
 *   r3 first of three registers (scene s16, switch id u16, dest). reg[first+2] = the switch-flag test
 *   of that switch on that scene (a byte). The register addresses are not wrapped after the first. */
void port_QOp_F82E_read_switch_flag_on_floor(CPUState* ctx) {
    const u32 first_off = vm_off(ctx->gpr[3]);
    const u32 base = g_u32(ctx, K_VmRegsPtr);
    const u32 scene = g_u32(ctx, base + first_off);
    const u32 sw = g_u32(ctx, base + first_off + 4);
    const u32 res = guest_call(ctx, K_TSwitch_TestForSceneBool, sw & 0xFFFFu, (u32)(s32)(s16)scene);
    g_w32(ctx, g_u32(ctx, K_VmRegsPtr) + first_off + 8, res & 0xFFu);
}

/* 0x80104B64 PSO3_QOp_F82D_read_switch_flag (20 instructions)
 *   r3 first of two registers (switch id u16, dest). reg[first+1] (address not wrapped) = the switch
 *   flag for the current scene (a byte). */
void port_QOp_F82D_read_switch_flag(CPUState* ctx) {
    const u32 first = ctx->gpr[3];
    const u32 sw = vm_get(ctx, first) & 0xFFFFu;
    const u32 res = guest_call(ctx, K_TSwitch_CheckForScene, sw);
    g_w32(ctx, g_u32(ctx, K_VmRegsPtr) + vm_off(first) + 4, res & 0xFFu);
}

/* 0x80104C78 PSO3_QOp_F82A_reset_kills (15 instructions)
 *   r3 register holding a player slot. Sets the player's s16 kill counter (+0x11A) to 0. */
void port_QOp_F82A_reset_kills(CPUState* ctx) {
    const u32 player = player_by_slot(ctx, vm_get(ctx, ctx->gpr[3]));
    if (player != 0)
        guest_call(ctx, K_Object_SetHalf11a, player, 0u);
}

/* 0x80104CBC PSO3_QOp_F829_get_num_kills (26 instructions)
 *   r3 register holding a player slot, r4 dest register. reg[dest] = the player's s16 at +0x11A, 0
 *   without a player. */
void port_QOp_F829_get_num_kills(CPUState* ctx) {
    const u32 slot_reg = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 player = player_by_slot(ctx, vm_get(ctx, slot_reg));
    if (player != 0)
        vm_set(ctx, dest, (u32)(s32)(s16)guest_call(ctx, K_StackCount_GetS16_11A, player));
    else
        vm_set(ctx, dest, 0);
}

/* 0x801050C8 PSO3_QOp_F811_clear_ba_rules (12 instructions): zeroes the 0x2C-byte Battle-Arena rules block. */
void port_QOp_F811_clear_ba_rules(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_memset, K_BaRules, 0u, BA_RULES_SIZE);
}

/* 0x801050F8 PSO3_QOp_F810_ba_initial_floor (29 instructions), frame 0x50
 *   Operand word 0 = floor index (0..0x11). Copies the 18-word floor table to the frame (the original
 *   does, and the words stay there), then initialises the ring buffer with the table entry. */
void port_QOp_F810_ba_initial_floor(CPUState* ctx) {
    u32 sp = port_frame_enter(ctx, 0x50);
    /* copy the floor table to the frame, as the original does */
    for (u32 i = 0; i < BA_FLOOR_COUNT; i++) g_w32(ctx, sp + STK_BUF + 4 * i, g_u32(ctx, K_BaFloorTable + 4 * i));
    const u32 floor = g_u32(ctx, K_QopArgs);
    /* ring-buffer size for the floor comes from the copied table */
    if (floor <= BA_LAST_FLOOR)
        guest_call(ctx, K_RingBuffer_Init, K_BaRingBuf, g_u32(ctx, sp + STK_BUF + 4 * floor), 0u);
    port_frame_leave(ctx, 0x50);
}

/* 0x801051DC PSO3_QOp_F80D_map_designate_ex (24 instructions)
 *   r3 first of five registers (index, a, type s16, b, c). Calls PSO3_Table69e8_SetType(type, index,
 *   a, b, c). */
void port_QOp_F80D_map_designate_ex(CPUState* ctx) {
    const u32 first = ctx->gpr[3];
    const u32 index = vm_get(ctx, first);
    const u32 a     = vm_get(ctx, first + 1);
    const u32 type  = (u32)(s32)(s16)vm_get(ctx, first + 2);
    const u32 b     = vm_get(ctx, first + 3);
    const u32 c     = vm_get(ctx, first + 4);
    ctx->gpr[3] = guest_call(ctx, K_Table69e8_SetType, type, index, a, b, c);
}

/* 0x8010523C PSO3_QOp_F80C_disable_map (9 instructions): map-enabled global = 0. */
void port_QOp_F80C_disable_map(CPUState* ctx) { guest_call(ctx, K_Global_Set5434, 0u); }

/* 0x80105268 PSO3_QOp_F80B_enable_map (9 instructions): map-enabled global = 1. */
void port_QOp_F80B_enable_map(CPUState* ctx) { guest_call(ctx, K_Global_Set5434, 1u); }

/* 0x8010528C PSO3_QOp_F80A_get_coord_of_player (42 instructions), frame 0x30
 *   r3 first of three dest registers (x, y, z), r4 register holding a player slot. When the player
 *   exists, stores its position truncated to integers (fctiwz, saturating) into the three registers. */
void port_QOp_F80A_get_coord_of_player(CPUState* ctx) {
    const u32 first = ctx->gpr[3], slot_reg = ctx->gpr[4];
    u32 sp = port_frame_enter(ctx, 0x30);
    const u32 player = player_by_slot(ctx, vm_get(ctx, slot_reg));
    if (player != 0) {
        const u32 pos = guest_call(ctx, K_GetPosPtr, player);
        if (pos != 0) {
            vm_set(ctx, first, fctiwz_spill(ctx, (f64)g_f32(ctx, pos), sp + 8));
            vm_set(ctx, first + 1, fctiwz_spill(ctx, (f64)g_f32(ctx, pos + 4), sp + 0x10));
            vm_set(ctx, first + 2, fctiwz_spill(ctx, (f64)g_f32(ctx, pos + 8), sp + 0x18));
        }
    }
    port_frame_leave(ctx, 0x30);
}

/* 0x80105334 PSO3_QOp_F809_get_number_of_players (14 instructions)
 *   r3 dest register. reg = the number of non-empty entries of the 12-entry active player list. */
void port_QOp_F809_get_number_of_players(CPUState* ctx) {
    const u32 dest = ctx->gpr[3];
    const u32 n = guest_call(ctx, K_ActiveList12_Count);
    vm_set(ctx, dest, n);
}

/* 0x80105398 PSO3_QOp_ED_create_bgmctrl (13 instructions)
 *   Allocates 0x1C bytes and constructs the quest BGM controller in it (parent from r13 - 0x5054).
 *   Host side effect: heap allocation, creates a task object. */
void port_QOp_ED_create_bgmctrl(CPUState* ctx) {
    u32 obj = guest_call(ctx, K_Heap_Alloc, BGM_CTRL_SIZE);
    if (obj != 0)
        obj = guest_call(ctx, K_QuestBgmCtrl_Ctor, obj, g_u32(ctx, K_Task1Parent));
    ctx->gpr[3] = obj;
}

/* 0x80105470 PSO3_QOp_E5_warp_off (8 instructions): clears the quest-warp global. */
void port_QOp_E5_warp_off(CPUState* ctx) { guest_call(ctx, K_Global_Clear7ac0); }

/* 0x8010549C PSO3_QOp_E4_warp_on (8 instructions): sets the quest-warp global to 1. */
void port_QOp_E4_warp_on(CPUState* ctx) { guest_call(ctx, K_Global_Set7ac0One); }

/* 0x80105514 PSO3_QOp_DE_delete_bank_item (51 instructions), frame 0x30
 *   r3 first of six registers (a 6-byte card/item id), r4 dest register. Builds a cleared 0x14-byte
 *   record in the frame with the six low bytes and asks PSO3_Mode_GetVariantWithClearCardEvent(rec, 0)
 *   (which may delete the match); reg[dest] = 1 if it reported a hit, else 0. */
void port_QOp_DE_delete_bank_item(CPUState* ctx) {
    const u32 first = ctx->gpr[3], dest = ctx->gpr[4];
    u32 sp = port_frame_enter(ctx, 0x30);
    guest_call(ctx, K_ClearCardEventData, sp + STK_BUF);
    for (u32 i = 0; i < 6; i++)
        g_w8(ctx, sp + STK_BUF + i, vm_get(ctx, first + i));
    const u32 hit = guest_call(ctx, K_Mode_GetVariantWithClearCardEvent, sp + STK_BUF, 0u);
    vm_set(ctx, dest, hit != 0 ? 1u : 0u);
    port_frame_leave(ctx, 0x30);
}

/* 0x801055E0 PSO3_QOp_DB_set_returncity (12 instructions)
 *   When the local player exists, runs PSO3_TObjPlayer_Set_3B0 with 0 (return to city). */
void port_QOp_DB_set_returncity(CPUState* ctx) {
    const u32 player = player_by_slot(ctx, g_u32(ctx, K_LocalSlot));
    if (player != 0)
        ctx->gpr[3] = guest_call(ctx, K_Set_3B0_ThunkA, player);
    else
        ctx->gpr[3] = player;
}

/* 0x80105610 PSO3_QOp_DA_set_returnhunter (12 instructions)
 *   When the local player exists, runs PSO3_TObjPlayer_Set_3B0 with 1 (return to hunter). */
void port_QOp_DA_set_returnhunter(CPUState* ctx) {
    const u32 player = player_by_slot(ctx, g_u32(ctx, K_LocalSlot));
    if (player != 0)
        ctx->gpr[3] = guest_call(ctx, K_Set_3B0_ThunkB, player);
    else
        ctx->gpr[3] = player;
}

/* 0x80105678 PSO3_QOp_F1_leti_fixed_camera (68 instructions), frame 0x50
 *   r3 first of six registers (eye x, y, z, target x, y, z). Converts the six ints to single floats
 *   in the frame (eye at sp + 0x14, target at sp + 8) and calls Vec3_Copy_ThunkR(sp + 0x14, sp + 8),
 *   which writes both vectors to the fixed-camera globals. */
void port_QOp_F1_leti_fixed_camera(CPUState* ctx) {
    const u32 first = ctx->gpr[3];
    u32 sp = port_frame_enter(ctx, 0x50);
    static const u32 out[6] = { 0x14, 0x18, 0x1C, 0x08, 0x0C, 0x10 };   /* frame slot of each value */
    for (u32 i = 0; i < 6; i++) {
        const f32 f = s32_to_f32_spill(ctx, sp + 0x20 + 8 * i, vm_get(ctx, first + i));
        g_w32(ctx, sp + out[i], f32_bits(f));
    }
    ctx->gpr[3] = guest_call(ctx, K_Vec3_Copy_ThunkR, sp + STK_EYE, sp + STK_BUF);
    port_frame_leave(ctx, 0x50);
}
