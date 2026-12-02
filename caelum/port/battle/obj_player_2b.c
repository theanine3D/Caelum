/* Battle batch 2b: player actions, effects and field helpers.
 * Original PAL guest-memory behavior; host effects include sound, rendering,
 * action callbacks and object deletion. Drafts are not registered yet. */
#include "port.h"
#include "leafops.h"
/* TObject fields (named in readability round 3). */
enum {
    OBJ_VTABLE = 0x18,   /* vtable pointer */
};

#define VT2B(obj, slot) g_u32(ctx, g_u32(ctx, (obj) + OBJ_VTABLE) + (slot))
/* TObjPlayer field offsets used in this file. */
enum { PLAYER_ROOM = 0x28,           /* u16: nearest room / cull index */
       PLAYER_FLAGS = 0x30,          /* u32 status flags (see PLAYER_FLAG_*) */
       PLAYER_POS_X = 0x38,          /* f32 position x (y at 0x3C, z at 0x40) */
       PLAYER_POS_Z = 0x40,
       PLAYER_PREV_X = 0x44,         /* f32 previous position, copied from 0x38 each tick (z at 0x4C) */
       PLAYER_PREV_Z = 0x4C,
       PLAYER_ACTION_ARG = 0xB8,     /* s16: optional argument of the current action */
       PLAYER_ACTION_MASK = 0x320,   /* u32: 1 << action id of the current action */
       PLAYER_STATE = 0x324,         /* s16 state: 1 normal, 2, 3 and 6 other action states */
       PLAYER_ACTION = 0x326,        /* s16 current action id */
       PLAYER_PREV_ACTION = 0x32A,   /* s16 previous action id */
       PLAYER_REFCOUNT = 0x360,      /* counter record (count at +4), also flagged on move */
       PLAYER_CURSOR = 0x424,        /* -> cursor / interaction record */
       PLAYER_BUTTONS = 0x550,       /* action button map */
       PLAYER_EQUIP = 0x634,         /* equipment record */
       PLAYER_COUNTER = 0x644,       /* counter record tested on map entry */
       PLAYER_HIST_INDEX = 0x6AC };  /* index of the 16-slot position history ring */
enum { PLAYER_PALETTE = 0x500 };    /* the action palette (as in sys/object.c) */
/* Fields of the cursor record (obj + PLAYER_CURSOR). */
enum { CURSOR_TARGET = 0x4F8,        /* record holding the targeted field object id */
       CURSOR_TALK = 0x510 };        /* record holding the talk target (id, distance, ...) */
#define PLAYER_FLAG_TALK_LOCK 0x00100000u /* player is facing-locked on its talk target */
#define TALK_LOCK_ACQUIRE_DIST_SQ (GUEST_R2 - 0x6970) /* f32 2500.0: lock when closer than 50 */
#define TALK_LOCK_RELEASE_DIST_SQ (GUEST_R2 - 0x696C) /* f32 3600.0: release when farther than 60 */
static void set_fpr_single(CPUState* ctx, unsigned reg, f64 value)
{
    ctx->fpr[reg] = (f64)(f32)value; ctx->ps1[reg] = ctx->fpr[reg];
}
static void restore_paired2b(CPUState* ctx, unsigned reg, f64 value, f64 paired)
{
    union { f32 f; u32 u; } lane = {(f32)paired};
    if (!(lane.u & 0x7F800000u) && (lane.u & 0x7FFFFFu)) lane.u = 0;
    ctx->fpr[reg] = value; ctx->ps1[reg] = (f64)lane.f;
}
static f64 read_f64(CPUState* ctx, u32 at)
{
    return lf_f64(((u64)g_u32(ctx, at) << 32) | g_u32(ctx, at + 4));
}
static f64 biased2b(CPUState* ctx, u32 at, u32 value)
{
    g_w32(ctx, at, 0x43300000u); g_w32(ctx, at + 4, value ^ 0x80000000u);
    return read_f64(ctx, at);
}
static void store_double2b(CPUState* ctx, u32 at, unsigned reg)
{
    u64 bits = lf_f64bits(ctx->fpr[reg]);
    g_w32(ctx, at, (u32)(bits >> 32)); g_w32(ctx, at + 4, (u32)bits);
}

/* TEffect (timed effect) fields. */
enum { EFFECT_STEP = 0x64,           /* f32: time added per update */
       EFFECT_LIMIT = 0x70,          /* f32: lifetime limit */
       EFFECT_AGE = 0x74 };          /* f32: current age */
/* TLightFlashEffect fields. */
enum { FLASH_DURATION = 0x1C,        /* u32: lifetime in updates */
       FLASH_AGE = 0x4C,             /* u32: updates so far */
       FLASH_PLAYER_SLOT = 0x60 };   /* u16: slot of the player the flash follows */
enum { FLASH_COLOR = 0x24,           /* color (moved toward the phase target) */
       FLASH_TARGET_POS = 0x34,      /* vec3: first-half position target */
       FLASH_POS = 0x40,             /* vec3: current particle position */
       FLASH_MOVE_STEP = 0x50,       /* f32: step passed to Vec3_MoveTowards */
       FLASH_PARTICLE_OBJ = 0x54 };  /* object whose u16 +0x1C is the particle id */
/* TLightFlashEffect_Update stack slots. */
enum { STK_FLASH_RGBA_A = 0x8,       /* color copy (also the first-half color target) */
       STK_FLASH_RGBA_B = 0x18,      /* color copy of the player particle */
       STK_FLASH_POS = 0x28,         /* player particle position */
       STK_FLASH_BIAS_LIFE = 0x38,   /* int-to-double scratch: lifetime */
       STK_FLASH_BIAS_AGE = 0x40 };  /* int-to-double scratch: age; also holds the half-life cut (+4) */
/* FileType_ComputeScaledMagic stack slots. */
enum { STK_MAGIC_OUT = 0x8,          /* out: magic value from FileType_GetMagic */
       STK_MAGIC_BIAS = 0x10 };      /* int-to-double scratch */
/* WinScroll_DrawBar window / content fields and stack slot. */
enum { SCROLLBAR_RECT = 0x8 };       /* stack: rect (x0, y0, x1, y1) followed by 4 uv words */
/* TTypewriterText fields (as in render/misc.c). */
enum { TW_FLAGS = 0x2, TW_SCALE = 0x1C, TW_MAX_WIDTH = 0x20, TW_STRING = 0x24, TW_SHOWN = 0x28 };
/* Camera controller object fields (as in render/camera.c). */
enum { CAMCTRL_CELL_EYE = 0xD4, CAMCTRL_EYE = 0x178 };
/* Window fields (as in ui/cdeck_edit_40.c and render/text_rndb.c). */
enum { WINDOW_FLAGS = 0x30, RECT_SCALE = 0x38 };
/* Path projectile object (as in battle/cmap_folder.c). */
enum { PROJ_FADE_STATE = 0x98, PROJ_FADE_VALUE = 0x9C, PROJ_MODEL = 0xA8, PROJ_PATH_START = 0xB0,
       PROJ_LATERAL = 0xB8, PROJ_SAMPLE_POINT = 0xBC, PROJ_HEADING_B = 0xC8, PROJ_BANK_ANGLE = 0xD0 };
