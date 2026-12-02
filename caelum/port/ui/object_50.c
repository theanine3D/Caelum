/* Batch50: keyboard motion shortcuts, walking Meka NPC and object adapters. */
#include "port.h"

/* Fields of the player motion-set object (PlyMotionSet) used by the keyboard handler. */
enum {
    PLYMOTION_OWNER = 0x40C,          /* owner object whose vtable slots run the motion commands */
    PLYMOTION_OWNER_VTABLE = 0x8,     /* owner: -> vtable (not the 0x18 of ordinary objects) */
    PLYMOTION_ACTION_BUTTONS = 0x550  /* embedded action-button map (checked with IsPressed) */
};

/* Ctrl-key motion handler: owner vtable slots that the two action buttons trigger. */
enum {
    PLYMOTION_SLOT_BUTTON_4 = 0x10C,  /* action button mask 4 / Ctrl+key 0x24 */
    PLYMOTION_SLOT_BUTTON_2 = 0x110,  /* action button mask 2 / Ctrl+key 0x18 */
    PLYMOTION_BUTTON_NODE = 0x400     /* node id passed to ProcessNodeAtC before the button test */
};

/* Constants of the Meka update (pool offsets are subtracted from r2, data offsets are r13 offsets). */
#define MEKA_RAND_SCALE_POOL 0x3CB8     /* f32 3.0517578125e-05 (2^-15): scales rand() to [0,1) */
#define MEKA_HALF_POOL 0x3CB4           /* f32 0.5: threshold / random-duration factor */
#define MEKA_TURN_STEP_DATA (-0x6BB0)   /* u32 2000: yaw step per frame while walking */
#define MEKA_STATE_THRESHOLD_DATA (-0x6BAC) /* f32 0.8: below this sample, return to idle */
#define MEKA_TURN_TIME_DATA (-0x6BB8)   /* u32 30: base turn duration in frames */
#define MEKA_IDLE_TIME_DATA (-0x6BB4)   /* u32 90: base idle duration in frames */

/* Fields of the walking Meka NPC (TObjNpcWalkingMeka_Hero). */
enum {
    MEKA_YAW = 0x60,        /* turning angle, advanced while walking */
    MEKA_WALK_TIMER = 0x3B8,/* signed countdown until the next state change */
    MEKA_WALK_STATE = 0x3BC /* 0 = idle, 1 / 2 = turning one way / the other */
};

/* Stack slots of the Meka update: scratch doubles for the int-to-float bias trick. */
enum {
    STK_MEKA_SAVED_F31 = 0x30,
    STK_MEKA_SAVED_LR = 0x2C,
    STK_MEKA_SCRATCH_RAND2 = 0x10,
    STK_MEKA_SCRATCH_B = 0x18,
    STK_MEKA_SCRATCH_A = 8
};

/* Field offsets of the objects handled by the small adapters below (names as in the other port files). */
enum {
    PLAYER_ACTION_LIST = 0x340,       /* TObjPlayer: action list */
    PLAYER_MARKER = 0x360,            /* TObjPlayer: footstep marker sub-object */
    PLITEMS_ITEM_LIST = 0x1C4,        /* TPlyItem: -> TItemList */
    PAD_COUNTERS = 0x2C,              /* pad record: 14 s16 hold counters */
    OBJ_POSITION = 0x38,              /* TObjFieldBase: vec3 position */
    PLAYER_YAW = 0x60,                /* TObjPlayer: yaw */
    ENEMY_HIT_CENTER = 0x2FC,         /* enemy: hit center vec3 */
    ENEMY_HIT_CENTER_COPY = 0x74,     /* enemy: vec3 the hit center is copied to */
    OBJ_VTABLE = 0x18,                /* TObject: vtable pointer */
    VT_SLOT_54 = 0x54                 /* vtable slot 0x54 (Update of the card city door) */
};
#define SD_ITEM_CLASS (-0x5580)        /* r13 word: the item class value to look for */

static void set_fpr(CPUState* ctx, unsigned reg, double value) {
    ctx->fpr[reg] = value;
    ctx->ps1[reg] = value;
}

