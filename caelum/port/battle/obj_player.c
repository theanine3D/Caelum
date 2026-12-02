/* Battle batch 2a: lights, targeting, field objects, NPC reactions and warp gates.
 * Readable PAL guest-memory ports; registration waits for batch replay proof.
 * Host effects: object destruction, matrix operations and UI/virtual callbacks.
 * Registry loops and quicksort require the game's valid counts/indices.
 */
#include "port.h"
#include "leafops.h"

/* Virtual call target: the function pointer at byte offset slot of obj's vtable. */
#define VT2A(obj, slot) g_u32(ctx, g_u32(ctx, (obj) + 0x18u) + (slot))

/* Guest data tables and constants. */
#define LIGHT_PRESET_DIRS    G_LIGHT_PRESET_DIRS /* 0x18-byte records; f32 x3 direction first (-158, 15, 269 ...) */
#define LIGHT_PRESET_COLORS  G_LIGHT_PRESET_COLORS /* same records, f32 x3 colour (-165, 19, 287 ...) */
#define SLOT_KIND_PRIORITY   G_SLOT_KIND_PRIORITY /* u8 per action index: priority of a kind-3 action */
#define BAR_BIAS_SIGNED_F64  G_BAR_BIAS_SIGNED_F64 /* f64 2^52 + 2^31: int->double conversion bias (signed) */
#define BAR_BIAS_UNSIGNED_F64 G_BAR_BIAS_UNSIGNED_F64 /* f64 2^52: int->double conversion bias (unsigned) */
#define WARP_BIAS_SIGNED_F64 G_WARP_BIAS_SIGNED_F64 /* f64 2^52 + 2^31 (signed int bias) */
#define WARP_BIAS_UNSIGNED_F64 G_WARP_BIAS_UNSIGNED_F64 /* f64 2^52 (unsigned int bias) */
#define ASPECT_SCALE_TABLE   G_ASPECT_SCALE_TABLE /* f32 per aspect index: 34.0, 51.0, 68.0 ... */
#define FIELDOBJ_SORTED_TABLE G_FIELD_REGISTRY /* u32 pointers to field objects, sorted by id (u16 at +0x1C) */
#define FIELDBASE_VTABLE     G_FIELDBASE_VTABLE /* TObjFieldBase vtable */
#define EXPIRE_C_VTABLE      G_EXPIRE_C_VTABLE /* TExpireEffectC vtable */

/* Other game-object offsets used below. */
enum {
    LIGHT_DIR = 0x1C, LIGHT_COLOR = 0x28, LIGHT_PRESET = 0x34,
    FADE_MODE = 0x24,
    ITEM_EFFECT_BITS = 0x180,
    CURSOR_ACTION_LIST = 0x24, CURSOR_SELECTED_ACTION = 0x520,
    NPC_MOTION_INFO = 0x350, NPC_VARIANT = 0x368,
    FIELDOBJ_ID = 0x1C, FIELD_MAP = 0x10,
    WARP_RANGE = 0xAC, WARP_MOTION_TIME = 0xB0
};

/* Stack slots. */
enum {
    STK_PULSE_SCRATCH_RED = 0x28, STK_PULSE_SCRATCH_GREEN = 0x40, STK_PULSE_SCRATCH_BLUE = 0x58,
    STK_PULSE_OUT_RED = 0x38, STK_PULSE_OUT_GREEN = 0x50, STK_PULSE_OUT_BLUE = 0x68,
    STK_VOL_TEMP = 8,
    STK_PROBE_TARGET_COPY = 8, STK_PROBE_SOURCE_COPY = 0x20,
    STK_PROBE_TARGET = 0x38, STK_PROBE_SOURCE = 0x50,
    STK_PROBE_TARGET_POS = 0x40, STK_PROBE_SOURCE_POS = 0x58,
    STK_PROBE_TARGET_YAW = 0x4C, STK_PROBE_SOURCE_YAW = 0x64,
    STK_PROBE_SOURCE_COUNT = 0x54, STK_PROBE_TARGET_COUNT = 0x3C
};
enum { OBJ_VTABLE = 0x18, OBJ_POSITION = 0x38, OBJ_YAW = 0x60,
       FIELDOBJ_VOLUMES = 0xA4, FIELDOBJ_VOLUME_COUNT = 0xA8,
       FIELDOBJ_VOLUME_WORLD = 0x9C, FIELDOBJ_SHARED_SLOT = 0xA0,
       NPC_STATE = 0x326, NPC_SUBSTATE = 0x328, NPC_HOME_YAW = 0x384,
       WARP_WINDOW = 0xB0, WARP_PLAYER = 0xB8, WARP_INFO = 0xC0 };