/* Action record (as in battle/action.c). */
enum { AREC_ID_COUNT = 0x14C, AREC_COND = 0x150, AREC_FLAGS = 0x154 };
/* Weapon trail (TItemEffectWeapon) fields: vertex array of 0x20-byte pairs. */
enum { TRAIL_VERTS = 0x1C, TRAIL_COUNT = 0x20, TRAIL_COLOR = 0x24 };

/** 800CEB94 PSO3_TObjPlayer_HasStatus10InField (18): r3=player;
 * return field status10, otherwise0. */
void port_TObjPlayer_HasStatus10InField(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredSubOutsideList, obj)) guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, obj, 0x10);
    else ctx->gpr[3] = 0;
}

/** 800D02A4 PSO3_TObjPlayer_HandleActionButtons (109): r3=player;
 * process action buttons in priority order and report a handled action.
 * Calls action/thread/slot services; input is not rewindable by cold fuzzing. */
void port_TObjPlayer_HandleActionButtons(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], handled = 0;
    /* Button 4 (mask 4): primary action, optionally aimed at the cursor target. */
    if (guest_call(ctx, PSO3_ActionButtonMap_IsPressed, obj + PLAYER_BUTTONS, 4) &&
        guest_call(ctx, PSO3_Object_UpdateAt340, obj, 1)) {
        u32 target = 0, mode = 1;
        if (guest_call(ctx, PSO3_Bits32_TestViaThunk15, obj)) {
            u32 id = guest_call(ctx, PSO3_Object_GetHalf4, g_u32(ctx, obj + PLAYER_CURSOR) + CURSOR_TARGET);
            target = guest_call(ctx, PSO3_FieldObj_FindById_800B0D30, id); mode = 0;
        }
        if (guest_call(ctx, PSO3_TObjPlayer_HandleActionInput, obj, mode, target)) {
            u32 id = (u16)guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, obj);
            guest_call(ctx, PSO3_Object_ProcessSlot, id, 1); handled = 1;
        }
    /* Mask 0x400: second action, or start a quest thread when the slot allows. */
    } else if (guest_call(ctx, PSO3_ActionButtonMap_IsPressed, obj + PLAYER_BUTTONS, 0x400) &&
               guest_call(ctx, PSO3_Object_UpdateAt340, obj, 2)) {
        u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, obj);
        if (guest_call(ctx, PSO3_TObjPlayer_GetIfState1AndTest, id) &&
            guest_call(ctx, PSO3_Field_IsZero_Thunk, obj + PLAYER_PALETTE)) {
            id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, obj);
            if (guest_call(ctx, PSO3_TObjPlayer_CanSlotAct, id)) {
                id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, obj);
                guest_call(ctx, PSO3_QuestThread_CreateIfState1, id);
            }
        } else if (guest_call(ctx, PSO3_TObjPlayer_HandleActionInput, obj, 2, 0)) {
            id = (u16)guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, obj);
            guest_call(ctx, PSO3_Object_ProcessSlot, id, 2); handled = 1;
        }
    /* Mask 2: third action. */
    } else if (guest_call(ctx, PSO3_ActionButtonMap_IsPressed, obj + PLAYER_BUTTONS, 2) &&
               guest_call(ctx, PSO3_Object_UpdateAt340, obj, 3) &&
               guest_call(ctx, PSO3_TObjPlayer_HandleActionInput, obj, 3, 0)) {
        u32 id = (u16)guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, obj);
        guest_call(ctx, PSO3_Object_ProcessSlot, id, 3); handled = 1;
    }
    ctx->gpr[3] = handled;
}

/** 800D2D00 PSO3_TObjPlayer_UpdateActionButtonTarget (91): r3=player;
 * select pickup/interaction action from cursor and busy state, update both
 * button rows. May play an unavailable-action sound. */
void port_TObjPlayer_UpdateActionButtonTarget(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], cursor = g_u32(ctx, obj + PLAYER_CURSOR);
    if (!cursor) { ctx->gpr[3] = 0; return; }
    u32 record = cursor + CURSOR_TARGET, kind = 0, target = 0;
    if ((u16)guest_call(ctx, PSO3_Object_GetHalf4, record) != 0xFFFF) {
        u32 id = guest_call(ctx, PSO3_Object_GetHalf4, record);
        target = guest_call(ctx, PSO3_FieldObj_FindById_800B0D30, id);
        if (target) kind = guest_call(ctx, PSO3_Object_ProcessSub98, target);
    }
    if (kind == 4) {
        if (guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, obj, 0xE0)) kind = 0;
        else {
            u32 id = guest_call(ctx, PSO3_Object_GetHalf4, record);
            u32 item = guest_call(ctx, PSO3_FieldObj_FindById_800B0D30, id);
            if (guest_call(ctx, PSO3_TObjPlayer_CanPickUpItem, obj, item)) {
                if (guest_call(ctx, PSO3_TObj_TestFlags334_Thunk4, obj)) guest_call(ctx, PSO3_Object_ProcessSub340B, obj, 1);
            } else {
                kind = 0;
                if (!guest_call(ctx, PSO3_TObj_HasFlag334_100, obj) &&
                    guest_call(ctx, PSO3_ActionButtonMap_IsPressed, obj + PLAYER_BUTTONS, 4)) {
                    u32 position = guest_call(ctx, PSO3_TObjFieldBase_GetPosPtr, target);
                    guest_call(ctx, PSO3_SE_Play_80130608, 0x2416, position, 0, 1);
                }
            }
        }
    }
    if (!kind && guest_call(ctx, PSO3_TObj_TestFlags334_Thunk4, obj)) kind = 2;
    guest_call(ctx, PSO3_Object_ProcessTwoSteps, obj, 0, 0, 0, (u16)kind);
    guest_call(ctx, PSO3_Object_ProcessTwoSteps, obj, 0, 1, 0, (u16)kind);
}

/* TObjPlayer fields (named in readability round 3). */
enum {
    PLAYER_HP = 0x32C,   /* s16 current HP; <= 0 sets the knocked-out flags */
};

/** 800D40FC PSO3_TObjPlayer_OnEnterMap (101): r3=player; refresh equipment,
 * interaction/room state, ordered virtual services and transition counters. */
void port_TObjPlayer_OnEnterMap(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    /* Refresh equipment effects and the talk lock. */
    guest_call(ctx, PSO3_ItemEffArmor_UpdateForPlayers, obj + PLAYER_EQUIP);
    guest_call(ctx, PSO3_TObjPlayer_UpdateTalkTargetLock, obj);
    if (guest_call(ctx, VT2B(obj, 0x4C), obj, 3) && !guest_call(ctx, PSO3_TObj_TestFlags334_Thunk3, obj)) {
        guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
        u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, obj);
        g_w16(ctx, obj + PLAYER_ROOM, guest_call(ctx, PSO3_RoomCull_FindNearestForPlayer, id));
    }
    guest_call(ctx, PSO3_TObjPlayer_ClearFlags334_Thunk5, obj);
    /* Call the player's virtual services (vtable slots) in the original order. */
    const u32 slots[] = {0xAC, 0x8C, 0x90, 0x94, 0x98, 0x9C, 0xA0, 0xA4, 0xA8};
    for (u32 i = 0; i < sizeof slots / sizeof slots[0]; ++i)
        guest_call(ctx, VT2B(obj, slots[i]), obj);
    if ((s32)guest_call(ctx, PSO3_TItemMag_GetU32, obj + PLAYER_COUNTER) <= 0)
        guest_call(ctx, PSO3_TObjMotion_ClearFlags30, obj, 0x04000100u);
    else {
        guest_call(ctx, PSO3_Counter_SubClamp, obj + PLAYER_COUNTER, 1);
        guest_call(ctx, PSO3_TObjFieldBase_OrFlags30, obj, 0x04000000u);
    }
    if (g_s16(ctx, obj + PLAYER_HP) <= 0) guest_call(ctx, PSO3_TObjFieldBase_OrFlags30, obj, 0xA00);
    guest_call(ctx, PSO3_Object_DecRefCount, obj + PLAYER_REFCOUNT);
}