static u32 motion_method50(CPUState* ctx, u32 self, u32 offset) {
    const u32 owner = g_u32(ctx, self + PLYMOTION_OWNER);
    const u32 fn = g_u32(ctx, g_u32(ctx, owner + PLYMOTION_OWNER_VTABLE) + offset);
    ctx->gpr[12] = fn;
    ctx->ctr = fn;
    return (u32)(s32)(s16)guest_call(ctx, fn, owner);
}

/** 800DED10 PSO3_PlyMotionSet_HandleKeyboardInput (588 instructions).
 * Resolve the two action-button shortcuts first, then Ctrl-key motion commands
 * in the original priority order. Each command calls its owner's virtual slot. */
void port_PlyMotionSet_HandleKeyboardInput(CPUState* ctx) {
    const u32 self = ctx->gpr[3], old31 = ctx->gpr[31];
    /* Keep r31 = self across the guest calls, like the original. */
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 result = (u32)-1;
    if (!g_u32(ctx, self + PLYMOTION_OWNER)) goto done;
    if (guest_call(ctx, PSO3_PlyMotionSet_GetMode, self) || !guest_call(ctx, PSO3_TObjPlayer_IsSubScene0F_800CBFEC)) goto none;

    /* Shortcut 1: Ctrl+0x24, or action button 4 pressed (unless flag 334 bit 0x100 is set). */
    int requested = guest_call(ctx, PSO3_Kbd_IsCtrlHeldGlobal) && guest_call(ctx, PSO3_Kbd_HasQueuedChar, 0x24);
    if (!requested && !guest_call(ctx, PSO3_TObj_HasFlag334_100, self) &&
        guest_call(ctx, PSO3_Object_ProcessNodeAtC, self + PLYMOTION_ACTION_BUTTONS, PLYMOTION_BUTTON_NODE) &&
        guest_call(ctx, PSO3_ActionButtonMap_IsPressed, self + PLYMOTION_ACTION_BUTTONS, 4)) requested = 1;
    if (requested) { result = motion_method50(ctx, self, PLYMOTION_SLOT_BUTTON_4); goto done; }

    /* Shortcut 2: Ctrl+0x18, or action button 2 pressed. */
    requested = guest_call(ctx, PSO3_Kbd_IsCtrlHeldGlobal) && guest_call(ctx, PSO3_Kbd_HasQueuedChar, 0x18);
    if (!requested && !guest_call(ctx, PSO3_TObj_HasFlag334_100, self) &&
        guest_call(ctx, PSO3_Object_ProcessNodeAtC, self + PLYMOTION_ACTION_BUTTONS, PLYMOTION_BUTTON_NODE) &&
        guest_call(ctx, PSO3_ActionButtonMap_IsPressed, self + PLYMOTION_ACTION_BUTTONS, 2)) requested = 1;
    if (requested) { result = motion_method50(ctx, self, PLYMOTION_SLOT_BUTTON_2); goto done; }

    /* Ctrl held: first queued key in table order picks the owner vtable slot to call. */
    if (guest_call(ctx, PSO3_Kbd_IsCtrlHeldGlobal)) {
        static const struct { u16 key, method; } commands[] = {
            {0x40,0x60},{0x41,0x68},{0x42,0x70},{0x43,0x54},
            {0x44,0x7C},{0x45,0x80},{0x46,0x84},{0x47,0x88},
            {0x48,0x8C},{0x49,0x90},{0x4A,0x94},{0x4B,0x98},
            {0x1C,0x6C},{0x2E,0x50},{0x2F,0x9C},{0x30,0xA0},
            {0x31,0xA4},{0x32,0xA8},{0x33,0xAC},{0x17,0xB0},
            {0x11,0xB4},{0x1E,0xB8},{0x1D,0xBC},{0x20,0xC0},
            {0x19,0xC4},{0x21,0xC8},{0x1A,0xCC},{0x26,0xD0},
            {0x22,0xD4},{0x23,0xD8},{0x12,0xDC},{0x13,0xE0},
            {0x15,0xE4},{0x16,0xE8},{0x28,0xEC},{0x1F,0xF0},
            {0x10,0xF4},{0x14,0xF8},{0x29,0xFC},{0x27,0x100},
            {0x25,0x104},{0x1B,0x108},{0x2A,0x114},{0x2B,0x118},
            {0x2C,0x11C},{0x2D,0x120}
        };
        for (unsigned i = 0; i < sizeof commands / sizeof commands[0]; ++i)
            if (guest_call(ctx, PSO3_Kbd_HasQueuedChar, commands[i].key)) {
                result = motion_method50(ctx, self, commands[i].method);
                goto done;
            }
    }
none:
    result = (u32)(s32)(s16)guest_call(ctx, PSO3_Motion_None_Stub);
done:
    ctx->gpr[3] = result;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* Signed integer conversion through the original guest scratch slot. */
static float signed_float50(CPUState* ctx, u32 at, u32 value) {
    union { u64 u; double d; } input = { ((u64)0x43300000u << 32) | (value ^ 0x80000000u) };
    union { u64 u; double d; } bias = { ((u64)g_u32(ctx,G_INT2F_SIGNED_CDA8) << 32) | g_u32(ctx,0x8041CDACu) };
    g_w32(ctx, at, 0x43300000u);
    g_w32(ctx, at + 4, value ^ 0x80000000u);
    return (float)(input.d - bias.d);
}

/** 8027243C PSO3_TObjNpcWalkingMeka_Hero_Update (156 instructions).
 * Turn while walking; when the signed timer expires choose the next idle/turn
 * state and randomized duration, then perform the normal NPC base update. */
void port_TObjNpcWalkingMeka_Hero_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3], old31 = ctx->gpr[31];
    const double oldf31 = ctx->fpr[31], oldps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    port_save_fpr(ctx, sp + STK_MEKA_SAVED_F31, 31);
    g_w32(ctx, sp + STK_MEKA_SAVED_LR, old31);
    ctx->gpr[31] = self;
    u32 state = g_u32(ctx, self + MEKA_WALK_STATE);
    /* Walking (state 1 or 2): turn by a fixed step, in opposite directions. */
    if (state) {
        const u32 delta = g_u32(ctx, SMALL_DATA(MEKA_TURN_STEP_DATA));
        g_w32(ctx, self + MEKA_YAW, g_u32(ctx, self + MEKA_YAW) + (state == 2 ? delta : 0u - delta));
    }
    const s32 remaining = g_s32(ctx, self + MEKA_WALK_TIMER);
    g_w32(ctx, self + MEKA_WALK_TIMER, (u32)remaining - 1);
    /* Timer ran out: pick the next state and a randomized duration. */
    if (remaining < 0) {
        const float scale = g_f32(ctx, GUEST_R2 - MEKA_RAND_SCALE_POOL);
        if (state <= 2) {
            const u32 random = guest_call(ctx, SDK_rand);
            const float sample = (float)(scale * signed_float50(ctx, sp + STK_MEKA_SCRATCH_A, random));
            if (!state) state = sample > g_f32(ctx, GUEST_R2 - MEKA_HALF_POOL) ? 1 : 2;
            else if (sample < g_f32(ctx, SMALL_DATA(MEKA_STATE_THRESHOLD_DATA))) state = 0;
            else state = state == 1 ? 2 : 1;
            g_w32(ctx, self + MEKA_WALK_STATE, state);
        }
        const u32 duration = g_u32(ctx, SMALL_DATA(state ? MEKA_TURN_TIME_DATA : MEKA_IDLE_TIME_DATA));
        const float base = (float)(g_f32(ctx, GUEST_R2 - MEKA_HALF_POOL) *
                                  signed_float50(ctx, sp + (state ? STK_MEKA_SCRATCH_B : STK_MEKA_SCRATCH_A), duration));
        set_fpr(ctx, 31, base); // preserve live f31 for nested guest stack spills
        const u32 random = guest_call(ctx, SDK_rand);
        const float sample = (float)(scale * signed_float50(ctx, sp + STK_MEKA_SCRATCH_RAND2, random));
        double combined = 0;
        u64 converted = 0;
        ppc_fma(ctx, base, sample, base, true, false, false, &combined);
        ppc_fctiw(ctx, combined, true, &converted);
        const u32 scratch = sp + (state ? STK_MEKA_SCRATCH_A : STK_MEKA_SCRATCH_B);
        g_w32(ctx, scratch, (u32)(converted >> 32));
        g_w32(ctx, scratch + 4, (u32)converted);
        g_w32(ctx, self + MEKA_WALK_TIMER, (u32)converted);
    }
    /* Normal NPC base update. */
    guest_call(ctx, PSO3_TObjNpcBase_Update, self);
    ctx->gpr[31] = old31;
    ctx->fpr[31] = oldf31;
    ctx->ps1[31] = oldps31;
    port_frame_leave(ctx, 0x40);
}