static void set_fpr_single(CPUState* ctx, unsigned reg, f64 value)
{
    ctx->fpr[reg] = (f64)(f32)value;
    ctx->ps1[reg] = ctx->fpr[reg];
}
static f64 read_f64(CPUState* ctx, u32 at)
{
    return lf_f64(((u64)g_u32(ctx, at) << 32) | g_u32(ctx, at + 4));
}
static void store_double2a(CPUState* ctx, u32 at, unsigned reg)
{
    u64 bits = lf_f64bits(ctx->fpr[reg]);
    g_w32(ctx, at, (u32)(bits >> 32)); g_w32(ctx, at + 4, (u32)bits);
}
/* Preserve the original integer-conversion scratch words, including their bias. */
static f64 biased2a(CPUState* ctx, u32 at, u32 word)
{
    g_w32(ctx, at, 0x43300000u); g_w32(ctx, at + 4, word);
    return read_f64(ctx, at);
}

/** 80021A7C PSO3_TSceneLight_Update (32): approach preset direction/color,
 * then submit lighting. r3=light; calls the lighting backend. */
void port_TSceneLight_Update(CPUState* ctx)
{
    u32 light = ctx->gpr[3];
    /* Approach the preset direction by a fraction (f32 0.725). */
    set_fpr_single(ctx, 1, g_f32(ctx, GUEST_R2 - 0x7DC8));
    guest_call(ctx, PSO3_Vec3_ApproachFraction_80022774, light + LIGHT_DIR,
               LIGHT_PRESET_DIRS + g_u32(ctx, light + LIGHT_PRESET) * 0x18u);
    /* Same fraction (f32 0.725) for the colour. */
    set_fpr_single(ctx, 1, g_f32(ctx, GUEST_R2 - 0x7DC8));
    guest_call(ctx, PSO3_Vec3_ApproachFraction_80022774, light + LIGHT_COLOR,
               LIGHT_PRESET_COLORS + g_u32(ctx, light + LIGHT_PRESET) * 0x18u);
    /* Mark lighting dirty, then submit direction and colour. */
    g_w32(ctx, G_CAMERA_LIGHT_ACTIVE, 1);
    guest_call(ctx, PSO3_Light_SetDirAndColor, light + LIGHT_DIR, light + LIGHT_COLOR);
}

/** 80038A18 PSO3_TExpireEffectA_Dtor (22): destroy sprite, optionally free.
 * r3=object,r4=signed delete flag; returns object; host deletion side effects. */
void port_TExpireEffectA_Dtor(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    if (obj) {
        g_w32(ctx, obj + OBJ_VTABLE, G_GAME_PARTICLE0_VTABLE);
        guest_call(ctx, PSO3_TBillboardSprite_Dtor, obj, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_TBillboardSprite_OperatorDelete, obj);
    }
    ctx->gpr[3] = obj;
}

/** 8003B2C8 PSO3_TExpireEffectC_Dtor (22): C sprite destructor.
 * r3=object,r4=delete flag; returns object; may free guest object. */
void port_TExpireEffectC_Dtor(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    if (obj) {
        g_w32(ctx, obj + OBJ_VTABLE, EXPIRE_C_VTABLE);
        guest_call(ctx, PSO3_TBillboardSprite_Dtor, obj, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_TBillboardSprite_OperatorDelete, obj);
    }
    ctx->gpr[3] = obj;
}

/** 8003CEE0 PSO3_TObjCityAreaWarp_IsSceneCity (11): return scene==15. */
void port_TObjCityAreaWarp_IsSceneCity(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 15u;
}
/** 80049270 PSO3_Stub_Return0ViaThunk (10): normalize split-screen to bool. */
void port_Stub_Return0ViaThunk(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0;
}
/** 8004B37C PSO3_TFadeEffect_Update (23): dispatch fade mode1/2/3.
 * r3=effect; callbacks advance fade state. Other modes leave the object alone. */
void port_TFadeEffect_Update(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    switch (g_s32(ctx, obj + FADE_MODE)) {
    case 1: guest_call(ctx, PSO3_TFadeEffect_StepFadeOutB, obj); break;
    case 2: guest_call(ctx, PSO3_TFadeEffect_StepFadeInB, obj); break;
    case 3: guest_call(ctx, PSO3_TFadeEffect_StepFadeA, obj); break;
    }
}

/** 80066148 PSO3_TItemEquipBase_TryApplyEffect (26): set effect only when
 * prerequisite mask is present and effect mask absent. r3=item,r4=prereq,r5=effect;
 * returns whether set. Calls the original bit helpers in their original order. */
void port_TItemEquipBase_TryApplyEffect(CPUState* ctx)
{
    u32 bits = ctx->gpr[3] + ITEM_EFFECT_BITS, prerequisite = ctx->gpr[4], effect = ctx->gpr[5];
    u32 changed = 0;
    if (guest_call(ctx, PSO3_Bits32_Test_8001968C, bits, prerequisite) &&
        !guest_call(ctx, PSO3_Bits32_Test_8001968C, bits, effect)) {
        guest_call(ctx, PSO3_Bits32_Set, bits, effect); changed = 1;
    }
    ctx->gpr[3] = changed;
}
/** 800661B0 PSO3_TItemEquipBase_TryRemoveEffect (21): clear existing effect.
 * r3=item,r4=mask; returns whether removed. */