/** 800D4290 PSO3_Object_DecRefCount (20): r3=counter record; decrement
 * valid count, normalize negative to sentinel via original helper, return count. */
void port_Object_DecRefCount(CPUState* ctx)
{
    u32 record = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Object_Check4NotMinus1, record)) {
        u32 count = g_u32(ctx, record + 4) - 1;
        g_w32(ctx, record + 4, count);
        if ((s32)count < 0) guest_call(ctx, PSO3_Object_Set4Minus1B, record);
    }
    ctx->gpr[3] = g_u32(ctx, record + 4);
}

/** 800D4334 PSO3_TObjPlayer_RecordPositionHistory (35): r3=player;
 * append changed XZ position to16-slot ring, copy previous vector and flag it. */
void port_TObjPlayer_RecordPositionHistory(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    set_fpr_single(ctx, 1, g_f32(ctx, obj + PLAYER_PREV_X)); set_fpr_single(ctx, 0, g_f32(ctx, obj + PLAYER_POS_X));
    int moved = ctx->fpr[1] != ctx->fpr[0];
    if (!moved) {
        set_fpr_single(ctx, 1, g_f32(ctx, obj + PLAYER_PREV_Z)); set_fpr_single(ctx, 0, g_f32(ctx, obj + PLAYER_POS_Z));
        moved = ctx->fpr[1] != ctx->fpr[0];
    }
    /* A change in x or z advances the 16-slot history ring and stores the old position. */
    if (moved) {
        u32 next = g_u32(ctx, obj + PLAYER_HIST_INDEX) + 1;
        g_w32(ctx, obj + PLAYER_HIST_INDEX, next);
        if ((s32)next >= 16) g_w32(ctx, obj + PLAYER_HIST_INDEX, 0);
        set_fpr_single(ctx, 1, g_f32(ctx, obj + PLAYER_POS_X)); set_fpr_single(ctx, 2, g_f32(ctx, obj + PLAYER_POS_Z));
        guest_call(ctx, PSO3_TObjPlayer_SetPositionHistoryEntry, obj, g_u32(ctx, obj + PLAYER_HIST_INDEX));
    }
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, obj + PLAYER_PREV_X, obj + PLAYER_POS_X);
    guest_call(ctx, PSO3_Object_SetFlag8, obj + PLAYER_REFCOUNT);
}

/** 800D6AA4 PSO3_TObjPlayer_UpdateTalkTargetLock (85): r3=player;
 * acquire/release facing lock using distance hysteresis; returns1 only on acquisition. */
void port_TObjPlayer_UpdateTalkTargetLock(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], cursor = g_u32(ctx, obj + PLAYER_CURSOR), result = 0;
    f64 saved = ctx->fpr[31], paired = ctx->ps1[31];
    /* Read the talk target (id, squared distance) from the cursor record; f31 holds the distance. */
    if (cursor) {
        u32 id = guest_call(ctx, PSO3_TObjPlayer_GetU16At4, cursor + CURSOR_TALK);
        guest_call(ctx, PSO3_TObjPlayer_GetFloatAt8, g_u32(ctx, obj + PLAYER_CURSOR) + CURSOR_TALK);
        ctx->fpr[31] = ctx->fpr[1];
        guest_call(ctx, PSO3_TObjPlayer_GetU32At0, g_u32(ctx, obj + PLAYER_CURSOR) + CURSOR_TALK);
        u32 flags = g_u32(ctx, obj + PLAYER_FLAGS);
        /* Not locked: acquire when the target is near and the player faces it. Locked: release when it is gone, far or not faced. */
        if (!(flags & PLAYER_FLAG_TALK_LOCK)) {
            if ((u16)id != 0xFFFF) {
                u32 target = guest_call(ctx, PSO3_FieldObj_FindById_800B0D30, id);
                set_fpr_single(ctx, 0, g_f32(ctx, TALK_LOCK_ACQUIRE_DIST_SQ));
                if (target && ctx->fpr[31] < ctx->fpr[0]) {
                    u32 position = guest_call(ctx, PSO3_TObjFieldBase_GetPosPtr, target);
                    if (guest_call(ctx, PSO3_TObjPlayer_IsFacingPoint, obj, position)) {
                        g_w32(ctx, obj + PLAYER_FLAGS, g_u32(ctx, obj + PLAYER_FLAGS) | PLAYER_FLAG_TALK_LOCK); result = 1;
                    }
                }
            }
        } else if ((u16)id == 0xFFFF) g_w32(ctx, obj + PLAYER_FLAGS, flags & ~PLAYER_FLAG_TALK_LOCK);
        else {
            u32 target = guest_call(ctx, PSO3_FieldObj_FindById_800B0D30, id);
            if (target) {
                set_fpr_single(ctx, 0, g_f32(ctx, TALK_LOCK_RELEASE_DIST_SQ));
                int release = ctx->fpr[31] > ctx->fpr[0];
                if (!release) {
                    u32 position = guest_call(ctx, PSO3_TObjFieldBase_GetPosPtr, target);
                    release = !guest_call(ctx, PSO3_TObjPlayer_IsFacingPoint, obj, position);
                }
                if (release) g_w32(ctx, obj + PLAYER_FLAGS, g_u32(ctx, obj + PLAYER_FLAGS) & ~PLAYER_FLAG_TALK_LOCK);
            }
        }
    }
    restore_paired2b(ctx, 31, saved, paired);
    ctx->gpr[3] = result;
}

/** 800D733C PSO3_TObjPlayer_RunActionPhases (99): r3=player; run ordered
 * phases with state-specific early exits and equipment notifications. */
