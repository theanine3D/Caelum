/* Batch108: the remaining ports of the original 200-function queue (creature figures, card effects, scene
 * reloads and title layout) plus re-homed drafts that gained a witness.
 * Behavior-preserving PAL ports (pso_ep3_ports_batch108.md). Guest memory only through the accessors;
 * registers the original leaves for its callees (pass-through r3/r4/r5, float scratch) are mirrored. */
#include "port.h"
#include "layout.h"

#define FN8_HEAP_ALLOC     PSO3_Heap_Alloc_80134514   /* PSO3_Heap_Alloc(size) */
#define FN8_MARK_DELETE    PSO3_UIObject_MarkForDelete_80017B74   /* PSO3_UIObject_MarkForDelete(obj) */
#define FN8_WINDOW_CLOSE   PSO3_Window_Close   /* PSO3_Window_Close(win) */
#define FN8_SPRINTF        SDK_sprintf
#define FN8_SLOT_OBJ       PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC   /* PSO3_TCFigureCreatureBase_GetCardSlotObj(figure, -1) */
#define FN8_SLOT_SUB       PSO3_CardSlot_GetSubD8_80144FA0   /* PSO3_CardSlot_GetSubD8(slot) */
#define FN8_PROJECT        PSO3_Battle_ProjectToScreen   /* PSO3_Battle_ProjectToScreen(out, cell, 0) */
#define FN8_VEC3_COPY      PSO3_Vec3_Copy_8000EF4C   /* PSO3_Vec3_Copy(dst, src) */

enum { OBJ8_VTABLE = 0x18 };

/* PSO3_TCFigureCreatureBase_SpawnTechniqueEffect: figure fields, vtable slot, stack slots, constants */
enum {
    FIGURE_FACING = 0x188,            /* the figure's facing angle (Y rotation) */
    FIGURE_VT_GET_ORIGIN = 0x68,      /* vtable slot: get the figure's origin point (self, out) */
    SPAWN_STK_RECORD = 8,             /* the next attack record pointer */
    SPAWN_STK_TARGET = 0xC,           /* target point (3 floats) */
    SPAWN_STK_CAST = 0x18             /* cast point (3 floats) */
};
#define CP_F32_0_0        G_F_OFFSET_XY   /* f32 0.0 */
#define CP_CAST_FRONT     G_CP_CAST_FRONT   /* f32 6.0: cast point distance in front of the figure */
#define CP_TARGET_FRONT   CONST_POOL(-0x43E8)   /* f32 20.0: default target distance when there is no attack record */

/* PSO3_Card_ComputeEffect: ability context / action / record fields and stack slots */
enum {
    CARDFX_STK_REQUIRED = 8,          /* s16: required source card handle (-1 = none) */
    CARDFX_STK_RANGE = 0xA,           /* s16: attack range */
    CARDFX_STK_MODE = 0xC,            /* s32: target mode */
    CARDFX_STK_GROUP_FLAGS = 0x10,    /* 4 x s32 group flags */
    CARDFX_ACTION_SOURCE = 4,         /* s16: source card handle of the action */
    CARDFX_ACTION_HANDLES = 8,        /* 36 x s16 card handles (also the output list) */
    CARDFX_ACTX_SIDES = 0x2C,         /* 4 x pointer: per-player side data */
    CARDFX_SIDE_SLOTS = 0x70,         /* 8 field slots, 0x10 bytes each, handle in the first s16 */
    CARDFX_REC_FORCE = 0x44           /* s8: record forces the target to be listed */
};

/* PSO3_TCardAeUnloadA_Update / unload_tail_p108b: unload animation object fields */
enum {
    UNLOAD_FRAME = 0x1C,              /* frame counter */
    UNLOAD_TIME = 0x20,               /* f32 animation time */
    UNLOAD_PART_A = 0x24, UNLOAD_PART_B = 0x28, UNLOAD_PART_C = 0x2C,   /* the three animation parts */
    UNLOAD_COUNTER_A_DONE = 0x48,     /* released the hold on counter r13-0x3FBC */
    UNLOAD_COUNTER_B_DONE = 0x4C,     /* registered on counter r13-0x3FB8 */
    UNLOAD_TIMER = 0x50,              /* ticks up to 300 */
    UNLOAD_PART_C_FRAMES = 4          /* part C: frame count */
};
#define CP_UNLOAD_STEP    G_POOL_F32_0_5   /* f32 0.5: animation step per update */
#define MAGIC_DOUBLE_BIAS G_MAGIC_DOUBLE_BIAS           /* f64 0x4330000000000000 (2^52): int-to-float conversion bias */
#define BATTLE_STATE      G_BATTLE_STATE_804C6F40           /* battle state block; byte +6 is the battle state */