void port_TItemEquipBase_TryRemoveEffect(CPUState* ctx)
{
    u32 bits = ctx->gpr[3] + ITEM_EFFECT_BITS, mask = ctx->gpr[4], changed = 0;
    if (guest_call(ctx, PSO3_Bits32_Test_8001968C, bits, mask)) {
        guest_call(ctx, PSO3_Flags_AndNot_8001967C, bits, mask); changed = 1;
    }
    ctx->gpr[3] = changed;
}

/** 8009AFFC PSO3_CursorTarget_Matches_Thunk (8): forward record,type,index. */
void port_CursorTarget_Matches_Thunk(CPUState* ctx)
{
    guest_call(ctx, PSO3_CursorTarget_Matches, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
}
/** 8009B01C PSO3_CursorTarget_Matches (26): match both low-byte target keys.
 * r3=record,r4=type,r5=index; returns bool. */
void port_CursorTarget_Matches(CPUState* ctx)
{
    u32 record = ctx->gpr[3], type = ctx->gpr[4], index = ctx->gpr[5];
    u32 match = 0;
    if ((u8)guest_call(ctx, PSO3_GetByte0_8009a5cc, record) == (u8)type)
        match = (u8)guest_call(ctx, PSO3_Object_GetByte1D, record) == (u8)index;
    ctx->gpr[3] = match;
}
/** 8009BA20 PSO3_Quicksort_FloatKeyed8_Thunk (27): recursively partition
 * inclusive index range. r3/r4=list arguments,r5=low,r6=high; mutates list.
 * Garbage indices can recurse indefinitely, as in the original. */
void port_Quicksort_FloatKeyed8_Thunk(CPUState* ctx)
{
    u32 list = ctx->gpr[3], aux = ctx->gpr[4], low = ctx->gpr[5], high = ctx->gpr[6];
    if ((s32)low < (s32)high) {
        u32 pivot = guest_call(ctx, PSO3_Quicksort_FloatKeyed8, list, aux, low, high);
        guest_call(ctx, PSO3_Quicksort_FloatKeyed8_Thunk, list, aux, low, pivot - 1);
        guest_call(ctx, PSO3_Quicksort_FloatKeyed8_Thunk, list, aux, pivot + 1, high);
    }
}

/** 8009BC54 PSO3_TLockOnCursor_SetupLocalAttackArea (110): populate cursor
 * attack areas from selected action or sorted eligible actions. r3=cursor;
 * invokes targeting callbacks; list loops trust the game's record count. */
void port_TLockOnCursor_SetupLocalAttackArea(CPUState* ctx)
{
    u32 cursor = ctx->gpr[3];
    if (!guest_call(ctx, PSO3_Bits32_Test_Thunk5, cursor)) return;
    if (guest_call(ctx, PSO3_Global_Get5d88)) return;
    u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910,
        (u16)guest_call(ctx, PSO3_TLockOnCursor_GetTargetPlayer, cursor));
    if (!player) return;
    if (guest_call(ctx, PSO3_TObj_HasFlag334_100, player) &&
        guest_call(ctx, PSO3_Record_TestNotBit2, cursor + CURSOR_SELECTED_ACTION)) {
        u32 type = guest_call(ctx, PSO3_GetByte0_8009a5cc, cursor + CURSOR_SELECTED_ACTION);
        u32 index = guest_call(ctx, PSO3_Object_GetByte1D, cursor + CURSOR_SELECTED_ACTION);
        if (!guest_call(ctx, PSO3_Scene_IsBattleOrSubOutsideList)) {
            if (!guest_call(ctx, PSO3_TObjPlayer_IsSubScene0Or12) || (u8)type != 4 || (u8)index != 10) return;
        }
        guest_call(ctx, PSO3_TObjPlayer_ComputeAttackArea, cursor, player, 0, (u8)type, (u8)index);
        return;
    }
    s32 count = (s32)guest_call(ctx, PSO3_Object_Get0C, cursor + CURSOR_ACTION_LIST);
    u32 entry = guest_call(ctx, PSO3_Object_Get4K, cursor + CURSOR_ACTION_LIST);
    for (s32 i = 0; i < count; ++i, entry += 4) {
        u32 priority = guest_call(ctx, PSO3_TObjPlayer_CanStartGroundedAction, cursor, player, (u32)i);
        guest_call(ctx, PSO3_Object_SetHalf0G, entry, (u32)(s32)(s8)priority);
        guest_call(ctx, PSO3_Object_SetHalf2D, entry, (u32)(s32)(s16)i);
    }
    guest_call(ctx, PSO3_List_SortByLeadingPair, cursor + CURSOR_ACTION_LIST);
    entry = guest_call(ctx, PSO3_Object_Get4K, cursor + CURSOR_ACTION_LIST);
    u32 output = 0;
    for (s32 i = 0; i < count; ++i, entry += 4) {
        if (!(s16)guest_call(ctx, PSO3_Object_GetSignedHalf0F, entry)) continue;
        u32 key = guest_call(ctx, PSO3_Object_GetSignedHalf2E, entry);
        u32 index = guest_call(ctx, PSO3_Bits32_Test_Thunk15, player, (u32)(s32)(s16)key);
        key = guest_call(ctx, PSO3_Object_GetSignedHalf2E, entry);
        u32 type = guest_call(ctx, PSO3_Bits32_Test_Thunk14, player, (u32)(s32)(s16)key);
        guest_call(ctx, PSO3_TObjPlayer_ComputeAttackArea, cursor, player, output++,
                   (u32)(s32)(s16)type, (u32)(s32)(s16)index);
    }
}