void port_TObjPlayer_RunActionPhases(CPUState* ctx)
{
    u32 obj = ctx->gpr[3]; guest_call(ctx, PSO3_TObjPlayer_ClearFlags334, obj, 0x10);
    s32 state = g_s16(ctx, obj + PLAYER_STATE);
    if (state == 1) {
        if (guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 14 || !g_u32(ctx, G_QVM_G_FREEZE)) {
            guest_call(ctx, PSO3_TObjPlayer_UpdateActionButtonTarget, obj);
            guest_call(ctx, PSO3_TObjPlayer_DoAction, obj, (u32)g_s16(ctx, obj + PLAYER_ACTION), 7);
            if (guest_call(ctx, PSO3_TObjPlayer_TestFlag334_30, obj)) return;
            guest_call(ctx, PSO3_TObjPlayer_DoAction, obj, (u32)g_s16(ctx, obj + PLAYER_ACTION), 2);
            if (guest_call(ctx, PSO3_TObjPlayer_TestFlag334_30, obj)) return;
        }
        guest_call(ctx, PSO3_TObjPlayer_DoAction, obj, (u32)g_s16(ctx, obj + PLAYER_ACTION), 3);
    } else if (state == 2) {
        if (!guest_call(ctx, PSO3_TObjPlayer_IsInCurrentSceneObj, obj) && !guest_call(ctx, PSO3_TObjPlayer_TestFlag334_4, obj))
            guest_call(ctx, PSO3_TObjPlayer_DoAction, obj, 0x16, 0);
        else {
            if (guest_call(ctx, PSO3_TObjPlayer_IsModeAt4Eq2, obj + PLAYER_EQUIP) &&
                guest_call(ctx, PSO3_TObjPlayer_IsFlag30_2000000, obj) && guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, obj, 4)) {
                guest_call(ctx, PSO3_TObjPlayer_SetFlag334_400000, obj);
                guest_call(ctx, PSO3_TObjPlayer_SetFlagAndNotifyForSlots, obj + PLAYER_EQUIP);
            }
            guest_call(ctx, PSO3_TObjPlayer_DoAction, obj, (u32)g_s16(ctx, obj + PLAYER_ACTION), 8);
        }
    } else if (state == 3 || state == 6) {
        guest_call(ctx, PSO3_TObjPlayer_DoAction, obj, (u32)g_s16(ctx, obj + PLAYER_ACTION), 7);
        if (!guest_call(ctx, PSO3_TObjPlayer_TestFlag334_30, obj))
            guest_call(ctx, PSO3_TObjPlayer_DoAction, obj, (u32)g_s16(ctx, obj + PLAYER_ACTION), 3);
    }
}

/** 800D7804 PSO3_TObjPlayer_SetAction (27): r3=player,r4=action,r5=optional
 * argument (-1 retains old); set action mask and notify flags. */
void port_TObjPlayer_SetAction(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], action = ctx->gpr[4], arg = ctx->gpr[5];
    g_w16(ctx, obj + PLAYER_PREV_ACTION, (u32)g_s16(ctx, obj + PLAYER_ACTION));
    g_w16(ctx, obj + PLAYER_ACTION, action);
    if (!guest_call(ctx, PSO3_TObjPlayer_IsMinusOne, (u32)(s32)(s16)arg)) g_w16(ctx, obj + PLAYER_ACTION_ARG, arg);
    u32 shift = (u32)(s32)(s16)action & 63;
    g_w32(ctx, obj + PLAYER_ACTION_MASK, shift < 32 ? 1u << shift : 0);
    guest_call(ctx, PSO3_TObjPlayer_OrFlags334, obj, 0x10);
}

/* The game's phase jump tables map Begin/Update/Control/Stop/unused/Request/
 * End/Interrupt/ForceStop to these child functions. r4 becomes the table base
 * before the original calls a child, so retain that argument as well. */
static void action_phase2b(CPUState* ctx, u32 table, const u32 children[9])
{
    u32 obj = ctx->gpr[3], phase = (u32)(s32)(s16)ctx->gpr[4];
    if (phase <= 8 && children[phase]) guest_call(ctx, children[phase], obj, table);
}
/** 800E131C PSO3_TObjPlayer_Action10_AnimState (31): r3=player,r4=phase;
 * dispatch animation-state phase callback. */
void port_TObjPlayer_Action10_AnimState(CPUState* ctx)
{
    static const u32 children[9] = {PSO3_PlayerAct_AnimState_Begin,PSO3_PlayerAct_AnimState_Update,PSO3_Stub_Nop_DG,
        PSO3_PlayerAct_AnimState_Stop,0,PSO3_PlayerAct_AnimState_Request,PSO3_PlayerAct_AnimState_End,PSO3_PlayerAct_AnimState_Interrupt,PSO3_Stub_Nop_DH};
    action_phase2b(ctx, G_SWITCHDATA_D_0CA0, children);
}
/** 800E8348 PSO3_TObjPlayer_Action04_Run (31): r3=player,r4=phase;
 * dispatch run action callback. */
void port_TObjPlayer_Action04_Run(CPUState* ctx)
{
    static const u32 children[9] = {PSO3_PlayerAct_Run_Begin,PSO3_PlayerAct_Run_Update,PSO3_PlayerAct_Run_Control,
        PSO3_PlayerAct_Run_Stop,0,PSO3_PlayerAct_Run_Request,PSO3_PlayerAct_Run_End,PSO3_PlayerAct_Run_Interrupt,PSO3_PlayerAct_Run_ForceStop};
    action_phase2b(ctx, G_SWITCHDATA_D_0E74, children);
}
/** 800E8CA4 PSO3_TObjPlayer_Action02_Walk (31): r3=player,r4=phase;
 * dispatch walk action callback. */
void port_TObjPlayer_Action02_Walk(CPUState* ctx)
{
    static const u32 children[9] = {PSO3_PlayerAct_Walk_Begin,PSO3_PlayerAct_Walk_Update,PSO3_PlayerAct_Walk_Control,
        PSO3_PlayerAct_Walk_Stop,0,PSO3_PlayerAct_Walk_Request,PSO3_PlayerAct_Walk_End,PSO3_PlayerAct_Walk_Interrupt,PSO3_PlayerAct_Walk_ForceStop};
    action_phase2b(ctx, G_SWITCHDATA_D_0EBC, children);
}
/** 800E94DC PSO3_TObjPlayer_Action01_Idle (31): r3=player,r4=phase;
 * dispatch idle action callback. */
void port_TObjPlayer_Action01_Idle(CPUState* ctx)
{
    static const u32 children[9] = {PSO3_PlayerAct_Idle_Begin,PSO3_PlayerAct_Idle_Update,PSO3_PlayerAct_Idle_Control,
        PSO3_Stub_Nop_CG,0,PSO3_PlayerAct_Idle_Request,PSO3_Stub_Nop_CI,PSO3_PlayerAct_Idle_Interrupt,PSO3_Stub_Nop_CH};
    action_phase2b(ctx, G_SWITCHDATA_D_0EE0, children);
}

/** 800E736C PSO3_TObjPlayer_CanStartActionWithSlotKind (24): r3=player,
 * r4=kind; kind2 additionally requires an eligible equipped cane; returns bool. */
void port_TObjPlayer_CanStartActionWithSlotKind(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], kind = ctx->gpr[4];
    if (kind == 2) {
        u32 item = guest_call(ctx, PSO3_Item_GetSlotKind6, obj);
        if (!item || !guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0_Thunk, item)) { ctx->gpr[3] = 0; return; }
    }
    guest_call(ctx, PSO3_TObjPlayer_CanStartAction, obj);
}
/** 800E73CC PSO3_TObjPlayer_CanStartAction (50): r3=player;
 * check ordered general/action/state gates and field-scene eligibility. */
void port_TObjPlayer_CanStartAction(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], allowed = 0;
    if (!guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, obj, 0x20006) &&
        !guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, obj, 0x02000000u) &&
        !guest_call(ctx, PSO3_TObj_TestFlags334, obj, 2) &&
        !guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, obj, 0x00548000u)) {
        int ready = 1;
        if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, obj)) {
            if (guest_call(ctx, PSO3_TObj_HasFlag334_100, obj) || !guest_call(ctx, PSO3_Bits32_Test_Thunk17, obj)) ready = 0;
        }
        if (ready) allowed = guest_call(ctx, PSO3_TObjPlayer_IsStoredSubOutsideList, obj) != 0;
    }
    ctx->gpr[3] = allowed;
}