static void set_fpr(CPUState* ctx, unsigned reg, double value) { ctx->fpr[reg] = value; ctx->ps1[reg] = value; }
static void set_fpr_ps0(CPUState* ctx, unsigned reg, double value) { ctx->fpr[reg] = value; }
static double read_f64(CPUState* ctx, u32 at) {
    union { u64 u; double d; } v = { ((u64)g_u32(ctx, at) << 32) | g_u32(ctx, at + 4) };
    return v.d;
}
static double round_to_single(double v) { return (double)(float)v; }
static void write_f32(CPUState* ctx, u32 at, double value) { union { float f; u32 u; } v = { (float)value }; g_w32(ctx, at, v.u); }
static double magic108(CPUState* ctx, u32 at, u32 word) {
    g_w32(ctx, at, 0x43300000u);
    g_w32(ctx, at + 4, word);
    return read_f64(ctx, at);
}
static void clear_cr1eq108(CPUState* ctx) { ctx->cr &= ~(0x80000000u >> 6); }
static void fmadds_to_fpr(CPUState* ctx, unsigned out, double a, double c, double b) {
    double value;
    if (ppc_fma(ctx, a, c, b, true, false, false, &value)) set_fpr(ctx, out, value);
}
static void fmsubs_to_fpr(CPUState* ctx, unsigned out, double a, double c, double b) {
    double value;
    if (ppc_fma(ctx, a, c, b, true, true, false, &value)) set_fpr(ctx, out, value);
}
static void fnmsubs_to_fpr(CPUState* ctx, unsigned out, double a, double c, double b) {
    double value;
    if (ppc_fma(ctx, a, c, b, true, true, true, &value)) set_fpr(ctx, out, value);
}
static u32 fctiwz_store108(CPUState* ctx, unsigned reg, double value, u32 at) {
    u64 bits;
    union { u64 u; double d; } v;
    if (ppc_fctiw(ctx, value, true, &bits)) { v.u = bits; ctx->fpr[reg] = v.d; }
    v.d = ctx->fpr[reg];
    g_w32(ctx, at, (u32)(v.u >> 32));
    g_w32(ctx, at + 4, (u32)v.u);
    return (u32)v.u;
}
static u32 virtual_method(CPUState* ctx, u32 obj, u32 slot) { return g_u32(ctx, g_u32(ctx, obj + OBJ8_VTABLE) + slot); }
static void drop_field108(CPUState* ctx, u32 field, u32 fn) {
    const u32 object = g_u32(ctx, field);
    ctx->gpr[3] = object;
    if (object) { guest_call(ctx, fn, object); g_w32(ctx, field, 0); }
}

/* Batch108 part 2: technique effect spawn for creature figures, card effect target collection, the
 * card unload animation update and the Dark Gunner bone points. */

/* PSO3_TCFigureCreatureBase_SpawnTechniqueEffect (8020E428, 172 instructions). r3 figure, r4 technique
 * code (high half = kind, low half = technique index). Gets the figure's origin (virtual +0x68), builds
 * the cast point one unit in front of the figure (rotated by its facing, +0x188), and the target point
 * from the next attack record (or a default point in front when there is none). For kind 1 it spawns
 * the technique effect named by the index (jump table 0x80474648) and returns 1; any other kind or an
 * unhandled index returns 0. */