/** 8009BED4 PSO3_TObjPlayer_CanStartGroundedAction (79): classify eligibility
 * for one action slot. r4=player,r5=slot; returns signed-byte priority/kind. */
void port_TObjPlayer_CanStartGroundedAction(CPUState* ctx)
{
    u32 player = ctx->gpr[4], slot = ctx->gpr[5];
    u32 kind = (u16)guest_call(ctx, PSO3_Bits32_Test_Thunk14, player, slot);
    u32 index = (u16)guest_call(ctx, PSO3_Bits32_Test_Thunk15, player, slot), result = 0;
    switch (kind) {
    case 1:
        if (guest_call(ctx, PSO3_Bits32_Test_Thunk16, player, 0)) result = 1;
        break;
    case 2:
        if (guest_call(ctx, PSO3_TObjPlayer_CanStartActionWithSlotKind, player, index)) result = 2;
        break;
    case 3:
        if (guest_call(ctx, PSO3_TObjPlayer_TryActionIfGrounded, player, index))
            result = g_u8(ctx, SLOT_KIND_PRIORITY + index);
        break;
    case 4:
        if (guest_call(ctx, PSO3_Bits32_Test_Thunk16, player, slot) &&
            guest_call(ctx, PSO3_Scene_IsBattleOrSubOutsideList) &&
            guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, player, 0x0043001Eu) &&
            (index == 9 || index == 10)) result = 15;
        break;
    case 5: result = (u32)(s32)(s8)(index + 3); break;
    }
    ctx->gpr[3] = result;
}

/** 8009F124 PSO3_WinScroll_BlendBarPulseColor (108): triangle pulse toward
 * white, opaque ARGB. r3..5=RGB,r6=time,r7=period,r8/9/10=start/peak/end.
 * Preserves scratch conversions and PPC fused-single operations. */
void port_WinScroll_BlendBarPulseColor(CPUState* ctx)
{
    u32 red = ctx->gpr[3], green = ctx->gpr[4], blue = ctx->gpr[5];
    u32 time = ctx->gpr[6], period = ctx->gpr[7];
    u32 start = ctx->gpr[8], peak = ctx->gpr[9], end = ctx->gpr[10];
    s32 phase = (s32)(time - (u32)port_div((s32)time, (s32)period) * period);
    u32 sp = port_frame_enter(ctx, 0x70);
    u32 packed = 0xFF000000u | ((red & 255) << 16) | ((green & 255) << 8) | (blue & 255);
    if (phase >= (s32)start && phase <= (s32)end) {
        u32 offset = phase < (s32)peak ? 8 : 0x18;
        u32 numerator = phase < (s32)peak ? (u32)phase - start : end - (u32)phase;
        u32 denominator = phase < (s32)peak ? peak - start : end - peak;
        ctx->fpr[2] = read_f64(ctx, BAR_BIAS_SIGNED_F64);
        set_fpr_single(ctx, 1, biased2a(ctx, sp + offset, numerator ^ 0x80000000u) - ctx->fpr[2]);
        set_fpr_single(ctx, 0, biased2a(ctx, sp + offset + 8, denominator ^ 0x80000000u) - ctx->fpr[2]);
        set_fpr_single(ctx, 5, ctx->fpr[1] / ctx->fpr[0]);
        ctx->fpr[4] = read_f64(ctx, BAR_BIAS_SIGNED_F64);
        ctx->fpr[3] = read_f64(ctx, BAR_BIAS_UNSIGNED_F64);
        u32 colors[3] = {red & 255, green & 255, blue & 255};
        const u32 scratch[3] = {STK_PULSE_SCRATCH_RED, STK_PULSE_SCRATCH_GREEN, STK_PULSE_SCRATCH_BLUE};
        const u32 converted[3] = {STK_PULSE_OUT_RED, STK_PULSE_OUT_GREEN, STK_PULSE_OUT_BLUE};
        packed = 0xFF000000u;
        for (u32 c = 0; c < 3; ++c) {
            unsigned delta = c == 0 ? 2 : 1, base = c == 0 ? 1 : 0;
            set_fpr_single(ctx, delta, biased2a(ctx, sp + scratch[c], (255 - colors[c]) ^ 0x80000000u) - ctx->fpr[4]);
            set_fpr_single(ctx, base, biased2a(ctx, sp + scratch[c] + 8, colors[c]) - ctx->fpr[3]);
            unsigned dest = c == 0 ? 2 : c == 1 ? 1 : 0;
            lf_fma(ctx, dest, delta, 5, base, 1, 0, 0);
            unsigned integer = c == 1 ? 2 : dest;
            lf_fctiw(ctx, integer, dest, 1);
            store_double2a(ctx, sp + converted[c], integer);
            packed |= (g_u32(ctx, sp + converted[c] + 4) & 255) << (16 - c * 8);
        }
    }
    port_frame_leave(ctx, 0x70);
    ctx->gpr[3] = packed;
}