/* Copy each pair of words before storing it, retaining the original behavior
 * for overlapping source/destination ranges (a whole-structure memcpy differs). */
static void copy_rows50(CPUState* ctx,unsigned rows) {
    u32 dest=ctx->gpr[3],src=ctx->gpr[4],a=0,b=0;
    for(unsigned i=0;i<rows;i++) {
        a=g_u32(ctx,src+8*i);b=g_u32(ctx,src+8*i+4);
        g_w32(ctx,dest+8*i,a);g_w32(ctx,dest+8*i+4,b);
    }
    ctx->gpr[0]=b;ctx->gpr[4]=a;ctx->gpr[5]=src+rows*8-4;ctx->gpr[6]=dest+rows*8-4;ctx->ctr=0;
}

/** 800D4310 PSO3_TObj_TestFlags334_Thunk3 (9 instructions).
 * Tests flag bit 0x02000000 of the flags word at +0x334. */
void port_TObj_TestFlags334_Thunk3(CPUState* ctx) {
    guest_call(ctx,PSO3_TObj_TestFlags334,ctx->gpr[3],0x02000000);
}

/** 80068308 PSO3_ByteSwap16InPlace_Thunk26 (9 instructions). */
void port_ByteSwap16InPlace_Thunk26(CPUState* ctx) {
    u32 p=ctx->gpr[3]+8;g_w16(ctx,p,ctx->gpr[4]);guest_call(ctx,PSO3_ByteSwap16InPlace,p);
}