void port_TCFigureCreatureBase_SpawnTechniqueEffect(CPUState* ctx) {
    const u32 self = ctx->gpr[3], code = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 cast = sp + SPAWN_STK_CAST, target = sp + SPAWN_STK_TARGET, record = sp + SPAWN_STK_RECORD;
    const u32 facing = g_u32(ctx, self + FIGURE_FACING);
    /* clear the record, then get the figure origin into the cast point */
    g_w32(ctx, record, 0);
    guest_call(ctx, virtual_method(ctx, self, FIGURE_VT_GET_ORIGIN), self, cast);
    /* build the figure transform (translate to origin, rotate by facing) and put the cast point (0, 0, 6) through it */
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);
    guest_call(ctx, PSO3_Nj_Translate_80388288, cast);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, facing);
    set_fpr(ctx, 1, g_f32(ctx, CP_F32_0_0));
    set_fpr(ctx, 0, g_f32(ctx, CP_CAST_FRONT));
    write_f32(ctx, cast, ctx->fpr[1]); write_f32(ctx, cast + 4, ctx->fpr[1]); write_f32(ctx, cast + 8, ctx->fpr[0]);
    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, cast, cast);
    /* the target point: the next attack record's position, or (0, 0, 20) in front when there is none */
    guest_call(ctx, PSO3_CardFigure_NextAttackRecord, self, record, 0);
    const u32 rec = g_u32(ctx, record);
    if (rec) {
        guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC, rec, target, 0);
    } else {
        set_fpr(ctx, 1, g_f32(ctx, CP_F32_0_0));
        set_fpr(ctx, 0, g_f32(ctx, CP_TARGET_FRONT));
        write_f32(ctx, target, ctx->fpr[1]); write_f32(ctx, target + 4, ctx->fpr[1]); write_f32(ctx, target + 8, ctx->fpr[0]);
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, target, target);
    }
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    /* kind 1: spawn the effect named by the technique index (anything else: result 0) */
    u32 result = 0;
    if ((code >> 16) == 1) {
        result = 1;
        switch (code & 0xFFFFu) {
        case 0:  guest_call(ctx, PSO3_TTecFoie_Create2, self, cast, facing, 3); break;
        case 1:  guest_call(ctx, PSO3_TTecGiFoie_Create, self, cast, 2); break;
        case 2:  guest_call(ctx, PSO3_TTecRaFoie_Create, self, cast, target, 3); break;
        case 3:  guest_call(ctx, PSO3_TTecBarta_Create2, self, cast, facing, 2); break;
        case 4:  guest_call(ctx, PSO3_TTecGiBarta_CreateAndSpawn2, self, cast, facing, 2); break;
        case 5:  guest_call(ctx, PSO3_TTecRaBarta_Create3, self, cast, target, 2); break;
        case 6:  guest_call(ctx, PSO3_TCCTecZonde_Create, self, cast, target, 0xA); break;
        case 7:  guest_call(ctx, PSO3_TCCTecGiZonde_Spawn, self, cast, self, 2); break;
        case 8:  guest_call(ctx, PSO3_TTecRaZonde_Create, self, cast, 2); break;
        case 9: {
            const u32 attack = g_u32(ctx, record);
            if (attack) guest_call(ctx, PSO3_TCCTecGrants_CreateEffect, attack, target, 3);
            break;
        }
        case 13: guest_call(ctx, PSO3_TTecSifta_Create, self, cast, 3); break;
        case 15: guest_call(ctx, PSO3_TTecResta_Create, self, cast, 3); break;
        case 16: guest_call(ctx, PSO3_TTecAnti_Create, self, cast, 3); break;
        case 18: guest_call(ctx, PSO3_TechEffect17C_New, self, cast, facing, 2); break;
        default: result = 0; break;
        }
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Card_ComputeEffect (802769A0, 153 instructions). r3 ability context, r4 source action, r5
 * output action. Copies the action into the output, reads the attack range and target mode (stack
 * +0xA/+0xC/+8), then evaluates the four player groups (target modes 6..9 force mode 2; mode 8/9
 * also clears group 0's flag). It then walks each player's 36 card handles at action +8: every handle
 * owned by that player with an ability record is appended to the output list (output +8) when the
 * group flag is off or the record's +0x44 byte is set; otherwise the player's field slots 7..14 are
 * scanned and matching targets appended, and if none of them was valid the handle itself is appended
 * when it is a valid target and passes the status-condition check. Returns 0 when there is no range
 * or no owning player, otherwise 1. */
void port_Card_ComputeEffect(CPUState* ctx) {
    const u32 actx = ctx->gpr[3], action = ctx->gpr[4], out = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x70);
    const u32 mode_slot = sp + CARDFX_STK_MODE, flags = sp + CARDFX_STK_GROUP_FLAGS;
    const s16 owner = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (u32)(s32)g_s16(ctx, action + CARDFX_ACTION_SOURCE));
    /* copy the action into the output, read range / target mode; bail out with 0 when there is none */
    guest_call(ctx, PSO3_ActionCtx_Copy_801E23B4, out, action);
    if (guest_call(ctx, PSO3_Attack_GetRangeAndTargetMode, actx, action, sp + CARDFX_STK_RANGE, mode_slot, sp + CARDFX_STK_REQUIRED) == 0 || owner == -1) {
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x70);
        return;
    }
    /* evaluate the four player groups */
    for (s32 group = 0; group < 4; group++) {
        const s32 mode = g_s32(ctx, mode_slot);
        if (mode >= 6 && mode < 10) {
            if (mode >= 8) g_w32(ctx, flags + group * 4, 0);
            g_w32(ctx, mode_slot, 2);
        } else {
            g_w32(ctx, flags + group * 4, guest_call(ctx, PSO3_Attack_TestGroupB_802777FC, actx, action, (u32)group));
            guest_call(ctx, PSO3_Attack_TestGroupA_802779FC, actx, action, (u32)group);
        }
    }
    /* walk every player's card handles and append the valid targets to the output list */
    u32 count = 0;
    for (s32 player = 0; player < 4; player++) {
        for (u32 k = 0; k < 0x24; k++) {
            const u32 handle_at = action + CARDFX_ACTION_HANDLES + k * 2;
            const s16 handle_owner = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (u32)(s32)g_s16(ctx, handle_at));
            if (player != handle_owner) continue;
            const u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, actx, (u32)(s32)g_s16(ctx, handle_at));
            if (rec == 0) continue;
            if (g_s32(ctx, flags + player * 4) == 0 || g_s8(ctx, rec + CARDFX_REC_FORCE) != 0) {
                g_w16(ctx, out + CARDFX_ACTION_HANDLES + count * 2, g_u16(ctx, handle_at));
                count++;
                continue;
            }
            /* otherwise scan the player's field slots for valid targets */
            u32 valid = 0;
            for (u32 j = 0; j < 8; j++) {
                const u32 side = g_u32(ctx, actx + CARDFX_ACTX_SIDES + player * 4);
                const u32 slot_handle = (u32)(s32)g_s16(ctx, side + CARDFX_SIDE_SLOTS + j * 0x10);
                if (guest_call(ctx, PSO3_Card_IsValidTarget, actx, slot_handle) == 0) continue;
                if (guest_call(ctx, PSO3_Attack_ScanGroupB, actx, action, slot_handle) != 0) {
                    g_w16(ctx, out + CARDFX_ACTION_HANDLES + count * 2, (u16)slot_handle);
                    count++;
                }
                valid++;
            }
            /* none valid: list the handle itself when it is a valid target and passes the status condition */
            if (valid != 0) continue;
            if (guest_call(ctx, PSO3_Card_IsValidTarget, actx, (u32)(s32)g_s16(ctx, handle_at)) == 0) continue;
            const s16 required = g_s16(ctx, sp + CARDFX_STK_REQUIRED);
            if (required != -1) {
                const s16 source = g_s16(ctx, action + CARDFX_ACTION_SOURCE);
                if (required != source &&
                    guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles_802788F0, actx, (u32)(s32)required, (u32)(s32)source,
                               (u32)(s32)g_s16(ctx, handle_at), 0xFFFFFFFFu, 0xFFFFFFFFu) == 0)   /* PSO3_StatusSlot_EvalConditionByHandles */
                    continue;
            }
            g_w16(ctx, out + CARDFX_ACTION_HANDLES + count * 2, g_u16(ctx, handle_at));
            count++;
        }
    }
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x70);
}

/* Shared tail of PSO3_TCardAeUnloadA_Update: when the battle state byte (0x804C6F46) is 4 or more, the
 * object releases its hold on the counter at r13-0x3FBC once (+0x48), then registers once on the
 * counter at r13-0x3FB8 (+0x4C) and afterwards counts its own timer (+0x50) up to 300. Below 4 it
 * releases the hold and marks itself for deletion. Leaves r3 as the original does. */