/** 800A669C PSO3_TObjNpcBase_StateTurnToHome (57): initiate/advance home yaw.
 * r3=NPC; virtual motion callbacks and signed-angle stepping. */
void port_TObjNpcBase_StateTurnToHome(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    s32 state = g_s16(ctx, obj + NPC_SUBSTATE);
    u32 yaw = g_u32(ctx, obj + OBJ_YAW), home = g_u32(ctx, obj + NPC_HOME_YAW);
    if (state == 0) {
        g_w16(ctx, obj + NPC_SUBSTATE, yaw == home ? 1 : 2);
        guest_call(ctx, VT2A(obj, 0x14C), obj, yaw != home);
    } else if (state == 2) {
        if (yaw != home) {
            u32 speed = g_u32(ctx, g_u32(ctx, obj + NPC_MOTION_INFO) + 8);
            g_w32(ctx, obj + OBJ_YAW, guest_call(ctx, PSO3_S16_StepToward, yaw, home, speed));
        } else {
            g_w16(ctx, obj + NPC_SUBSTATE, 1);
            guest_call(ctx, VT2A(obj, 0x14C), obj, 0);
        }
    }
}
/** 800A6780 PSO3_TObjNpcBase_StartReaction (61): enter reaction state1..4
 * from configured variant; r3=NPC. Already-reacting states1..5 are retained. */
void port_TObjNpcBase_StartReaction(CPUState* ctx)
{
    u32 obj = ctx->gpr[3]; s32 current = g_s16(ctx, obj + NPC_STATE);
    if (current >= 1 && current < 6) return;
    s32 variant = g_s32(ctx, obj + NPC_VARIANT);
    g_w16(ctx, obj + NPC_STATE, variant >= 1 && variant <= 3 ? variant + 1 : 1);
    g_w16(ctx, obj + NPC_SUBSTATE, 0);
    guest_call(ctx, VT2A(obj, 0x14C), obj, 0);
}

/** 800B0D30 PSO3_FieldObj_FindById (49): resolve player IDs0..11 or binary
 * search sorted field registry. r3=16-bit ID; returns object/null. */
void port_FieldObj_FindById(CPUState* ctx)
{
    u32 id = (u16)ctx->gpr[3];
    if (id == 0xFFFF) { ctx->gpr[3] = 0; return; }
    if (id < 12) { guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, id); return; }
    s32 low = 0, high = (s32)(g_u32(ctx, G_FIELDOBJ_TOTAL_COUNT) - 1);
    while (low < high) {
        s32 middle = (s32)((u32)low + (u32)high) / 2;
        u32 obj = g_u32(ctx, FIELDOBJ_SORTED_TABLE + (u32)middle * 4);
        if (g_u16(ctx, obj + FIELDOBJ_ID) < id) low = middle + 1;
        else high = middle;
    }
    u32 obj = g_u32(ctx, FIELDOBJ_SORTED_TABLE + (u32)low * 4);
    ctx->gpr[3] = obj && g_u16(ctx, obj + FIELDOBJ_ID) == id ? obj : 0;
}

/* TObjFieldBase fields (named in readability round 3). */
enum {
    VOLUME_WORLD_POS = 0x1C,   /* vec3 world position of the volume (local pos rotated + object pos) */
};

/** 800B0EB4 PSO3_TObjFieldBase_UpdateVolumeWorldPos (47): transform each
 * collision part's local center to world space. r3=object; matrix side effects. */