/** 8011E3E0 PSO3_AnimScript_FindFrames (48): r4=animation record;
 * scan variable-length script for matching motion, update frame/time and return1.
 * Unterminated/corrupt scripts have the original unbounded-scan behavior. */
void port_AnimScript_FindFrames(CPUState* ctx)
{
    u32 record = ctx->gpr[4], script = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR_ON);
    for (;;) {
        s32 flags = g_s16(ctx, script);
        if (flags == -1) break;
        if (!(flags & 1)) {
            if (!(flags & 2)) break;
            if ((s32)g_u16(ctx, record) == g_s16(ctx, script + 4)) {
                s32 index = g_s16(ctx, record + 6);
                if (index >= g_s16(ctx, script + 6)) { g_w16(ctx, record + 6, 0); index = 0; }
                u32 frame = script + (u32)(index * 2 + 4) * 2;
                g_w16(ctx, record + 4, (u32)g_s16(ctx, frame));
                g_w32(ctx, record + 8, (u32)g_s16(ctx, frame + 2));
                ctx->gpr[3] = 1; return;
            }
        }
        s32 halfwords = g_s16(ctx, script + 2) / 2;
        script += (u32)(halfwords + 2) * 2;
    }
    ctx->gpr[3] = 0;
}

/** 80125454 PSO3_Field_FindNearestTrackedPlayer (49): r4=position,
 * f1=squared radius; return whether a tracked player is inside the radius.
 * Mode1 scans the live tracked count; other modes test the single position. */
void port_Field_FindNearestTrackedPlayer(CPUState* ctx)
{
    u32 position = ctx->gpr[4], result = 0;
    f64 saved = ctx->fpr[31]; ctx->fpr[31] = ctx->fpr[1];
    if (guest_call(ctx, PSO3_Mode_StubbedModeFlag) == 1) {
        if (g_u32(ctx, G_GAME_CAMERA_OBJ)) {
            s32 count = (s32)guest_call(ctx, PSO3_GetGlobal7A98);
            for (s32 i = 0; i < count; ++i) {
                guest_call(ctx, PSO3_Vec3_DistSq, position,
                    g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMCTRL_CELL_EYE + (u32)i * 12);
                if (ctx->fpr[1] < ctx->fpr[31]) { result = 1; break; }
            }
        }
    } else if (g_u32(ctx, G_GAME_CAMERA_OBJ)) {
        guest_call(ctx, PSO3_Vec3_DistSq, position, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMCTRL_EYE);
        result = ctx->fpr[1] < ctx->fpr[31];
    }
    ctx->fpr[31] = saved; ctx->gpr[3] = result;
}

/** 80145950 PSO3_TEffect_AdvanceLifetime (16): r3=effect;
 * delete if age exceeds limit, else add the float timestep (also on unordered). */
void port_TEffect_AdvanceLifetime(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    set_fpr_single(ctx, 1, g_f32(ctx, obj + EFFECT_AGE)); set_fpr_single(ctx, 0, g_f32(ctx, obj + EFFECT_LIMIT));
    if (ctx->fpr[1] > ctx->fpr[0]) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
    else {
        set_fpr_single(ctx, 0, ctx->fpr[1] + g_f32(ctx, obj + EFFECT_STEP));
        g_w32(ctx, obj + EFFECT_AGE, lf_f32bits((f32)ctx->fpr[0]));
    }
}

/* TTypewriterConfig fields (named in readability round 3). */
enum {
    TWCFG_FLAGS = 0x14,   /* u16 flags, copied to TW_FLAGS */
    TWCFG_SHOWN = 0x10,   /* u32 shown count, copied to TW_SHOWN */
    TWCFG_STRING = 0x18,   /* u32 string pointer, copied to TW_STRING */
};

/* TTypewriter fields (named in readability round 3). */
enum {
    TW_ASPECT_SCALE = 0x2C,   /* f32 aspect scale from Video_GetAspectScale */
};

/** 80161FB8 PSO3_Video_GetAspectScale_Thunk (48): r3=record;
 * construct display record from current video configuration and aspect scale,
 * returning the record (the historical name is misleading). */
void port_Video_GetAspectScale_Thunk(CPUState* ctx)
{
    u32 obj = ctx->gpr[3]; guest_call(ctx, PSO3_Vt8045b260_Ctor, obj);
    g_w32(ctx, obj + 8, G_TTYPEWRITER_VTABLE);
    u32 config = g_u32(ctx, G_WIDGET_DEFAULTS_PTR);
    set_fpr_single(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5DDC));
    const u32 destinations[] = {0xC, 0x10, 0x1C};
    for (u32 k = 0; k < 3; ++k) {
        set_fpr_single(ctx, 1, g_f32(ctx, config + 4 + k * 4));
        g_w32(ctx, obj + destinations[k], lf_f32bits((f32)ctx->fpr[1]));
    }
    g_w16(ctx, obj + TW_FLAGS, g_u32(ctx, config + TWCFG_FLAGS));
    g_w32(ctx, obj + TW_MAX_WIDTH, g_u32(ctx, GUEST_R2 - 0x5DDC));
    g_w32(ctx, obj + TW_SHOWN, g_u32(ctx, config + TWCFG_SHOWN));
    guest_call(ctx, PSO3_Video_GetAspectScale, (u32)g_s8(ctx, obj + 4));
    g_w32(ctx, obj + TW_ASPECT_SCALE, lf_f32bits((f32)ctx->fpr[1]));
    if (g_u16(ctx, obj + TW_FLAGS) & 4) {
        set_fpr_single(ctx, 0, g_f32(ctx, obj + TW_ASPECT_SCALE) * (f64)g_f32(ctx, GUEST_R2 - 0x5DC4)); /* f32 0.5: scale when flag 4 is set */
        g_w32(ctx, obj + TW_ASPECT_SCALE, lf_f32bits((f32)ctx->fpr[0]));
    }
    set_fpr_single(ctx, 1, g_f32(ctx, obj + TW_ASPECT_SCALE)); set_fpr_single(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5DDC));
    if (ctx->fpr[1] <= ctx->fpr[0]) g_w32(ctx, obj + TW_MAX_WIDTH, g_u32(ctx, GUEST_R2 - 0x5DE0)); /* f32 900000.0 replaces a zero or negative value */
    g_w32(ctx, obj + TW_STRING, g_u32(ctx, config + TWCFG_STRING)); ctx->gpr[3] = obj;
}

/** 80167670 PSO3_FileType_ComputeScaledMagic (42): r3=type,r4=level,r5=group;
 * combine indexed magic value and signed level adjustment, returning float f1.
 * Keeps integer-conversion scratch and PPC fused rounding. */