static void unload_tail_p108b(CPUState* ctx, u32 self) {
    ctx->gpr[3] = BATTLE_STATE;
    if (g_s8(ctx, BATTLE_STATE + 6) >= 4) {
        if (g_s32(ctx, self + UNLOAD_COUNTER_A_DONE) == 0) {
            g_w32(ctx, self + UNLOAD_COUNTER_A_DONE, 1);
            ctx->gpr[3] = g_u32(ctx, G_CAMFOCUS_COUNTER);
            g_w32(ctx, G_CAMFOCUS_COUNTER, ctx->gpr[3] - 1);
        }
        if (g_s32(ctx, self + UNLOAD_COUNTER_B_DONE) == 0) {
            g_w32(ctx, self + UNLOAD_COUNTER_B_DONE, 1);
            ctx->gpr[3] = g_u32(ctx, G_BATTLE_UNLOAD_COUNTER_B);
            g_w32(ctx, G_BATTLE_UNLOAD_COUNTER_B, ctx->gpr[3] + 1);
        } else {
            const s32 timer = g_s32(ctx, self + UNLOAD_TIMER);
            ctx->gpr[3] = (u32)timer;
            if (timer < 0x12C) g_w32(ctx, self + UNLOAD_TIMER, (u32)(timer + 1));
        }
    } else {
        if (g_s32(ctx, self + UNLOAD_COUNTER_A_DONE) == 0) {
            g_w32(ctx, self + UNLOAD_COUNTER_A_DONE, 1);
            ctx->gpr[3] = g_u32(ctx, G_CAMFOCUS_COUNTER);
            g_w32(ctx, G_CAMFOCUS_COUNTER, ctx->gpr[3] - 1);
        }
        guest_call(ctx, FN8_MARK_DELETE, self);
    }
}

/* PSO3_TCardAeUnloadA_Update (802CCC04, 132 instructions). r3 unload animation object. Counts its
 * frame (+0x1C). In camera mode 5 it advances the animation time (+0x20) by the r2-0x355C step while
 * the three animation parts (+0x24/+0x28/+0x2C) exist, clamping it to (frame count of part +0x2C) - 1,
 * and then runs the shared tail only when the camera flag bit (halfword +2, bit 0) is set. In any other
 * camera mode it runs the shared tail directly. */
void port_TCardAeUnloadA_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 frame = g_u32(ctx, self + UNLOAD_FRAME);
    g_w32(ctx, self + UNLOAD_FRAME, frame + 1);
    const u32 mode = guest_call(ctx, PSO3_TCameraCtrl_GetCurrentMode, frame);
    if ((mode & 0xFFFFu) == 5) {
        /* advance the animation time and clamp it to the last frame of part C */
        if (g_u32(ctx, self + UNLOAD_PART_A) && g_u32(ctx, self + UNLOAD_PART_B) && g_u32(ctx, self + UNLOAD_PART_C)) {
            set_fpr(ctx, 1, g_f32(ctx, self + UNLOAD_TIME));
            set_fpr(ctx, 0, g_f32(ctx, CP_UNLOAD_STEP));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
            const double bias = read_f64(ctx, MAGIC_DOUBLE_BIAS);
            set_fpr_ps0(ctx, 1, bias);
            write_f32(ctx, self + UNLOAD_TIME, ctx->fpr[0]);
            const u32 last = g_u32(ctx, g_u32(ctx, self + UNLOAD_PART_C) + UNLOAD_PART_C_FRAMES) - 1;
            ctx->gpr[3] = last;
            set_fpr(ctx, 2, g_f32(ctx, self + UNLOAD_TIME));
            set_fpr(ctx, 0, round_to_single(magic108(ctx, sp + 8, last) - bias));
            if (ctx->fpr[2] >= ctx->fpr[0]) {
                set_fpr(ctx, 0, round_to_single(magic108(ctx, sp + 8, last) - bias));
                write_f32(ctx, self + UNLOAD_TIME, ctx->fpr[0]);
            }
        }
        /* the shared tail runs only when the camera flag is set */
        const u32 cam = guest_call(ctx, PSO3_TCameraCtrl_GetCurrentMode_Thunk);
        if (g_u16(ctx, cam + 2) & 1) unload_tail_p108b(ctx, self);
    } else {
        unload_tail_p108b(ctx, self);
    }
    port_frame_leave(ctx, 0x20);
}


/* ---- part3: offline scene entry, blocking field reload, Boma figure models, title player-side layout ---- */

enum {
    BOMA_KIND = 0x540,                /* figure field: Boma kind index (selects grid and model) */
    BOMA_MODEL_BONES = 0x430,         /* model field: bone block */
    BOMA_BONES_NODES = 8,             /* bone block field: node array */
    BOMA_SHARED_MOTIONS = 0x434,      /* shared model field: 8-byte motion entries */
    BOMA_NAMES_MOTION_BASE = 0xDC     /* offset of the motion index words in the 0x8046E3D0 table */
};
#define QUEST_THREAD_SIZE 0x194u      /* sizeof(TQuestThread) */
#define AREA_REF_P3   G_AREA_REF   /* the current area reference (lis 0x804B, -0x60E0) */
#define OBJ_LAYERS_P3 G_GAME_SPECIALCAM_OBJ   /* the scene object layer list (lis 0x804B, -0x5D6C) */
#define FIELD_POS_P3  G_FIELD_POS_P3   /* the field-object position table (lis 0x8049, +0x7980) */

/* The optional quest thread: when r13-0x548C names a quest, allocate a TQuestThread (0x194 bytes)
 * and construct it for that quest. */
static void quest_thread_p3(CPUState* ctx) {
    if (g_u32(ctx, G_QUEST_FILE_MODE_LOAD) == 0) return;
    const u32 thread = guest_call(ctx, FN8_HEAP_ALLOC, QUEST_THREAD_SIZE);
    if (thread) guest_call(ctx, PSO3_TQuestThread_Ctor, thread, g_u32(ctx, G_QUEST_FILE_MODE_LOAD), 0);
}

/* Run the scene object layers once: pre-update, update and present. */
static void run_layers_p3(CPUState* ctx) {
    guest_call(ctx, PSO3_ObjList_PreUpdate_Stub_80133498, OBJ_LAYERS_P3);
    guest_call(ctx, PSO3_Task_UpdateWithLayerMask_80133E70, OBJ_LAYERS_P3);
    guest_call(ctx, PSO3_ObjList_Present_80133440, OBJ_LAYERS_P3);
}