void port_TObjFieldBase_UpdateVolumeWorldPos(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    if (!obj || !g_u32(ctx, obj + FIELDOBJ_VOLUMES)) return;
    if (!guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, obj)) return;
    u32 sp = port_frame_enter(ctx, 0x30);
    s32 count = g_s32(ctx, obj + FIELDOBJ_VOLUME_COUNT);
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, obj + OBJ_YAW));
    for (s32 i = 0; i < count; ++i) {
        u32 offset = (u32)i * 0x2C;
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_VOL_TEMP, g_u32(ctx, obj + FIELDOBJ_VOLUMES) + offset);
        guest_call(ctx, PSO3_Nj_CalcVectorCur_80388018, sp + STK_VOL_TEMP, sp + STK_VOL_TEMP);
        guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, sp + STK_VOL_TEMP, obj + OBJ_POSITION);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, g_u32(ctx, obj + FIELDOBJ_VOLUMES) + offset + VOLUME_WORLD_POS, sp + STK_VOL_TEMP);
    }
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    port_frame_leave(ctx, 0x30);
}

/** 800B1A48 PSO3_FieldObjRegistry_FindProximityHit (89): test nearby objects'
 * collision part lists. r4=source,r5=position,r6=optional hit output; returns bool.
 * Keeps both24-byte stack descriptors and invokes the collision/copy callees. */
void port_FieldObjRegistry_FindProximityHit(CPUState* ctx)
{
    u32 source = ctx->gpr[4], position = ctx->gpr[5], output = ctx->gpr[6];
    if (!source || !g_u32(ctx, source + FIELDOBJ_VOLUMES)) { ctx->gpr[3] = 0; return; }
    u32 sp = port_frame_enter(ctx, 0x80);
    g_w32(ctx, sp + STK_PROBE_SOURCE, g_u32(ctx, source + FIELDOBJ_VOLUMES));
    g_w32(ctx, sp + STK_PROBE_SOURCE_COUNT, g_u32(ctx, source + FIELDOBJ_VOLUME_COUNT));
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_PROBE_SOURCE_POS, position);
    g_w32(ctx, sp + STK_PROBE_SOURCE_YAW, g_u32(ctx, source + OBJ_YAW));
    for (s32 i = g_s32(ctx, G_FIELD_OBJ_COUNT); i < g_s32(ctx, G_FIELDOBJ_TOTAL_COUNT); ++i) {
        u32 target = guest_call(ctx, PSO3_FieldObjRegistry_At, (u32)i);
        if (!target || target == source) continue;
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, target, 0x80000800u)) continue;
        if (!g_u32(ctx, target + FIELDOBJ_VOLUMES)) continue;
        guest_call(ctx, PSO3_Vec3_DistXZSq_8009F360, source + OBJ_POSITION, target + OBJ_POSITION);
        if (!(ctx->fpr[1] < (f64)g_f32(ctx, GUEST_R2 - 0x6CC8))) continue;
        g_w32(ctx, sp + STK_PROBE_TARGET, g_u32(ctx, target + FIELDOBJ_VOLUMES));
        g_w32(ctx, sp + STK_PROBE_TARGET_COUNT, g_u32(ctx, target + FIELDOBJ_VOLUME_COUNT));
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_PROBE_TARGET_POS, target + OBJ_POSITION);
        g_w32(ctx, sp + STK_PROBE_TARGET_YAW, g_u32(ctx, target + OBJ_YAW));
        for (u32 k = 0; k < 24; k += 4) g_w32(ctx, sp + STK_PROBE_TARGET_COPY + k, g_u32(ctx, sp + STK_PROBE_TARGET + k));
        for (u32 k = 0; k < 24; k += 4) g_w32(ctx, sp + STK_PROBE_SOURCE_COPY + k, g_u32(ctx, sp + STK_PROBE_SOURCE + k));
        u32 hit = guest_call(ctx, PSO3_Collision_PartListsIntersect, sp + STK_PROBE_SOURCE_COPY, sp + STK_PROBE_TARGET_COPY);
        if (hit) {
            if (output) guest_call(ctx, PSO3_Struct2c_CopyMixed, output, hit);
            ctx->gpr[3] = 1; port_frame_leave(ctx, 0x80); return;
        }
    }
    ctx->gpr[3] = 0; port_frame_leave(ctx, 0x80);
}

/** 800B2964 PSO3_TObjFieldBase_Dtor (25): clear collision parts, destroy
 * root, optionally free. r3=object,r4=delete flag; returns object. */
void port_TObjFieldBase_Dtor(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    if (obj) {
        g_w32(ctx, obj + OBJ_VTABLE, FIELDBASE_VTABLE);
        g_w32(ctx, obj + FIELDOBJ_VOLUME_COUNT, 0); g_w32(ctx, obj + FIELDOBJ_VOLUMES, 0);
        guest_call(ctx, PSO3_TObjRootBase_Dtor, obj, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, obj);
    }
    ctx->gpr[3] = obj;
}
/** 800B29C8 PSO3_TObjFieldBase_Ctor (29): initialize field base and its
 * collision/flag members. r3=object; returns object. */