/** 8006835C PSO3_ByteSwap16InPlace_Thunk16 (9 instructions). */
void port_ByteSwap16InPlace_Thunk16(CPUState* ctx) {
    u32 p=ctx->gpr[3]+6;g_w16(ctx,p,ctx->gpr[4]);guest_call(ctx,PSO3_ByteSwap16InPlace,p);
}

/** 8008C8AC PSO3_Object_ProcessSub20C (9 instructions). */
void port_Object_ProcessSub20C(CPUState* ctx) {
    guest_call(ctx,PSO3_Object_Get64HalfBit4,g_u32(ctx,ctx->gpr[3]+0x20));
}

/** 8008C8DC PSO3_Object_ProcessSub20B (9 instructions). */
void port_Object_ProcessSub20B(CPUState* ctx) {
    guest_call(ctx,PSO3_Object_Get64HalfBit0B,g_u32(ctx,ctx->gpr[3]+0x20));
}

/** 800CA834 PSO3_Pad_ClearHoldCounters (9 instructions). */
void port_Pad_ClearHoldCounters(CPUState* ctx) {
    u32 p=ctx->gpr[3];for(unsigned i=0;i<14;i++)g_w16(ctx,p+PAD_COUNTERS+2*i,0);ctx->gpr[0]=0x46;ctx->gpr[4]=28;ctx->gpr[5]=0;ctx->ctr=0;
}

/** 8000FEBC PSO3_ByteSwap16AtPlus2 (9 instructions). */
void port_ByteSwap16AtPlus2(CPUState* ctx) {
    guest_call(ctx,PSO3_ByteSwap16InPlace,ctx->gpr[3]+2);
}

/** 800EFF00 PSO3_ByteSwap16AtPlus2_Dup (9 instructions). */
void port_ByteSwap16AtPlus2_Dup(CPUState* ctx) {
    guest_call(ctx,PSO3_ByteSwap16InPlace,ctx->gpr[3]+2);
}