/* One Boma bone grid (part of 801F6090): if grids[kind] is still empty, allocate a 0x18-byte
 * Vec3Grid (f1/f2/f3 from r2 constants, kind 2), store it in grids[kind], and bind it to the shared
 * model's motion entry (word at 0x8046E4AC + motion_off, 8-byte entries of the shared model +0x434)
 * and to the kind's model (+0x430 -> +8) with the given first/last bone numbers. */
static void boma_grid_p3(CPUState* ctx, u32 self, u32 grids, u32 motion_off, u32 first, u32 last) {
    const u32 models = G_BOMA_MODEL_TABLE /* per-kind model pointers */, names = G_BOMA_MOTION_TABLE /* motion table */;
    if (g_u32(ctx, grids + g_u32(ctx, self + BOMA_KIND) * 4) != 0) return;
    u32 grid = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x18);
    /* the grid vector constants: f1 7.0, f2 12.0, f3 1.0 */
    if (grid) {
        set_fpr(ctx, 1, g_f32(ctx, G_BOMA_STEP_FRAME));
        set_fpr(ctx, 2, g_f32(ctx, G_BOMA_TRAIL_END_FRAME));
        set_fpr(ctx, 3, g_f32(ctx, G_F32_ONE_2C00));
        grid = guest_call(ctx, PSO3_Vec3Grid_Alloc, grid, 2, grid);   /* PSO3_Vec3Grid_Alloc (r5 = the block too) */
    }
    const u32 motion = g_u32(ctx, names + BOMA_NAMES_MOTION_BASE + motion_off);
    g_w32(ctx, grids + g_u32(ctx, self + BOMA_KIND) * 4, grid);
    const u32 shared_motions = g_u32(ctx, g_u32(ctx, G_GLOBAL_BOMA_MODEL) + BOMA_SHARED_MOTIONS);
    const u32 at = g_u32(ctx, self + BOMA_KIND) * 4;
    const u32 model = g_u32(ctx, models + at);
    const u32 entry = shared_motions + motion * 8;
    const u32 bones = g_u32(ctx, model + BOMA_MODEL_BONES);
    /* r8 (the bone block) and r9 (the slot offset) are left as the original sets them */
    guest_call(ctx, PSO3_SetGlobal97834_Call3e5bc, g_u32(ctx, grids + at), g_u32(ctx, bones + BOMA_BONES_NODES), g_u32(ctx, entry + 4),
               first, last, bones, at);                                      /* PSO3_SetGlobal97834_Call3e5bc */
}



/* ===================================================================================== */
/* Re-homed drafts of batch105/106 (ports written then, witnesses found or retried now)   */
/* ===================================================================================== */

/* batch105 helper names used by the re-homed 800C6AA8 draft */
#define FN_HEAP_ALLOC        PSO3_Heap_Alloc_80134514   /* PSO3_Heap_Alloc(size) */
#define FN_TOBJECT_CTOR      PSO3_TObject_Ctor_80134A60   /* PSO3_TObject_Ctor(self, parent) */
#define FN_TOBJECT_DTOR      PSO3_TObject_Dtor   /* PSO3_TObject_Dtor(self, flags) */
#define FN_TOBJECT_SETPARENT PSO3_TObject_SetParent   /* PSO3_TObject_SetParent(obj, parent) */
#define FN_REGISTRY_COUNT    PSO3_FieldObjRegistry_CountLow
#define FN_REGISTRY_AT       PSO3_FieldObjRegistry_At   /* PSO3_FieldObjRegistry_At(index) */
#define OBJ_LAYERS           G_GAME_SPECIALCAM_OBJ   /* the scene object layer list */
#define AREA_REF             G_AREA_REF
#define OBJ_VTABLE           0x18          /* TObject virtual table */
#define FN8_CURSOR_ECHO      PSO3_TCCMenuSeqBase_SendCursorEcho   /* PSO3_TCCMenuSeqBase_SendCursorEcho(menu, kind, value) */
#define FN8_LOCAL_BATTLE     PSO3_Battle_IsCardBattleAndLocal5BAC
#define FN8_MARK_DELETE      PSO3_UIObject_MarkForDelete_80017B74   /* PSO3_UIObject_MarkForDelete(obj) */
#define FN8_MSG1E_INIT       PSO3_BattleMsg1E_Init   /* PSO3_BattleMsg1E_Init(packet) */
#define FN8_MSG_SWAP         PSO3_Pkt_ByteSwapHdr16_32   /* PSO3_Pkt_ByteSwapHdr16_32(packet) */
#define FN8_PREV_STATE       PSO3_TCardEntryMenu_ReturnToPrevState   /* PSO3_TCardEntryMenu_ReturnToPrevState(menu) */
#define FN8_REMOTE_BATTLE    PSO3_Battle_IsCardBattleRemoteSide
#define FN8_SEND_EVENT       PSO3_Battle_SendEventPacket_8023E6B0   /* PSO3_Battle_SendEventPacket(battle, packet) */
#define FN8_SET_STATE        PSO3_TCCMenuSeqBase_SetState   /* PSO3_TCCMenuSeqBase_SetState(menu, state) */
#define FN8_STATE_CHANGED    PSO3_TCCMenuSeqBase_IsStateJustChanged   /* PSO3_TCCMenuSeqBase_IsStateJustChanged(menu) */
#define FN8_TOBJECT_CTOR     PSO3_TObject_Ctor_80134A60   /* PSO3_TObject_Ctor(self, parent) */