void port_FileType_ComputeScaledMagic(CPUState* ctx)
{
    u32 type = ctx->gpr[3], level = ctx->gpr[4], group = ctx->gpr[5];
    u32 sp = port_frame_enter(ctx, 0x20);
    u32 index = guest_call(ctx, PSO3_Math_Index16, type, level, group);
    u32 category = g_u8(ctx, G_KB_KEY_TABLE + index);
    level += (u32)(s32)g_s8(ctx, G_KB_STEP_LEFT_TABLE + category);
    guest_call(ctx, PSO3_FileType_GetMagic, type, index, sp + STK_MAGIC_OUT, 0);
    guest_call(ctx, PSO3_Math_ScaleIntByConst, type, g_u32(ctx, sp + STK_MAGIC_OUT));
    set_fpr_single(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5D08) * ctx->fpr[1]); /* f32 0.5 scale */
    ctx->fpr[2] = read_f64(ctx, G_INT_TO_F64_BIAS_A);
    set_fpr_single(ctx, 1, biased2b(ctx, sp + STK_MAGIC_BIAS, level) - ctx->fpr[2]);
    set_fpr_single(ctx, 3, g_f32(ctx, GUEST_R2 - 0x5D0C)); /* f32 19.0 */
    set_fpr_single(ctx, 2, g_f32(ctx, GUEST_R2 - 0x5D10)); /* f32 1.0 */
    lf_fma(ctx, 0, 3, 1, 0, 1, 0, 0);
    set_fpr_single(ctx, 1, ctx->fpr[2] + ctx->fpr[0]);
    ctx->gpr[3] = level ^ 0x80000000u;
    port_frame_leave(ctx, 0x20);
}

/* TLightFlashEffect fields (named in readability round 3). */
enum {
    FLASH_LIGHT_PARAM_B = 0x58,   /* f32 start value of second LightFlash_AddOrUpdate param (f2) */
    FLASH_LIGHT_PARAM_A = 0x5C,   /* f32 start value of first LightFlash_AddOrUpdate param (f1) */
};

/** 80141128 PSO3_TLightFlashEffect_Update (128): r3=effect; interpolate
 * light intensity/radius across two lifetime halves and move particle position/
 * color toward its phase target. Calls particle/light services and may delete. */
void port_TLightFlashEffect_Update(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], sp = port_frame_enter(ctx, 0x70);
    f64 old30 = ctx->fpr[30], paired30 = ctx->ps1[30];
    f64 old31 = ctx->fpr[31], paired31 = ctx->ps1[31];
    if (!guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, obj + FLASH_PLAYER_SLOT))) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
    } else {
        guest_call(ctx, PSO3_ParticleCtrl_CopyPosAndRgba2, sp + STK_FLASH_POS, sp + STK_FLASH_RGBA_B, g_u16(ctx, obj + FLASH_PLAYER_SLOT));
        ctx->fpr[3] = read_f64(ctx, G_F64_I2D_BIAS_1F00);
        set_fpr_single(ctx, 0, biased2b(ctx, sp + STK_FLASH_BIAS_LIFE, g_u32(ctx, obj + FLASH_DURATION)) - ctx->fpr[3]);
        set_fpr_single(ctx, 1, g_f32(ctx, GUEST_R2 - 0x6410)); /* f32 0.5: half of the lifetime */
        set_fpr_single(ctx, 6, ctx->fpr[1] * ctx->fpr[0]);
        lf_fctiw(ctx, 0, 6, 1); store_double2b(ctx, sp + STK_FLASH_BIAS_AGE, 0);
        u32 age = g_u32(ctx, obj + FLASH_AGE);
        int first = (s32)age < g_s32(ctx, sp + STK_FLASH_BIAS_AGE + 4);
        f64 age_float = biased2b(ctx, sp + STK_FLASH_BIAS_AGE, age) - ctx->fpr[3];
        if (first) {
            set_fpr_single(ctx, 4, g_f32(ctx, G_GAME_LIGHT_VEC3_Z));
            set_fpr_single(ctx, 5, g_f32(ctx, G_GAME_LIGHT_VEC3_Y));
            set_fpr_single(ctx, 1, g_f32(ctx, obj + FLASH_LIGHT_PARAM_B) - ctx->fpr[4]);
            set_fpr_single(ctx, 0, g_f32(ctx, obj + FLASH_LIGHT_PARAM_A) - ctx->fpr[5]);
            set_fpr_single(ctx, 2, (f64)(f32)age_float / ctx->fpr[6]);
            lf_fma(ctx, 31, 2, 1, 4, 1, 0, 0);
            lf_fma(ctx, 30, 2, 0, 5, 1, 0, 0);
        } else {
            set_fpr_single(ctx, 4, g_f32(ctx, obj + FLASH_LIGHT_PARAM_B));
            set_fpr_single(ctx, 5, g_f32(ctx, obj + FLASH_LIGHT_PARAM_A));
            set_fpr_single(ctx, 1, g_f32(ctx, G_GAME_LIGHT_VEC3_Z) - ctx->fpr[4]);
            set_fpr_single(ctx, 0, g_f32(ctx, G_GAME_LIGHT_VEC3_Y) - ctx->fpr[5]);
            set_fpr_single(ctx, 2, age_float);
            set_fpr_single(ctx, 2, ctx->fpr[2] - ctx->fpr[6]);
            set_fpr_single(ctx, 2, ctx->fpr[2] / ctx->fpr[6]);
            lf_fma(ctx, 30, 2, 1, 4, 1, 0, 0);
            lf_fma(ctx, 31, 2, 0, 5, 1, 0, 0);
        }
        u32 id = (u16)guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, g_u32(ctx, obj + FLASH_PARTICLE_OBJ));
        ctx->fpr[1] = first ? ctx->fpr[30] : ctx->fpr[31];
        ctx->fpr[2] = first ? ctx->fpr[31] : ctx->fpr[30];
        guest_call(ctx, PSO3_LightFlash_AddOrUpdate, id);
        if (first) guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, sp + STK_FLASH_RGBA_A, sp + STK_FLASH_RGBA_B);
        set_fpr_single(ctx, 1, g_f32(ctx, obj + FLASH_MOVE_STEP));
        guest_call(ctx, PSO3_Vec3_MoveTowards_8009F624, obj + FLASH_POS, first ? obj + FLASH_TARGET_POS : sp + STK_FLASH_POS, obj + FLASH_POS);
        set_fpr_single(ctx, 1, g_f32(ctx, GUEST_R2 - 0x640C)); /* f32 0.1: move-toward step */
        guest_call(ctx, PSO3_Vec3_MoveToward, first ? sp + STK_FLASH_RGBA_A : obj + FLASH_COLOR,
                   first ? obj + FLASH_COLOR : sp + STK_FLASH_RGBA_B);
        id = (u16)guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, g_u32(ctx, obj + FLASH_PARTICLE_OBJ));
        guest_call(ctx, PSO3_Particle_CopyColorAndPos, id, obj + FLASH_POS, obj + FLASH_COLOR);
        u32 next = g_u32(ctx, obj + FLASH_AGE) + 1; g_w32(ctx, obj + FLASH_AGE, next);
        ctx->gpr[3] = g_u32(ctx, obj + FLASH_DURATION);
        if ((s32)ctx->gpr[3] < (s32)next) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
    }
    restore_paired2b(ctx, 31, old31, paired31);
    restore_paired2b(ctx, 30, old30, paired30);
    port_frame_leave(ctx, 0x70);
}

/** 801734C8 PSO3_WinScroll_DrawBar (122): r3=content,r4=window,r5=scroll
 * offset,r6=origin,r7=view extent. Draw textured track and pulsing thumb with
 * the original per-operation single precision and rectangle scaling callbacks. */