/** 800DE020 PSO3_TPlyOnCountOver_TestBit10 (9 instructions). */
void port_TPlyOnCountOver_TestBit10(CPUState* ctx) {
    guest_call(ctx,PSO3_Bits32_Test_8001968C,ctx->gpr[3],0x10);
}

/** 800DE044 PSO3_TPlyOnCountOver_TestBit8_b (9 instructions). */
void port_TPlyOnCountOver_TestBit8_b(CPUState* ctx) {
    guest_call(ctx,PSO3_Bits32_Test_8001968C,ctx->gpr[3],8);
}

/** 800DE068 PSO3_TPlyOnCountOver_TestBit2_b (9 instructions). */
void port_TPlyOnCountOver_TestBit2_b(CPUState* ctx) {
    guest_call(ctx,PSO3_Bits32_Test_8001968C,ctx->gpr[3],2);
}

/** 800DD85C PSO3_TPlyOnCountOver_MoveSpeed_ComputeDefault (9 instructions). */
void port_TPlyOnCountOver_MoveSpeed_ComputeDefault(CPUState* ctx) {
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x6950));guest_call(ctx,PSO3_TPlyOnCountOver_MoveSpeed_Compute);
}

/** 800D0268 PSO3_Object_ResetAt340 (9 instructions). */
void port_Object_ResetAt340(CPUState* ctx) {
    guest_call(ctx,PSO3_Bits_SetBit,ctx->gpr[3]+PLAYER_ACTION_LIST);
}

/** 800CDD34 PSO3_TObjPlayer_TestFlag334_40000 (9 instructions). */
void port_TObjPlayer_TestFlag334_40000(CPUState* ctx) {
    guest_call(ctx,PSO3_TObj_TestFlags334,ctx->gpr[3],0x40000);
}

/** 800DCB34 PSO3_TObj_TestFlags334_Thunk2 (9 instructions). */
void port_TObj_TestFlags334_Thunk2(CPUState* ctx) {
    guest_call(ctx,PSO3_TObj_TestFlags334,ctx->gpr[3],0x400000);
}

/** 800EEF14 PSO3_TPlyOnCountOver_GetPlayerMarkerKind_Thunk (9 instructions). */
void port_TPlyOnCountOver_GetPlayerMarkerKind_Thunk(CPUState* ctx) {
    guest_call(ctx,PSO3_TPlyOnCountOver_GetPlayerMarkerKind,ctx->gpr[3]+PLAYER_MARKER);
}

/** 800D74C8 PSO3_TObjPlayer_SetFlag334_400000 (9 instructions). */
void port_TObjPlayer_SetFlag334_400000(CPUState* ctx) {
    guest_call(ctx,PSO3_TObjPlayer_OrFlags334,ctx->gpr[3],0x400000);
}

/** 800D01FC PSO3_Object_ProcessSub340C (9 instructions). */
void port_Object_ProcessSub340C(CPUState* ctx) {
    guest_call(ctx,PSO3_Object_Clear0C,ctx->gpr[3]+PLAYER_ACTION_LIST);
}

/** 8008C6E0 PSO3_Object_ProcessSub20E (9 instructions). */
void port_Object_ProcessSub20E(CPUState* ctx) {
    guest_call(ctx,PSO3_Object_Set66Bit1,g_u32(ctx,ctx->gpr[3]+0x20));
}

/** 800D069C PSO3_TObjPlayer_Call9ae68At4 (9 instructions). */
void port_TObjPlayer_Call9ae68At4(CPUState* ctx) {
    guest_call(ctx,PSO3_Record_SetByte1,ctx->gpr[3]+4);
}

/** 800D06C0 PSO3_Object_SetByteAt4 (9 instructions). */
void port_Object_SetByteAt4(CPUState* ctx) {
    guest_call(ctx,PSO3_Record_SetByte0,ctx->gpr[3]+4);
}

/** 8008C83C PSO3_Object_ProcessSub20D (9 instructions). */
void port_Object_ProcessSub20D(CPUState* ctx) {
    guest_call(ctx,PSO3_Text_ConvertToU16At70,g_u32(ctx,ctx->gpr[3]+0x20));
}