/* Battle object / message fields shared by the battle event ports below */
enum {
    BATTLE_STATE_BYTE = 0x38,         /* u8: battle state (3 = phase running) */
    BATTLE_PHASE = 0x2C,              /* s32: battle phase */
    BATTLE_TEAM = 0x34,               /* u32: local team index */
    BATTLE_RESULT_BLOCK = 0x1B44,     /* pointer to the result block (+0x8C = last error code) */
    BATTLE_PLAYERS = 0xE00,           /* 4 x pointer: player objects */
    BATTLE_STORY_ANSWERED = 0x1B2C,   /* 4 x u32: story-character answer received */
    BATTLE_PUBLISHED = 0xDC8,         /* u32: power computed and published, attack queue pending */
    RESULT_ERROR = 0x8C,              /* result block: error code */
    PLAYER_FLAGS = 0x248,             /* player object: flag word (0x2000 = waiting for story answers) */
    PLAYER_FLAG_WAIT = 0x2000,
    MSG_ID = 8,                       /* message: event id */
    MSG_PLAYER = 0x10,                /* s16: end-phase message, sender player index */
    MSG_STORY_PLAYER = 0x11,          /* s8: story-character message, sender player index */
    MSG_PHASE_ARG0 = 0x12,            /* s16: end-phase argument */
    MSG_PHASE_ARG1 = 0x14,            /* end-phase argument block */
    EVT1E_ID = 8,                     /* event 1E packet: id copied from the message */
    EVT1E_RESULT = 0x0C,              /* event 1E packet: result byte (end phase) */
    EVT1E_PHASE = 0x0D                /* event 1E packet: phase byte (story character: 1 ack, 2 reply) */
};
#define BATTLE_ERR_BAD_STATE   (-0x5D)   /* error: battle state or phase is wrong */
#define BATTLE_ERR_BAD_PLAYER  (-0x78)   /* error: player index outside 0..3 */
#define BATTLE_ERR_NO_PLAYER   (-0x72)   /* error: no player object in that slot */

/* Card-entry menu fields */
enum {
    ENTRYMENU_WINDOW_FIRST = 0x6C,    /* four window pointers at +0x6C..+0x78 */
    ENTRYMENU_WINDOW_LAST = 0x78,
    ENTRYMENU_CONTROL = 0x88,         /* the control object */
    ENTRYMENU_VT_REMOTE_CURSOR = 0x1C /* vtable slot: follow the remote cursor (menu, entry) */
};
#define RULETEXT_CONFIRM_LEAVE 0x2F   /* rule text id of the leave yes/no question */
#define ENTRYMENU_STATE_MOVE   0x13   /* state after "yes": move the entries */

/* Rule menu battle entries (0x804F2FE8, 0x8C bytes each) */
enum {
    ENTRY_SIZE = 0x8C,
    ENTRY_WEIGHT = 0x64,              /* s16 */
    ENTRY_KIND = 0x66,                /* s8: 0 none, 1 human, 2 COM */
    ENTRY_PLAYER_INDEX = 0x67,        /* s8 */
    ENTRY_OWNER = 0x5C                /* u32: owning player (compared with the local player index) */
};




/* PSO3_Battle_SendEndPhaseMsg (802417AC, 64 instructions). r3 battle, r4 received message.
 * When the local side controls the battle: validate (battle state 3, phase 3, player 0..3),
 * end the player's phase and sweep (result 0), or record error -0x5D / -0x78 / -0x72 in
 * +0x1B44+0x8C; then send the result as event 1E. */
void port_Battle_SendEndPhaseMsg(CPUState* ctx) {
    const u32 battle = ctx->gpr[3], message = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30), packet = sp + 8;
    if (guest_call(ctx, PSO3_Battle_CanLocalControl, battle, message)) {
        /* validate: battle state 3, phase 3, player 0..3 */
        s32 error = 0;
        if (g_u8(ctx, battle + BATTLE_STATE_BYTE) != 3) error = BATTLE_ERR_BAD_STATE;
        if (g_s32(ctx, battle + BATTLE_PHASE) != 3) error = BATTLE_ERR_BAD_STATE;
        guest_call(ctx, PSO3_ByteSwap16At2And16Alt36, message);
        const s32 player = g_s16(ctx, message + MSG_PLAYER);
        if (player < 0 || player >= 4) error = BATTLE_ERR_BAD_PLAYER;
        const u32 state = g_u32(ctx, battle + BATTLE_RESULT_BLOCK);
        if (error == 0) {
            const u32 slot = g_u32(ctx, battle + BATTLE_PLAYERS + (u32)player * 4);
            if (slot) {
                g_w32(ctx, state + RESULT_ERROR, 0);
                guest_call(ctx, PSO3_Battle_EndPhaseAndSweep, slot, (u32)g_s16(ctx, message + MSG_PHASE_ARG0), message + MSG_PHASE_ARG1);   /* EndPhaseAndSweep */
            } else g_w32(ctx, state + RESULT_ERROR, (u32)BATTLE_ERR_NO_PLAYER);
        } else g_w32(ctx, state + RESULT_ERROR, (u32)error);
        /* reply with event 1E carrying the result */
        guest_call(ctx, FN8_MSG1E_INIT, packet);
        g_w32(ctx, packet + EVT1E_ID, g_u32(ctx, message + MSG_ID));
        const u32 state_now = g_u32(ctx, battle + BATTLE_RESULT_BLOCK);
        g_w8(ctx, packet + EVT1E_RESULT, g_u32(ctx, state_now + RESULT_ERROR));
        guest_call(ctx, FN8_MSG_SWAP, packet, state_now);
        guest_call(ctx, FN8_SEND_EVENT, battle, packet);
    }
    port_frame_leave(ctx, 0x30);
}





/* PSO3_TCardEntryMenu_StateConfirmLeave (8028E148, 111 instructions). r3 card-entry menu.
 * On entry lock the windows (flag 0x40) and the control object and ask yes/no (rule text 0x2F).
 * Echo the cursor in local card battles, follow the remote side's cursor; "yes" (entry 0) moves
 * the entries and goes to state 0x13, anything else (or cancel) returns to the previous state. */