void port_TObjFieldBase_Ctor(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    guest_call(ctx, PSO3_TObjRootBase_Ctor, obj);
    g_w32(ctx, obj + OBJ_VTABLE, FIELDBASE_VTABLE);
    guest_call(ctx, PSO3_TObjFieldBase_ClearFirstWord, obj + 0x98);
    guest_call(ctx, PSO3_Bits32_Ctor, obj + FIELDOBJ_SHARED_SLOT);
    g_w32(ctx, obj + 0x90, 0); g_w32(ctx, obj + FIELDOBJ_VOLUME_COUNT, 0);
    g_w32(ctx, obj + FIELDOBJ_VOLUMES, 0); g_w16(ctx, obj + 0x94, 0xFFFF);
    g_w32(ctx, obj + FIELDOBJ_VOLUME_WORLD, 0); guest_call(ctx, PSO3_TObjFieldBase_ClearU16_96, obj);
    ctx->gpr[3] = obj;
}

/** 800B97F0 PSO3_TObjCardCityMapWarp_Update (55): advance/wrap motion
 * timer against the selected motion's last frame. r3=warp; preserves conversion scratch. */
void port_TObjCardCityMapWarp_Update(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], sp = port_frame_enter(ctx, 0x30);
    u32 variant = guest_call(ctx, PSO3_TObjCardCityMapWarp_GetVariantField1, obj);
    u32 motion = guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, G_CARD_CITY_MODEL_TABLE), variant);
    ctx->fpr[2] = read_f64(ctx, WARP_BIAS_SIGNED_F64);
    set_fpr_single(ctx, 1, biased2a(ctx, sp + 0x10, g_u32(ctx, obj + WARP_MOTION_TIME) ^ 0x80000000u) - ctx->fpr[2]);
    set_fpr_single(ctx, 0, ctx->fpr[1] + g_f32(ctx, GUEST_R2 - 0x6B98));
    ctx->fpr[3] = read_f64(ctx, WARP_BIAS_UNSIGNED_F64);
    set_fpr_single(ctx, 1, biased2a(ctx, sp + 8, g_u32(ctx, motion + 4) - 1) - ctx->fpr[3]);
    lf_fctiw(ctx, 0, 0, 1); store_double2a(ctx, sp + 0x18, 0);
    g_w32(ctx, obj + WARP_MOTION_TIME, g_u32(ctx, sp + 0x1C));
    u32 word = g_u32(ctx, obj + WARP_MOTION_TIME) ^ 0x80000000u;
    set_fpr_single(ctx, 0, biased2a(ctx, sp + 0x20, word) - ctx->fpr[2]);
    if (ctx->fpr[0] >= ctx->fpr[1]) {
        set_fpr_single(ctx, 0, biased2a(ctx, sp + 0x20, word) - ctx->fpr[2]);
        set_fpr_single(ctx, 0, ctx->fpr[0] - ctx->fpr[1]);
        lf_fctiw(ctx, 0, 0, 1); store_double2a(ctx, sp + 0x18, 0);
        g_w32(ctx, obj + WARP_MOTION_TIME, g_u32(ctx, sp + 0x1C));
    }
    port_frame_leave(ctx, 0x30);
}

/** 800C3864 PSO3_TObjMapWarp_CancelOrRefresh (144): maintain activation
 * windows and per-player proximity callbacks. r3=warp; UI/virtual side effects. */
void port_TObjMapWarp_CancelOrRefresh(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    if (!guest_call(ctx, VT2A(obj, 0x40), obj)) {
        u32 window = g_u32(ctx, obj + WARP_WINDOW);
        if (window) { guest_call(ctx, PSO3_Window_Close, window); g_w32(ctx, obj + WARP_WINDOW, 0); }
        return;
    }
    if (g_u32(ctx, obj + WARP_WINDOW)) {
        guest_call(ctx, PSO3_Flags4_ClearBit1, g_u32(ctx, obj + WARP_WINDOW));
        guest_call(ctx, PSO3_TAdDrawLineTask_ClearFlag10_80018220, g_u32(ctx, obj + WARP_WINDOW));
    }
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0)) {
        u32 info = g_u32(ctx, obj + WARP_INFO), found = 0;
        if (info) {
            guest_call(ctx, PSO3_Window_OpenPlayerInfoAndEnableByProximity, info);
            if (!guest_call(ctx, PSO3_Object_Get14C, g_u32(ctx, obj + WARP_INFO))) {
                guest_call(ctx, VT2A(obj, 0x38), obj); return;
            }
        }
        for (u32 slot = 0; slot < 4; ++slot) {
            set_fpr_single(ctx, 1, g_f32(ctx, obj + WARP_RANGE));
            u32 player = guest_call(ctx, PSO3_Lobby_GetPlayerInRange, obj, (u16)slot);
            if (!player) continue;
            found = 1;
            info = g_u32(ctx, obj + WARP_INFO);
            u32 id = info ? guest_call(ctx, PSO3_TObj_GetPlayerAndU16_1C, info) :
                           (u16)guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, player);
            guest_call(ctx, VT2A(obj, 0x3C), obj, id);
            if (guest_call(ctx, VT2A(obj, 0x48), obj, slot)) {
                guest_call(ctx, VT2A(obj, 0x38), obj);
                guest_call(ctx, VT2A(obj, 0x4C), obj, player);
            }
        }
        if (!found) guest_call(ctx, VT2A(obj, 0x38), obj);
    } else {
        set_fpr_single(ctx, 1, g_f32(ctx, obj + WARP_RANGE));
        u32 player = guest_call(ctx, PSO3_Lobby_GetPlayerInRange, obj, (u16)g_u32(ctx, G_GAME_HUD_SEAT));
        if (player) {
            guest_call(ctx, VT2A(obj, 0x3C), obj, g_u32(ctx, G_GAME_HUD_SEAT));
            u32 index = guest_call(ctx, PSO3_Get3CC, player);
            if (guest_call(ctx, VT2A(obj, 0x48), obj, index)) {
                guest_call(ctx, VT2A(obj, 0x38), obj);
                guest_call(ctx, VT2A(obj, 0x4C), obj, player);
            }
        } else guest_call(ctx, VT2A(obj, 0x38), obj);
    }
}