/** 800924B0 PSO3_GameData_TestFlags10_ThunkL (9 instructions). */
void port_GameData_TestFlags10_ThunkL(CPUState* ctx) {
    guest_call(ctx,PSO3_GameData_TestFlags10,ctx->gpr[3],0x40000);
}

/** 800C8914 PSO3_GameData_TestFlags10_ThunkK (9 instructions). */
void port_GameData_TestFlags10_ThunkK(CPUState* ctx) {
    guest_call(ctx,PSO3_GameData_TestFlags10,ctx->gpr[3],0x1000000);
}

/** 800C8938 PSO3_GameData_TestFlags10_ThunkJ (9 instructions). */
void port_GameData_TestFlags10_ThunkJ(CPUState* ctx) {
    guest_call(ctx,PSO3_GameData_TestFlags10,ctx->gpr[3],0x800000);
}

/** 800C895C PSO3_GameData_TestFlags10_ThunkI (9 instructions). */
void port_GameData_TestFlags10_ThunkI(CPUState* ctx) {
    guest_call(ctx,PSO3_GameData_TestFlags10,ctx->gpr[3],0x400000);
}

/** 800C8980 PSO3_GameData_TestFlags10_ThunkH (9 instructions). */
void port_GameData_TestFlags10_ThunkH(CPUState* ctx) {
    guest_call(ctx,PSO3_GameData_TestFlags10,ctx->gpr[3],0x200000);
}

/** 800C89A4 PSO3_GameData_TestFlags10_ThunkG (9 instructions). */
void port_GameData_TestFlags10_ThunkG(CPUState* ctx) {
    guest_call(ctx,PSO3_GameData_TestFlags10,ctx->gpr[3],0x100000);
}

/** 800C89C8 PSO3_GameData_TestFlags10_ThunkF (9 instructions). */
void port_GameData_TestFlags10_ThunkF(CPUState* ctx) {
    guest_call(ctx,PSO3_GameData_TestFlags10,ctx->gpr[3],0x80000);
}

/** 800D2CD8 PSO3_Bits32_Test_Thunk8 (10 instructions). */
void port_Bits32_Test_Thunk8(CPUState* ctx) {
    guest_call(ctx,PSO3_Bits32_Test_8001968C,ctx->gpr[3]+0x40,2);
}

/** 8006EA8C PSO3_TItemMag_TestBit1At4 (10 instructions). */
void port_TItemMag_TestBit1At4(CPUState* ctx) {
    guest_call(ctx,PSO3_Bits32_Test_8001968C,ctx->gpr[3]+4,1);
}

/** 800D2B48 PSO3_Object_GetByteIndexedVia (10 instructions). */
void port_Object_GetByteIndexedVia(CPUState* ctx) {
    u32 p=ctx->gpr[3],index=ctx->gpr[4];guest_call(ctx,PSO3_Object_GetByteIndexed,p,g_u32(ctx,p),index);
}

/** 800D2BE0 PSO3_GetByte0_8009a5ccViaThunk2 (10 instructions). */
void port_GetByte0_8009a5ccViaThunk2(CPUState* ctx) {
    u32 p=ctx->gpr[3],index=ctx->gpr[4];guest_call(ctx,PSO3_GetByte0_8009a5ccViaThunk,p,g_u32(ctx,p),index);
}

/** 800D28E4 PSO3_Object_ProcessEntryVia (10 instructions). */
void port_Object_ProcessEntryVia(CPUState* ctx) {
    u32 p=ctx->gpr[3],index=ctx->gpr[4];guest_call(ctx,PSO3_Object_ProcessEntry,p,g_u32(ctx,p),index);
}

/** 800B10A0 PSO3_Struct60_CopyRows (10 instructions). */
void port_Struct60_CopyRows(CPUState* ctx) {
    copy_rows50(ctx,12);
}

/** 800EC4A4 PSO3_Flags_AndNot_Thunk5 (10 instructions). */
void port_Flags_AndNot_Thunk5(CPUState* ctx) {
    guest_call(ctx,PSO3_Flags_AndNot_8001967C,ctx->gpr[3]+0x40,0x20);
}