void port_TCardEntryMenu_StateConfirmLeave(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    /* on entry: lock the windows and control, ask yes/no */
    if (guest_call(ctx, FN8_STATE_CHANGED, menu)) {
        guest_call(ctx, PSO3_Object_ProcessSub4268);
        for (u32 field = ENTRYMENU_WINDOW_FIRST; field <= ENTRYMENU_WINDOW_LAST; field += 4) {
            const u32 window = g_u32(ctx, menu + field);
            if (window) guest_call(ctx, PSO3_TWindowBase_SetFlag40, window);
        }
        const u32 control = g_u32(ctx, menu + ENTRYMENU_CONTROL);
        if (control) guest_call(ctx, PSO3_TObjControl_SetFlag8, control);
        guest_call(ctx, PSO3_TCardEntryMenu_ShowYesNo, menu, guest_call(ctx, PSO3_RuleText_Get, RULETEXT_CONFIRM_LEAVE));   /* ShowYesNo(RuleText_Get) */
    }
    /* then follow the dialog: echo the local cursor, follow the remote cursor, handle the answer */
    const u32 dialog = guest_call(ctx, PSO3_Global_Get4198);
    if (!dialog) { guest_call(ctx, PSO3_TCCEntryCounter_SendLocalPlayerFF); return; }               /* SendLocalPlayerFF */
    if (guest_call(ctx, FN8_LOCAL_BATTLE)) {
        const u32 entry = guest_call(ctx, PSO3_WindowRef_GetCurrentEntry, dialog);
        guest_call(ctx, FN8_CURSOR_ECHO, menu, 0, (u32)(s32)(s16)entry);
    }
    if (guest_call(ctx, FN8_REMOTE_BATTLE)) {
        const u32 remote = guest_call(ctx, PSO3_Object_Get24B, dialog);
        guest_call(ctx, g_u32(ctx, g_u32(ctx, menu + OBJ8_VTABLE) + ENTRYMENU_VT_REMOTE_CURSOR), menu, remote);
    }
    if (guest_call(ctx, PSO3_WindowRef_GetFlag2, dialog)) {
        if (guest_call(ctx, FN8_LOCAL_BATTLE)) {
            const u32 entry = guest_call(ctx, PSO3_WindowRef_GetCurrentEntry, dialog);
            guest_call(ctx, FN8_CURSOR_ECHO, menu, 1, (u32)(s32)(s16)entry);
        }
        if ((s32)guest_call(ctx, PSO3_WindowRef_GetCurrentEntry, dialog) == 0) {
            guest_call(ctx, PSO3_Mem_MoveThunk6);
            guest_call(ctx, FN8_SET_STATE, menu, ENTRYMENU_STATE_MOVE);
        } else guest_call(ctx, FN8_PREV_STATE, menu);
        guest_call(ctx, PSO3_Object_DeleteWrap_Thunk);
    } else if (guest_call(ctx, PSO3_WindowRef_GetFlag4, dialog)) {
        if (guest_call(ctx, FN8_LOCAL_BATTLE)) guest_call(ctx, FN8_CURSOR_ECHO, menu, 2, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_Object_DeleteWrap_Thunk);
        guest_call(ctx, FN8_PREV_STATE, menu);
    }
}

/* PSO3_Battle_SendStoryCharacterEvent (8023FD3C, 120 instructions). r3 battle, r4 message.
 * When the local side controls the battle: acknowledge (event 1E phase 1) and mark the sender's
 * story-character choice done. Once every opposing story character (not flag 2) has answered,
 * clear their wait flags (0x2000), compute power, publish, then step the attack queue; otherwise
 * set the sender's wait flag. Reply with event 1E phase 2. */
void port_Battle_SendStoryCharacterEvent(CPUState* ctx) {
    const u32 battle = ctx->gpr[3], message = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x40);
    if (guest_call(ctx, PSO3_Battle_CanLocalControl, battle, message)) {
        guest_call(ctx, PSO3_ByteSwap16At2_Thunk41, message);
        /* acknowledge with event 1E phase 1 */
        const u32 ack = sp + 0x18, reply = sp + 8;
        guest_call(ctx, FN8_MSG1E_INIT, ack);
        u32 id = g_u32(ctx, message + MSG_ID);
        g_w32(ctx, ack + EVT1E_ID, id);
        g_w8(ctx, ack + EVT1E_PHASE, 1);
        guest_call(ctx, FN8_MSG_SWAP, ack, id);
        guest_call(ctx, FN8_SEND_EVENT, battle, ack);
        if (battle) {
            g_w32(ctx, battle + BATTLE_STORY_ANSWERED + (u32)g_s8(ctx, message + MSG_STORY_PLAYER) * 4, 1);
            u32 all = 1;
            for (u32 i = 0; i < 4; i++) {
                const u32 slot = battle + i * 4;
                const u32 player = g_u32(ctx, slot + BATTLE_PLAYERS);
                ctx->gpr[3] = player;
                if (!player) continue;
                if (g_u32(ctx, battle + BATTLE_TEAM) == guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, player)) continue;   /* Session_GetTeamIndex */
                const u32 story = guest_call(ctx, PSO3_Session_GetStoryCharacter_8023C03C, g_u32(ctx, slot + BATTLE_PLAYERS));       /* Session_GetStoryCharacter */
                if (guest_call(ctx, PSO3_Object_Mask50_80238D7C, story, 2)) continue;
                if (g_u32(ctx, slot + BATTLE_STORY_ANSWERED) == 0) { all = 0; break; }
            }
            if (all && g_u32(ctx, battle + BATTLE_PUBLISHED) == 0) {
                for (u32 i = 0; i < 4; i++) {
                    const u32 player = g_u32(ctx, battle + BATTLE_PLAYERS + i * 4);
                    ctx->gpr[3] = player;
                    if (!player) continue;
                    g_w32(ctx, player + PLAYER_FLAGS, g_u32(ctx, player + PLAYER_FLAGS) & ~(u32)PLAYER_FLAG_WAIT);
                    guest_call(ctx, PSO3_Player_PublishState_8023BD98, g_u32(ctx, battle + BATTLE_PLAYERS + i * 4), 0, 0xE00 + i * 4);   /* Player_PublishState */
                }
                guest_call(ctx, PSO3_Battle_ComputePowerAndPublish, battle);                     /* Battle_ComputePowerAndPublish */
                g_w32(ctx, battle + BATTLE_PUBLISHED, 1);
            } else {
                const u32 player = g_u32(ctx, battle + BATTLE_PLAYERS + (u32)g_s8(ctx, message + MSG_STORY_PLAYER) * 4);
                g_w32(ctx, player + PLAYER_FLAGS, g_u32(ctx, player + PLAYER_FLAGS) | (u32)PLAYER_FLAG_WAIT);
                guest_call(ctx, PSO3_Player_PublishState_8023BD98, g_u32(ctx, battle + BATTLE_PLAYERS + (u32)g_s8(ctx, message + MSG_STORY_PLAYER) * 4), 0);
            }
            if (g_u32(ctx, battle + BATTLE_PUBLISHED)) {
                guest_call(ctx, PSO3_Battle_StepAttackQueue, battle);                     /* Battle_StepAttackQueue */
                g_w32(ctx, battle + BATTLE_PUBLISHED, 0);
            }
        }
        /* reply with event 1E phase 2 */
        guest_call(ctx, FN8_MSG1E_INIT, reply);
        id = g_u32(ctx, message + MSG_ID);
        g_w32(ctx, reply + EVT1E_ID, id);
        g_w8(ctx, reply + EVT1E_PHASE, 2);
        guest_call(ctx, FN8_MSG_SWAP, reply, id);
        guest_call(ctx, FN8_SEND_EVENT, battle, reply);
    }
    port_frame_leave(ctx, 0x40);
}