void port_WinScroll_DrawBar(CPUState* ctx)
{
    u32 content = ctx->gpr[3], window = ctx->gpr[4], scroll = ctx->gpr[5];
    u32 origin = ctx->gpr[6], extent = ctx->gpr[7], sp = port_frame_enter(ctx, 0x50);
    f64 old31 = ctx->fpr[31], paired31 = ctx->ps1[31];
    if (g_s32(ctx, window + WINDOW_FLAGS) >= 0) {
        set_fpr_single(ctx, 0, g_f32(ctx, content + 4)); set_fpr_single(ctx, 1, g_f32(ctx, extent + 4));
        int clipped = ctx->fpr[0] <= ctx->fpr[1];
        if (!clipped) {
            set_fpr_single(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5AE8)); /* f32 0.0 */
            clipped = ctx->fpr[1] < ctx->fpr[0];
        }
        if (!clipped) {
            guest_call(ctx, PSO3_Nj_Begin2D_8038D610, 0);
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_GAME_WINICON_TEXLIST));
            guest_call(ctx, PSO3_Nj_SetSpriteTexAndColor_8038D904, 0, 0xFF646464u);
            set_fpr_single(ctx, 2, (f64)g_f32(ctx, GUEST_R2 - 0x5AE0) + g_f32(ctx, window + RECT_SCALE)); /* f32 0.1196: track pulse base */
            set_fpr_single(ctx, 31, g_f32(ctx, GUEST_R2 - 0x5AE4) / ctx->fpr[2]); /* f32 -1.0 / pulse: draw scale */
            f32 x = g_f32(ctx, origin), y = g_f32(ctx, origin + 4);
            g_w32(ctx, sp + SCROLLBAR_RECT, lf_f32bits(x)); g_w32(ctx, sp + SCROLLBAR_RECT + 4, lf_f32bits(y));
            g_w32(ctx, sp + SCROLLBAR_RECT + 8, lf_f32bits((f32)((f64)g_f32(ctx, GUEST_R2 - 0x5ADC) + x)));
            g_w32(ctx, sp + SCROLLBAR_RECT + 0xC, lf_f32bits((f32)((f64)y + g_f32(ctx, extent + 4))));
            const u32 uv0[] = {0x5AD8,0x5AD4,0x5AD0,0x5ACC};
            for (u32 i = 0; i < 4; ++i) g_w32(ctx, sp + SCROLLBAR_RECT + 0x10 + i * 4, g_u32(ctx, GUEST_R2 - uv0[i]));
            guest_call(ctx, PSO3_Window_ScaleRect_801585A0, window, sp + SCROLLBAR_RECT);
            ctx->fpr[1] = ctx->fpr[31]; guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, sp + SCROLLBAR_RECT);
            u32 color = guest_call(ctx, PSO3_WinScroll_BlendBarPulseColor, 0x86, 0xFF, 0x41,
                g_u32(ctx, content + 8), 0x1C2, 0x12C, 0x13B, 0x14A);
            guest_call(ctx, PSO3_Nj_SetColorARGB_8038D954, color);
            set_fpr_single(ctx, 0, (f64)g_f32(ctx, GUEST_R2 - 0x5AC8) + g_f32(ctx, window + RECT_SCALE)); /* f32 0.1495: thumb pulse base */
            set_fpr_single(ctx, 31, g_f32(ctx, GUEST_R2 - 0x5AE4) / ctx->fpr[0]);
            set_fpr_single(ctx, 4, g_f32(ctx, content + 4)); set_fpr_single(ctx, 3, g_f32(ctx, extent + 4));
            if (ctx->fpr[4] <= ctx->fpr[3]) {
                set_fpr_single(ctx, 1, g_f32(ctx, origin + 4));
                set_fpr_single(ctx, 0, ctx->fpr[1] + ctx->fpr[3]);
            } else {
                set_fpr_single(ctx, 0, g_f32(ctx, scroll + 4) * ctx->fpr[3]);
                set_fpr_single(ctx, 0, ctx->fpr[0] / ctx->fpr[4]);
                set_fpr_single(ctx, 1, g_f32(ctx, origin + 4) + ctx->fpr[0]);
                set_fpr_single(ctx, 0, g_f32(ctx, window + 0x1C) * ctx->fpr[3]);
                set_fpr_single(ctx, 0, ctx->fpr[0] / ctx->fpr[4]);
                set_fpr_single(ctx, 0, ctx->fpr[1] + ctx->fpr[0]);
            }
            g_w32(ctx, sp + SCROLLBAR_RECT + 4, lf_f32bits((f32)ctx->fpr[1]));
            g_w32(ctx, sp + SCROLLBAR_RECT + 0xC, lf_f32bits((f32)ctx->fpr[0]));
            x = g_f32(ctx, origin);
            g_w32(ctx, sp + SCROLLBAR_RECT, lf_f32bits(x));
            g_w32(ctx, sp + SCROLLBAR_RECT + 8, lf_f32bits((f32)((f64)g_f32(ctx, GUEST_R2 - 0x5ADC) + x)));
            const u32 uv1[] = {0x5AC4,0x5AD4,0x5AC0,0x5ACC};
            for (u32 i = 0; i < 4; ++i) g_w32(ctx, sp + SCROLLBAR_RECT + 0x10 + i * 4, g_u32(ctx, GUEST_R2 - uv1[i]));
            guest_call(ctx, PSO3_Window_ScaleRect_801585A0, window, sp + SCROLLBAR_RECT);
            ctx->fpr[1] = ctx->fpr[31]; guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, sp + SCROLLBAR_RECT);
            guest_call(ctx, PSO3_Nj_End2D_8038D650);
        }
    }
    restore_paired2b(ctx, 31, old31, paired31);
    port_frame_leave(ctx, 0x50);
}

/** 8019513C PSO3_PlyMotion_IsClassGroupValid_Thunk (17): r3=wrapper;
 * return wrapped class group when valid, otherwise null. */
void port_PlyMotion_IsClassGroupValid_Thunk(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_PlyMotion_IsClassGroupValid, g_u32(ctx, obj)) ? g_u32(ctx, obj) : 0;
}
/* TPathProjectileB fields (named in readability round 3). */
enum {
    PROJ_PATH_RECORD = 0xAC,   /* u32: path record (+4 = point count) */
};

/** 8019B7A4 PSO3_TPathProjectileB_Draw (56): r3=projectile; draw optional
 * dotted path and textured motion model with ordered matrix operations. */
void port_TPathProjectileB_Draw(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Global5CF4_ActiveAndModeNot2or4) == 1 && !guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance)) {
        set_fpr_single(ctx, 1, g_f32(ctx, GUEST_R2 - 0x5234)); /* f32 1.0: dot spacing */
        guest_call(ctx, PSO3_Gfx_DrawDottedCurve, obj, g_u32(ctx, obj + PROJ_MODEL), g_u32(ctx, obj + PROJ_PATH_START));
    }
    if (!g_u32(ctx, obj + PROJ_FADE_STATE)) return;
    u32 textures = g_u32(ctx, G_PATH_PROJECTILE_TEXLIST);
    ctx->gpr[3] = textures;
    if (!textures) return;
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, textures); guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_Translate_80388288, obj + 0x38);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, obj + 0x60));
    guest_call(ctx, PSO3_Nj_Translate_80388288, obj + PROJ_SAMPLE_POINT);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, obj + PROJ_HEADING_B));
    guest_call(ctx, PSO3_Nj_RotateZ_80387920, 0, g_u32(ctx, obj + PROJ_BANK_ANGLE));
    if (g_u32(ctx, obj + PROJ_FADE_STATE) != 3) {
        set_fpr_single(ctx, 1, g_f32(ctx, obj + PROJ_FADE_VALUE));
        ctx->fpr[2] = ctx->fpr[1]; ctx->fpr[3] = ctx->fpr[1];
        guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);
    }
    set_fpr_single(ctx, 1, g_f32(ctx, obj + PROJ_LATERAL));
    guest_call(ctx, PSO3_Nj_DrawMotionEnvMap_80393F14, g_u32(ctx, obj + PROJ_MODEL), g_u32(ctx, obj + PROJ_PATH_RECORD));
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
}
/** 801D0654 PSO3_Object_GetSubField1c (22): r3=wrapper;
 * return attached record's field1c when enabled, otherwise0. */