/** 800C9154 PSO3_Kbd_IsShiftHeld_Thunk (10 instructions). */
void port_Kbd_IsShiftHeld_Thunk(CPUState* ctx) {
    guest_call(ctx,PSO3_Kbd_IsShiftHeld_8008D014,G_KBD_STATE);
}

/** 8002D974 PSO3_TEditor_ExpTenToF (10 instructions). */
void port_TEditor_ExpTenToF(CPUState* ctx) {
    guest_call(ctx,0x8034CAB8u);set_fpr(ctx,1,(float)ctx->fpr[1]);
}

/** 800EB368 PSO3_TObjPlayer_SetGlobal5580AndUpdate1C4 (10 instructions). */
void port_TObjPlayer_SetGlobal5580AndUpdate1C4(CPUState* ctx) {
    u32 p=ctx->gpr[3];g_w32(ctx,SMALL_DATA(SD_ITEM_CLASS),ctx->gpr[4]);guest_call(ctx,PSO3_Item_BuildRecordIfClassMatchA,g_u32(ctx,p+PLITEMS_ITEM_LIST));
}

/** 8003CE84 PSO3_Object_SetFloatD0 (10 instructions). */
void port_Object_SetFloatD0(CPUState* ctx) {
    u32 p=ctx->gpr[3];union{float f;u32 u;}v={(float)ctx->fpr[1]};g_w32(ctx,p+0xD0,v.u);guest_call(ctx,PSO3_Object_OrB0,p,0x100);
}

/** 8004D678 PSO3_Heap_FreeToViaThunk4 (10 instructions). */
void port_Heap_FreeToViaThunk4(CPUState* ctx) {
    guest_call(ctx,PSO3_Heap_FreeTo,g_u32(ctx,G_ALLOC_HEAP_PTR),ctx->gpr[3]);
}

/** 8004D6A0 PSO3_Heap_AllocFromViaThunk (10 instructions). */
void port_Heap_AllocFromViaThunk(CPUState* ctx) {
    guest_call(ctx,PSO3_Heap_AllocFrom_8009E8B4,g_u32(ctx,G_ALLOC_HEAP_PTR),ctx->gpr[3]);
}

/** 800E9248 PSO3_TObjPlayer_SnapToFloorAtPos (10 instructions). */
void port_TObjPlayer_SnapToFloorAtPos(CPUState* ctx) {
    u32 p=ctx->gpr[3];guest_call(ctx,PSO3_TObjPlayer_InitAndSendSub3F,p,p+OBJ_POSITION,g_u32(ctx,p+PLAYER_YAW));
}

/** 80026078 PSO3_Struct28_CopyRows (10 instructions). */
void port_Struct28_CopyRows(CPUState* ctx) {
    copy_rows50(ctx,5);
}

/** 8003B8B4 PSO3_TObjEnemyBase_CopyHitCenterTo74 (11 instructions). */
void port_TObjEnemyBase_CopyHitCenterTo74(CPUState* ctx) {
    u32 p=ctx->gpr[3];guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,p+ENEMY_HIT_CENTER_COPY,p+ENEMY_HIT_CENTER);
}

/** 80068258 PSO3_Record_IsValidKindPair (11 instructions). */
void port_Record_IsValidKindPair(CPUState* ctx) {
    u32 p=ctx->gpr[3];guest_call(ctx,PSO3_Record_IsValidKind,g_u8(ctx,p),g_u8(ctx,p+1));
}

/** 800B8F18 PSO3_TObjCardCityDoor_Update (11 instructions). */
void port_TObjCardCityDoor_Update(CPUState* ctx) {
    u32 p=ctx->gpr[3],fn=g_u32(ctx,g_u32(ctx,p+OBJ_VTABLE)+VT_SLOT_54);ctx->gpr[12]=fn;ctx->ctr=fn;guest_call(ctx,fn,p);
}

/** 8005D2EC PSO3_TItem_BuildItemRecordAndStars (11 instructions). */
void port_TItem_BuildItemRecordAndStars(CPUState* ctx) {
    u32 p=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_TItem_BuildItemRecord,p,sp+8);guest_call(ctx,PSO3_Record_GetTypeValue,sp+8);port_frame_leave(ctx,0x20);
}