/* PSO3_RuleMenu_RegisterPlayers (802C640C, 117 instructions).
 * Re-register the four battle entries (0x804F2FE8, 0x8C bytes each; +0x66 kind 1 human / 2 COM,
 * +0x67 player index, +0x64 weight). In card battles COM entries register only on the local
 * host, the local human always, and other humans when not yet in a battle context. */
void port_RuleMenu_RegisterPlayers(CPUState* ctx) {
    const u32 entries = G_RESULT_TABLE;
    #define FN_REGISTER_ENTRY PSO3_Battle_RegisterPlayerEntry   /* PSO3_Battle_RegisterPlayerEntry(index, entry, com, 0) */
    #define FN_SET_WEIGHT     PSO3_Table_SetWeightPtr   /* PSO3_Table_SetWeightPtr(index, weight) */
    /* card battles: COM entries only on the local host, the local human always, other humans when not in a battle context */
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C)) {
        guest_call(ctx, PSO3_StaticInit_Set4xMinus1);
        for (u32 i = 0; i < 4; i++) {
            const u32 entry = entries + i * ENTRY_SIZE;
            const u32 kind = g_u8(ctx, entry + ENTRY_KIND);
            ctx->gpr[3] = kind;
            if ((s8)kind == 0) continue;
            const u32 index = (u32)g_s8(ctx, entry + ENTRY_PLAYER_INDEX);
            if ((s8)kind == 2) {
                if (!guest_call(ctx, PSO3_Battle_IsLocalIdxEq5BAC, kind)) continue;
                guest_call(ctx, FN_REGISTER_ENTRY, index, entry, 1, 0);
                guest_call(ctx, PSO3_Str_CopyN, (u32)g_s8(ctx, entry + ENTRY_PLAYER_INDEX));
                guest_call(ctx, FN_SET_WEIGHT, (u32)g_s8(ctx, entry + ENTRY_PLAYER_INDEX), (u32)g_s16(ctx, entry + ENTRY_WEIGHT));
                continue;
            }
            const u32 local = (u32)(s32)(s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex, kind);   /* GetLocalPlayerIndex */
            if (g_u32(ctx, entry + ENTRY_OWNER) == local) {
                guest_call(ctx, FN_REGISTER_ENTRY, index, entry, 0, 0);
                continue;
            }
            if (guest_call(ctx, PSO3_Battle_IsFlag4404Set, local)) continue;        /* IsFlag4404Set */
            if (!guest_call(ctx, PSO3_Battle_IsLocalIdxEq5BAC)) continue;
            if (guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, i)) continue;            /* PlayerBattleCtx_GetIfNotInBattle */
            guest_call(ctx, FN_REGISTER_ENTRY, (u32)g_s8(ctx, entry + ENTRY_PLAYER_INDEX), entry, 1, 0);
            guest_call(ctx, PSO3_Str_CopyN, (u32)g_s8(ctx, entry + ENTRY_PLAYER_INDEX));
            guest_call(ctx, FN_SET_WEIGHT, (u32)g_s8(ctx, entry + ENTRY_PLAYER_INDEX), 0);
        }
    } else {
        /* other scenes: register every human and COM entry */
        guest_call(ctx, PSO3_StaticInit_Set4xMinus1);
        for (u32 i = 0; i < 4; i++) {
            const u32 entry = entries + i * ENTRY_SIZE;
            const s32 kind = g_s8(ctx, entry + ENTRY_KIND);
            if (kind == 1) guest_call(ctx, FN_REGISTER_ENTRY, (u32)g_s8(ctx, entry + ENTRY_PLAYER_INDEX), entry, 0, 0);
            else if (kind == 2) {
                guest_call(ctx, FN_REGISTER_ENTRY, (u32)g_s8(ctx, entry + ENTRY_PLAYER_INDEX), entry, 1, 0);
                guest_call(ctx, FN_SET_WEIGHT, (u32)g_s8(ctx, entry + ENTRY_PLAYER_INDEX), (u32)g_s16(ctx, entry + ENTRY_WEIGHT));
            }
        }
    }
    #undef FN_REGISTER_ENTRY
    #undef FN_SET_WEIGHT
}