void port_Object_GetSubField1c(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    ctx->gpr[3] = g_u32(ctx, obj + 0xC) && guest_call(ctx, PSO3_Object_Get4Bit0B, obj) ?
        g_u32(ctx, g_u32(ctx, obj + 0xC) + 0x1C) : 0;
}
/* ActionButtonMap fields (named in readability round 3). */
enum {
    ACTBTNMAP_INPUT = 0xC,   /* ptr to the underlying input object (0 = none) */
};

/** 801D07C0 PSO3_ActionButtonMap_IsPressed (29): r3=map,r4=mask;
 * test enabled mapped button and underlying input, returning final helper result. */
void port_ActionButtonMap_IsPressed(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], mask = ctx->gpr[4];
    if (g_u32(ctx, obj + ACTBTNMAP_INPUT) && guest_call(ctx, PSO3_Object_Get4Bit0, obj) &&
        guest_call(ctx, PSO3_Object_TestBits8B, obj, mask))
        guest_call(ctx, PSO3_Object_TestBits8A, g_u32(ctx, obj + ACTBTNMAP_INPUT), mask);
    else ctx->gpr[3] = 0;
}

/* TItemEffectWeapon fields (named in readability round 3). */
enum {
    TRAILVERT_COLOR = 0xC,   /* u32 colour of the first vertex; high byte = lifetime */
};

/** 801D64A4 PSO3_TItemEffectWeapon_Update (36): r3=trail;
 * decay paired vertices and truncate at the first expired high-byte lifetime.
 * Loop uses the original live pair count; corrupt counts need not terminate. */
void port_TItemEffectWeapon_Update(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], pair = 0;
    while ((s32)pair != g_s32(ctx, obj + TRAIL_COUNT) / 2) {
        u32 vertex = g_u32(ctx, obj + TRAIL_VERTS) + pair * 0x20;
        guest_call(ctx, PSO3_Counter_DecHighByte_Thunk, vertex + TRAILVERT_COLOR, 0x3F);
        if (!(g_u32(ctx, vertex + TRAILVERT_COLOR) & 0xFF000000u)) { g_w32(ctx, obj + TRAIL_COUNT, pair * 2); break; }
        guest_call(ctx, PSO3_Counter_DecHighByte_Thunk, g_u32(ctx, obj + TRAIL_VERTS) + pair * 0x20 + 0x1C, 0x3F);
        ++pair;
    }
}
/* TItemEffectWeapon fields (named in readability round 3). */
enum {
    TRAILVERT_POS2 = 0x10,   /* vec3 position of the pair's second vertex */
    TRAILVERT_COLOR2 = 0x1C,   /* u32 colour of the second vertex (masked 0x4FFFFFFF) */
};

/** 801D6810 PSO3_TItemEffectWeapon_PushTrailPair (61): r3=trail,r4/r5=endpoints;
 * shift up to32 vertices and prepend endpoint pair with its two color masks. */
void port_TItemEffectWeapon_PushTrailPair(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    if (!g_u32(ctx, obj + TRAIL_VERTS) || !a || !b) return;
    u32 count = g_u32(ctx, obj + TRAIL_COUNT);
    if (count == 32) g_w32(ctx, obj + TRAIL_COUNT, count - 2);
    count = g_u32(ctx, obj + TRAIL_COUNT);
    if (count) {
        u32 data = g_u32(ctx, obj + TRAIL_VERTS);
        guest_call(ctx, SDK_memmove, data + 0x20, data, count << 4);
    }
    for (u32 k = 0; k < 3; ++k) {
        set_fpr_single(ctx, 0, g_f32(ctx, b + k * 4));
        g_w32(ctx, g_u32(ctx, obj + TRAIL_VERTS) + k * 4, lf_f32bits((f32)ctx->fpr[0]));
    }
    g_w32(ctx, g_u32(ctx, obj + TRAIL_VERTS) + TRAILVERT_COLOR, g_u32(ctx, obj + TRAIL_COLOR));
    for (u32 k = 0; k < 3; ++k) {
        set_fpr_single(ctx, 0, g_f32(ctx, a + k * 4));
        g_w32(ctx, g_u32(ctx, obj + TRAIL_VERTS) + TRAILVERT_POS2 + k * 4, lf_f32bits((f32)ctx->fpr[0]));
    }
    g_w32(ctx, g_u32(ctx, obj + TRAIL_VERTS) + TRAILVERT_COLOR2, g_u32(ctx, obj + TRAIL_COLOR) & 0x4FFFFFFFu);
    ctx->gpr[3] = g_u32(ctx, obj + TRAIL_COUNT);
    g_w32(ctx, obj + TRAIL_COUNT, ctx->gpr[3] + 2);
}

/** 801DB37C PSO3_SubCmd_ValidateFieldObjTarget (21): r3=command;
 * return whether target exists and is not the local slot. */
void port_SubCmd_ValidateFieldObjTarget(CPUState* ctx)
{
    u32 command = ctx->gpr[3];
    if (!guest_call(ctx, PSO3_FieldObj_FindById_800B0D30, g_u16(ctx, command + 2))) ctx->gpr[3] = 0;
    else ctx->gpr[3] = guest_call(ctx, PSO3_TItem_IsLocalSlot, command, g_u16(ctx, command + 2)) == 0;
}
/* ActionRecord fields (named in readability round 3). */
enum {
    AREC_FIELD_134 = 0x134,   /* word block zeroed by Mem_ZeroThunkD (first field after head) */
    REC_BYTE_B = 0x151,   /* u8 cleared by Init, copied with the record */
    AREC_VALUE_A = 0x158,   /* u8 value, copied together with +0x159 */
    REC_BYTE_B2 = 0x159,   /* u8 cleared by Init, copied with +0x158 */
};

/** 801DEA4C PSO3_ActionRecord_Init (29): r3=record;
 * initialize four slot states, auxiliary storage and action flags in order. */
void port_ActionRecord_Init(CPUState* ctx)
{
    u32 obj = ctx->gpr[3]; g_w32(ctx, obj, 0);
    for (u32 k = 0; k < 4; ++k) guest_call(ctx, PSO3_CardSlotState_Init_801DEAC0, obj + 4 + k * 0x4C);
    guest_call(ctx, PSO3_Mem_ZeroThunkD, obj + AREC_FIELD_134);
    g_w32(ctx, obj + AREC_ID_COUNT, 0); g_w8(ctx, obj + AREC_COND, 0);
    g_w32(ctx, obj + AREC_FLAGS, 0); g_w8(ctx, obj + REC_BYTE_B, 0);
    g_w8(ctx, obj + AREC_VALUE_A, 0); g_w8(ctx, obj + REC_BYTE_B2, 0);
}