/** 800C44C4 PSO3_TObjMapWarp_CanActivate (57): gate warp by global locks,
 * selected player's busy state and flag334. r3=warp; returns bool. */
void port_TObjMapWarp_CanActivate(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], player = 0, slot = g_u16(ctx, obj + WARP_PLAYER);
    if (slot != 0xFFFF) {
        player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
        if (!player || guest_call(ctx, PSO3_TObj_HasFlag334_100, player)) { ctx->gpr[3] = 0; return; }
    }
    if (!g_u32(ctx, G_MAP_WARP_ENABLED) || g_u32(ctx, G_QVM_G_FREEZE)) { ctx->gpr[3] = 0; return; }
    if (player && guest_call(ctx, VT2A(player, 0x84), player)) { ctx->gpr[3] = 0; return; }
    ctx->gpr[3] = player ? guest_call(ctx, PSO3_TObj_TestFlags334_Thunk4, player) == 0 : 1;
}
/** 800C8A8C PSO3_Video_GetAspectScale (12): r3=player index; returns float
 * table value in f1, using the original game-data aspect selector. */
void port_Video_GetAspectScale(CPUState* ctx)
{
    u32 index = guest_call(ctx, PSO3_GetCurrentGameData_Thunk, ctx->gpr[3]);
    ctx->gpr[3] = ASPECT_SCALE_TABLE;
    set_fpr_single(ctx, 1, g_f32(ctx, ctx->gpr[3] + index * 4));
}
/** 800CD3D8 PSO3_TObjPlayer_IsMyFrameTurn (17): r3=player,r4=frame mask;
 * return player ID equals masked global frame. */
void port_TObjPlayer_IsMyFrameTurn(CPUState* ctx)
{
    u32 mask = ctx->gpr[4], player = ctx->gpr[3];
    u32 id = (u16)guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, player);
    ctx->gpr[3] = id == (g_u32(ctx, G_GAME_FIGURE_TICK) & mask);
}
/** 800CE080 PSO3_TObjPlayer_IsActiveInCurrentMap (20): r3=player; return
 * not disabled and stored map matches current map. */
void port_TObjPlayer_IsActiveInCurrentMap(CPUState* ctx)
{
    u32 player = ctx->gpr[3];
    ctx->gpr[3] = !guest_call(ctx, PSO3_TObjPlayer_TestFlag334_4, player) &&
        g_u32(ctx, player + FIELD_MAP) == g_u32(ctx, G_ADLINE_TREE_A);
}
/** 800CE910 PSO3_TObjPlayer_TickAttackBuff (17): r3=player; tick buff in
 * field sub-scenes, otherwise return0. */
void port_TObjPlayer_TickAttackBuff(CPUState* ctx)
{
    u32 player = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredSubOutsideList, player)) guest_call(ctx, PSO3_TNpcGroupA_TickAttackBuff, player);
    else ctx->gpr[3] = 0;
}
/** 800CEAF8 PSO3_TObjPlayer_TickStatus0F_DamageOverTime (21): r3=player;
 * tick field status only outside excluded/flagged states; return callee result/0. */
void port_TObjPlayer_TickStatus0F_DamageOverTime(CPUState* ctx)
{
    u32 player = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredSubOutsideList, player) && !guest_call(ctx, PSO3_TObjPlayer_IsFlag30_2000000, player))
        guest_call(ctx, PSO3_TNpcGroupA_TickStatus0F_DamageOverTime, player);
    else ctx->gpr[3] = 0;
}
/** 800CEB4C PSO3_TObjPlayer_HasStatus20InField (18): r3=player;
 * return flag20 test in field sub-scenes, otherwise0. */
void port_TObjPlayer_HasStatus20InField(CPUState* ctx)
{
    u32 player = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredSubOutsideList, player)) guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, player, 0x20);
    else ctx->gpr[3] = 0;
}
